#include "app/session.h"
#include <algorithm>
#include <chrono>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <ctime>
#include <fstream>
#include <fcntl.h>
#include <sys/file.h>
#include <thread>
#include <unistd.h>
#include "core/atomic_file.h"
#include "core/log.h"
#include "core/paths.h"
#include "app/profile_directory.h"
#include "app/sound_output.h"
#include "data/installed.h"
#include "data/music_files.h"
#include "formats/saves.h"
#include "game/fingerprint.h"
#include "game/game.h"
#include "game/levels.h"
#include "presentation/counters.h"
#include "presentation/hud.h"
#include "version.h"

namespace fs = std::filesystem;
using namespace axy;
namespace airxonix {
namespace {
constexpr uint64_t kHashEvery = 250;
fs::path ghost_file(const fs::path& dir, int mode, int level) { return dir / std::format("{}-{:02}.ghost", mode, level); }
constexpr bool is_cleared(Screen s) { return s == Screen::LevelClear || s == Screen::ModeComplete; }

// The original believes its options file: with a line that does not exist its menu cannot start a game, and a key code beyond
// the table of 256 makes it read foreign memory. Every value that is possible stays, the others get the original's default.
// Returns how many were replaced; the file as it was is kept beside it.
int repair_options(const fs::path& save_dir) {
    const auto path = resolve_nocase(save_dir, "gameinf.bin");
    if (!path) return 0;
    const std::string data = read_file(*path).value_or("");
    if (data.size() < sizeof(GameOptions)) return 0;       // the game starts with its defaults
    GameOptions found;
    std::memcpy(&found, data.data(), sizeof found);
    GameOptions good{.speed = 800, .sound_volume = 1000, .music_volume = 800, .game_select_line = 0, .high_score_mode = 0, .key_forward = 'A', .key_backward = 'Z', .key_left = 'X', .key_right = 'C', .speech = 1, .slots = {}, .last_slot = 0};
    int replaced = 0;
    const auto keep = [&](auto GameOptions::* field) {
        GameOptions tried = good;
        tried.*field = found.*field;
        if (formats::check(tried).empty()) good = tried; else ++replaced;
    };
    keep(&GameOptions::speed); keep(&GameOptions::sound_volume); keep(&GameOptions::music_volume); keep(&GameOptions::game_select_line); keep(&GameOptions::high_score_mode);
    good.speech = found.speech;
    for (auto key : {&GameOptions::key_forward, &GameOptions::key_backward, &GameOptions::key_left, &GameOptions::key_right}) if (found.*key < 256) good.*key = found.*key; else ++replaced;
    if (found.last_slot <= kSaveSlotCount) good.last_slot = found.last_slot; else ++replaced;
    for (size_t i = 0; i < std::size(good.slots); ++i) {
        GameOptions tried = good;
        tried.slots[i] = found.slots[i];
        if (formats::check(tried).empty()) good = tried; else ++replaced;
    }
    if (!replaced) return 0;
    std::error_code ec;
    fs::copy_file(*path, path->string() + ".damaged", fs::copy_options::overwrite_existing, ec);
    return write_file_atomic(*path, std::string_view(reinterpret_cast<const char*>(&good), sizeof good)) ? replaced : 0;
}
constexpr char kGhostMagic[8] = {'A', 'X', 'X', 'G', 'H', 'O', 'S', '1'};
} // namespace

std::string Session::edition(const fs::path& game_dir) {
    std::string ignored;
    const auto data = data::load_installed(game_dir, ignored);
    return data ? data->edition : "";
}

struct Session::Checkpoint {
    game::Game game;
    uint64_t step = 0;
    size_t events = 0, marks = 0, hashes = 0;          // of the recording
    Ghost track;
    uint32_t attempt_ms = 0;
    bool track_complete = false;
};

Session::Session(SessionOptions o) : options_(std::move(o)), timeline_(options_.replay ? options_.replay->step_ms : options_.settings.step_ms) {
    if (options_.autopilot_mode) pilot_.emplace(*options_.autopilot_mode, options_.autopilot_all_modes);
}
Session::~Session() {
    stop();
    std::error_code ec;
    if (!scratch_.empty()) fs::remove_all(scratch_, ec);
    if (lock_ >= 0) ::close(lock_);
}

// The player's own files stay untouched: the game gets a copy.
bool Session::open_scratch(std::string& error) {
    std::string t = (fs::temp_directory_path() / "airxonix-session-XXXXXX").string();
    if (!::mkdtemp(t.data())) { error = "cannot create a temporary directory"; return false; }
    scratch_ = t;
    std::error_code ec;
    if (!options_.replay) {
        for (const char* n : Replay::kFiles) if (const auto p = resolve_nocase(options_.save_dir, n)) fs::copy_file(*p, scratch_ / n, ec);
    } else for (const char* n : Replay::kFiles)
        if (const auto f = options_.replay->files.find(n); f != options_.replay->files.end()) std::ofstream(scratch_ / n, std::ios::binary) << f->second;
    return true;
}

bool Session::open_profile(std::string& error) {
    const fs::path& dir = options_.save_dir;
    std::error_code ec;
    fs::create_directories(dir, ec);
    lock_ = ::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (lock_ < 0) { error = "cannot use " + dir.string() + ": " + std::strerror(errno); return false; }
    if (::flock(lock_, LOCK_EX | LOCK_NB) != 0) { error = "This profile is in use by another running game. Close it or choose another profile."; return false; }
    for (const auto& e : fs::directory_iterator(dir, ec)) { // left by a crash while saving
        const std::string n = e.path().filename().string();
        if (n.starts_with(".") && n.ends_with(".tmp")) fs::remove(e.path(), ec);
    }
    return true;
}

void Session::begin_recording(const game::Setup& setup, const CustomLevel* level) {
    recording_on_ = true;
    Replay& r = recording_;
    r.edition = setup.data->edition; r.application = AXY_VERSION; r.step_ms = int(step_ms_); r.aspect = setup.screen.aspect; r.screen_height = setup.screen.height;
    r.clock_start = setup.clock_start; r.sound = options_.sound; r.profile = options_.settings.profile;
    if (level) r.custom_level = to_text(*level);
    const std::time_t t = std::time(nullptr);
    std::tm tm{}; gmtime_r(&t, &tm);
    char text[32]; std::strftime(text, sizeof text, "%Y-%m-%dT%H:%M:%SZ", &tm);
    r.created = text;
    for (const char* n : Replay::kFiles) if (const auto contents = setup.files->read(n)) r.files[n] = *contents;
}

bool Session::start(std::string& error) {
    const Settings& set = options_.settings;
    const bool scratch = options_.replay || options_.scratch;
    if (!(scratch ? open_scratch(error) : open_profile(error))) return false;
    const fs::path& save_dir = scratch ? scratch_ : options_.save_dir;
    if (!options_.replay) {
        if (const int n = repair_options(save_dir)) notice(std::format("The options file was damaged: {} values were set back. The old file is kept as gameinf.bin.damaged.", n));
        if (::access(save_dir.c_str(), W_OK) != 0) notice("This profile cannot be written to: options, saved games and scores will be lost.");
    }

    game::Setup setup;
    setup.data = data::load_installed(set.game_dir, error);
    if (!setup.data) return false;
    setup.files = std::make_shared<ProfileDirectory>(save_dir, [this](std::string problem) { notice(std::move(problem)); });
    setup.music = std::make_shared<data::MusicFiles>(set.game_dir);
    setup.screen.aspect = options_.aspect;
    step_ms_ = uint32_t(set.step_ms);

    std::shared_ptr<CustomLevel> level;
    const auto take_level = [&](std::optional<CustomLevel> found) { if (found) level = std::make_shared<CustomLevel>(std::move(*found)); return level != nullptr; };
    if (options_.replay) {
        const Replay& r = *options_.replay;
        if (r.edition != setup.data->edition) { error = "This replay was recorded with another edition of the game."; return false; }
        if (!r.custom_level.empty() && !take_level(parse_level(r.custom_level, error))) return false;
        step_ms_ = uint32_t(r.step_ms); setup.screen.aspect = r.aspect; setup.screen.height = r.screen_height; setup.clock_start = r.clock_start;
        timeline_.set_unlimited(options_.unlimited || options_.fast_forward_to);
    } else {
        // The game derives its first music track from the system's running time; nothing else depends on it.
        setup.clock_start = options_.clock_start ? *options_.clock_start : 60'000 + uint32_t(std::chrono::system_clock::now().time_since_epoch().count() / 1'000'000 % 1'000'000);
        timeline_.set_unlimited(options_.unlimited);
        if (!options_.custom_level.empty() && !take_level(load_level(options_.custom_level, error))) return false;
    }
    if (level) if (const auto problems = validate(*level); !playable(problems)) { error = "The level cannot be played: " + problems.front().text; return false; }
    if (!options_.replay && !options_.record_to.empty()) begin_recording(setup, level.get());

    if (options_.sound) {
        constexpr audio::Output kOutputs[] = {audio::Output::Original, audio::Output::Clean, audio::Output::Headphones};
        audio::set_output(kOutputs[size_t(set.sound_output)]);
        std::string problem;
        if (!mixer_.open(set.audio_device, problem)) notice("No sound: " + problem);
        sound_ = std::make_shared<GameSound>(mixer_);
        setup.sound_output = sound_;
        set_volumes(set.master_volume, set.music_volume, set.effects_volume);
    }
    set_counter_style(counter_style(set));
    game_ = std::make_unique<game::Game>(setup);
    game_->canvas.adjust = hud_placer(setup.screen.aspect);
    game_->custom_level = std::move(level);
    thread_ = std::thread([this] { run(); });
    return true;
}

void Session::set_volumes(int master, int music, int effects) {
    mixer_.set_volumes(master, 100, 100);
    if (sound_) sound_->set_volumes(music, effects);
}
void Session::set_audio_paused(bool on) { mixer_.set_paused(on); }

void Session::let_the_game_save() {
    if (replaying() || !scratch_.empty()) return;
    timeline_.set_unlimited(true);
    timeline_.set_paused(false);
    const auto end = Timeline::Clock::now() + std::chrono::seconds(2);
    while (Timeline::Clock::now() < end && !ended_) {
        const auto frame = timeline_.view(Timeline::Clock::now(), true).current;
        const GameState* s = state_of(frame.get());
        // These write their file only after they have faded out.
        constexpr Screen kWritingLate[] = {Screen::HighScores, Screen::Options, Screen::Controls, Screen::SaveGame};
        if (!s || std::ranges::find(kWritingLate, s->screen) == std::end(kWritingLate)) return;
        const int vk = s->entering_name ? 13 : 27;
        input_.push({InputEvent::Key, vk, 1, 0, {}}, now_ms());
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        input_.push({InputEvent::Key, vk, 0, 0, {}}, now_ms());
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
}
void Session::stop() {
    stopping_ = true;
    timeline_.close();
    if (thread_.joinable()) thread_.join();
    mixer_.close();
}
double Session::now_ms() const { return std::chrono::duration<double, std::milli>(Timeline::Clock::now().time_since_epoch()).count(); }

// ---- the game thread ------------------------------------------------------------------------------------
void Session::run() {
    uint32_t elapsed_ms = 0;
    while (!stopping_) {
        auto picture = game_->step(elapsed_ms);
        if (!picture || !present(std::move(picture))) break;
        elapsed_ms = step_ms_;
        check_hash();
        answer_requests();
    }
    ended_ = true;
}

bool Session::present(std::shared_ptr<gfx::Frame> f) {
    const uint64_t step = ++step_;
    const auto state = observe(*game_);
    const GameState* before = state_of(last_.get());
    f->tick = step; f->step_ms = step_ms_;
    f->game = state;
    f->discontinuity = !before || is_cut(*before, *state);
    place_interface(*f);
    if (before) compare(*before, *state);
    last_ = f;
    if (step_hook_) step_hook_(f, step);
    bool last_step = options_.stop_after && step >= options_.stop_after;
    if (replaying()) {
        if (options_.fast_forward_to && step >= options_.fast_forward_to) { options_.fast_forward_to = 0; timeline_.set_unlimited(options_.unlimited); }
        last_step |= step >= options_.replay->steps;
    }
    if (!timeline_.submit(std::move(f)) || last_step) return false;
    deliver_input(state.get());
    return true;
}

void Session::deliver(const InputEvent& e) {
    engine::Keys& keys = game_->keys;
    if (e.type == InputEvent::Text) for (const uint8_t c : to_code_page(e.text)) keys.type(c);
    else if (e.b) keys.press(uint32_t(e.a));
    else keys.release(uint32_t(e.a));
}
void Session::deliver_input(const GameState* now) {
    const uint64_t step = step_;
    if (replaying()) {
        const auto& events = options_.replay->events;
        for (; next_event_ < events.size() && events[next_event_].step <= step; ++next_event_) deliver(events[next_event_].input);
        double ignored = 0;
        input_.take(now_ms(), 0, ignored);
        return;
    }
    const auto play = [&](const InputEvent& e) {
        deliver(e);
        if (recording_on_) recording_.events.push_back({step, e});
    };
    if (pilot_ && now) for (const AutoKey& k : pilot_->update(*now, step)) play({InputEvent::Key, int(k.vk), k.down ? 1 : 0, 0, {}});
    double age = 0;
    for (const InputEvent& e : input_.take(now_ms(), options_.settings.input_buffer_ms, age)) play(e);
    if (age > 0) input_age_ = age;
}

void Session::check_hash() {
    const uint64_t step = step_;
    if (step % kHashEvery != 0) return;
    if (recording_on_) recording_.hashes.emplace_back(step, game::fingerprint(*game_));
    if (!replaying()) return;
    const auto& h = options_.replay->hashes;
    while (next_hash_ < h.size() && h[next_hash_].first < step) ++next_hash_;
    if (next_hash_ == h.size() || h[next_hash_].first != step) return;
    ++hashes_checked_;
    if (h[next_hash_].second != game::fingerprint(*game_) && !diverged_) { diverged_ = step; log::warn(log::Cat::Simulation, "the replay diverged at step {}", step); }
}

void Session::answer_requests() {
    const int request = request_.exchange(0);
    if (!request || replaying()) return;
    if (!practice()) notice("Checkpoints belong to practice mode.");
    else if (!options_.settings.checkpoints) notice("Checkpoints are turned off in the settings.");
    else if (request == 1) save_checkpoint_now();
    else load_checkpoint_now();
}
void Session::save_checkpoint_now() {
    const GameState* s = state_of(last_.get());
    if (!s || s->screen != Screen::Play) { notice("Checkpoints can be saved while you play a level."); return; }
    checkpoint_ = std::make_unique<Checkpoint>(Checkpoint{*game_, step_, recording_.events.size(), recording_.marks.size(), recording_.hashes.size(), track_, attempt_ms_, track_complete_});
    notice("Checkpoint saved.");
}
// The recording continues from the checkpoint, as if the abandoned attempt had not happened.
void Session::load_checkpoint_now() {
    if (!checkpoint_) { notice("There is no checkpoint yet."); return; }
    const Checkpoint& c = *checkpoint_;
    *game_ = c.game;
    step_ = c.step;
    if (recording_on_) { recording_.events.resize(c.events); recording_.marks.resize(c.marks); recording_.hashes.resize(c.hashes); }
    for (const InputEvent& e : input_.reconcile(game_->keys)) { deliver(e); if (recording_on_) recording_.events.push_back({step_, e}); }
    if (sound_) sound_->resume();
    last_.reset();
    track_ = c.track; attempt_ms_ = c.attempt_ms; track_complete_ = c.track_complete;
    notice("Checkpoint restored.");
}

void Session::mark(const char* kind, int value) { if (recording_on_) recording_.marks.push_back({step_, kind, value}); }
void Session::compare(const GameState& a, const GameState& b) {
    const auto fire = [&](Event e) { std::lock_guard l(mutex_); if (event_) event_(e); };
    const bool cut = is_cut(a, b);
    if (in_level(b.screen) && (a.mode != b.mode || a.level != b.level || !in_level(a.screen))) mark("level", b.mode * 100 + b.level);
    if (b.screen == Screen::Play && a.screen == Screen::Play && !cut) {
        if (a.player.drawing_trail && !b.player.drawing_trail && b.filled_cells > a.filled_cells) { fire(Event::AreaCaptured); mark("capture", b.percent); }
        if (b.player.trail_hit && !a.player.trail_hit) fire(Event::TrailHit);
        for (size_t i = 0; i < b.bonuses.size(); ++i) if (a.bonuses[i].visible && !b.bonuses[i].visible && b.labels[i].visible) { fire(Event::BonusTaken); mark("bonus", int(i)); }
        if (b.score != a.score) mark("score", b.score);
    }
    if (b.died && !a.died) { fire(b.time_over ? Event::TimeOver : Event::LifeLost); mark(b.time_over ? "time over" : "death", b.lives); }
    if (is_cleared(b.screen) && !is_cleared(a.screen)) { fire(Event::LevelClear); mark("clear", b.score); }
    recording_.mode = b.mode; recording_.level = b.level; recording_.score = b.score;
    track_ghost(a, b);
}

// The fastest cleared run of each level, as player positions over the time played in the attempt. The level's own clock
// would not do: a bonus sets it back.
void Session::track_ghost(const GameState& before, const GameState& s) {
    if (options_.ghost_dir.empty() || replaying()) return;
    if (s.screen == Screen::Play && before.screen != Screen::Play && before.screen != Screen::Pause && before.screen != Screen::GameMenu) {
        track_.clear(); attempt_ms_ = 0;
        track_complete_ = before.screen == Screen::Intro;
        auto loaded = std::make_shared<Ghost>();
        std::ifstream in(ghost_file(options_.ghost_dir, s.mode, s.level), std::ios::binary);
        char magic[8]{}; uint32_t n = 0;
        if (in.read(magic, 8) && !std::memcmp(magic, kGhostMagic, 8) && in.read(reinterpret_cast<char*>(&n), 4) && n < 200'000) {
            loaded->resize(n);
            if (!in.read(reinterpret_cast<char*>(loaded->data()), std::streamsize(n * sizeof(GhostPoint))) || !std::ranges::is_sorted(*loaded, {}, &GhostPoint::time_ms)) loaded->clear();
        }
        std::lock_guard l(mutex_);
        ghost_ = loaded->empty() ? nullptr : loaded;
    }
    if (s.screen == Screen::Play) {
        attempt_ms_ += uint32_t(options_.settings.step_ms);
        if (step_ % 4 == 0) track_.push_back({attempt_ms_, s.player.position, s.player.drawing_trail});
    }
    if (!is_cleared(s.screen) || track_.empty()) return;
    std::shared_ptr<const Ghost> best;
    { std::lock_guard l(mutex_); best = ghost_; }
    if (track_complete_ && (!best || track_.back().time_ms < best->back().time_ms)) {
        std::error_code ec;
        fs::create_directories(options_.ghost_dir, ec);
        const fs::path file = ghost_file(options_.ghost_dir, s.mode, s.level), partial = file.string() + ".tmp";
        std::ofstream out(partial, std::ios::binary);
        const uint32_t n = uint32_t(track_.size());
        out.write(kGhostMagic, 8); out.write(reinterpret_cast<const char*>(&n), 4); out.write(reinterpret_cast<const char*>(track_.data()), std::streamsize(n * sizeof(GhostPoint)));
        out.close();
        if (out) fs::rename(partial, file, ec);
        if (best) notice("New best run of this level.");
    }
    track_.clear();
}
std::shared_ptr<const Session::Ghost> Session::ghost() const { std::lock_guard l(mutex_); return ghost_; }

bool Session::finish_recording(std::string& error) {
    if (!recording_on_ || step_ < 100) return true;
    recording_.steps = step_;
    std::error_code ec;
    fs::create_directories(options_.record_to.parent_path(), ec);
    return recording_.save(options_.record_to, error);
}
uint64_t Session::fingerprint() const { return game::fingerprint(*game_); }
std::string_view Session::replay_status() const { return !replaying() ? "" : diverged_ ? "diverged" : hashes_checked_ ? "in sync" : "not checked yet"; }
void Session::on_step(std::function<void(const gfx::FramePtr&, uint64_t)> f) { step_hook_ = std::move(f); }
void Session::on_event(std::function<void(Event)> f) { std::lock_guard l(mutex_); event_ = std::move(f); }
void Session::on_notice(std::function<void(std::string)> f) { std::lock_guard l(mutex_); notice_ = std::move(f); }
void Session::notice(std::string s) { log::info(log::Cat::App, "{}", s); std::lock_guard l(mutex_); if (notice_) notice_(std::move(s)); }
} // namespace airxonix
