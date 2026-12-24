// airxonix-scene-shots: runs the user's game without a window, builds the Enhanced scene for every step as the program
// does, and writes pictures of chosen steps. For looking at the result and for measuring build_scene.
#include <SDL3/SDL.h>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <thread>
#include "app/settings.h"
#include "game/adapter.h"
#include "gfx/frame_io.h"
#include "gfx/reference.h"
#include "guest/guest.h"
#include "presentation/counters.h"
#include "presentation/hud.h"
#include "presentation/scene.h"

using namespace axy;
namespace {
struct Poke { uint32_t address; char type; double value; };
struct Host final : win32::Host {
    std::mutex mutex;
    std::condition_variable changed;
    gfx::FramePtr waiting;                      // handed to the main thread, which draws it while the guest stands still
    std::multimap<uint64_t, std::pair<uint32_t, bool>> keys;
    std::multimap<uint64_t, Poke> pokes;
    uint64_t now = 0, last = 0;
    bool raw = false;                           // the engine's own interface, stretched
    void present(std::shared_ptr<gfx::Frame> f) override {
        if (!raw) airxonix::place_interface(*f);
        ++now;
        {
            std::unique_lock l(mutex);
            waiting = std::move(f);
            changed.notify_all();
            changed.wait(l, [&] { return !waiting; });
        }
        for (auto [it, end] = keys.equal_range(now); it != end; ++it) win32::post_key(it->second.first, 0, false, it->second.second, false);
        for (auto [it, end] = pokes.equal_range(now); it != end; ++it) {
            const Poke& p = it->second;
            const auto at = airxonix::guest_address(p.address);
            if (p.type == 'f') guest::ref<float>(at) = float(p.value);
            else if (p.type == 'b') guest::ref<int8_t>(at) = int8_t(p.value);
            else guest::ref<int32_t>(at) = int32_t(p.value);
        }
        if (now >= last) guest::request_exit(0);
    }
    int message_box(std::string_view t, std::string_view, uint32_t) override { std::printf("message box: %.*s\n", int(t.size()), t.data()); return 1; }
};
bool save_png(const gfx::Image& image, const std::string& file) {
    std::vector<uint32_t> opaque(image.rgba);
    for (uint32_t& c : opaque) c |= 0xff000000u;
    SDL_Surface* s = SDL_CreateSurfaceFrom(image.width, image.height, SDL_PIXELFORMAT_RGBA32, opaque.data(), image.width * 4);
    const bool ok = s && SDL_SavePNG(s, file.c_str());
    SDL_DestroySurface(s);
    return ok;
}
void list_draws(const gfx::Frame& f, const render::Scene& scene, const std::string& file) {
    FILE* out = std::fopen(file.c_str(), "w");
    if (!out) return;
    for (const auto& c : f.cameras) std::fprintf(out, "camera %g %g %g tan %g %g\n", c.position.x, c.position.y, c.position.z, c.tan_x, c.tan_y);
    for (size_t i = 0; i < f.world_draws.size(); ++i) {
        const auto& d = f.world_draws[i];
        const auto tag = i < scene.surfaces.size() ? scene.surfaces[i] : render::SurfaceTag{};
        std::fprintf(out, "%zu %s src %x from %x camera %u tex %u add %d zf %u n %u i %u at %g %g %g rgb %g %g %g lit %d size %g surface %d%s\n", i, d.kind == gfx::Kind::Object ? "obj" : d.kind == gfx::Kind::Squares ? "sqr" : "par",
                     d.source, d.caller, d.camera, d.state.texture, d.state.blend, d.state.z_func, d.vertex_count, d.index_count, d.origin.x, d.origin.y, d.origin.z, d.rgb.x, d.rgb.y, d.rgb.z, d.lit, d.size, int(tag.surface), tag.interface ? " interface" : "");
        for (uint32_t v = 0; v < std::min(d.vertex_count, 8u); ++v) {
            const auto& w = f.world_vertices[d.first_vertex + v];
            std::fprintf(out, "    %g %g %g light %g normal %g %g %g uv %g %g\n", w.pos.x, w.pos.y, w.pos.z, w.light, w.normal.x, w.normal.y, w.normal.z, w.u, w.v);
        }
    }
    for (const auto& d : f.tl_draws) {
        std::fprintf(out, "tl world %d tex %u add %d zf %u n %u\n", d.world, d.state.texture, d.state.blend, d.state.z_func, d.vertex_count);
        for (uint32_t v = 0; v < std::min(d.vertex_count, d.world < 0 ? 80u : 4u); ++v) { const auto& w = f.tl_vertices[d.first_vertex + v]; std::fprintf(out, "    %g %g %g %g uv %g %g %08x\n", w.x, w.y, w.z, w.rhw, w.u, w.v, w.color); }
    }
    for (const auto& m : scene.meshes) std::fprintf(out, "mesh surface %d texture %u vertices %zu indices %zu\n", int(m.surface), m.texture, m.vertices.size(), m.indices.size());
    std::fclose(out);
}
// Steps worth looking at, for choosing shots and strips.
void name_events(const airxonix::GameState& a, const airxonix::GameState& b, uint64_t step) {
    const auto say = [&](const char* what, int index) { std::printf("event %lu %s %d\n", step, what, index); };
    if (a.screen != b.screen) std::printf("event %lu screen %s\n", step, std::string(airxonix::screen_name(b.screen)).c_str());
    if (!airxonix::in_level(a.screen) || !airxonix::in_level(b.screen)) return;
    for (uint32_t i = 0; i < std::min(a.ball_count, b.ball_count); ++i) if (a.balls[i].velocity_x * b.balls[i].velocity_x < 0 || a.balls[i].velocity_z * b.balls[i].velocity_z < 0) say("ball bounces", int(i));
    for (uint32_t i = 0; i < std::min(a.mine_count, b.mine_count); ++i) {
        if (a.mines[i].velocity_x * b.mines[i].velocity_x < 0 || a.mines[i].velocity_z * b.mines[i].velocity_z < 0) say("mine bounces", int(i));
        if (a.mines[i].position.y > 0 && b.mines[i].position.y <= 0) say("mine lands", int(i));
    }
    if (b.filled_cells > a.filled_cells) say("capture", b.filled_cells - a.filled_cells);
    const auto along_x = [](const airxonix::GameState& s) { return s.player.from.x != s.player.to.x; };
    if (!(a.player.from == a.player.to) && !(b.player.from == b.player.to) && along_x(a) != along_x(b)) say("player turns", 0);
}
int usage() {
    std::fputs("usage: airxonix-scene-shots <game> <save> <last step> [key:STEP:VK[:HELD]] [poke:STEP:ADDRESS:i|f|bVALUE] [shot:STEP:FILE]\n"
               "       [preset:NAME] [size:WxH] [set:KEY=VALUE] [alpha:A] [raw] [events] [backend:vulkan|opengl] [strip:STEP:PREFIX]\n"
               "  FILE .png = the renderer with the current settings, .ref.png = the software rasteriser, .frame, .txt = list of draws\n"
               "  strip: ten pictures PREFIX0.png ... over two steps, as a fast display shows them, and the places of moving things\n", stderr);
    return 2;
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 4) return usage();
    static Host host;
    host.last = std::strtoull(argv[3], nullptr, 10);
    airxonix::Settings settings;
    settings.apply(airxonix::Preset::EnhancedHigh);
    std::multimap<uint64_t, std::string> shots;
    int width = 1280, height = 960;
    float alpha = 1;
    bool events = false;
    render::Backend backend = render::Backend::Auto;
    std::map<uint64_t, std::string> strips;
    for (int i = 4; i < argc; ++i) {
        const std::string a = argv[i];
        const char* rest = argv[i] + a.find(':') + 1;
        char* e = nullptr;
        if (a.starts_with("key:")) {
            const auto t = std::strtoull(rest, &e, 10);
            const auto vk = uint32_t(std::strtoul(e + 1, &e, 0));
            const auto n = *e ? std::strtoul(e + 1, nullptr, 10) : 4;
            host.keys.insert({t, {vk, true}}); host.keys.insert({t + n, {vk, false}});
        } else if (a.starts_with("poke:")) {
            const auto t = std::strtoull(rest, &e, 10);
            const auto at = uint32_t(std::strtoul(e + 1, &e, 16));
            host.pokes.insert({t, {at, e[1], std::strtod(e + 2, nullptr)}});
        } else if (a.starts_with("shot:")) { const auto t = std::strtoull(rest, &e, 10); shots.insert({t, e + 1}); }
        else if (a == "raw") host.raw = true;
        else if (a == "events") events = true;
        else if (a.starts_with("backend:")) backend = std::string_view(rest) == "opengl" ? render::Backend::OpenGL : render::Backend::Vulkan;
        else if (a.starts_with("strip:")) { const auto t = std::strtoull(rest, &e, 10); strips[t] = e + 1; }
        else if (a.starts_with("alpha:")) alpha = std::strtof(rest, nullptr);
        else if (a.starts_with("size:")) { if (std::sscanf(rest, "%dx%d", &width, &height) != 2) return usage(); }
        else if (a.starts_with("preset:")) { airxonix::Preset p; if (!airxonix::parse_preset(rest, p)) return usage(); settings.apply(p); }
        else if (a.starts_with("set:")) { const std::string_view kv = rest; const auto eq = kv.find('='); if (eq == kv.npos || !settings.set(kv.substr(0, eq), kv.substr(eq + 1))) { std::fprintf(stderr, "unknown setting %s\n", rest); return 2; } }
        else return usage();
    }
    airxonix::set_counter_style(airxonix::counter_style(settings));
    airxonix::StartOptions o;
    o.game_dir = argv[1]; o.save_dir = argv[2]; o.registry_file = o.save_dir / "registry.ini";
    o.sound = false; o.sleep_really = false; o.aspect = std::max(4.0 / 3.0, double(width) / height);
    o.adjust = airxonix::hud_placer(o.aspect);
    proton::set_frame_hook([](gfx::Frame& f) { airxonix::finish_frame(f); });
    std::string error;
    if (!guest::init_memory()) { std::fprintf(stderr, "The memory below 4 GiB that the game needs is not available.\n"); return 1; } // before the graphics driver takes it
    std::unique_ptr<render::Renderer> renderer;
    if (!strips.empty() || std::ranges::any_of(shots, [](const auto& s) { return s.second.ends_with(".png") && !s.second.ends_with(".ref.png"); })) {
        renderer = render::open_offscreen(settings.graphics, error, backend);
        if (!renderer) { std::fprintf(stderr, "%s\n", error.c_str()); return 1; }
    }
    if (!airxonix::start_game(o, host, error)) { std::fprintf(stderr, "%s\n", error.c_str()); return 1; }

    render::Scene scene;
    gfx::FramePtr previous;
    double build_seconds = 0, worst = 0;
    uint64_t built = 0;
    int failures = 0;
    while (!guest::has_exited()) {
        gfx::FramePtr current;
        {
            std::unique_lock l(host.mutex);
            host.changed.wait_for(l, std::chrono::milliseconds(20), [&] { return bool(host.waiting); });
            current = host.waiting;
        }
        if (!current) continue;
        const uint64_t step = host.now;
        for (const float at : {0.5f, alpha}) {  // two pictures per step, like a 240 Hz display
            const auto begin = std::chrono::steady_clock::now();
            airxonix::build_scene(previous, current, at, double(step) * 0.008, settings, scene);
            const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
            const auto* state = airxonix::state_of(current.get());
            if (state && airxonix::in_level(state->screen)) { build_seconds += seconds; worst = std::max(worst, seconds); ++built; }
        }
        for (auto [it, end] = shots.equal_range(step); it != end; ++it) {
            const std::string& file = it->second;
            const auto* state = airxonix::state_of(current.get());
            std::printf("%lu %s %s\n", step, state ? std::string(airxonix::screen_name(state->screen)).c_str() : "-", file.c_str());
            bool ok = true;
            if (file.ends_with(".frame")) ok = gfx::save_frame(*current, file);
            else if (file.ends_with(".txt")) list_draws(*current, scene, file);
            else if (file.ends_with(".ref.png")) ok = save_png(gfx::rasterize(*current, width, height), file);
            else { gfx::Image image; ok = renderer->capture(scene, nullptr, width, height, image, error) && save_png(image, file); }
            if (renderer && renderer->stats().gpu_ms > 0) std::printf("gpu %.2f ms in a picture before\n", renderer->stats().gpu_ms);
            if (!ok) { std::fprintf(stderr, "could not write %s: %s\n", file.c_str(), error.c_str()); ++failures; }
        }
        for (const auto& [first, prefix] : strips) if (step == first || step == first + 1) for (int i = 1; i <= 5; ++i) {
            const int number = int(step - first) * 5 + i - 1;
            airxonix::build_scene(previous, current, float(i) / 5, (double(step) + i * 0.2) * 0.008, settings, scene);
            gfx::Image image;
            if (!renderer->capture(scene, nullptr, width, height, image, error) || !save_png(image, prefix + std::to_string(number) + ".png")) ++failures;
            std::printf("strip %d", number);
            for (const auto& s : scene.spheres) std::printf(" ball %.6f %.6f", s.centre.x, s.centre.z);
            for (const auto& p : scene.placed) std::printf(" %x %.6f %.6f", current->world_draws[p.draw].caller, p.origin.x, p.origin.z);
            std::printf("\n");
        }
        if (events) if (const auto *a = airxonix::state_of(previous.get()), *b = airxonix::state_of(current.get()); a && b) name_events(*a, *b, step);
        previous = current;
        { std::lock_guard l(host.mutex); host.waiting.reset(); }
        host.changed.notify_all();
    }
    std::printf("build_scene %.4f ms on average, %.4f ms at most, %lu pictures\n", built ? 1000 * build_seconds / double(built) : 0, 1000 * worst, built);
    std::fflush(stdout);
    renderer.reset();
    _Exit(guest::crashed() || failures);
}
