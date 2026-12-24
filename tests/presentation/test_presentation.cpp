#include <gtest/gtest.h>
#include <cmath>
#include <numbers>
#include "presentation/hud.h"
#include "presentation/scene.h"
#include "presentation/snake_mesh.h"
#include "presentation/surfaces.h"

using namespace airxonix;
namespace {
constexpr float kPi = std::numbers::pi_v<float>;

// Moves a snake by the original's rules (docs/snake-movement.md) and records its path in a ring of 2048 nodes.
struct Walker {
    struct Node { float x, y, z, angle, length; };
    std::vector<Node> ring = std::vector<Node>(2048);
    int cursor;
    float x = 0.5f, z = 0.3f, heading = kPi / 2, travelled = 0, progress = 0, length = 0.04f, target = 0.04f;
    explicit Walker(int start = 1) : cursor(start) {
        ring[size_t(start - 1)] = {x, 0.005f, z, heading, 10};
        ring[size_t(start)] = {x, 0.005f, z, heading, 1};
    }
    float direction() const { return heading + 0.14f * std::sin(travelled * 200); }
    void forward(float step, float turn) {
        heading += turn;
        const float d = direction();
        x += step * std::cos(d); z += step * std::sin(d);
        if (progress >= 0.003f) { cursor = (cursor + 1) & 2047; progress = 0; }
        progress += step; travelled += step;
        ring[size_t(cursor)] = {x, 0.005f, z, heading, progress};
        length = std::min(length + step / 2, target);
        moved_direction = d;
    }
    void backward(float step) {
        progress += step; travelled += step;
        while (ring[size_t(cursor)].length < step) { step -= ring[size_t(cursor)].length; cursor = (cursor - 1) & 2047; }
        Node& n = ring[size_t(cursor)];
        const Node& o = ring[size_t((cursor - 1) & 2047)];
        const float t = step / n.length;
        n.x += (o.x - n.x) * t; n.z += (o.z - n.z) * t; n.angle += (o.angle - n.angle) * t; n.length -= step;
        x = n.x; z = n.z; heading = n.angle;
    }
    std::shared_ptr<GameState> state(float speed = 0.03f) const {
        auto s = std::make_shared<GameState>();
        s->screen = Screen::Play; s->body = true; s->level = 1;
        s->head = {x, 0.005f, z}; s->heading = heading; s->move_direction = moved_direction; s->speed = speed;
        s->length = length; s->target_length = target; s->travelled = travelled;
        s->bulges.fill(1);
        s->path.newest = cursor;
        float distance = 0;
        for (int at = cursor; s->path.count < Path::kCapacity; at = (at - 1) & 2047) {
            const Node& n = ring[size_t(at)];
            const bool oldest = n.length >= 0.5f;
            s->path.points[s->path.count++] = {{n.x, n.y, n.z}, n.angle, oldest ? 0 : n.length, distance};
            if (oldest || distance > length + 0.1f) break;
            distance += n.length;
        }
        return s;
    }
    float moved_direction = kPi / 2;
};
// A lively course: straight, both turning directions at the original's fastest rate, quick alternation.
float turn_at(int i, float dt) {
    const float rate = i % 400 < 100 ? 0 : i % 400 < 200 ? 2.4f : i % 400 < 300 ? -2.4f : (i / 12 % 2 ? 2.4f : -2.4f);
    return rate * dt / 1000;
}
float distance_to_path(const Path& path, gfx::Vec3 p) {
    float best = 1e9f;
    for (uint32_t i = 0; i + 1 < path.count; ++i) {
        const gfx::Vec3 a = path.points[i].position, b = path.points[i + 1].position;
        const float dx = b.x - a.x, dz = b.z - a.z, l = dx * dx + dz * dz;
        const float t = l > 0 ? std::clamp(((p.x - a.x) * dx + (p.z - a.z) * dz) / l, 0.f, 1.f) : 0;
        best = std::min(best, std::hypot(p.x - a.x - dx * t, p.z - a.z - dz * t));
    }
    return best;
}
float apart(gfx::Vec3 a, gfx::Vec3 b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }
float dot(gfx::Vec3 a, gfx::Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

TEST(Body, FollowsTheRecordedPathAtEveryMoment) {
    for (const float dt : {5.f, 8.f, 16.f, 33.f}) {
        // The true path bulges out of the straight line between two nodes by spacing^2 x curvature / 8; the smooth line may too.
        const float spacing = 0.003f + 0.045f * dt / 1000, curvature = 2.4f / 0.045f + 0.14f * 200;
        const float allowed = spacing * spacing * curvature / 8 + 1e-6f;
        Walker w(2000);                                 // the ring wraps on the way
        w.target = 0.5f;
        auto before = w.state();
        BodyBuilder b;
        for (int i = 0; i < 1500; ++i) {
            w.forward(0.045f * dt / 1000, turn_at(i, dt));
            auto now = w.state();
            if (i % 7 == 0) for (const float alpha : {0.f, 0.3f, 1.f}) {
                ASSERT_TRUE(b.sections(before.get(), *now, alpha, body_shape(render::Level::High)));
                for (size_t k = 1; k < b.result().size(); ++k) ASSERT_LT(distance_to_path(now->path, b.result()[k].centre), allowed) << "dt " << dt << " step " << i << " ring " << k;
            }
            before = now;
        }
    }
}

TEST(Body, RadiusAndTailMatchTheOriginalAtItsOwnSegments) {
    Walker w; w.target = 0.2f;
    for (int i = 0; i < 1200; ++i) w.forward(0.00036f, turn_at(i, 8));
    auto s = w.state();
    for (size_t i = 40; i < 72; ++i) s->bulges[i] = 1 + 0.4f * std::sin(float(i - 40) * kPi / 31);
    BodyBuilder b;
    ASSERT_TRUE(b.sections(nullptr, *s, 1, {0.0001f, 12, 0}));
    for (uint32_t i = 0; i < s->path.count && s->path.points[i].distance < s->length; ++i) {
        const float d = s->path.points[i].distance, remaining = s->length - d;
        const int entry = int(d * 1900 + 32);
        const float bulge = entry < 127 ? s->bulges[size_t(entry)] : 1, next = entry < 127 ? s->bulges[size_t(entry) + 1] : 1;
        const float original = (remaining > 0.04f ? 0.005f : remaining * 0.125f);
        const BodySection& mine = b.result()[size_t(d / 0.0001f + 0.5f) + 1];
        EXPECT_NEAR(mine.radius, original * bulge, original * std::fabs(next - bulge) + 2e-5f) << d;
    }
    EXPECT_NEAR(b.result().back().distance, s->length, 1e-6f);
    EXPECT_NEAR(b.result().back().radius, 0, 1e-6f);
}

TEST(Body, OneStepEndsWhereTheNextBegins) {
    Walker w(2040); w.target = 0.3f;
    BodyBuilder a, b;
    auto s0 = w.state();
    w.forward(0.0003f, 0);
    auto s1 = w.state();
    for (int i = 0; i < 900; ++i) {
        const bool recoil = i % 300 > 280;
        if (recoil) w.backward(0.0003f); else w.forward(0.00036f, turn_at(i, 8));
        auto s2 = w.state(recoil ? -0.03f : 0.045f);
        if (s0->path.count > 3) {
            ASSERT_TRUE(a.sections(s0.get(), *s1, 1, body_shape(render::Level::Medium)));
            ASSERT_TRUE(b.sections(s1.get(), *s2, 0, body_shape(render::Level::Medium)));
            const size_t n = std::min(a.result().size(), b.result().size());
            ASSERT_LE(std::max(a.result().size(), b.result().size()), n + 1);
            for (size_t k = 1; k + 1 < n; ++k) ASSERT_LT(apart(a.result()[k].centre, b.result()[k].centre), 1.2e-4f) << i << " ring " << k;
        }
        s0 = s1; s1 = s2;
    }
}

TEST(Body, HeadMovesEvenlyBetweenSteps) {
    Walker w; w.target = 0.2f;
    for (int i = 0; i < 300; ++i) w.forward(0.001f, 0.01f);
    auto a = w.state();
    w.forward(0.001f, 0.01f); w.forward(0.001f, 0.01f); w.forward(0.001f, 0.01f); w.forward(0.001f, 0.01f);
    auto b = w.state();
    BodyBuilder builder;
    gfx::Vec3 last = a->head;
    float shortest = 1, longest = 0;
    for (int i = 1; i <= 10; ++i) {
        ASSERT_TRUE(builder.sections(a.get(), *b, float(i) / 10, body_shape(render::Level::High)));
        const float d = apart(last, builder.result()[1].centre);
        shortest = std::min(shortest, d); longest = std::max(longest, d);
        last = builder.result()[1].centre;
    }
    EXPECT_NEAR(shortest, 0.0004f, 4e-5f);
    EXPECT_NEAR(longest, 0.0004f, 4e-5f);
    EXPECT_LT(apart(last, b->head), 1e-6f);
}

TEST(Body, MeshIsClosedSmoothAndUntwisted) {
    Walker w; w.target = 0.4f;
    for (int i = 0; i < 1500; ++i) w.forward(0.00048f, turn_at(i, 8));
    auto s = w.state();
    for (const auto level : {render::Level::Off, render::Level::Low, render::Level::Medium, render::Level::High, render::Level::Ultra}) {
        const BodyShape shape = body_shape(level);
        BodyBuilder b;
        ASSERT_TRUE(b.sections(nullptr, *s, 1, shape));
        for (size_t k = 1; k + 1 < b.result().size(); ++k) {
            ASSERT_GT(dot(b.result()[k].side, b.result()[k + 1].side), 0.8f) << k;
            ASSERT_GT(b.result()[k].up.y, 0.5f);
            ASSERT_LE(b.result()[k + 1].distance - b.result()[k].distance, shape.spacing * 1.01f);
        }
        render::Scene::Mesh m;
        b.mesh(*s, {}, shape, m);
        const uint32_t row = uint32_t(shape.segments) + 1;
        ASSERT_EQ(m.vertices.size(), b.result().size() * row);
        for (size_t i = 0; i < m.vertices.size(); ++i) {
            ASSERT_NEAR(dot(m.vertices[i].normal, m.vertices[i].normal), 1, 1e-3f);
            ASSERT_TRUE(std::isfinite(m.vertices[i].pos.x) && std::isfinite(m.vertices[i].light));
        }
        for (size_t r = 0; r < b.result().size(); ++r) {
            const auto &first = m.vertices[r * row], &last = m.vertices[r * row + row - 1];
            ASSERT_LT(apart(first.pos, last.pos), 1e-7f);
            ASSERT_NEAR(last.v - first.v, 3, 1e-5f);   // whole repeats: the seam cannot be seen
            ASSERT_NEAR(first.u, b.result()[r].distance * 55, 1e-3f);
        }
        for (const uint32_t i : m.indices) ASSERT_LT(i, m.vertices.size());
    }
}

TEST(Body, OriginalVerticesAreAmongTheRebuiltOnes) {
    Walker w; w.target = 0.1f;
    for (int i = 0; i < 400; ++i) w.forward(0.0004f, 0);
    auto s = w.state();
    BodyBuilder b;
    const BodyShape shape = body_shape(render::Level::High);
    ASSERT_TRUE(b.sections(nullptr, *s, 1, shape));
    render::Scene::Mesh m;
    b.mesh(*s, {}, shape, m);
    // First section of the original: 12 vertices, 30 degrees apart from -75, across the heading.
    for (int k = 0; k < 12; ++k) {
        const float a = float(-75 + 30 * k) * kPi / 180;
        const gfx::Vec3 want{s->head.x + 0.005f * std::cos(a) * std::cos(s->heading + kPi / 2), s->head.y + 0.005f * std::sin(a), s->head.z + 0.005f * std::cos(a) * std::sin(s->heading + kPi / 2)};
        const auto& got = m.vertices[size_t(shape.segments + 1) + size_t(k * shape.segments / 12)];
        EXPECT_LT(apart(got.pos, want), 1e-5f) << k;
        EXPECT_NEAR(got.v, 0.25f + 0.25f * float(k), 1e-5f);
    }
}

TEST(Path, AdvanceAcrossTheWrapAndInRecoil) {
    Walker w(2046);
    for (int i = 0; i < 5; ++i) w.forward(0.001f, 0);
    auto a = w.state();
    for (int i = 0; i < 9; ++i) w.forward(0.001f, 0);
    auto b = w.state();
    EXPECT_NEAR(path_advance(*a, *b), 0.009f, 1e-6f);
    EXPECT_NEAR(path_advance(*b, *a), -0.009f, 1e-6f);
    for (int i = 0; i < 4; ++i) w.backward(0.001f);
    auto c = w.state(-0.04f);
    EXPECT_NEAR(path_advance(*b, *c), -0.004f, 1e-6f);
    EXPECT_FALSE(is_cut(*b, *c));
}

TEST(Path, CutsWhereNothingConnects) {
    Walker w;
    for (int i = 0; i < 60; ++i) w.forward(0.001f, 0);
    auto a = w.state();
    w.forward(0.0005f, 0);
    auto b = w.state();
    EXPECT_FALSE(is_cut(*a, *b));
    b->level = 2;
    EXPECT_TRUE(is_cut(*a, *b));
    auto fresh = Walker().state();                      // same level again after a lost life
    fresh->screen = Screen::Intro;
    auto dead = w.state(0.25f);
    dead->screen = Screen::Death;
    EXPECT_TRUE(is_cut(*dead, *fresh));
    auto playing = w.state();
    fresh->screen = Screen::Play;
    EXPECT_TRUE(is_cut(*playing, *fresh));
}

TEST(Hud, KeepsItsDistanceToTheCorner) {
    for (const double aspect : {16.0 / 9, 16.0 / 10, 21.0 / 9, 32.0 / 9}) {
        const double tan_x = aspect * 0.75;
        float heart[3] = {0.4887f, 0.0083f, 0.512f}, clock[3] = {0.5111f, 0.0081f, 0.512f};
        ASSERT_TRUE(place_hud(aspect, 0x4104dd, heart));
        ASSERT_TRUE(place_hud(aspect, 0x41050f, clock));
        EXPECT_NEAR(tan_x + (heart[0] - 0.5) / 0.012, 1 - 0.0113 / 0.012, 1e-4);
        EXPECT_NEAR(tan_x - (clock[0] - 0.5) / 0.012, 1 - 0.0111 / 0.012, 1e-4);
        EXPECT_FLOAT_EQ(heart[1], 0.0083f);
    }
    float at[3] = {0.4887f, 0.0083f, 0.512f};
    EXPECT_FALSE(place_hud(4.0 / 3, 0x4104dd, at));
    EXPECT_FALSE(place_hud(16.0 / 9, 0x407f22, at));    // the snake's head is not interface
    EXPECT_FLOAT_EQ(at[0], 0.4887f);
}

void add_quad(gfx::Frame& f, float x0, float x1, int32_t world = -1) {
    f.tl_draws.push_back({uint32_t(f.tl_vertices.size()), 4, 0, 0, {}, world});
    for (const auto& [x, y] : {std::pair{x0, 0.f}, {x1, 0.f}, {x1, 20.f}, {x0, 20.f}}) f.tl_vertices.push_back({x, y, 0, 1, 0, 0, 0, 0});
}
TEST(Hud, FlatPicturesGetTheirProportionsBack) {
    gfx::Frame f; f.width = 1600; f.height = 900;       // the engine stretched everything by 4/3
    add_quad(f, 0, 1600); add_quad(f, 80, 120); add_quad(f, 1500, 1540); add_quad(f, 700, 900); add_quad(f, 300, 340, 0);
    f.world_draws.resize(1);
    place_interface(f, Screen::Play);
    const auto edges = [&](size_t q) { return std::pair{f.tl_vertices[q * 4].x, f.tl_vertices[q * 4 + 1].x}; };
    EXPECT_EQ(edges(0), (std::pair{0.f, 1600.f}));
    EXPECT_FLOAT_EQ(edges(1).first, 60); EXPECT_FLOAT_EQ(edges(1).second, 90);
    EXPECT_FLOAT_EQ(edges(2).first, 1525); EXPECT_FLOAT_EQ(edges(2).second, 1555);
    EXPECT_FLOAT_EQ(edges(3).first, 725); EXPECT_FLOAT_EQ(edges(3).second, 875);
    EXPECT_EQ(edges(4), (std::pair{300.f, 340.f}));     // belongs to a world object
    gfx::Frame g; g.width = 1600; g.height = 900;
    add_quad(g, 80, 120);
    place_interface(g, Screen::GameSelect);             // a page: everything moves towards the middle together
    EXPECT_FLOAT_EQ(g.tl_vertices[0].x, 260);
    gfx::Frame h; h.width = 1280; h.height = 960;
    add_quad(h, 80, 120);
    place_interface(h, Screen::Play);
    EXPECT_FLOAT_EQ(h.tl_vertices[0].x, 80);
}

std::shared_ptr<gfx::Frame> frame_with(std::shared_ptr<const GameState> s, std::initializer_list<uint32_t> callers) {
    auto f = std::make_shared<gfx::Frame>();
    for (const uint32_t c : callers) { gfx::WorldDraw d; d.caller = c; f->world_draws.push_back(d); }
    f->cameras.resize(3);
    f->game = std::move(s);
    return f;
}
TEST(Surfaces, ItemsFollowTheSnapshotAndInterfaceIsMarked) {
    auto s = std::make_shared<GameState>();
    s->screen = Screen::Play; s->item_count = 4;
    s->items[0].kind = ItemKind::Stone; s->items[1].kind = ItemKind::Apple; s->items[2].kind = ItemKind::Life; s->items[3].kind = ItemKind::Key;
    auto f = frame_with(s, {0x407c28, 0x407c38, 0x408066, 0x408066, 0x408066, 0x4080b2, 0x4104dd, 0x41955c, 0x41995e, 0x4156d2});
    std::vector<render::SurfaceTag> t;
    tag_surfaces(*f, s.get(), t);
    using enum render::Surface;
    const render::Surface want[] = {Foliage, Ground, Stone, Food, Metal, Metal, Metal, Skin, Shadow, Glow};
    for (size_t i = 0; i < std::size(want); ++i) EXPECT_EQ(t[i].surface, want[i]) << i;
    for (size_t i = 0; i < t.size(); ++i) EXPECT_EQ(t[i].interface, i == 6 || i == 9) << i;
}

TEST(Scene, ReplacesTheBodyAndReusesItsBuffers) {
    Walker w; w.target = 0.3f;
    for (int i = 0; i < 1200; ++i) w.forward(0.0004f, turn_at(i, 8));
    auto a = frame_with(w.state(), {0x407c38, 0x41955c, 0x41974c, 0x407f22});
    w.forward(0.0004f, 0);
    auto b = frame_with(w.state(), {0x407c38, 0x41955c, 0x41974c, 0x407f22});
    Settings settings;
    settings.graphics.enhanced = true; settings.snake = SnakeStyle::Curved;
    render::Scene scene;
    build_scene(a, b, 0.25f, 0, settings, scene);
    EXPECT_EQ(scene.hidden, (std::vector<uint32_t>{1, 2}));
    ASSERT_EQ(scene.meshes.size(), 1u);
    const auto* memory = scene.meshes[0].vertices.data();
    for (int i = 1; i < 20; ++i) build_scene(a, b, float(i) / 20, i, settings, scene);
    EXPECT_EQ(scene.meshes[0].vertices.data(), memory);
    b->discontinuity = true;
    build_scene(a, b, 0.25f, 0, settings, scene);
    EXPECT_EQ(scene.previous, nullptr);
    EXPECT_EQ(scene.alpha, 1);
    settings.graphics.enhanced = false;
    build_scene(a, b, 0.25f, 0, settings, scene);
    EXPECT_TRUE(scene.meshes.empty() && scene.hidden.empty() && scene.lights.empty());
}
TEST(Scene, SkinScreenGetsOneBodyPerCamera) {
    Walker w;
    for (int i = 0; i < 200; ++i) w.forward(0.0004f, 0);
    auto f = frame_with(w.state(), {0x41955c, 0x41974c, 0x41955c, 0x41974c, 0x41955c, 0x41974c});
    for (uint32_t i = 0; i < 6; ++i) { f->world_draws[i].camera = i / 2; f->world_draws[i].state.texture = uint8_t(i / 2); }
    Settings settings; settings.graphics.enhanced = true;
    render::Scene scene;
    build_scene(nullptr, f, 1, 0, settings, scene);
    ASSERT_EQ(scene.meshes.size(), 3u);
    EXPECT_EQ(scene.hidden.size(), 6u);
    for (uint32_t i = 0; i < 3; ++i) { EXPECT_EQ(scene.meshes[i].camera, i); EXPECT_EQ(scene.meshes[i].texture, i); EXPECT_EQ(scene.meshes[i].vertices.size(), scene.meshes[0].vertices.size()); }
}
TEST(Scene, SurvivesFramesWithoutStateOrPath) {
    render::Scene scene; Settings settings; settings.graphics.enhanced = true;
    build_scene(nullptr, nullptr, 1, 0, settings, scene);
    auto f = frame_with(nullptr, {0x41955c, 0x408066});
    build_scene(nullptr, f, 1, 0, settings, scene);
    EXPECT_TRUE(scene.hidden.empty());                  // nothing to replace it with, so the original stays
    auto empty = std::make_shared<GameState>(); empty->body = true;
    build_scene(f, frame_with(empty, {0x41955c}), 0.5f, 0, settings, scene);
    EXPECT_TRUE(scene.hidden.empty());
}
} // namespace
