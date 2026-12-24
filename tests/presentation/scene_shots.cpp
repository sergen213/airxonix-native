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
#include <vector>
#include "../game_runs/travel.h"
#include "app/session.h"
#include "core/log.h"
#include "gfx/frame_io.h"
#include "gfx/reference.h"
#include "presentation/scene.h"

using namespace axy;
namespace {
// Changes to the running game that bring about a situation worth a picture.
struct Poke { std::string name; std::vector<float> values; };
bool parse_poke(const std::string& text, Poke& poke) {
    struct Known { const char* name; size_t fewest, most; };
    constexpr Known kKnown[] = {{"lives", 1, 1}, {"time_left_ms", 1, 1}, {"required_cells", 1, 1}, {"level", 2, 2}, {"ball", 5, 5}, {"bonus", 1, 3}};
    const auto equals = text.find('=');
    if (equals == text.npos) return false;
    poke.name = text.substr(0, equals);
    for (const char* p = text.c_str() + equals; *p;) {
        char* end = nullptr;
        poke.values.push_back(std::strtof(p + 1, &end));
        if (end == p + 1 || (*end && *end != ',')) return false;
        p = end;
    }
    const auto known = std::ranges::find(kKnown, poke.name, &Known::name);
    const size_t n = poke.values.size();
    if (known == std::end(kKnown) || n < known->fewest || n > known->most) return false;
    const float first = poke.values[0];
    if (poke.name == "level") return first >= 0 && first < float(airxonix::kModeCapacity) && poke.values[1] >= 1;
    if (poke.name == "ball") return first >= 0 && first < float(airxonix::kBallCapacity);
    if (poke.name == "bonus") return first >= 0 && first < float(airxonix::kBonusCount) && n != 2;
    return true;
}
void apply(const Poke& poke, airxonix::game::Game& game) {
    airxonix::game::World& w = game.world;
    const std::vector<float>& v = poke.values;
    if (poke.name == "lives") w.lives = int(v[0]);
    else if (poke.name == "time_left_ms") w.time_left_ms = int(v[0]);
    else if (poke.name == "required_cells") w.required_cells = uint32_t(v[0]);
    else if (poke.name == "level") airxonix::travel_to(game, int(v[0]), int(v[1]));
    else if (poke.name == "ball") {
        airxonix::Ball& b = w.balls[size_t(v[0])];
        b.cell_x = v[1]; b.cell_z = v[2];
        b.velocity_x = v[3] * 0.002f; b.velocity_z = v[4] * 0.002f;             // the simulation moves balls in steps of 2 ms
        b.world_x = airxonix::kFieldMinimum + b.cell_x * airxonix::kCellSize; b.world_z = airxonix::kFieldMinimum + b.cell_z * airxonix::kCellSize;
        airxonix::game::refresh_ball_rolling(game, b);
    } else if (poke.name == "bonus") {
        airxonix::Bonus& b = w.bonuses[size_t(v[0])];
        b.delay_ms = 0;
        if (v.size() < 3) return;
        const gfx::Vec3 centre = airxonix::cell_centre(v[1], v[2]);
        b.cell_x = int(v[1]); b.cell_z = int(v[2]);
        b.world_x = centre.x; b.height = 0; b.world_z = centre.z;
    }
}

// Hands every step to the main thread, which draws it while the game stands still.
struct Handover {
    std::mutex mutex;
    std::condition_variable changed;
    gfx::FramePtr waiting;
    void give(const gfx::FramePtr& f) {
        std::unique_lock l(mutex);
        waiting = f;
        changed.notify_all();
        changed.wait(l, [&] { return !waiting; });
    }
    gfx::FramePtr look() {
        std::unique_lock l(mutex);
        changed.wait_for(l, std::chrono::milliseconds(20), [&] { return bool(waiting); });
        return waiting;
    }
    void done() {
        { std::lock_guard l(mutex); waiting.reset(); }
        changed.notify_all();
    }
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
    std::fputs("usage: airxonix-scene-shots <game> <save> <last step> [key:STEP:VK[:HELD]] [poke:STEP:NAME=VALUE,...] [shot:STEP:FILE]\n"
               "       [preset:NAME] [size:WxH] [set:KEY=VALUE] [alpha:A] [events] [backend:vulkan|opengl] [strip:STEP:PREFIX]\n"
               "  FILE .png = the renderer with the current settings, .ref.png = the software rasteriser, .frame, .txt = list of draws\n"
               "  poke, during play: lives=N, time_left_ms=N, required_cells=N, level=MODE,LEVEL (leaves the round for it),\n"
               "    ball=INDEX,X,Z,VX,VZ (cells and cells per second), bonus=KIND (falls now) or bonus=KIND,X,Z (lies there)\n"
               "  strip: ten pictures PREFIX0.png ... over two steps, as a fast display shows them, and the places of moving things\n", stderr);
    return 2;
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 4) return usage();
    log::set_level("warn");
    std::multimap<uint64_t, airxonix::InputEvent> keys;
    std::multimap<uint64_t, Poke> pokes;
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
            keys.insert({t, {airxonix::InputEvent::Key, int(vk), 1, 0, {}}}); keys.insert({t + n, {airxonix::InputEvent::Key, int(vk), 0, 0, {}}});
        } else if (a.starts_with("poke:")) {
            const auto t = std::strtoull(rest, &e, 10);
            Poke poke;
            if (*e != ':' || !parse_poke(e + 1, poke)) return usage();
            pokes.insert({t, std::move(poke)});
        } else if (a.starts_with("shot:")) { const auto t = std::strtoull(rest, &e, 10); shots.insert({t, e + 1}); }
        else if (a == "events") events = true;
        else if (a.starts_with("backend:")) backend = std::string_view(rest) == "opengl" ? render::Backend::OpenGL : render::Backend::Vulkan;
        else if (a.starts_with("strip:")) { const auto t = std::strtoull(rest, &e, 10); strips[t] = e + 1; }
        else if (a.starts_with("alpha:")) alpha = std::strtof(rest, nullptr);
        else if (a.starts_with("size:")) { if (std::sscanf(rest, "%dx%d", &width, &height) != 2) return usage(); }
        else if (a.starts_with("preset:")) { airxonix::Preset p; if (!airxonix::parse_preset(rest, p)) return usage(); settings.apply(p); }
        else if (a.starts_with("set:")) { const std::string_view kv = rest; const auto eq = kv.find('='); if (eq == kv.npos || !settings.set(kv.substr(0, eq), kv.substr(eq + 1))) { std::fprintf(stderr, "unknown setting %s\n", rest); return 2; } }
        else return usage();
    }
    settings.game_dir = argv[1]; settings.input_buffer_ms = 0;
    airxonix::SessionOptions o;
    o.settings = settings; o.save_dir = argv[2]; o.sound = false; o.unlimited = true; o.clock_start = 60'000;
    o.stop_after = std::strtoull(argv[3], nullptr, 10);
    o.aspect = std::max(4.0 / 3.0, double(width) / height);
    std::string error;
    std::unique_ptr<render::Renderer> renderer;
    if (!strips.empty() || std::ranges::any_of(shots, [](const auto& s) { return s.second.ends_with(".png") && !s.second.ends_with(".ref.png"); })) {
        renderer = render::open_offscreen(settings.graphics, error, backend);
        if (!renderer) { std::fprintf(stderr, "%s\n", error.c_str()); return 1; }
    }
    Handover handover;
    airxonix::Session session(std::move(o));
    session.on_step([&](const gfx::FramePtr& f, uint64_t step) {
        handover.give(f);
        for (auto [it, end] = keys.equal_range(step); it != end; ++it) session.input().push(it->second, 0);
        for (auto [it, end] = pokes.equal_range(step); it != end; ++it) apply(it->second, session.game());
    });
    if (!session.start(error)) { std::fprintf(stderr, "%s\n", error.c_str()); return 1; }

    render::Scene scene;
    gfx::FramePtr previous;
    double build_seconds = 0, worst = 0;
    uint64_t built = 0;
    int failures = 0;
    while (!session.ended()) {
        const gfx::FramePtr current = handover.look();
        if (!current) continue;
        const uint64_t step = current->tick;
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
        handover.done();
    }
    session.stop();
    std::printf("build_scene %.4f ms on average, %.4f ms at most, %lu pictures\n", built ? 1000 * build_seconds / double(built) : 0, 1000 * worst, built);
    return failures ? 1 : 0;
}
