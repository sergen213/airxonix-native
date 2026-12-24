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
#include "formats/saves.h"
#include "game/adapter.h"
#include "game/levels.h"
#include "game/state_hash.h"
#include "guest/guest.h"
#include "presentation/counters.h"
#include "presentation/hud.h"
#include "version.h"

namespace fs = std::filesystem;
using namespace axy;
namespace airxonix {
namespace {
constexpr uint64_t kHashEvery = 250;
std::string read_file(const fs::path& p) { std::error_code ec; if (!fs::is_regular_file(p, ec)) return {}; std::ifstream in(p, std::ios::binary); return {std::istreambuf_iterator<char>(in), {}}; }
fs::path ghost_file(const fs::path& dir, int mode, int level) { return dir / std::format("{}-{:02}.ghost", mode, level); }
constexpr bool is_cleared(Screen s) { return s == Screen::LevelClear || s == Screen::ModeComplete; }

// The original believes its options file: with a line that does not exist its menu cannot start a game, and a key code beyond
// the table of 256 makes it read foreign memory. Every value that is possible stays, the others get the original's default.
// Returns how many were replaced; the file as it was is kept beside it.
int repair_options(const fs::path& save_dir) {
    const auto path = resolve_nocase(save_dir, "gameinf.bin");
    if (!path) return 0;
    const std::string data = read_file(*path);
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
    const auto program = resolve_nocase(game_dir, "program.exe");
    const Build* build = program ? identify_build(*program) : nullptr;
    return build ? build->id : "";
}

Session::Session(SessionOptions o) : options_(std::move(o)), timeline_(options_.replay ? options_.replay->step_ms : options_.settings.step_ms) {
    if (options_.autopilot_mode) pilot_.emplace(*options_.autopilot_mode, options_.autopilot_all_modes);
}
Session::~Session() { discard_scratch(); if (lock_ >= 0) ::close(lock_); }

bool Session::start(std::string& error) {
    StartOptions s;
    const Settings& set = options_.settings;
    s.game_dir = set.game_dir; s.save_dir = options_.save_dir; s.registry_file = options_.registry_file;
    s.aspect = options_.aspect; s.sound = options_.sound; s.step_ms = uint32_t(set.step_ms); s.sleep_really = !options_.unlimited;
    s.master_volume = set.master_volume; s.music_volume = set.music_volume; s.effects_volume = set.effects_volume; s.audio_device = set.audio_device;
    constexpr audio::Output kOutputs[] = {audio::Output::Original, audio::Output::Clean, audio::Output::Headphones};
    s.sound_output = kOutputs[size_t(set.sound_output)];
    std::error_code ec;
    if (options_.replay || options_.scratch) {
        std::string t = (fs::temp_directory_path() / "airxonix-session-XXXXXX").string();
        if (!::mkdtemp(t.data())) { error = "cannot create a temporary directory"; return false; }
        scratch_ = s.save_dir = t;                                        // the player's own files stay untouched
        s.registry_file = scratch_ / "registry.ini";
        fs::copy_file(options_.registry_file, s.registry_file, ec);
        for (const char* n : {"setup.bin", "gameinf.bin", "hscore.bin"}) if (const auto p = resolve_nocase(options_.save_dir, n)) fs::copy_file(*p, scratch_ / n, ec);
    } else {
        fs::create_directories(s.save_dir, ec);
        lock_ = ::open(s.save_dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (lock_ < 0) { error = "cannot use " + s.save_dir.string() + ": " + std::strerror(errno); return false; }
        if (::flock(lock_, LOCK_EX | LOCK_NB) != 0) { error = "This profile is in use by another running game. Close it or choose another profile."; return false; }
        for (const auto& e : fs::directory_iterator(s.save_dir, ec)) { // left by a crash while saving
            const std::string n = e.path().filename().string();
            if (n.starts_with(".") && n.ends_with(".tmp")) fs::remove(e.path(), ec);
        }
    }
    if (!options_.replay) {
        if (const int n = repair_options(s.save_dir)) notice(std::format("The options file was damaged: {} values were set back. The old file is kept as gameinf.bin.damaged.", n));
        if (::access(s.save_dir.c_str(), W_OK) != 0) notice("This profile cannot be written to: options, saved games and scores will be lost.");
    }
    std::optional<CustomLevel> level;
    if (options_.replay) {
        const Replay& r = *options_.replay;
        if (r.edition != edition(set.game_dir)) { error = "This replay was recorded with another edition of the game."; return false; }
        for (const char* name : Replay::kFiles) {
            fs::remove(scratch_ / name, ec);
            if (const auto f = r.files.find(name); f != r.files.end()) std::ofstream(scratch_ / name, std::ios::binary) << f->second;
        }
        if (!r.custom_level.empty() && !(level = parse_level(r.custom_level, error))) return false;
        s.step_ms = uint32_t(r.step_ms); s.aspect = r.aspect; s.height = r.screen_height; s.clock_start = r.clock_start;
        s.sound = r.sound;
        if (!options_.sound) s.master_volume = 0; // silent for the listener, not for the game
        timeline_.set_unlimited(options_.unlimited || options_.fast_forward_to);
        s.sleep_really = false;
    } else {
        // The game derives its first music track from the system's running time; nothing else depends on it.
        s.clock_start = options_.clock_start ? *options_.clock_start : 60'000 + uint32_t(std::chrono::system_clock::now().time_since_epoch().count() / 1'000'000 % 1'000'000);
        timeline_.set_unlimited(options_.unlimited);
        if (!options_.custom_level.empty() && !(level = load_level(options_.custom_level, error))) return false;
        if (!options_.record_to.empty()) {
            recording_on_ = true;
            Replay& r = recording_;
            r.edition = edition(set.game_dir); r.application = AXY_VERSION; r.step_ms = set.step_ms; r.aspect = s.aspect; r.screen_height = s.height; r.clock_start = s.clock_start; r.sound = s.sound; r.profile = set.profile;
            if (level) r.custom_level = to_text(*level);
            const std::time_t t = std::time(nullptr);
            std::tm tm{}; gmtime_r(&t, &tm);
            char text[32]; std::strftime(text, sizeof text, "%Y-%m-%dT%H:%M:%SZ", &tm);
            r.created = text;
            for (const char* n : Replay::kFiles) if (const auto p = resolve_nocase(s.save_dir, n)) r.files[n] = read_file(*p);
        }
    }
    s.adjust = hud_placer(s.aspect);
    set_counter_style(counter_style(set));
    proton::set_frame_hook([](gfx::Frame& f) { finish_frame(f); });
    if (!start_game(s, *this, error)) return false;
    if (level && !install_custom_level(*level, error)) { guest::request_exit(0); return false; }
    return true;
}
void Session::let_the_game_save() {
    if (replaying() || !scratch_.empty()) return;
    timeline_.set_unlimited(true);
    timeline_.set_paused(false);
    const auto end = Timeline::Clock::now() + std::chrono::seconds(2);
    while (Timeline::Clock::now() < end && !guest::has_exited()) {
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
    guest::request_exit(0);
    timeline_.close();
    for (int i = 0; i < 200 && guest::live_threads() > 0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
}
void Session::discard_scratch() { std::error_code ec; if (!scratch_.empty()) fs::remove_all(scratch_, ec); scratch_.clear(); }
double Session::now_ms() const { return std::chrono::duration<double, std::milli>(Timeline::Clock::now().time_since_epoch()).count(); }

void Session::present(std::shared_ptr<gfx::Frame> f) {
    place_interface(*f);                          // here because the engine adds its text after the frame hook
    const uint64_t step = ++step_;
    const GameState* now = state_of(f.get());
    if (const GameState* before = state_of(last_.get()); before && now) compare(*before, *now);
    last_ = f;
    if (step_hook_) step_hook_(f, step);
    if (replaying()) {
        const Replay& r = *options_.replay;
        if (options_.fast_forward_to && step >= options_.fast_forward_to) { options_.fast_forward_to = 0; timeline_.set_unlimited(options_.unlimited); }
        if (step >= r.steps) { timeline_.submit(std::move(f)); guest::request_exit(0); return; }
    }
    if (options_.stop_after && step >= options_.stop_after) guest::request_exit(0);
    if (!timeline_.submit(std::move(f))) { guest::request_exit(0); return; }

    if (replaying()) {
        const auto& events = options_.replay->events;
        for (; next_event_ < events.size() && events[next_event_].step <= step; ++next_event_) deliver(events[next_event_].input);
        double ignored = 0;
        input_.take(now_ms(), 0, ignored);
        return;
    }
    if (pilot_ && now) for (const AutoKey& k : pilot_->update(*now, step)) {
        const InputEvent e{InputEvent::Key, int(k.vk), k.down ? 1 : 0, 0, {}};
        deliver(e);
        if (recording_on_) recording_.events.push_back({step, e});
    }
    double age = 0;
    for (const InputEvent& e : input_.take(now_ms(), options_.settings.input_buffer_ms, age)) {
        deliver(e);
        if (recording_on_) recording_.events.push_back({step, e});
    }
    if (age > 0) input_age_ = age;
}

void Session::between_steps() {
    apply_volumes();
    const uint64_t step = step_;
    if (step % kHashEvery == 0) {
        if (recording_on_) recording_.hashes.emplace_back(step, state_hash());
        if (replaying()) {
            const auto& h = options_.replay->hashes;
            while (next_hash_ < h.size() && h[next_hash_].first < step) ++next_hash_;
            if (next_hash_ < h.size() && h[next_hash_].first == step) {
                ++hashes_checked_;
                if (h[next_hash_].second != state_hash() && !diverged_) { diverged_ = step; log::warn(log::Cat::Simulation, "the replay diverged at step {}", step); }
            }
        }
    }
    const int request = request_.exchange(0);
    if (!request) return;
    if (replaying()) return;
    if (!practice()) { notice("Checkpoints belong to practice mode."); return; }
    if (!options_.settings.checkpoints) { notice("Checkpoints are turned off in the settings."); return; }
    const GameState* s = state_of(last_.get());
    if (request == 1) {
        if (!s || s->screen != Screen::Play) { notice("Checkpoints can be saved while you play a level."); return; }
        bool resumed = false;
        std::string error;
        auto taken = guest::take_snapshot(resumed, error);
        if (resumed) {
            // The recording continues from the checkpoint, as if the abandoned attempt had not happened.
            step_ = checkpoint_at_.step;
            if (recording_on_) { recording_.events.resize(checkpoint_at_.events); recording_.marks.resize(checkpoint_at_.marks); recording_.hashes.resize(checkpoint_at_.hashes); }
            for (const InputEvent& e : input_.reconcile()) { deliver(e); if (recording_on_) recording_.events.push_back({step_, e}); }
            last_.reset();
            track_ = checkpoint_at_.track; attempt_ms_ = checkpoint_at_.attempt; track_complete_ = checkpoint_at_.complete;
            notice("Checkpoint restored.");
        } else if (taken) {
            checkpoint_ = std::move(taken);
            checkpoint_at_ = {step_, recording_.events.size(), recording_.marks.size(), recording_.hashes.size(), track_, attempt_ms_, track_complete_};
            log::info(log::Cat::Saves, "checkpoint: {:.1f} MiB", double(guest::snapshot_bytes(*checkpoint_)) / 1048576);
            notice("Checkpoint saved.");
        } else notice("No checkpoint: " + error);
    } else {
        if (!checkpoint_) { notice("There is no checkpoint yet."); return; }
        std::string* error = new std::string;                              // a restore does not come back to free the stack
        guest::restore_snapshot(checkpoint_, *error);
        notice("The checkpoint could not be restored: " + *error);
        delete error;
    }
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
std::string_view Session::replay_status() const { return !replaying() ? "" : diverged_ ? "diverged" : hashes_checked_ ? "in sync" : "not checked yet"; }
void Session::on_step(std::function<void(const gfx::FramePtr&, uint64_t)> f) { step_hook_ = std::move(f); }
void Session::on_event(std::function<void(Event)> f) { std::lock_guard l(mutex_); event_ = std::move(f); }
void Session::on_notice(std::function<void(std::string)> f) { std::lock_guard l(mutex_); notice_ = std::move(f); }
void Session::on_message(std::function<int(std::string, std::string, uint32_t)> f) { std::lock_guard l(mutex_); message_ = std::move(f); }
void Session::notice(std::string s) { log::info(log::Cat::App, "{}", s); std::lock_guard l(mutex_); if (notice_) notice_(std::move(s)); }
int Session::message_box(std::string_view text, std::string_view caption, uint32_t flags) {
    log::warn(log::Cat::App, "the game says: {}", text);
    std::function<int(std::string, std::string, uint32_t)> f;
    { std::lock_guard l(mutex_); f = message_; }
    return f ? f(std::string(text), std::string(caption), flags) : 1;
}
} // namespace airxonix
