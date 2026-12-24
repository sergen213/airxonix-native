#include "app/headless.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <numeric>
#include <thread>
#include "app/display.h"
#include "core/log.h"
#include "game/state_hash.h"
#include "gfx/frame_io.h"
#include "gfx/reference.h"
#include "guest/guest.h"
#include "presentation/scene.h"

using namespace axy;
namespace fs = std::filesystem;
namespace airxonix {
namespace {
bool save_png(const gfx::Image& image, const fs::path& file) {
    SDL_Surface* s = SDL_CreateSurfaceFrom(image.width, image.height, SDL_PIXELFORMAT_RGBA32, const_cast<uint32_t*>(image.rgba.data()), image.width * 4);
    const bool ok = s && SDL_SavePNG(s, file.c_str());
    SDL_DestroySurface(s);
    return ok;
}
// What a run is judged by. Everything is measured from the game's own state.
struct Observer {
    uint64_t steps = 0, play_steps = 0, hash_every = 1000, trail_step = 0; // trail_step: the first one with a long trail
    int levels = 0, captures = 0, trails_hit = 0, bonuses = 0, lost = 0, cleared = 0, frames_with_world = 0, best_percent = 0;
    double moved = 0, worst_step_error = 0;       // in cells
    bool menu = false, in_play = false;
    std::shared_ptr<const gfx::Frame> last;
    std::vector<std::pair<uint64_t, uint64_t>> hashes;

    void step(const gfx::FramePtr& f, uint64_t n) {
        steps = n;
        if (n % hash_every == 0) hashes.emplace_back(n, state_hash());
        if (!f->world_draws.empty()) ++frames_with_world;
        const GameState *a = state_of(last.get()), *b = state_of(f.get());
        if (b) {
            menu |= b->screen == Screen::MainMenu;
            if (b->screen == Screen::Play && !in_play) { ++levels; in_play = true; }
            if (b->screen == Screen::Intro || !in_level(b->screen)) in_play = false;
            if (a && a->screen == Screen::Play && b->screen == Screen::Play && !is_cut(*a, *b)) {
                ++play_steps;
                const double d = std::hypot(b->player.position.x - a->player.position.x, b->player.position.z - a->player.position.z) / kCellSize;
                moved += d;
                // Nothing may move the player faster than its speed times the length of the step. The original cuts the time for
                // a cell to whole milliseconds, which gives away less than one.
                worst_step_error = std::max(worst_step_error, d - double(std::max(a->player.speed, b->player.speed)) * (b->step_ms + 1));
                if (!trail_step && b->trail_count >= 12) trail_step = n;
                if (a->player.drawing_trail && !b->player.drawing_trail && b->filled_cells > a->filled_cells) ++captures;
                if (b->player.trail_hit && !a->player.trail_hit) ++trails_hit;
                for (size_t i = 0; i < b->bonuses.size(); ++i) bonuses += a->bonuses[i].visible && !b->bonuses[i].visible && b->labels[i].visible;
                best_percent = std::max(best_percent, b->percent);
            }
            if (b->died && !(a && a->died)) ++lost;
            const auto is_cleared = [](Screen s) { return s == Screen::LevelClear || s == Screen::ModeComplete; };
            if (a && is_cleared(b->screen) && !is_cleared(a->screen)) ++cleared;
        }
        last = f;
    }
};
} // namespace

Percentiles percentiles(std::vector<float> v) {
    Percentiles p;
    if (v.empty()) return p;
    std::ranges::sort(v);
    const auto at = [&](double q) { return double(v[std::min(v.size() - 1, size_t(q * double(v.size())))]); };
    const auto low = [&](double share) { // average of the slowest share, as frames per second
        const size_t n = std::max<size_t>(1, size_t(double(v.size()) * share));
        const double sum = std::accumulate(v.end() - long(n), v.end(), 0.0);
        return sum > 0 ? 1000 * double(n) / sum : 0;
    };
    p.average = std::accumulate(v.begin(), v.end(), 0.0) / double(v.size());
    p.p50 = at(0.5); p.p95 = at(0.95); p.p99 = at(0.99); p.low1 = low(0.01); p.low01 = low(0.001);
    return p;
}

int run_headless(const CommandLine& c, SessionOptions o, std::unique_ptr<Session>& session) {
    std::string error;
    std::map<uint64_t, std::string> shots;
    for (const auto& s : c.shots) {
        const auto colon = s.find(':');
        const uint64_t step = std::strtoull(s.c_str(), nullptr, 10);
        if (colon == s.npos || !step || colon + 1 == s.size()) { std::fprintf(stderr, "--shot: use STEP:FILE\n"); return 2; }
        shots[step] = s.substr(colon + 1);
    }
    if (!c.replay.empty()) {
        Replay r;
        if (!Replay::load(c.replay, r, error)) { std::fprintf(stderr, "%s\n", error.c_str()); return 1; }
        o.replay = std::move(r);
    }
    if (c.action == CommandLine::Action::BenchmarkSimulation) { if (!o.autopilot_mode) o.autopilot_mode = 0; if (!o.stop_after) o.stop_after = 20'000; }
    if (!o.stop_after && !o.replay) o.stop_after = 5000;
    if (c.settings.aspect == Aspect::Wide) o.aspect = c.settings.width && c.settings.height ? std::max(4.0 / 3.0, double(c.settings.width) / c.settings.height) : 16.0 / 9.0;
    o.unlimited = c.present_fps == 0;
    o.clock_start = 60'000;                                                  // two equal command lines give equal runs
    if (!guest::init_memory()) { std::fprintf(stderr, "The memory below 4 GiB that the game needs is not available.\n"); return 1; }
    const int width = c.settings.width ? c.settings.width : 1280, height = c.settings.height ? c.settings.height : int(std::lround(1280 / o.aspect));
    std::unique_ptr<render::Renderer> renderer;
    if (c.present_fps || (!shots.empty() && c.settings.renderer != render::Backend::Auto)) {
        renderer = render::open_offscreen(c.settings.graphics, error, c.settings.renderer);
        if (!renderer) { std::fprintf(stderr, "no off-screen renderer: %s\n", error.c_str()); return 1; }
    }
    session = std::make_unique<Session>(std::move(o));
    static Observer seen;
    // Pictures are drawn on the main thread, between the step before and the step itself; the guest waits meanwhile.
    struct Shot { gfx::FramePtr frame; std::string file; };
    static std::mutex mutex;
    static std::vector<Shot> due;
    session->on_step([&shots](const gfx::FramePtr& f, uint64_t n) {
        seen.step(f, n);
        if (const auto s = shots.find(n); s != shots.end() && s->second.ends_with(".data")) std::ofstream(s->second, std::ios::binary) << writable_data();
        else if (s != shots.end()) { std::lock_guard l(mutex); due.push_back({f, s->second}); }
    });
    const auto begin = std::chrono::steady_clock::now();
    if (!session->start(error)) { std::fprintf(stderr, "%s\n", error.c_str()); return 1; }
    if (c.present_fps) session->timeline().set_speed(8);
    render::Scene scene;
    uint64_t presented = 0;
    std::vector<float> gpu;
    int failures = 0;
    const auto write_shots = [&] {
        std::vector<Shot> now;
        { std::lock_guard l(mutex); now.swap(due); }
        for (auto& s : now) {
            bool ok = false;
            if (s.file.ends_with(".frame")) ok = gfx::save_frame(*s.frame, s.file);
            else if (renderer) { build_scene(nullptr, s.frame, 1, double(s.frame->tick) * 0.008, c.settings, scene); gfx::Image image; ok = renderer->capture(scene, nullptr, width, height, image, error) && save_png(image, s.file); }
            else ok = save_png(gfx::rasterize(*s.frame, width, height), s.file);
            if (!ok) { std::fprintf(stderr, "could not write %s %s\n", s.file.c_str(), error.c_str()); ++failures; }
        }
    };
    auto next = begin;
    while (!guest::has_exited()) {
        write_shots();
        if (!c.present_fps) { SDL_DelayNS(500'000); continue; }
        if (c.present_fps > 0) { next += std::chrono::nanoseconds(1'000'000'000 / c.present_fps); std::this_thread::sleep_until(next); }
        const auto v = session->timeline().view(std::chrono::steady_clock::now(), false);
        if (!v.current) continue;
        build_scene(v.previous, v.current, v.alpha, double(presented) / 60, c.settings, scene);
        gfx::Image image;
        if (!renderer->capture(scene, nullptr, width, height, image, error)) { std::fprintf(stderr, "%s\n", error.c_str()); ++failures; break; }
        if (renderer->stats().gpu_ms > 0) gpu.push_back(renderer->stats().gpu_ms);
        ++presented;
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
    session->stop();
    write_shots();
    if (!shots.empty() && shots.rbegin()->first > seen.steps) { std::fprintf(stderr, "the run ended at step %lu, before the last picture\n", seen.steps); ++failures; }
    if (!session->finish_recording(error)) { std::fprintf(stderr, "%s\n", error.c_str()); ++failures; }
    std::printf("steps %lu\nplay_steps %lu\nseconds %.3f\nsteps_per_second %.0f\nmain_menu %d\nlevels_started %d\n", seen.steps, seen.play_steps, seconds, double(seen.steps) / seconds, seen.menu, seen.levels);
    std::printf("moved_cells %.3f\nworst_step_error_cells %.6f\n", seen.moved, seen.worst_step_error);
    std::printf("captures %d\nbest_percent %d\ntrails_hit %d\nbonuses %d\nlives_lost %d\nlevels_cleared %d\nworld_frames %d\ntrail_step %lu\n", seen.captures, seen.best_percent, seen.trails_hit, seen.bonuses, seen.lost, seen.cleared, seen.frames_with_world, seen.trail_step);
    if (presented) std::printf("presented %lu\nrenderer %s\ndevice %s\nray_query %d\ngpu_ms %.3f\n", presented, renderer->stats().backend.c_str(), renderer->stats().device.c_str(), renderer->stats().ray_query, percentiles(gpu).average);
    if (session->replaying()) std::printf("hashes_checked %lu\ndiverged_at %ld\n", session->hashes_checked(), session->diverged() ? long(*session->diverged()) : -1);
    for (const auto& [step, hash] : seen.hashes) std::printf("hash@%lu %016lx\n", step, hash);
    std::printf("crashed %d\n", guest::crashed());
    return guest::crashed() || failures || session->diverged() ? 1 : 0;
}

int run_benchmark(const CommandLine& c, SessionOptions o, std::unique_ptr<Session>& session) {
    std::string error;
    if (!o.autopilot_mode) o.autopilot_mode = 0;
    if (!guest::init_memory()) { std::fprintf(stderr, "The memory below 4 GiB that the game needs is not available.\n"); return 1; }
    const std::string preset(preset_name(c.settings.preset));
    static std::atomic<bool> playing{false};
    const auto watch = [](const gfx::FramePtr& f, uint64_t) {
        const GameState* s = state_of(f.get());
        if (s && s->screen == Screen::Play) playing = true;
    };
    FrameStats stats;
    render::Stats device;
    int width = c.settings.width ? c.settings.width : 1920, height = c.settings.height ? c.settings.height : 1080;
    static std::unique_ptr<Display> display;
    std::unique_ptr<render::Renderer> offscreen;
    using Clock = std::chrono::steady_clock;
    if (c.headless) {
        offscreen = render::open_offscreen(c.settings.graphics, error, c.settings.renderer);
        if (!offscreen) { std::fprintf(stderr, "%s\n", error.c_str()); return 1; }
        o.aspect = std::max(4.0 / 3.0, double(width) / height);
    } else {
        display = std::make_unique<Display>(c.settings, fs::path{}, fs::path{});
        if (!display->open(false, error)) { std::fprintf(stderr, "%s\n", error.c_str()); return 1; }
        o.aspect = display->aspect(); width = display->width(); height = display->height();
    }
    session = std::make_unique<Session>(std::move(o));
    session->on_step(watch);
    // Without the display's message boxes: nobody could answer them while this thread starts the game.
    if (!session->start(error)) { std::fprintf(stderr, "%s\n", error.c_str()); return 1; }
    session->timeline().set_unlimited(true);                                 // through the menus
    for (int i = 0; i < 3000 && !playing && !guest::has_exited(); ++i) SDL_Delay(10);
    session->timeline().set_unlimited(false);
    if (!playing) { std::fprintf(stderr, "the level did not start\n"); return 1; }
    if (display) display->attach(*session);
    const auto run = [&](double seconds) {
        const auto end = Clock::now() + std::chrono::duration<double>(seconds);
        if (display) { display->run([&] { return Clock::now() < end && !guest::has_exited(); }, true); return display->take_stats(); }
        FrameStats s;
        render::Scene scene;
        gfx::Image image;
        for (auto last = Clock::now(); last < end && !guest::has_exited();) {
            const auto v = session->timeline().view(last, false);
            build_scene(v.previous, v.current, v.alpha, double(s.presented) / 60, c.settings, scene);
            if (!offscreen->capture(scene, nullptr, width, height, image, error)) break;
            const auto now = Clock::now();
            s.intervals.push_back(std::chrono::duration<float, std::milli>(now - last).count());
            s.gpu.push_back(offscreen->stats().gpu_ms);
            ++s.presented; last = now;
        }
        s.seconds = seconds;
        return s;
    };
    run(1.5);                                                                // pipelines and textures
    stats = run(c.benchmark_seconds);
    device = display ? display->renderer_stats() : offscreen->stats();
    if (display) { width = display->width(); height = display->height(); }
    const Percentiles frame = percentiles(stats.intervals), gpu = percentiles(stats.gpu), cpu = percentiles(stats.cpu);
    std::printf("preset %s\nresolution %dx%d%s\nbackend %s\ndevice %s\ndriver %s\n", preset.c_str(), width, height, c.headless ? " (off-screen, with read-back)" : "", device.backend.c_str(), device.device.c_str(), device.driver.c_str());
    std::printf("frames %lu\nfps_average %.1f\nframe_ms_average %.3f\nframe_ms_p50 %.3f\nframe_ms_p95 %.3f\nframe_ms_p99 %.3f\nfps_1_percent_low %.1f\nfps_0.1_percent_low %.1f\n", stats.presented, frame.average > 0 ? 1000 / frame.average : 0, frame.average, frame.p50, frame.p95, frame.p99, frame.low1, frame.low01);
    std::printf("gpu_ms_average %.3f\ngpu_ms_p99 %.3f\ncpu_ms_average %.3f\nsimulation_ms_per_step %.3f\ndraw_calls %u\ntriangles %u\nvideo_memory_mib %lu\n", gpu.average, gpu.p99, cpu.average, session->timeline().compute_ms(), device.draw_calls, device.triangles, device.video_memory >> 20);
    for (const auto& p : device.passes) std::printf("pass %s %.3f\n", p.name.c_str(), p.ms);
    session->stop();
    if (display) display->close();
    return guest::crashed();
}
} // namespace airxonix
