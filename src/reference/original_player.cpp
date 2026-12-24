#include "reference/original_player.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string_view>
#include <thread>
#include <utility>
#include "guest/guest.h"
#include "reference/original_state.h"
#include "win32/host.h"

namespace airxonix::reference {
using namespace axy;
namespace fs = std::filesystem;
namespace {
enum Key : uint32_t { Enter = 0x0d, Escape = 0x1b, Space = 0x20, Left = 0x25, Up = 0x26, Right = 0x27, Down = 0x28 };
constexpr uint64_t kPatience = 4000;            // steps without the expected screen before the tour gives up
// Steps of play after which the tour interrupts a level.
constexpr uint64_t kPauseAt = 300, kSaveAt = 700, kReturnAt = 1100, kLoadAt = 1700, kQuitAt = 9000;
// With a schedule the runtime moves its clock by 1 ms and the rest is added here.
uint32_t runtime_step(const PlayOptions& o) { return o.schedule.empty() ? o.step_ms : 1; }
} // namespace

bool copy_profile(const fs::path& from, const fs::path& to, std::string& error) {
    std::error_code ec;
    if (!fs::is_directory(from)) {
        const fs::path name = from.filename() == "hscore.bin" ? "hscore.bin" : "gameinf.bin";
        if (fs::copy_file(from, to / name, ec)) return true;
        error = "cannot copy " + from.string();
        return false;
    }
    for (const char* name : {"gameinf.bin", "hscore.bin"})
        if (fs::exists(from / name) && !fs::copy_file(from / name, to / name, ec)) { error = "cannot copy " + (from / name).string(); return false; }
    return true;
}

Tour::Tour(bool menus) {
    if (!menus) return;
    using enum Screen;
    begin({
        {MainMenu, Down}, {MainMenu, Enter},                                                // options
        {Options, Right, 60}, {Options, Left, 90}, {Options, Down}, {Options, Left, 60}, {Options, Right, 60}, {Options, Down}, {Options, Left, 50}, {Options, Right, 50},
        {Options, Down}, {Options, Enter}, {Options, Right}, {Options, Left}, {Options, Right}, {Options, Down}, {Options, Enter},  // speech, then controls
        {Controls, 'W'}, {Controls, 'S'}, {Controls, 'A'}, {Controls, 'D'}, {Controls, Enter, 4, 200},
        {Options, Down, 4, 200}, {Options, Enter},
        {MainMenu, Down, 4, 200}, {MainMenu, Enter},                                        // high scores
        {HighScores, Right, 4, 150}, {HighScores, Right, 4, 150}, {HighScores, Left, 4, 150}, {HighScores, Escape, 4, 100},
        {MainMenu, Down, 4, 200}, {MainMenu, Enter},                                        // information, two pages
        {Help, Enter, 4, 700}, {Help, Enter, 4, 900},
        {MainMenu, Up, 4, 200}, {MainMenu, Up}, {MainMenu, Up}, {MainMenu, Enter},          // choice of the game, left again
        {GameSelect, Down}, {GameSelect, Down}, {GameSelect, Up}, {GameSelect, Escape, 4, 100},
        {MainMenu, Enter, 4, 200},                                                          // saved games: none yet
        {GameSelect, Down}, {GameSelect, Down}, {GameSelect, Down}, {GameSelect, Down}, {GameSelect, Down}, {GameSelect, Enter, 4, 100},
        {LoadGame, Down, 4, 100}, {LoadGame, Down}, {LoadGame, Up}, {LoadGame, Escape, 4, 100},
    });
}
void Tour::begin(std::vector<Stop> stops) {
    std::ranges::reverse(stops);
    stops_ = std::move(stops);
    waiting_since_ = 0;
}

std::vector<AutoKey> Tour::update(const GameState& s, uint64_t step) {
    using enum Screen;
    std::vector<AutoKey> keys;
    if (held_ && step >= release_at_) { keys.push_back({held_, false}); held_ = 0; ready_since_ = step; }
    if (s.screen == Play && ++play_steps_ && stops_.empty()) switch (play_steps_) {
    case kPauseAt: begin({{Play, 'P', 4, 0}, {Pause, Space, 4, 200}}); break;
    case kSaveAt: begin({{Play, Escape, 4, 0}, {GameMenu, Down, 4, 100}, {GameMenu, Enter, 4, 40}, {SaveGame, Down, 4, 100}, {SaveGame, Enter, 4, 60}}); break;
    case kReturnAt: begin({{Play, Escape, 4, 0}, {GameMenu, Up, 4, 60}, {GameMenu, Down, 4, 40}, {GameMenu, Escape, 4, 60}}); break;
    case kLoadAt: begin({{Play, Escape, 4, 0}, {GameMenu, Down, 4, 100}, {GameMenu, Down, 4, 40}, {GameMenu, Enter, 4, 40}, {LoadGame, Down, 4, 100}, {LoadGame, Enter, 4, 60}}); break;
    case kQuitAt: begin({{Play, Escape, 4, 0}, {GameMenu, Up, 4, 60}, {GameMenu, Up, 4, 40}, {GameMenu, Up, 4, 40}, {GameMenu, Enter, 4, 60}}); break;
    default: break;
    }
    const bool takes = s.takes_keys || s.screen == Play || s.screen == Pause || s.screen == GameMenu;
    if (s.screen != screen_ || takes != taking_) { screen_ = s.screen; taking_ = takes; ready_since_ = step; }
    if (stops_.empty() || held_) return keys;
    if (!waiting_since_) waiting_since_ = step;
    const Stop& next = stops_.back();
    if (step - waiting_since_ > kPatience) { stops_.clear(); return keys; }     // another way than expected: the autopilot goes on
    if (s.screen != next.screen || !takes || step - ready_since_ < uint64_t(next.pause)) return keys;
    keys.push_back({next.key, true});
    held_ = next.key; release_at_ = step + uint64_t(next.hold);
    stops_.pop_back();
    waiting_since_ = 0;
    return keys;
}

std::vector<KeyEvent> RecklessPlayer::update(const GameState& s, uint64_t step) {
    constexpr uint64_t kTurnSteps = 37, kLetterSteps = 30, kRestartAfter = 25;
    constexpr uint32_t kBackspace = 0x08;
    constexpr uint32_t kWay[] = {Up, Right, Up, Left, Down, Right, Right, Down, Left, Up, Left};    // hits its own trail now and then
    constexpr std::string_view kName = "Anna";
    std::vector<KeyEvent> events;
    const auto let_go = [&] { if (held_) events.push_back({KeyEvent::Release, std::exchange(held_, 0)}); };
    if (s.entering_name) {
        let_go();
        if (step < next_letter_) return events;
        next_letter_ = step + kLetterSteps;
        if (typed_ < kName.size()) events.push_back({KeyEvent::Type, uint8_t(kName[typed_])});
        else if (typed_ == kName.size()) events.append_range(std::array{KeyEvent{KeyEvent::Press, kBackspace}, KeyEvent{KeyEvent::Release, kBackspace}});
        else events.append_range(std::array{KeyEvent{KeyEvent::Press, Enter}, KeyEvent{KeyEvent::Release, Enter}});
        ++typed_;
        return events;
    }
    typed_ = 0;
    if (s.screen != Screen::Play) { let_go(); return events; }
    if (step < next_turn_) return events;
    let_go();
    next_turn_ = step + kTurnSteps;
    if (turns_ == kRestartAfter && !std::exchange(restarted_, true)) {                              // the level from its beginning
        events.append_range(std::array{KeyEvent{KeyEvent::Press, kBackspace}, KeyEvent{KeyEvent::Release, kBackspace}});
        return events;
    }
    held_ = kWay[turns_++ % std::size(kWay)];
    events.push_back({KeyEvent::Press, held_});
    return events;
}

OriginalPlayer::OriginalPlayer(PlayOptions o) : options_(std::move(o)), pilot_(options_.mode, options_.all_modes), tour_(options_.menus) {
    std::string dir = (fs::temp_directory_path() / "airxonix-reference-XXXXXX").string();
    if (::mkdtemp(dir.data())) scratch_ = dir;
    save_dir_ = scratch_ / "saves";
    pilot_.set_steering(!options_.reckless);
}
OriginalPlayer::~OriginalPlayer() { std::error_code ec; if (!scratch_.empty()) fs::remove_all(scratch_, ec); }

bool OriginalPlayer::read_schedule(std::string& error) {
    std::ifstream in(options_.schedule);
    if (!in) { error = "cannot read " + options_.schedule.string(); return false; }
    for (std::string line; std::getline(in, line);) {
        std::istringstream words(line);
        std::string what;
        uint64_t step = 0;
        uint32_t value = 0, down = 0;
        if (!(words >> what) || what[0] == '#') continue;
        words >> step;
        if (what == "clock") options_.clock_start = uint32_t(step);
        else if (what == "stop") options_.steps = std::min(options_.steps, step);
        else if (what == "dt" && words >> value) scheduled_lengths_[step] = value;
        else if (what == "key" && words >> std::hex >> value >> std::dec >> down) scheduled_keys_.insert({step, {down ? KeyEvent::Press : KeyEvent::Release, value}});
        else if (what == "text" && words >> std::hex >> value) scheduled_keys_.insert({step, {KeyEvent::Type, value}});
        else if (what == "poke" && words >> std::hex >> value >> down) scheduled_keys_.insert({step, {KeyEvent::Poke, value, down}});
    }
    return true;
}

bool OriginalPlayer::play(std::string& error) {
    if (scratch_.empty()) { error = "cannot create a scratch folder"; return false; }
    if (!options_.schedule.empty() && !read_schedule(error)) return false;
    fs::create_directories(save_dir_);
    if (!options_.profile.empty() && !copy_profile(options_.profile, save_dir_, error)) return false;
    StartOptions o;
    o.game_dir = options_.game_dir; o.save_dir = save_dir_; o.registry_file = scratch_ / "registry.ini";
    o.height = options_.height; o.aspect = options_.aspect; o.sound = options_.sound; o.high_quality = options_.high_quality;
    o.step_ms = runtime_step(options_);
    o.sleep_really = false; o.clock_start = options_.clock_start; 
    o.before_start = [this] {
        constexpr uint32_t kDrawScreenBorder = 0x405b00;
        constexpr uint8_t kReturn[] = {0xc3}, kPushFrame[] = {0x55};        // the runtime makes the function return at once
        if (options_.screen_border) guest::patch(guest_address(kDrawScreenBorder), kReturn, kPushFrame);
        if (before_start) before_start();
    };
    ::setenv("SDL_AUDIO_DRIVER", "dummy", 1);
    proton::set_frame_hook(finish_frame);
    if (!start_game(o, *this, error)) return false;
    while (!guest::has_exited()) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    for (int i = 0; i < 200 && guest::live_threads(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    if (guest::crashed()) error = "the original crashed";
    else error = complaint_;
    return error.empty();
}
void OriginalPlayer::stop() { guest::request_exit(0); }

void OriginalPlayer::present(std::shared_ptr<gfx::Frame> f) { frame_ = std::move(f); }

std::vector<KeyEvent> OriginalPlayer::keys_of_this_step() {
    std::vector<KeyEvent> events;
    if (!options_.schedule.empty()) {
        for (auto [it, end] = scheduled_keys_.equal_range(step_); it != end; ++it) events.push_back(it->second);
        return events;
    }
    const GameState* s = state_of(frame_.get());
    if (!s) return events;
    std::vector<AutoKey> keys = tour_.update(*s, step_);
    if (!tour_.busy() && !(options_.reckless && s->entering_name)) keys.append_range(pilot_.update(*s, step_));
    for (const AutoKey& k : keys) events.push_back({k.down ? KeyEvent::Press : KeyEvent::Release, k.vk});
    if (options_.reckless && !tour_.busy()) events.append_range(reckless_.update(*s, step_));
    return events;
}

uint32_t OriginalPlayer::picture_time() const { return win32::now_ms() - runtime_step(options_); }

void OriginalPlayer::between_steps() {
    ++step_;
    if (on_step) on_step({step_, *frame_, state_of(frame_.get())});
    if (step_ >= options_.steps) { stop(); return; }
    const std::vector<KeyEvent> keys = keys_of_this_step();
    for (const KeyEvent& k : keys) {
        if (k.kind == KeyEvent::Type) win32::post_text(win32::to_utf8(std::string(1, char(k.code))));
        else if (k.kind == KeyEvent::Poke) guest::ref<uint32_t>(guest_address(k.code)) = k.value;
        else win32::post_key(k.code, 0, k.code >= Left && k.code <= Down, k.kind == KeyEvent::Press, false);
    }
    if (!options_.schedule.empty()) {
        const auto change = scheduled_lengths_.upper_bound(step_);          // the last one up to this step holds
        const uint32_t length = change == scheduled_lengths_.begin() ? options_.step_ms : std::prev(change)->second;
        win32::advance_time(length - runtime_step(options_));
    }
    if (on_input) on_input(keys);
}
int OriginalPlayer::message_box(std::string_view text, std::string_view, uint32_t) {
    complaint_ = "the original shows a message: " + std::string(text);
    stop();
    return 1;
}
} // namespace airxonix::reference
