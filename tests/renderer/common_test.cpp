#include <gtest/gtest.h>
#include <map>
#include <set>
#include "common/dynamic_scale.h"
#include "common/loss_policy.h"
#include "common/materials.h"
#include "common/prepare.h"
#include "synthetic.h"

using namespace axy::render;
namespace {
float distance(Vec3 a, Vec3 b) { return length(a - b); }

TEST(Fit, CentresAndKeepsTheShape) {
    Rect r = fit(640, 480, 1920, 1080);
    EXPECT_EQ(r.w, 1440); EXPECT_EQ(r.h, 1080); EXPECT_EQ(r.x, 240); EXPECT_EQ(r.y, 0);
    r = fit(1706, 960, 1920, 1080);             // the guest's even width: no one pixel bars
    EXPECT_EQ(r.w, 1920); EXPECT_EQ(r.h, 1080); EXPECT_EQ(r.x, 0);
    r = fit(640, 480, 600, 900);
    EXPECT_EQ(r.w, 600); EXPECT_EQ(r.h, 450); EXPECT_EQ(r.y, 225);
}

TEST(Camera, InterpolationKeepsAnOrthonormalView) {
    const auto a = synthetic::camera({0, 0.1f, 0}, 0.2f, 0.1f), b = synthetic::camera({0.01f, 0.12f, 0.02f}, 0.9f, 1.3f);
    for (float t : {0.f, 0.25f, 0.5f, 0.75f, 1.f}) {
        const auto c = interpolate(a, b, t);
        EXPECT_NEAR(length(c.right), 1, 1e-4); EXPECT_NEAR(length(c.down), 1, 1e-4); EXPECT_NEAR(length(c.forward), 1, 1e-4);
        EXPECT_NEAR(dot(c.right, c.down), 0, 1e-4); EXPECT_NEAR(dot(c.right, c.forward), 0, 1e-4);
        EXPECT_NEAR(dot(cross(c.right, c.down), c.forward), dot(cross(a.right, a.down), a.forward), 1e-3) << "handedness";
        EXPECT_LT(distance(c.position, lerp(a.position, b.position, t)), 1e-6);
    }
    const auto start = interpolate(a, b, 0.0001f);
    EXPECT_LT(distance(start.forward, a.forward), 1e-3); EXPECT_LT(distance(start.right, a.right), 1e-3); EXPECT_LT(distance(start.down, a.down), 1e-3);
    const auto middle = interpolate(a, b, 0.5f);
    EXPECT_NEAR(std::acos(dot(middle.forward, a.forward)), std::acos(dot(middle.forward, b.forward)), 0.06);
}

TEST(Light, IsFoundFromTheVertices) {
    auto f = synthetic::scene();
    f->light = {{0, 1, 0}, 0.1f, 0.9f};         // recorded wrongly
    const FittedLight l = fit_light(*f, 0, {}, {{0, -1, 0}, 0, 0});
    EXPECT_LT(distance(l.toward_light, synthetic::kTowardLight), 1e-3);
    EXPECT_NEAR(l.strength, synthetic::kStrength, 1e-3);
    EXPECT_NEAR(l.ambient, synthetic::kAmbient, 1e-3);
}

struct Edges { int open = 0, total = 0; };
Edges edges_of(const Mesh& m) {                 // by exact position: any crack shows as an edge with one face
    std::map<std::array<float, 6>, int> count;
    const auto& t = m.topology->indices;
    for (size_t i = 0; i < t.size(); ++i) {
        Vec3 a = m.vertices[t[i]].pos, b = m.vertices[t[i / 3 * 3 + (i + 1) % 3]].pos;
        if (std::tie(b.x, b.y, b.z) < std::tie(a.x, a.y, a.z)) std::swap(a, b);
        ++count[{a.x, a.y, a.z, b.x, b.y, b.z}];
    }
    Edges e;
    for (const auto& [k, n] : count) { ++e.total; e.open += n != 2; }
    return e;
}

TEST(Subdivision, RoundsASphereWithoutCracks) {
    MeshStore store;
    const auto s = synthetic::sphere(0.01f, 6, 8);
    const Mesh* coarse = store.acquire(s.vertices, s.indices, 1, {0}, {}, true);
    const Mesh* fine = store.acquire(s.vertices, s.indices, 1, {4}, {}, true);
    ASSERT_TRUE(coarse && fine);
    EXPECT_GE(fine->topology->indices.size(), coarse->topology->indices.size() * 16);
    EXPECT_EQ(edges_of(*fine).open, 0);
    const auto worst = [](const Mesh& m) {      // how far face centres lie inside the ideal sphere
        float w = 0;
        const auto& t = m.topology->indices;
        for (size_t i = 0; i < t.size(); i += 3) w = std::max(w, 0.01f - length((m.vertices[t[i]].pos + m.vertices[t[i + 1]].pos + m.vertices[t[i + 2]].pos) * (1 / 3.f)));
        return w;
    };
    EXPECT_LT(worst(*fine), worst(*coarse) * 0.35f);
    for (const auto& v : fine->vertices) EXPECT_LT(length(v.pos), 0.0106f);
}
TEST(Subdivision, KeepsABoxABox) {
    MeshStore store;
    const auto s = synthetic::box({0.01f, 0.02f, 0.03f});
    const Mesh* fine = store.acquire(s.vertices, s.indices, 1, {4}, {}, true);
    ASSERT_TRUE(fine);
    EXPECT_EQ(edges_of(*fine).open, 0);
    for (const auto& v : fine->vertices) {
        const float d = std::max({std::fabs(v.pos.x) / 0.01f, std::fabs(v.pos.y) / 0.02f, std::fabs(v.pos.z) / 0.03f});
        EXPECT_NEAR(d, 1, 1e-4);
    }
}
TEST(Meshes, SameContentIsProcessedOnce) {
    MeshStore store;
    const auto s = synthetic::sphere(0.01f);
    const Mesh* a = store.acquire(s.vertices, s.indices, 1, {3}, {}, true);
    EXPECT_EQ(a, store.acquire(s.vertices, s.indices, 1, {3}, {}, true));
    int meshes = 0, topologies = 0;
    for (int i = 0; i < 600; ++i) store.advance([&](Mesh&) { ++meshes; }, [&](Topology&) { ++topologies; });
    EXPECT_EQ(meshes, 1); EXPECT_EQ(topologies, 1);
    EXPECT_TRUE(store.live().empty());
}

// A long body whose length changes: while it grows or shrinks, every picture can bring a longer or shorter index list.
TEST(Meshes, AChangingLongBodyDoesNotFillTheIndexBuffer) {
    constexpr uint32_t kRow = 37, kIndexBuffer = 6u << 20;
    MeshStore store;
    std::vector<axy::gfx::WorldVertex> vertices;
    std::vector<uint32_t> indices;
    size_t held = 0, most = 0;
    for (uint32_t tick = 0; tick < 600; ++tick) {
        const uint32_t rings = 900 + (tick < 300 ? tick / 2 : (600 - tick) / 2);
        vertices.assign(size_t(rings) * kRow, {});
        for (uint32_t r = 0; r < rings; ++r) for (uint32_t k = 0; k < kRow; ++k) vertices[r * kRow + k].pos = {float(r), float(k), float(tick)};
        indices.clear();
        for (uint32_t r = 0; r + 1 < rings; ++r) for (uint32_t k = 0; k + 1 < kRow; ++k) {
            const uint32_t a = r * kRow + k, b = a + kRow;
            indices.insert(indices.end(), {a, a + 1, b + 1, a, b + 1, b});
        }
        store.advance([](Mesh&) {}, [&](Topology& t) { held -= t.indices.size(); });
        Mesh* m = store.acquire(vertices, indices, 1, {}, {}, true);
        ASSERT_TRUE(m);
        if (m->topology->first_index == kNowhere) { m->topology->first_index = 0; held += m->topology->indices.size(); }
        most = std::max(most, held);
    }
    EXPECT_LT(most, kIndexBuffer / 2);          // the other half is for the rest of the scene and frames in flight
}

Scene pair(std::shared_ptr<axy::gfx::Frame> a, std::shared_ptr<axy::gfx::Frame> b, float alpha) { Scene s; s.previous = std::move(a); s.current = std::move(b); s.alpha = alpha; return s; }
const PreparedDraw* find(const Prepared& p, const Scene& s, uint32_t source) {
    for (const Item& i : p.order) if (i.type == Item::World && p.draws[i.index].identity >> 32 == source) return &p.draws[i.index];
    (void)s;
    return nullptr;
}
// Dropped meshes are used again. If each could end up with the memory of the largest one, a long game would fill the machine.
TEST(Meshes, RecyclingDoesNotMakeEveryMeshAsLargeAsTheLargest) {
    MeshStore store;
    auto field = synthetic::sphere(0.1f, 60, 80);
    auto small = synthetic::box({0.01f, 0.02f, 0.03f});
    std::set<const Mesh*> seen;                 // the store never destroys a mesh, so these stay valid
    size_t largest = 0;
    for (int picture = 0; picture < 4000; ++picture) {
        const int count = 1 + picture % 23;     // the small ones come and go, everything changes its shape
        for (int i = 0; i <= count; ++i) {
            auto& shape = i == count ? field : small;
            shape.vertices[0].pos.x = float(picture * 32 + i) * 1e-6f;
            const Mesh* m = store.acquire(shape.vertices, shape.indices, i == count ? 1 : 2, {0}, {}, true);
            ASSERT_TRUE(m);
            seen.insert(m);
            largest = std::max(largest, m->vertices.size());
        }
        store.advance([](Mesh&) {}, [](Topology&) {});
    }
    size_t held = 0;
    for (const Mesh* m : seen) held += m->vertices.capacity();
    EXPECT_GT(seen.size(), 100u);
    EXPECT_LT(held, 30 * largest) << seen.size() << " meshes";
}
TEST(Prepare, GlidesBetweenStepsAndJumpsOverLongDistances) {
    Preparer p;
    Scene s = pair(synthetic::scene(0.020f), synthetic::scene(0.024f), 0.25f);
    EXPECT_NEAR(find(p.prepare(s, {}), s, 0x300)->now.origin.x, 0.021f, 1e-6);
    s = pair(synthetic::scene(0.020f), synthetic::scene(0.080f), 0.25f); // further than teleport_distance
    EXPECT_NEAR(find(p.prepare(s, {}), s, 0x300)->now.origin.x, 0.080f, 1e-6);
    s.teleport_distance = 0.1f;
    EXPECT_NEAR(find(p.prepare(s, {}), s, 0x300)->now.origin.x, 0.035f, 1e-6);
    auto cut = synthetic::scene(0.024f);
    cut->discontinuity = true;
    s = pair(synthetic::scene(0.020f), cut, 0.25f);
    EXPECT_NEAR(find(p.prepare(s, {}), s, 0x300)->now.origin.x, 0.024f, 1e-6);
}
TEST(Prepare, FollowsAnObjectWhoseNumberChanged) {
    const auto frame = [](std::vector<float> xs) {
        synthetic::Builder b;
        b.add(synthetic::plane(0.1f, 0, 0.8f), {}, 1, synthetic::state(0xff, 8));
        for (uint32_t i = 0; i < xs.size(); ++i) b.add(synthetic::sphere(0.01f), {xs[i], 0.01f, 0}, 7, synthetic::state(0xff), {1, 1, 1}, i);
        return b.done();
    };
    Preparer p;
    const Prepared& r = p.prepare(pair(frame({-0.05f, 0.00f, 0.05f}), frame({0.002f, 0.052f}), 0.5f), {}); // the first one was eaten
    ASSERT_EQ(r.draws.size(), 3u);
    EXPECT_NEAR(r.draws[1].now.origin.x, 0.001f, 1e-6);
    EXPECT_NEAR(r.draws[2].now.origin.x, 0.051f, 1e-6);
}
TEST(Prepare, ParallelCamerasShareTheSceneAndOthersAreInterface) {
    synthetic::Builder b;
    b.add(synthetic::plane(0.1f, 0, 0.8f), {}, 1, synthetic::state(0xff, 8));
    auto f = b.done();
    auto moved = f->cameras[0];
    moved.position = moved.position + Vec3{0.02f, 0, 0};
    f->cameras.push_back(moved);
    f->cameras.push_back(synthetic::camera({0.5f, 0, 0.5f}, 0));
    b.add(synthetic::sphere(0.01f), {0, 0.01f, 0}, 2, synthetic::state(0xff)).camera = 1;
    b.add(synthetic::sphere(0.001f), {0.5f, 0, 0.51f}, 3, synthetic::state(0xff)).camera = 2;
    Preparer p;
    Scene s = pair(nullptr, f, 1);
    PrepareOptions o;
    o.enhanced = true;
    const Prepared& r = p.prepare(s, o);
    ASSERT_EQ(r.draws.size(), 3u);
    EXPECT_FALSE(r.draws[1].interface); EXPECT_EQ(r.draws[1].camera, 0u); EXPECT_NEAR(r.draws[1].now.origin.x, -0.02f, 1e-6);
    EXPECT_TRUE(r.draws[2].interface); EXPECT_EQ(r.draws[2].camera, 2u);
}
TEST(Classify, FindsGroundAndDrawnShadows) {
    std::vector<SurfaceTag> tags;
    classify(*synthetic::scene(), tags);
    ASSERT_EQ(tags.size(), 5u);
    EXPECT_EQ(tags[0].surface, Surface::Ground);
    EXPECT_EQ(tags[1].surface, Surface::Shadow);
    EXPECT_EQ(tags[2].surface, Surface::Generic);
    EXPECT_EQ(tags[4].surface, Surface::Glow);
}

TEST(LossPolicy, ForgetsOldLosses) {
    LossPolicy p;
    EXPECT_EQ(p.lost(10), AfterLoss::Restart);
    EXPECT_EQ(p.lost(10 + LossPolicy::kForget + 1), AfterLoss::Restart);
    EXPECT_EQ(p.lost(10 + LossPolicy::kForget + 20), AfterLoss::RestartClassic);
    EXPECT_TRUE(p.classic_only());
    EXPECT_EQ(p.lost(1e6), AfterLoss::GiveUp);  // even Classic fails: never again
}
// A GPU whose time follows the number of pixels.
struct Load { float full_ms; DynamicScale scale{}; float at = 1; int changes = 0;
    void run(int pictures, float target, float lowest) { for (int i = 0; i < pictures; ++i) { const float next = scale.update(full_ms * at * at, target, lowest); changes += next != at; at = next; } } };
TEST(DynamicScale, FindsASizeAndStaysThere) {
    Load l{20};
    l.run(2000, 10, 0.5f);
    EXPECT_LT(l.full_ms * l.at * l.at, 10);     // fits
    EXPECT_GT(l.full_ms * l.at * l.at, 5);      // and is not smaller than it has to be
    const int changes = l.changes;
    l.run(5000, 10, 0.5f);
    EXPECT_EQ(l.changes, changes);              // no swinging between two sizes
    l.full_ms = 6;                              // the scene got simpler
    l.run(179, 10, 0.5f);
    EXPECT_EQ(l.changes, changes);              // not at once
    l.run(2000, 10, 0.5f);
    EXPECT_FLOAT_EQ(l.at, 1);
}
TEST(DynamicScale, KeepsItsLimitAndIgnoresSpikes) {
    Load l{200};
    l.run(3000, 10, 0.65f);
    EXPECT_NEAR(l.at, 0.7f, 1e-4f);             // the smallest step that is not below the limit
    DynamicScale s;
    for (int i = 0; i < 1000; ++i) EXPECT_EQ(s.update(i % 50 ? 5.f : 60.f, 10, 0.5f), 1) << i;
}
TEST(Materials, PolishTurnsAnyFloorIntoAMirrorOrMakesItMatt) {
    for (const Surface s : {Surface::Ground, Surface::Block, Surface::Frame}) {
        EXPECT_TRUE(mirrors(polished(kMaterials[size_t(s)], 1))) << int(s);
        EXPECT_FALSE(mirrors(polished(kMaterials[size_t(s)], -1))) << int(s);
    }
}
} // namespace
