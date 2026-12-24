// Runs the user's own game in the real window, as the application does, and measures or disturbs it. One game per process.
//
//   AIRXONIX_GAME_DIR=<folder with program.exe> scripts/gpu.sh scripts/headless.sh --size 1280x800 -- airxonix-display-check <command>
//
//     latency smooth|low-latency|classic FPS [SAMPLES]   from a key event to the step that reads it and to the picture that shows it
//     replay FILE FPS                                    plays a recording at this many pictures per second (0 = no limit), checks its hashes
//     changes STEPS [HELPER]                             switches picture, window mode, size and focus while the program plays
//     loads N                                            loads N levels, one after the other
//     focus-thief SECONDS                                opens a window of its own that takes the focus: the HELPER of "changes"
//
// Prints "key value" lines. Exit code: 0 as expected, 1 not, 77 the game or the private desktop is missing. scripts/soak.sh uses it.
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>
#include "app/display.h"
#include "app/headless.h"
#include "game/adapter.h"
#include "game/state_hash.h"
#include "guest/guest.h"

using namespace airxonix;
namespace guest = axy::guest;
namespace fs = std::filesystem;
namespace {
using Clock = std::chrono::steady_clock;
template <class T> T& at(uint32_t reference) { return guest::ref<T>(guest_address(reference)); }
double ms_between(Clock::time_point a, Clock::time_point b) { return std::chrono::duration<double, std::milli>(b - a).count(); }

struct Resources { long resident_kib = 0, threads = 0, files = 0; };
Resources resources() {
    Resources r;
    std::ifstream in("/proc/self/status");
    for (std::string l; std::getline(in, l);) {
        if (l.starts_with("VmRSS:")) r.resident_kib = std::atol(l.c_str() + 6);
        if (l.starts_with("Threads:")) r.threads = std::atol(l.c_str() + 8);
    }
    std::error_code ec;
    for ([[maybe_unused]] const auto& e : fs::directory_iterator("/proc/self/fd", ec)) ++r.files;
    return r;
}
void push_key(SDL_Scancode code, bool down) {
    SDL_Event e{};
    e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    e.key.timestamp = SDL_GetTicksNS(); e.key.scancode = code; e.key.down = down;
    SDL_PushEvent(&e);
}

// The window and the game in it. The guest's threads run until the process ends, so nothing here is ever destroyed.
struct Game {
    fs::path directory;
    Settings settings;
    SessionOptions options;
    Display* display = nullptr;
    Session* session = nullptr;

    bool open(std::string& error) {
        std::string pattern = (fs::temp_directory_path() / "airxonix-display-check-XXXXXX").string();
        if (!::mkdtemp(pattern.data())) { error = "no temporary directory"; return false; }
        directory = pattern;
        settings.game_dir = std::getenv("AIRXONIX_GAME_DIR");
        settings.window_mode = WindowMode::Windowed; settings.width = 1280; settings.height = 720; settings.vsync = false;
        if (!guest::init_memory()) { error = "no memory below 4 GiB"; return false; }
        display = new Display(settings, directory / "config.ini", directory);
        if (!display->open(false, error)) return false;
        options.settings = settings; options.aspect = display->aspect(); options.clock_start = 60'000;
        options.save_dir = directory / "saves"; options.registry_file = directory / "registry.ini";
        session = new Session(options);
        display->attach(*session);
        return true;
    }
    [[noreturn]] void leave(int code) {
        session->stop();
        session->discard_scratch();
        if (guest::crashed()) { std::printf("crashed 1\n"); code = 1; }
        display->close();
        std::error_code ec;
        fs::remove_all(directory, ec);
        std::fflush(stdout);
        ::_exit(code);
    }
};

double percentile(std::vector<double> v, double q) {
    if (v.empty()) return 0;
    std::ranges::sort(v);
    return v[std::min(v.size() - 1, size_t(q * double(v.size())))];
}

// ---- latency -------------------------------------------------------------------------------------------
// The player stands beside the field. A key event is put into SDL's queue at an irregular moment, as the desktop would, and
// followed until a picture shows him somewhere else. Enemies and clock are held still, so that nothing interrupts.
int latency(Game& game, const std::string& mode, int fps, int wanted) {
    Settings& set = game.settings;
    set.apply(mode == "classic" ? Preset::Classic : Preset::EnhancedHigh);
    if (mode == "low-latency") set.low_latency = set.graphics.low_latency = true;
    else if (mode != "classic" && mode != "smooth") return 2;
    set.fps_limit = fps;
    std::string error;
    if (!game.open(error)) { std::fprintf(stderr, "%s\n", error.c_str()); return 1; }

    struct Sample { Clock::time_point event, polled, computed, drawn; double queued = 0; const gfx::Frame* frame = nullptr; double whole = 0; };
    static std::mutex mutex;
    static std::optional<Sample> open_sample;
    static std::vector<Sample> samples;
    static std::atomic<bool> standing{false}, stop{false};
    static std::atomic<int> resting{0};
    static gfx::Vec3 rest;
    static gfx::FramePtr kept;                     // keeps the address in Sample::frame from being used again
    static Autopilot menus(0);
    menus.set_steering(false);
    Session* session = game.session;
    session->on_step([session](const gfx::FramePtr& f, uint64_t step) {
        const auto now = Clock::now();
        const GameState* s = state_of(f.get());
        if (!s) return;
        for (const AutoKey& k : menus.update(*s, step)) deliver({InputEvent::Key, int(k.vk), k.down, 0, {}});
        if (s->screen != Screen::Play) { standing = false; resting = 0; return; }
        at<int32_t>(kTimeLeftMs) = 60'000; at<uint32_t>(kMineCount) = 0;
        std::lock_guard l(mutex);
        const auto& p = s->player.position;
        if (open_sample && !open_sample->frame && open_sample->polled != Clock::time_point{} && (p.x != rest.x || p.z != rest.z)) {
            open_sample->computed = now; open_sample->queued = session->input_age_ms(); open_sample->frame = f.get(); kept = f;
        }
        if (s->player.from == s->player.to && p.x == rest.x) ++resting; else resting = 0;
        if (!open_sample) rest = p;
        standing = resting > 10;
    });
    game.display->on_picture([](const Timeline::View& v) {
        std::lock_guard l(mutex);
        if (!open_sample || !open_sample->frame) return;
        Sample& s = *open_sample;
        const auto now = Clock::now();
        const bool shows = v.current.get() == s.frame, later = v.current->tick > s.frame->tick;
        if (s.drawn == Clock::time_point{} && (later || (shows && v.alpha > 0))) s.drawn = now;
        if (s.drawn != Clock::time_point{} && s.whole == 0 && (later || (shows && v.alpha >= 1))) s.whole = ms_between(s.event, now);
    });
    if (!session->start(error)) { std::fprintf(stderr, "%s\n", error.c_str()); return 1; }

    std::thread player([wanted] {
        uint32_t random = 12345;
        bool right = true;
        const auto pause = [&](int from_us, int to_us) { random = random * 1664525 + 1013904223; std::this_thread::sleep_for(std::chrono::microseconds(from_us + int((random >> 8) % uint32_t(to_us - from_us)))); };
        for (int n = 0; n < wanted && !stop;) {
            if (!standing) { pause(1000, 2000); continue; }
            pause(20'000, 60'000);
            const SDL_Scancode code = right ? SDL_SCANCODE_RIGHT : SDL_SCANCODE_LEFT;
            { std::lock_guard l(mutex); open_sample.emplace(); open_sample->event = Clock::now(); }
            push_key(code, true);
            bool complete = false;
            for (int i = 0; i < 500 && !complete && !stop; ++i) { std::this_thread::sleep_for(std::chrono::milliseconds(1)); std::lock_guard l(mutex); complete = open_sample->whole > 0; }
            push_key(code, false);
            { std::lock_guard l(mutex); if (complete) { samples.push_back(*open_sample); ++n; } open_sample.reset(); standing = false; resting = 0; }
            right = !right;
        }
        stop = true;
    });
    const auto limit = Clock::now() + std::chrono::seconds(90);
    // Called right before the events are read.
    game.display->run([&] {
        const auto now = Clock::now();
        { std::lock_guard l(mutex); if (open_sample && open_sample->polled == Clock::time_point{}) open_sample->polled = now; }
        return !stop && now < limit && !guest::has_exited();
    });
    stop = true;
    player.join();
    const FrameStats stats = game.display->take_stats();
    std::printf("mode %s\nfps_limit %d\nfps %.1f\nsamples %zu\ngpu_ms %.2f\nstep_compute_ms %.2f\n", mode.c_str(), fps, double(stats.presented) / stats.seconds, samples.size(), percentiles(stats.gpu).p50, session->timeline().compute_ms());
    const auto row = [&](const char* name, auto&& of) {
        std::vector<double> v;
        for (const Sample& s : samples) v.push_back(of(s));
        std::printf("%s %.2f %.2f\n", name, percentile(v, 0.5), percentile(v, 0.95));
    };
    // median and 95th percentile
    row("event_to_window_loop", [](const Sample& s) { return ms_between(s.event, s.polled); });
    row("window_loop_to_step", [](const Sample& s) { return s.queued; });
    row("event_to_step", [](const Sample& s) { return ms_between(s.event, s.polled) + s.queued; });
    row("step_computed", [](const Sample& s) { return ms_between(s.polled, s.computed) - s.queued; });
    row("step_done_to_picture", [](const Sample& s) { return ms_between(s.computed, s.drawn); });
    row("event_to_picture", [](const Sample& s) { return ms_between(s.event, s.drawn); });
    row("event_to_whole_step_shown", [](const Sample& s) { return s.whole; });
    game.leave(int(samples.size()) == wanted ? 0 : 1);
}

// ---- replay --------------------------------------------------------------------------------------------
int replay(Game& game, const char* file, int fps) {
    Replay r;
    std::string error;
    if (!Replay::load(file, r, error)) { std::fprintf(stderr, "%s\n", error.c_str()); return 1; }
    const uint64_t length = r.steps;
    game.options.replay = std::move(r);
    game.settings.fps_limit = fps;
    if (!game.open(error)) { std::fprintf(stderr, "%s\n", error.c_str()); return 1; }
    static std::atomic<uint64_t> last_hash{0}, last_step{0};
    game.session->on_step([length](const gfx::FramePtr&, uint64_t step) { last_step = step; if (step == length) last_hash = state_hash(); });
    if (!game.session->start(error)) { std::fprintf(stderr, "%s\n", error.c_str()); return 1; }
    game.display->run([] { return !guest::has_exited(); });
    const FrameStats stats = game.display->take_stats();
    std::printf("fps_limit %d\nfps %.1f\nseconds %.1f\npictures %lu\nsteps %lu of %lu\nhashes_checked %lu\ndiverged_at %ld\nfinal_hash %016lx\n", fps, double(stats.presented) / stats.seconds, stats.seconds, stats.presented,
                last_step.load(), length, game.session->hashes_checked(), game.session->diverged() ? long(*game.session->diverged()) : -1, last_hash.load());
    game.leave(last_step == length && game.session->hashes_checked() && !game.session->diverged() ? 0 : 1);
}

// ---- changes -------------------------------------------------------------------------------------------
int changes(Game& game, uint64_t steps, const char* helper) {
    game.options.autopilot_mode = 0; game.options.stop_after = steps;
    std::string error;
    if (!game.open(error)) { std::fprintf(stderr, "%s\n", error.c_str()); return 1; }
    static std::atomic<uint64_t> step_now{0};
    static std::mutex mutex;
    static std::vector<std::pair<uint64_t, uint64_t>> hashes;
    game.session->on_step([](const gfx::FramePtr&, uint64_t step) { step_now = step; if (step % 1000 == 0) { std::lock_guard l(mutex); hashes.emplace_back(step, state_hash()); } });
    if (!game.session->start(error)) { std::fprintf(stderr, "%s\n", error.c_str()); return 1; }

    static std::atomic<int> focus_lost{0}, focus_gained{0}, sizes{0};
    SDL_AddEventWatch([](void*, SDL_Event* e) { focus_lost += e->type == SDL_EVENT_WINDOW_FOCUS_LOST; focus_gained += e->type == SDL_EVENT_WINDOW_FOCUS_GAINED; sizes += e->type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED; return true; }, nullptr);
    int count = 0;
    SDL_Window** windows = SDL_GetWindows(&count);
    SDL_Window* window = count ? windows[0] : nullptr;
    SDL_free(windows);
    int turn = 0, picture_switches = 0, mode_switches = 0, resizes = 0, focus_changes = 0, stalls = 0;
    uint64_t seen = 0;
    auto next = Clock::now() + std::chrono::seconds(5), moved = Clock::now();
    const auto tap = [](SDL_Scancode code) { push_key(code, true); push_key(code, false); };
    constexpr std::array<std::pair<int, int>, 6> kSizes{{{640, 480}, {1000, 420}, {1280, 720}, {500, 700}, {330, 250}, {1280, 720}}};
    std::vector<long> resident;
    game.display->run([&] {
        const auto now = Clock::now();
        if (step_now != seen) { seen = step_now; moved = now; }
        else if (now - moved > std::chrono::seconds(8)) { ++stalls; return false; }
        if (now >= next) {
            next = now + std::chrono::milliseconds(400);
            const int what = turn++ % 7;
            if (what < 3) { tap(SDL_SCANCODE_F6); ++picture_switches; }
            else if (what == 3) { tap(SDL_SCANCODE_F11); ++mode_switches; next = now + std::chrono::milliseconds(700); }
            else if (what == 4) { const auto [w, h] = kSizes[size_t(resizes++) % kSizes.size()]; SDL_SetWindowSize(window, w, h); }
            else if (what == 5 && helper && std::system((std::string(helper) + " focus-thief 1 &").c_str()) == 0) { ++focus_changes; next = now + std::chrono::milliseconds(2500); }
            else if (what == 6) resident.push_back(resources().resident_kib);
        }
        return !guest::has_exited();
    });
    std::printf("steps %lu of %lu\npicture_switches %d\nwindow_mode_switches %d\nresizes %d\nsize_events %d\nfocus_helpers %d\nfocus_lost %d\nfocus_gained %d\nstalls %d\nresident_kib", seen, steps, picture_switches, mode_switches, resizes, sizes.load(), focus_changes, focus_lost.load(), focus_gained.load(), stalls);
    for (const long r : resident) std::printf(" %ld", r);
    std::printf("\n");
    { std::lock_guard l(mutex); for (const auto& [step, hash] : hashes) std::printf("hash@%lu %016lx\n", step, hash); }
    game.leave(step_now >= steps && !stalls ? 0 : 1);
}

int steal_focus(double seconds) {
    if (!SDL_Init(SDL_INIT_VIDEO)) return 1;
    SDL_Window* w = SDL_CreateWindow("focus thief", 300, 200, 0);
    SDL_Surface* s = w ? SDL_GetWindowSurface(w) : nullptr;
    if (!s) return 1;
    const auto end = Clock::now() + std::chrono::duration<double>(seconds);
    SDL_RaiseWindow(w);
    while (Clock::now() < end) { for (SDL_Event e; SDL_PollEvent(&e);) {} SDL_UpdateWindowSurface(w); SDL_Delay(20); }
    SDL_Quit();
    return 0;
}

// ---- loads ---------------------------------------------------------------------------------------------
int loads(Game& game, int wanted) {
    std::string error;
    if (!game.open(error)) { std::fprintf(stderr, "%s\n", error.c_str()); return 1; }
    static std::atomic<int> loaded{0};
    static int in_play = 0, wrong = 0, limit = 0;
    static bool leaving = false;
    static Autopilot menus(0);
    menus.set_steering(false);
    limit = wanted;
    game.session->on_step([](const gfx::FramePtr& f, uint64_t step) {
        const GameState* s = state_of(f.get());
        if (!s) return;
        for (const AutoKey& k : menus.update(*s, step)) deliver({InputEvent::Key, int(k.vk), k.down, 0, {}});
        if (s->screen != Screen::Play) { leaving = false; in_play = 0; return; }
        if (leaving || ++in_play < 30) return;
        // Every step of 37 levels through the 82 visits all of them in an irregular order.
        const int n = loaded, index = n * 37 % 82;
        const auto place = [](int i) { int mode = 0; while (i >= int((&at<uint32_t>(kLevelCounts))[mode])) i -= int((&at<uint32_t>(kLevelCounts))[mode++]); return std::pair(mode, i); };
        if (n > 0) { const auto [mode, level] = place((n - 1) * 37 % 82); wrong += s->mode != mode || s->level != level + 1; }
        if (n >= limit) { guest::request_exit(0); return; }
        const auto [mode, level] = place(index);
        at<int32_t>(kGameMode) = mode; at<int32_t>(kResumeLevelIndex) = level; at<int32_t>(kResumeScore) = 0; at<int32_t>(kResumeLives) = 3; at<int32_t>(kRestartsLeft) = 6;
        at<int32_t>(kContinueFromRecord) = 1; at<int32_t>(kStartAgain) = 1; at<int32_t>(kLeaveConfirmed) = 1; at<int32_t>(kLeaveRequested) = 1;
        leaving = true;
        ++loaded;
    });
    if (!game.session->start(error)) { std::fprintf(stderr, "%s\n", error.c_str()); return 1; }
    game.session->timeline().set_speed(8);
    int reported = -1;
    const auto end = Clock::now() + std::chrono::seconds(360);
    std::printf("# loads  resident KiB  threads  files  renderer memory MiB\n");
    game.display->run([&] {
        if (const int n = loaded; n / 10 != reported) { reported = n / 10; const Resources r = resources(); std::printf("sample %d %ld %ld %ld %lu\n", n, r.resident_kib, r.threads, r.files, game.display->renderer_stats().video_memory >> 20); }
        return !guest::has_exited() && Clock::now() < end;
    });
    std::printf("levels_loaded %d\nwrong_levels %d\n", loaded.load(), wrong);
    game.leave(loaded == wanted && !wrong ? 0 : 1);
}
} // namespace

int main(int argc, char** argv) {
    const std::string command = argc > 1 ? argv[1] : "";
    if (command == "focus-thief") return steal_focus(argc > 2 ? std::atof(argv[2]) : 1);
    if (!std::getenv("AIRXONIX_GAME_DIR")) { std::puts("SKIPPED: AIRXONIX_GAME_DIR is not set"); return 77; }
    if (!std::getenv("AXY_HEADLESS_ID")) { std::puts("SKIPPED: runs only inside scripts/headless.sh"); return 77; }
    ::setenv("SDL_AUDIO_DRIVER", "dummy", 1);
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    static Game game;
    if (command == "latency" && argc >= 4) return latency(game, argv[2], std::atoi(argv[3]), argc > 4 ? std::max(1, std::atoi(argv[4])) : 200);
    if (command == "replay" && argc == 4) return replay(game, argv[2], std::atoi(argv[3]));
    if (command == "changes" && argc >= 3) return changes(game, std::strtoull(argv[2], nullptr, 10), argc > 3 ? argv[3] : nullptr);
    if (command == "loads" && argc == 3) return loads(game, std::max(1, std::atoi(argv[2])));
    std::fputs("commands: latency, replay, changes, loads, focus-thief\n", stderr);
    return 2;
}
