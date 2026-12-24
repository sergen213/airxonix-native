// Undergrowth and effects: decoration that must stay out of the way of the game.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <gtest/gtest.h>
#include "presentation/effects.h"
#include "presentation/scene.h"
#include "presentation/undergrowth.h"

using namespace airxonix;
using gfx::Vec3;
using render::Level;
using render::Surface;
namespace {
gfx::Texture green_picture() {
    auto pixels = std::make_shared<std::vector<uint32_t>>(64 * 64);
    for (size_t i = 0; i < pixels->size(); ++i) (*pixels)[i] = i < 1024 ? 0xffff0000u : 0xff206030u + uint32_t(i % 32) * 0x000400u; // sky above leaves
    gfx::Texture t;
    t.version = 5; t.width = t.height = 64; t.rgba = pixels;
    return t;
}
std::shared_ptr<GameState> playing() {
    auto s = std::make_shared<GameState>();
    s->screen = Screen::Play;
    s->level = 1; s->lives = 3; s->frame_ms = 8;
    s->head = {0.5f, 0.005f, 0.5f};
    s->speed = 0.03f; s->length = s->target_length = 0.1f;
    s->light = s->light_base = {1, 1, 1};
    s->item_count = 5;
    s->items[0] = {ItemKind::Apple, ItemMotion::Resting, {0.505f, 0, 0.5f}};
    s->items[1] = {ItemKind::Stone, ItemMotion::Resting, {0.45f, 0, 0.5f}};
    s->items[2] = {ItemKind::Cherry, ItemMotion::Falling, {0.42f, 0.5f, 0.5f}};
    s->items[3] = {ItemKind::Life, ItemMotion::Falling, {0.55f, 1, 0.5f}};
    s->items[4] = {ItemKind::Key, ItemMotion::Falling, {0.6f, 0.2f, 0.5f}};
    return s;
}
std::shared_ptr<gfx::Frame> frame(std::shared_ptr<const GameState> s, uint64_t tick, Vec3 eye = {0.5f, 0.032f, 0.45f}) {
    auto f = std::make_shared<gfx::Frame>();
    f->tick = tick;
    f->textures = {green_picture()};
    gfx::Camera c;
    c.position = eye; c.right = {1, 0, 0}; c.down = {0, -1, 0}; c.forward = {0, 0, 1};
    f->cameras = {c};
    gfx::WorldDraw forest;
    forest.caller = 0x407c28;
    forest.state.texture = 0;
    f->world_draws = {forest};
    f->game = std::move(s);
    return f;
}
render::Options all(Level l) { render::Options o; o.enhanced = true; o.vegetation = o.particles = l; return o; }
template <class F> void every_vertex(const Undergrowth::Growth& g, F f) {
    for (const auto& sector : g.vertices) for (const auto& v : sector) f(v.pos);
    for (const auto& v : g.twigs) f(v.pos);
}
void expect_outside(const Vec3& p) {
    const float x = p.x - 0.5f, z = p.z - 0.5f, r = std::hypot(x, z);
    EXPECT_GT(r, 0.1755f) << p.x << ' ' << p.y << ' ' << p.z;
    EXPECT_LT(r, 0.24f);
    EXPECT_GT(std::fabs(x), 0.021f) << "in a gate";
    EXPECT_GE(p.y, 0);
    EXPECT_LT(p.y, 0.07f);
}
size_t triangles(const render::Scene& s, size_t meshes) { size_t n = 0; for (size_t i = 0; i < meshes; ++i) n += s.meshes[i].indices.size() / 3; return n; }
// The effects alone, one call per simulation step.
struct Show {
    Effects effects;
    render::Scene scene;
    render::Options options = all(Level::High);
    uint64_t tick = 100;
    size_t show(std::shared_ptr<const GameState> s, float alpha = 1) {
        scene.previous = scene.current;
        scene.current = frame(std::move(s), ++tick);
        size_t meshes = 0;
        effects.add(*scene.current, state_of(scene.current.get()), alpha, options, scene, meshes);
        scene.meshes.resize(meshes);
        return meshes;
    }
    size_t count(Effects::Kind k) const { return size_t(std::ranges::count(effects.active(), k, &Effects::Event::kind)); }
};
} // namespace

TEST(Undergrowth, StaysOutOfTheClearingAndTheGatesWithinItsBudget) {
    const gfx::Texture t = green_picture();
    size_t last = 0;
    for (const Level l : {Level::Low, Level::Medium, Level::High, Level::Ultra}) {
        size_t most = 0;
        for (uint32_t seed = 1; seed <= 520; seed += 7) {
            const auto g = Undergrowth::grow(seed, l, &t);
            most = std::max(most, g.triangles());
            every_vertex(g, expect_outside);
            for (uint32_t s = 0; s < Undergrowth::kSectors; ++s) for (const uint32_t i : g.indices[s]) ASSERT_LT(i, g.vertices[s].size());
            for (const uint32_t i : g.twig_indices) ASSERT_LT(i, g.twigs.size());
            if (HasFailure()) return;
        }
        EXPECT_GT(most, last);
        EXPECT_LT(most, Undergrowth::kMaxTriangles);
        last = most;
    }
    EXPECT_EQ(Undergrowth::grow(1, Level::Off, &t).triangles(), 0u);
}
TEST(Undergrowth, SameLevelSamePlants) {
    const auto a = Undergrowth::grow(205, Level::High, nullptr), b = Undergrowth::grow(205, Level::High, nullptr), c = Undergrowth::grow(206, Level::High, nullptr);
    for (uint32_t s = 0; s < Undergrowth::kSectors; ++s) {
        ASSERT_EQ(a.vertices[s].size(), b.vertices[s].size());
        EXPECT_TRUE(a.vertices[s].empty() || !std::memcmp(a.vertices[s].data(), b.vertices[s].data(), a.vertices[s].size() * sizeof(gfx::WorldVertex)));
        EXPECT_EQ(a.indices[s], b.indices[s]);
    }
    EXPECT_NE(a.triangles(), c.triangles());
}
TEST(Undergrowth, LeavesFaceTheirNormals) { // the renderer turns the normal of a face seen from behind
    const auto g = Undergrowth::grow(3, Level::Medium, nullptr);
    size_t wrong = 0, all = 0;
    for (uint32_t s = 0; s < Undergrowth::kSectors; ++s)
        for (size_t i = 0; i + 2 < g.indices[s].size(); i += 3) {
            const auto &a = g.vertices[s][g.indices[s][i]], &b = g.vertices[s][g.indices[s][i + 1]], &c = g.vertices[s][g.indices[s][i + 2]];
            const Vec3 u{b.pos.x - a.pos.x, b.pos.y - a.pos.y, b.pos.z - a.pos.z}, v{c.pos.x - a.pos.x, c.pos.y - a.pos.y, c.pos.z - a.pos.z};
            const Vec3 n{u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x}, m{a.normal.x + b.normal.x + c.normal.x, a.normal.y + b.normal.y + c.normal.y, a.normal.z + b.normal.z + c.normal.z};
            wrong += n.x * m.x + n.y * m.y + n.z * m.z < 0;
            ++all;
        }
    EXPECT_EQ(wrong, 0u) << "of " << all;
}
TEST(Undergrowth, KeepsItsBuffersAndRewritesOnlyWhatMoves) {
    Undergrowth u;
    render::Scene scene;
    auto s = playing();
    const auto show = [&](uint64_t tick) { const auto f = frame(s, tick); size_t meshes = 0; u.add(*f, s.get(), all(Level::High), scene, meshes); return meshes; };
    const size_t meshes = show(1);
    ASSERT_EQ(meshes, Undergrowth::kSectors + 1);
    std::vector<std::vector<gfx::WorldVertex>> before;
    std::vector<const gfx::WorldVertex*> data;
    for (const auto& m : scene.meshes) { before.push_back(m.vertices); data.push_back(m.vertices.data()); }
    show(2);
    for (size_t i = 0; i < meshes; ++i) EXPECT_EQ(scene.meshes[i].vertices.data(), data[i]);
    // A pair of eyes appears behind the plants: they duck there, and nowhere else.
    s = playing();
    s->creature_count = 1;
    s->creatures[0] = {CreatureKind::Monster, 0, {0.5f + 0.21f * std::cos(0.7f), 0.0175f, 0.5f + 0.21f * std::sin(0.7f)}};
    show(3);
    size_t changed = 0;
    for (size_t i = 0; i < meshes; ++i) {
        ASSERT_EQ(scene.meshes[i].vertices.size(), before[i].size());
        changed += !before[i].empty() && std::memcmp(scene.meshes[i].vertices.data(), before[i].data(), before[i].size() * sizeof(gfx::WorldVertex)) != 0;
    }
    EXPECT_GE(changed, 1u);
    EXPECT_LE(changed, 6u);
    // Nothing reaches into the line of sight itself.
    const Vec3 eye{0.5f, 0.032f, 0.45f}, to = s->creatures[0].position;
    for (size_t i = 0; i + 1 < meshes; ++i)
        for (const auto& v : scene.meshes[i].vertices) {
            const float dx = to.x - eye.x, dz = to.z - eye.z, t = ((v.pos.x - eye.x) * dx + (v.pos.z - eye.z) * dz) / (dx * dx + dz * dz);
            if (t <= 0 || t >= 1 || std::hypot(v.pos.x - eye.x - dx * t, v.pos.z - eye.z - dz * t) > 0.003f) continue;
            EXPECT_GT(std::fabs(v.pos.y - (eye.y + (to.y - eye.y) * t)), 0.001f);
        }
}

TEST(Effects, EatingSplashesAndEnds) {
    Show s;
    s.show(playing());
    EXPECT_TRUE(s.effects.active().empty());
    auto eaten = playing();
    eaten->items[0].position = {0.6f, 0.9f, 0.6f};
    eaten->items[0].motion = ItemMotion::Falling;
    eaten->score = 100;
    EXPECT_GT(s.show(eaten), 0u);
    ASSERT_EQ(s.count(Effects::Kind::Juice), 1u);
    EXPECT_FLOAT_EQ(s.effects.active()[0].position.x, 0.505f);
    for (int i = 0; i < 140; ++i) s.show(eaten); // 1.1 s
    EXPECT_TRUE(s.effects.active().empty());
    EXPECT_EQ(s.show(eaten), 0u);
}
TEST(Effects, StandStillWhilePausedAndRepeatExactly) {
    const auto run = [](int pause) {
        Show s;
        s.show(playing());
        auto eaten = playing();
        eaten->items[0].position = {0.6f, 0.9f, 0.6f};
        s.show(eaten);
        for (int i = 0; i < 20; ++i) s.show(eaten);
        auto paused = std::make_shared<GameState>(*eaten);
        paused->paused = true; paused->frame_ms = 0;
        for (int i = 0; i < pause; ++i) s.show(paused);
        s.show(eaten);
        std::vector<Vec3> out;
        for (const auto& m : s.scene.meshes) for (const auto& v : m.vertices) out.push_back(v.pos);
        return out;
    };
    const auto a = run(0), b = run(0), c = run(300);
    EXPECT_FALSE(a.empty());
    EXPECT_EQ(a, b);
    EXPECT_EQ(a, c);
}
TEST(Effects, NoticesStonesCollisionsAndTheKey) {
    Show s;
    s.show(playing());
    auto n = playing();
    n->items[1].position = {0.7f, 0.2f, 0.5f};
    s.show(n);
    EXPECT_EQ(s.count(Effects::Kind::Dust), 1u);
    n = std::make_shared<GameState>(*n);
    n->speed = -0.04f; n->target_length = 0.09f;
    s.show(n);
    EXPECT_EQ(s.count(Effects::Kind::Dust), 2u);
    EXPECT_EQ(s.count(Effects::Kind::Wound), 1u);
    n = std::make_shared<GameState>(*n);
    n->items[4].position = {0.6f, 0.05f, 0.5f};
    s.show(n);
    n = std::make_shared<GameState>(*n);
    n->items[4] = {ItemKind::Key, ItemMotion::Resting, {0.6f, 0.001f, 0.5f}};
    s.show(n);
    EXPECT_EQ(s.count(Effects::Kind::KeyLanded), 1u);
    for (int i = 0; i < 200; ++i) s.show(n);
    EXPECT_TRUE(s.effects.active().empty());
    EXPECT_GT(s.show(n), 0u); // the light around the key stays with it
    EXPECT_TRUE(std::ranges::all_of(s.scene.meshes, [](const auto& m) { return m.vertices.empty() || m.surface == Surface::Glow; }));
}
TEST(Effects, LightThatIsAlreadyThereNeedsNoFadeIn) { // after a loaded checkpoint, or in a single picture
    const auto brightest = [](const render::Scene& scene) { float most = 0; for (const auto& m : scene.meshes) for (const auto& v : m.vertices) most = std::max(most, v.light); return most; };
    auto open = playing();
    open->exit_open = true;
    Show fresh, opening;
    fresh.show(open);
    const float full = brightest(fresh.scene);
    EXPECT_GT(full, 0);
    opening.show(playing());
    opening.show(open);
    EXPECT_LT(brightest(opening.scene), full * 0.5f);
    for (int i = 0; i < 160; ++i) opening.show(open);
    EXPECT_GT(brightest(opening.scene), full * 0.8f);
}
TEST(Effects, NoBloodWithViolenceOffAndNothingAcrossACut) {
    Show s;
    auto a = playing(), b = playing();
    a->violence_off = b->violence_off = true;
    b->speed = -0.04f; b->target_length = 0.09f;
    s.show(a);
    s.show(b);
    EXPECT_EQ(s.count(Effects::Kind::Wound), 0u);
    auto next = playing();
    next->level = 2;
    next->items[0].position = {0.6f, 0, 0.6f};
    s.show(next);
    EXPECT_TRUE(s.effects.active().empty());
}
TEST(Effects, ReducedEffectsLeaveOnlySteadyLight) {
    Show s;
    s.options.reduced_effects = true;
    auto n = playing();
    n->exit_open = true;
    n->courier = Courier::Circling;
    n->courier_position = {0.52f, 0.024f, 0.5f};
    s.show(n);
    auto eaten = std::make_shared<GameState>(*n);
    eaten->items[0].position = {0.6f, 0.9f, 0.6f};
    size_t meshes = 0;
    for (int i = 0; i < 200; ++i) meshes = s.show(eaten);
    EXPECT_TRUE(s.effects.active().empty());
    ASSERT_GT(meshes, 0u);
    const auto still = s.scene.meshes[0].vertices;
    s.show(eaten);
    ASSERT_EQ(s.scene.meshes[0].vertices.size(), still.size());
    for (size_t i = 0; i < still.size(); ++i) EXPECT_EQ(s.scene.meshes[0].vertices[i].light, still[i].light);
}

TEST(Scenery, ClassicAndMenusStayAsTheyAre) {
    Settings settings;
    settings.graphics.enhanced = false;
    settings.graphics.vegetation = settings.graphics.particles = Level::High;
    render::Scene scene;
    build_scene(nullptr, frame(playing(), 1), 1, 0, settings, scene);
    EXPECT_TRUE(scene.meshes.empty());
    settings.graphics.enhanced = true;
    build_scene(nullptr, frame(playing(), 2), 1, 0, settings, scene);
    EXPECT_GT(triangles(scene, scene.meshes.size()), 1000u);
    auto menu = playing();
    menu->screen = Screen::MainMenu;
    build_scene(nullptr, frame(menu, 3), 1, 0, settings, scene);
    EXPECT_TRUE(scene.meshes.empty());
    build_scene(nullptr, frame(nullptr, 4), 1, 0, settings, scene); // a frame file carries no game state
    EXPECT_TRUE(scene.meshes.empty());
    settings.graphics.vegetation = settings.graphics.particles = Level::Off;
    build_scene(nullptr, frame(playing(), 5), 1, 0, settings, scene);
    EXPECT_TRUE(scene.meshes.empty());
}

#ifdef AXY_NATIVE_PROGRAM
TEST(Scenery, TheGameTakesTheSameCourseWithAndWithoutIt) {
    const char* game = std::getenv("AXY_GAME_DIR");
    if (!game) GTEST_SKIP() << "AXY_GAME_DIR is not set";
    std::string t = (std::filesystem::temp_directory_path() / "axy-scenery-XXXXXX").string();
    const std::filesystem::path scratch = mkdtemp(t.data());
    const auto hashes = [&](const char* name, const std::string& options) {
        const std::string dir = (scratch / name).string();
        const std::string command = std::string("SDL_AUDIO_DRIVER=dummy '") + AXY_NATIVE_PROGRAM + "' --config-dir '" + dir + "/config' --data-dir '" + dir + "/data' --game-dir '" + game
            + "' --headless --autopilot 0 --steps 3000 --resolution 640x360 --preset enhanced-high --present-fps 60 " + options + " 2>&1";
        std::string found, all;
        char line[1024];
        FILE* p = popen(command.c_str(), "r");
        while (p && std::fgets(line, sizeof line, p)) { all += line; if (std::string_view(line).starts_with("hash@")) found += line; }
        EXPECT_EQ(p ? pclose(p) : -1, 0) << all;
        return found;
    };
    const auto with = hashes("with", "--set graphics.vegetation=ultra --set graphics.particles=ultra"), without = hashes("without", "--set graphics.vegetation=off --set graphics.particles=off");
    std::error_code ec;
    std::filesystem::remove_all(scratch, ec);
    EXPECT_NE(with, "");
    EXPECT_EQ(with, without);
}
#endif
