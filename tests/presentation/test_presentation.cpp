#include <gtest/gtest.h>
#include <map>
#include <set>
#include "gfx/reference.h"
#include "presentation/backdrop.h"
#include "presentation/ball_mesh.h"
#include "presentation/effects.h"
#include "presentation/field_mesh.h"
#include "presentation/counters.h"
#include "presentation/hud.h"
#include "presentation/motion.h"
#include "presentation/scene.h"
#include "presentation/surfaces.h"
#include "synthetic.h"

using namespace synthetic;
using render::Level;
using render::Surface;
namespace {
constexpr double kAspects[] = {4.0 / 3, 16.0 / 10, 16.0 / 9, 21.0 / 9, 32.0 / 9};

Settings enhanced() {
    Settings s;
    s.graphics.enhanced = true;
    s.trail = s.capture = Level::High;
    return s;
}
std::vector<gfx::WorldVertex> vertices_of(const render::Scene& s, Surface surface) {
    std::vector<gfx::WorldVertex> all;
    for (const auto& m : s.meshes) if (m.surface == surface) all.insert(all.end(), m.vertices.begin(), m.vertices.end());
    return all;
}
struct Bounds { float left = 1e9f, right = -1e9f, top = 1e9f, bottom = -1e9f; float width() const { return right - left; } float height() const { return bottom - top; } };
Bounds bounds(const gfx::Frame& f, size_t draw) {
    Bounds b;
    const auto& d = f.tl_draws[draw];
    for (uint32_t i = 0; i < d.vertex_count; ++i) {
        const auto& v = f.tl_vertices[d.first_vertex + i];
        b = {std::min(b.left, v.x), std::max(b.right, v.x), std::min(b.top, v.y), std::max(b.bottom, v.y)};
    }
    return b;
}
} // namespace

// ---------------------------------------------------------------------------------------------- tags

TEST(Surfaces, KnowsWhatEachPartOfTheGameDraws) {
    FrameBuilder b;
    const std::pair<DrawSite, Surface> kExpected[] = {
        {DrawSite::Border, Surface::Block}, {DrawSite::FilledTops, Surface::Block}, {DrawSite::RisingTops, Surface::Block}, {DrawSite::LeftWalls, Surface::Block}, {DrawSite::Floor, Surface::Ground},
        {DrawSite::LeftWallShadows, Surface::Shadow}, {DrawSite::NearWallShadows, Surface::Shadow}, {DrawSite::ObjectShadow, Surface::Shadow}, {DrawSite::BallShadow, Surface::Shadow},
        {DrawSite::Background, Surface::Backdrop}, {DrawSite::NamePlate, Surface::Frame}, {DrawSite::Ball, Surface::Ball}, {DrawSite::Mine, Surface::Mine}, {DrawSite::DeviceBody, Surface::Vehicle},
        {DrawSite::Bonus, Surface::Bonus}, {DrawSite::ChaserBody, Surface::Vehicle}, {DrawSite::Glint, Surface::Glow}, {DrawSite::ShockWave, Surface::Glow}, {DrawSite::Unknown, Surface::Generic},
    };
    for (const auto& [site, surface] : kExpected) b.ball(site, {});
    std::vector<render::SurfaceTag> tags;
    tag_surfaces(*b.frame, nullptr, tags);
    ASSERT_EQ(tags.size(), std::size(kExpected));
    for (size_t i = 0; i < tags.size(); ++i) {
        EXPECT_EQ(tags[i].surface, kExpected[i].second) << i;
        EXPECT_FALSE(tags[i].interface) << i;
    }
}
TEST(Surfaces, SignsAndMenusBelongToTheInterface) {
    FrameBuilder b;
    for (const DrawSite site : {DrawSite::Sign, DrawSite::GameMenuButton, DrawSite::LevelTitle, DrawSite::LevelNumber, DrawSite::MenuTitle, DrawSite::MenuButton, DrawSite::MenuBall, DrawSite::MenuDevice}) b.ball(site, {});
    b.ball(DrawSite::MenuGround, {});
    std::vector<render::SurfaceTag> tags;
    tag_surfaces(*b.frame, nullptr, tags);
    for (size_t i = 0; i + 1 < tags.size(); ++i) EXPECT_TRUE(tags[i].interface) << i;
    EXPECT_FALSE(tags.back().interface);
    EXPECT_EQ(tags.back().surface, Surface::Backdrop);
}

// ---------------------------------------------------------------------------------------------- lights

TEST(Lights, StayWithinTheLimitAndNameTheDangerFirst) {
    auto s = playing_state();
    s->chaser = {true, {0.5f, 0.03f, 0.5f}, 0, 0};
    s->trail_count = 60;
    for (uint32_t i = 0; i < 60; ++i) s->trail[i] = {10, 100, uint8_t(i + 1), uint8_t(i < 5)};
    for (auto& b : s->bonuses) b = {true, 0, {20, 20}, cell_centre(20, 20)};
    const auto f = play_frame(s, 1);
    std::vector<render::PointLight> lights;
    for (const size_t limit : {1u, 4u, 16u}) {
        lights.clear();
        collect_lights(*f, nullptr, s.get(), 1, 0, true, limit, lights);
        EXPECT_EQ(lights.size(), limit);
        EXPECT_GT(lights[0].color.x, lights[0].color.z * 5);   // the chaser's red
    }
}
TEST(Lights, SteadyLightsDoNotChangeWithTime) {
    auto s = playing_state();
    s->chaser = {true, {0.5f, 0.03f, 0.5f}, 0, 0};
    s->trail_count = 30;
    for (uint32_t i = 0; i < 30; ++i) s->trail[i] = {10, 100, uint8_t(i + 1), uint8_t(i > 20)};
    s->bonuses[0] = {true, 0, {20, 20}, cell_centre(20, 20)};
    const auto f = play_frame(s, 1);
    std::vector<render::PointLight> first, second, moving;
    collect_lights(*f, nullptr, s.get(), 1, 0.0, true, 32, first);
    collect_lights(*f, nullptr, s.get(), 1, 0.37, true, 32, second);
    collect_lights(*f, nullptr, s.get(), 1, 0.37, false, 32, moving);
    ASSERT_EQ(first.size(), second.size());
    bool flickers = false;
    for (size_t i = 0; i < first.size(); ++i) { EXPECT_EQ(first[i].color, second[i].color); flickers |= !(moving[i].color == first[i].color); }
    EXPECT_TRUE(flickers);
}
TEST(Lights, FollowABonusSmoothlyButNotToItsNextPlace) {
    auto a = playing_state(), b = playing_state();
    a->bonuses[1] = {true, 0, {10, 10}, {0.45f, 0.02f, 0.45f}};
    b->bonuses[1] = {true, 0, {10, 10}, {0.45f, 0.01f, 0.45f}};
    const auto f = play_frame(b, 2);
    std::vector<render::PointLight> lights;
    const auto bonus_height = [&] { for (const auto& l : lights) if (std::fabs(l.position.z - b->bonuses[1].position.z) < 1e-6f) return l.position.y; return -1.f; };
    collect_lights(*f, a.get(), b.get(), 0.5f, 0, true, 32, lights);
    EXPECT_NEAR(bonus_height(), 0.021f, 1e-5f);
    b->bonuses[1].position = {0.55f, 0.01f, 0.55f};
    lights.clear();
    collect_lights(*f, a.get(), b.get(), 0.5f, 0, true, 32, lights);
    EXPECT_NEAR(bonus_height(), 0.016f, 1e-5f);
}

// ---------------------------------------------------------------------------------------------- wide pictures

TEST(WidePicture, DigitsKeepTheirShapeAndTheirCorner) {
    for (const double aspect : kAspects) {
        FrameBuilder b(aspect);
        const float w = float(b.frame->width), column = w / 40;
        b.picture(column * 2, 8, column * 3, 48, 0.5f, 0, 0.5625f, 0.078f);          // upper left
        b.picture(w - column * 2, 920, w, 960, 0.5f, 0, 0.5625f, 0.078f);            // lower right
        b.picture(0, 0, w / 20, w / 20, 0.25f, 0.127f, 0.372f, 0.249f);              // the engine keeps this one square
        place_interface(*b.frame, Screen::Play);
        const Bounds left = bounds(*b.frame, 0), right = bounds(*b.frame, 1), heart = bounds(*b.frame, 2);
        EXPECT_NEAR(left.width(), 32, 0.1f) << aspect; EXPECT_NEAR(left.left, 64, 0.1f) << aspect; EXPECT_NEAR(left.height(), 40, 0.1f);
        EXPECT_NEAR(right.width(), 64, 0.2f) << aspect; EXPECT_NEAR(right.right, w, 0.1f) << aspect;
        EXPECT_NEAR(heart.width(), 64, 0.2f) << aspect; EXPECT_NEAR(heart.height(), 64, 0.2f) << aspect; EXPECT_NEAR(heart.top, 0, 0.01f);
    }
}
TEST(WidePicture, MenusStayOneCentredPageOnAFullBackground) {
    for (const double aspect : kAspects) {
        FrameBuilder b(aspect);
        const float w = float(b.frame->width);
        b.picture(0, 0, w, 960, 0, 0.3f, 4, 4.3f);
        b.picture(w * 0.1f, 300, w * 0.2f, 340);
        place_interface(*b.frame, Screen::GameSelect);
        const Bounds page = bounds(*b.frame, 0), text = bounds(*b.frame, 1);
        EXPECT_FLOAT_EQ(page.left, 0); EXPECT_FLOAT_EQ(page.right, w);
        const auto& v = b.frame->tl_vertices;
        EXPECT_NEAR((v[2].u - v[0].u) / w, 4.f / 1280, 1e-5f) << aspect;            // as many pixels per repetition as at 4:3
        EXPECT_NEAR(w / 2 - text.left, 0.4f * 1280, 0.5f) << aspect;
        EXPECT_NEAR(text.width(), 128, 0.2f) << aspect;
    }
}
TEST(WidePicture, TheOriginalShapeIsLeftAlone) {
    FrameBuilder b;
    b.flat_square(DrawSite::Background, 0, 1, -0.04f, 2);
    b.picture(0, 0, 1280, 960, 0, 0, 4, 4);
    b.picture(100, 20, 140, 60);
    const auto vertices = b.frame->tl_vertices;
    const size_t world = b.frame->world_vertices.size();
    place_interface(*b.frame, Screen::Play);
    ASSERT_EQ(vertices.size(), b.frame->tl_vertices.size());
    for (size_t i = 0; i < vertices.size(); ++i) { EXPECT_EQ(vertices[i].x, b.frame->tl_vertices[i].x); EXPECT_EQ(vertices[i].u, b.frame->tl_vertices[i].u); }
    EXPECT_EQ(world, b.frame->world_vertices.size());
    EXPECT_FALSE(hud_placer(4.0 / 3));
}
TEST(WidePicture, TheAdvertisementKeepsItsDistanceToTheEdge) {
    const auto distance = [](double aspect, float x, float z) { return aspect / (4.0 / 3) - double(x) / (double(z) + 0.3); }; // at distance 1
    gfx::Vec3 original{0.0079f, -0.1365f, -0.29f};
    EXPECT_FALSE(place_hud(4.0 / 3, DrawSite::BrandPicture, original));
    for (const double aspect : {16.0 / 9, 21.0 / 9, 32.0 / 9}) {
        gfx::Vec3 moved{0.0079f, -0.1365f, -0.29f}, other{0.0079f, -0.1365f, -0.29f};
        EXPECT_TRUE(place_hud(aspect, DrawSite::BrandPicture, moved));
        EXPECT_NEAR(distance(aspect, moved.x, moved.z), distance(4.0 / 3, original.x, original.z), 1e-4);
        EXPECT_FALSE(place_hud(aspect, DrawSite::MenuButton, other));     // buttons stay in the middle
    }
}
TEST(WidePicture, TheSurroundingsReachBothEdges) {
    for (const double aspect : {16.0 / 9, 21.0 / 9, 32.0 / 9}) {
        FrameBuilder b(aspect, 240);
        gfx::Frame& f = *b.frame;
        f.textures[2] = plain_texture(3, 0xffffffffu);
        std::vector<gfx::WorldVertex> v;
        for (const auto& [x, z] : {std::pair{0.f, 0.f}, {0.f, 1.2f}, {1.f, 1.2f}, {1.f, 0.f}}) v.push_back({{x, kBackdropHeight, z}, 1, {0, 1, 0}, x * 8, z * 8 + 0.25f});
        const uint32_t draw = b.object(DrawSite::Background, {}, v, {0, 1, 2, 0, 2, 3}, 2);
        f.world_draws[draw].state.z_func = 8;
        f.tl_draws.push_back({0, 0, 0, 0, f.world_draws[draw].state, int32_t(draw)});
        f.order = {{gfx::OrderItem::Clear, 0}, {gfx::OrderItem::Tl, 0}};
        f.clears.push_back({});
        place_interface(f, Screen::Play);
        const auto image = gfx::rasterize(f, f.width, f.height);
        for (const int y : {2, 120, 237}) for (const int x : {2, f.width / 2, f.width - 3}) EXPECT_NE(image.rgba[size_t(y * f.width + x)] & 0xffffff, 0u) << aspect << ' ' << x << ' ' << y;
        for (uint32_t i = 0; i < f.world_draws[draw].vertex_count; ++i) { // the pattern goes on in the same density
            const auto& w = f.world_vertices[f.world_draws[draw].first_vertex + i];
            EXPECT_NEAR(w.u, w.pos.x * 8, 1e-3f); EXPECT_NEAR(w.v, w.pos.z * 8 + 0.25f, 1e-3f);
        }
    }
}
TEST(WidePicture, TheSurroundingsDriftWithoutAJumpWhenTheyStartAgain) {
    const auto with_drift = [](float drift) {
        FrameBuilder b;
        b.object(DrawSite::Background, {}, {{{0, kBackdropHeight, 0}, 1, {0, 1, 0}, 0, drift}, {{1, kBackdropHeight, 0}, 1, {0, 1, 0}, 8, drift}, {{0, kBackdropHeight, 1}, 1, {0, 1, 0}, 0, drift + 8}}, {0, 1, 2}, 2);
        return b.frame;
    };
    const auto a = with_drift(0.999f), b = with_drift(0.001f);
    EXPECT_NEAR(*backdrop_drift(a.get(), *b, 0.5f), 0.0f, 1e-4f);
    EXPECT_NEAR(*backdrop_drift(nullptr, *b, 0.5f), 0.001f, 1e-4f);
    EXPECT_FALSE(backdrop_drift(nullptr, *FrameBuilder().frame, 1));
}

// ---------------------------------------------------------------------------------------------- counters

namespace {
// A page with one bright bar on black in each 16 x 20 cell, drawn as the engine draws its digits.
FrameBuilder with_counters(double aspect) {
    FrameBuilder b(aspect);
    auto pixels = std::make_shared<std::vector<uint32_t>>(256 * 256, 0xff000000u);
    for (int y = 4; y < 16; ++y) for (int x = 0; x < 256; ++x) if (x % 16 >= 6 && x % 16 < 10) (*pixels)[size_t(y * 256 + x)] = 0xff20c0ffu;
    b.frame->textures[3] = {77, 1, 256, 256, pixels};
    const float w = float(b.frame->width), column = w / 40;
    b.picture(column * 2, 8, column * 3, 48, 0.0625f, 0, 0.125f, 0.078125f);
    b.picture(w - column, 920, w, 960, 0.125f, 0, 0.1875f, 0.078125f);
    return b;
}
struct StyleGuard { ~StyleGuard() { set_counter_style({}); } };
} // namespace

TEST(Counters, GrowTowardsTheirOwnCorner) {
    StyleGuard guard;
    for (const double aspect : kAspects) for (const float scale : {0.75f, 1.f, 1.5f, 2.f}) {
        FrameBuilder b = with_counters(aspect);
        set_counter_style({scale, false});
        place_interface(*b.frame, Screen::Play);
        const Bounds left = bounds(*b.frame, 0), right = bounds(*b.frame, 1);
        EXPECT_NEAR(left.left, 64 * scale, 0.2f); EXPECT_NEAR(left.top, 8 * scale, 0.2f); EXPECT_NEAR(left.width(), 32 * scale, 0.2f);
        EXPECT_NEAR(right.right, b.frame->width, 0.2f); EXPECT_NEAR(right.bottom, 960, 0.2f); EXPECT_NEAR(right.height(), 40 * scale, 0.2f);
        EXPECT_EQ(b.frame->textures.size(), 4u);               // still the game's own picture
    }
}
TEST(Counters, NeverMeetInTheMiddle) {
    StyleGuard guard;
    FrameBuilder b;
    b.picture(0, 920, 520, 960);                               // a long word, as in a translation
    b.picture(980, 920, 1280, 960);
    set_counter_style({2, false});
    place_interface(*b.frame, Screen::Play);
    EXPECT_LT(bounds(*b.frame, 0).right, bounds(*b.frame, 1).left);
    EXPECT_GT(bounds(*b.frame, 0).width(), 520);
}
TEST(Counters, LoseTheirPlateButNotTheirPlace) {
    StyleGuard guard;
    FrameBuilder plain = with_counters(16.0 / 9), clean = with_counters(16.0 / 9);
    place_interface(*plain.frame, Screen::Play);
    set_counter_style({1, true});
    place_interface(*clean.frame, Screen::Play);
    const auto& d = clean.frame->tl_draws[0];
    ASSERT_NE(d.state.texture, 3);
    EXPECT_TRUE(d.state.blend); EXPECT_EQ(d.state.src_blend, 5); EXPECT_EQ(d.state.dst_blend, 6);
    EXPECT_TRUE(clean.frame->textures[d.state.texture].fine) << "it changes with every new digit and must not go through the texture cache";
    // Both drawn over a bright ground: the bar has the same colour at the same place, the ground shows beside it.
    const auto draw = [](FrameBuilder& b) {
        b.frame->order.insert(b.frame->order.begin(), {gfx::OrderItem::Clear, 0});
        b.frame->clears.push_back({0xffffffffu});
        return gfx::rasterize(*b.frame, b.frame->width, b.frame->height);
    };
    const auto before = draw(plain), after = draw(clean);
    const Bounds box = bounds(*plain.frame, 0);
    const auto pixel = [&](const gfx::Image& i, float x, float y) { return i.rgba[size_t(int(box.top + y) * i.width + int(box.left + x))]; };
    const uint32_t was = pixel(before, 16, 20), is = pixel(after, 16, 20);
    for (const int shift : {0, 8, 16}) EXPECT_NEAR(int(was >> shift & 255), int(is >> shift & 255), 12);
    EXPECT_LT(pixel(before, 2, 20) & 255, 10u);                // the plate
    EXPECT_GT(pixel(after, 2, 20) & 255, 240u);                // the ground
    EXPECT_LT(pixel(after, 10, 20) & 255, 170u);               // the outline beside the bar
}
TEST(Counters, ClassicAtItsOwnSizeIsUntouched) {
    Settings s;
    EXPECT_EQ(counter_style(s), CounterStyle{});               // clean_counters is on, but Classic is not Enhanced
    s.graphics.enhanced = true;
    EXPECT_TRUE(counter_style(s).clean);
    s.counter_scale = 9;
    EXPECT_FLOAT_EQ(counter_style(s).scale, 2);
}

// ---------------------------------------------------------------------------------------------- field

namespace {
// Every kind of corner: blocks, a line, cells that touch at a corner, holes and rising cells.
std::shared_ptr<GameState> broken_field() {
    auto s = playing_state();
    fill(*s, 5, 5, 12, 12); fill(*s, 8, 8, 9, 9, uint8_t(FieldCell::Open));
    fill(*s, 20, 1, 20, 30);
    fill(*s, 30, 30, 30, 30); fill(*s, 31, 31, 31, 31); fill(*s, 32, 30, 32, 30);
    VisualRandom random(5);
    for (int z = 40; z < 60; ++z) for (int x = 3; x < 60; ++x) if (random() < 0.5f) fill(*s, x, z, x, z);
    return s;
}
using Key = std::tuple<int, int, int>;
Key key_of(Vec3 p) { return {int(std::lround(p.x * 2e6f)), int(std::lround(p.y * 2e6f)), int(std::lround(p.z * 2e6f))}; }
bool filled_near(const GameState& s, float cell_x, float cell_z, float reach) { // within the frame or a filled cell, or at most `reach` cells away
    for (int dz = -1; dz <= 1; ++dz) for (int dx = -1; dx <= 1; ++dx) {
        const int x = int(std::floor(cell_x)) + dx, z = int(std::floor(cell_z)) + dz;
        const float away_x = std::max({float(x) - cell_x, cell_x - float(x + 1), 0.f}), away_z = std::max({float(z) - cell_z, cell_z - float(z + 1), 0.f});
        if (std::hypot(away_x, away_z) <= reach && s.is_filled(x, z)) return true;
    }
    return false;
}
} // namespace

TEST(FieldMesh, TheShownBorderStaysWithinATenthOfACell) {
    const auto s = broken_field();
    for (const Level level : {Level::Off, Level::Low, Level::Medium, Level::High, Level::Ultra}) {
        FieldMesh mesh;
        mesh.update(nullptr, *s, 1, field_shape(level), {});
        ASSERT_FALSE(mesh.indices().empty());
        for (const auto& v : mesh.vertices()) {
            const float x = (v.pos.x - kFieldMinimum) / kCellSize, z = (v.pos.z - kFieldMinimum) / kCellSize;
            ASSERT_TRUE(filled_near(*s, x, z, 0.001f)) << x << ' ' << z;                // never over open floor
            ASSERT_LE(v.pos.y, kFilledHeight + 1e-6f);
            if (v.normal.y > 0.5f || x < 0 || z < 0 || x > kFieldCells || z > kFieldCells) continue;
            bool near_border = false;                                                  // a wall: the real border is close by
            for (int i = 0; i < 16 && !near_border; ++i) near_border = !filled_near(*s, x + 0.101f * std::cos(float(i) * kPi / 8), z + 0.101f * std::sin(float(i) * kPi / 8), 0);
            ASSERT_TRUE(near_border) << x << ' ' << z;
        }
    }
}
TEST(FieldMesh, HasNoCracksAndNoWrongSides) {
    const auto s = broken_field();
    for (const Level level : {Level::Off, Level::Low, Level::Medium, Level::High, Level::Ultra}) {
        FieldMesh mesh;
        mesh.update(nullptr, *s, 1, field_shape(level), {});
        std::map<std::pair<Key, Key>, int> edges;
        const auto &v = mesh.vertices(); const auto& index = mesh.indices();
        for (size_t t = 0; t < index.size(); t += 3) {
            const Vec3 a = v[index[t]].pos, b = v[index[t + 1]].pos, c = v[index[t + 2]].pos;
            if (key_of(a) == key_of(b) || key_of(b) == key_of(c) || key_of(c) == key_of(a)) continue;
            const Vec3 n = cross(b - a, c - a);
            ASSERT_GT(dot(n, v[index[t]].normal + v[index[t + 1]].normal + v[index[t + 2]].normal), 0);
            for (const auto& [p, q] : {std::pair{a, b}, std::pair{b, c}, std::pair{c, a}}) { ++edges[{key_of(p), key_of(q)}]; --edges[{key_of(q), key_of(p)}]; }
        }
        const int floor = 0, bottom = int(std::lround(kBorderBottom * 2e6f));
        for (const auto& [e, open] : edges) {
            if (open <= 0) continue;                        // each open edge is there once from each side
            const int y0 = std::get<1>(e.first), y1 = std::get<1>(e.second);
            ASSERT_TRUE((y0 == floor && y1 == floor) || (y0 == bottom && y1 == bottom)) << y0 << ' ' << y1 << " at level " << int(level); // only where the walls stand
        }
    }
}
TEST(FieldMesh, CoversEveryFilledCellAndNoOther) {
    const auto s = broken_field();
    FieldMesh mesh;
    mesh.update(nullptr, *s, 1, field_shape(Level::High), {});
    std::set<std::pair<int, int>> covered;
    for (size_t t = 0; t < mesh.indices().size(); t += 3) {
        const auto& v = mesh.vertices();
        const Vec3 a = v[mesh.indices()[t]].pos, b = v[mesh.indices()[t + 1]].pos, c = v[mesh.indices()[t + 2]].pos;
        if (std::min({a.y, b.y, c.y}) < kFilledHeight - 1e-6f) continue;
        for (int z = int((std::min({a.z, b.z, c.z}) - kFieldMinimum) / kCellSize) - 1; z <= int((std::max({a.z, b.z, c.z}) - kFieldMinimum) / kCellSize) + 1; ++z)
            for (int x = int((std::min({a.x, b.x, c.x}) - kFieldMinimum) / kCellSize) - 1; x <= int((std::max({a.x, b.x, c.x}) - kFieldMinimum) / kCellSize) + 1; ++x) {
                const Vec3 p = cell_centre(float(x), float(z)) + Vec3{1e-5f, 0, 2e-5f};
                const auto side = [&](Vec3 from, Vec3 to) { return (to.x - from.x) * (p.z - from.z) - (to.z - from.z) * (p.x - from.x); };
                if (side(a, b) <= 0 && side(b, c) <= 0 && side(c, a) <= 0) covered.insert({x, z});
            }
    }
    for (int z = 0; z < kFieldCells; ++z) for (int x = 0; x < kFieldCells; ++x) ASSERT_EQ(covered.contains({x, z}), s->is_filled(x, z)) << x << ' ' << z;
}
TEST(FieldMesh, RisesSmoothlyAndIsOnlyRebuiltWhenItChanges) {
    auto a = playing_state(), b = playing_state();
    fill(*b, 10, 10, 20, 20, 3);
    b->rising_heights[3] = 0.004f;
    FieldMesh mesh;
    const FieldShape shape = field_shape(Level::High);
    mesh.update(a.get(), *b, 0.5f, shape, {});
    EXPECT_NEAR(mesh.height(15, 15), 0.002f, 1e-6f);
    mesh.update(a.get(), *b, 1, shape, {});
    EXPECT_NEAR(mesh.height(15, 15), 0.004f, 1e-6f);
    const uint64_t version = mesh.version();
    mesh.update(b.get(), *b, 0.3f, shape, {});
    EXPECT_EQ(mesh.version(), version);
    mesh.update(b.get(), *b, 0.3f, field_shape(Level::Low), {});
    EXPECT_NE(mesh.version(), version);
}

// ---------------------------------------------------------------------------------------------- balls

TEST(Balls, TouchTheWallAtABounce) {
    // 5 units in 8 ms at 1 per ms: 2 towards the wall at 12, 3 ... the turn lies after 5 ms.
    const BallState a{BallKind::SoftFirst, {0.500f, 0.005f, 0.500f}, 0.001f, 0.0005f}, b{BallKind::SoftFirst, {0.502f, 0.005f, 0.504f}, -0.001f, 0.0005f};
    EXPECT_NEAR(ball_position(a, b, 8, 5.f / 8).x, 0.505f, 1e-6f);
    EXPECT_NEAR(ball_position(a, b, 8, 2.f / 8).x, 0.502f, 1e-6f);
    EXPECT_NEAR(ball_position(a, b, 8, 5.f / 8).z, 0.5025f, 1e-6f);      // the other axis goes straight on
    EXPECT_NEAR(ball_position(a, b, 8, 1).x, 0.502f, 1e-6f);
    EXPECT_NEAR(ball_position(a, b, 8, 0).x, 0.500f, 1e-6f);
}
TEST(Balls, JumpWhenTheyCannotHaveComeThere) {
    const BallState a{BallKind::SoftFirst, {0.45f, 0.005f, 0.45f}, 0.0001f, 0.0001f}, b{BallKind::SoftFirst, {0.55f, 0.005f, 0.45f}, 0.0001f, 0.0001f};
    EXPECT_EQ(ball_position(a, b, 8, 0.5f), b.position);
    BallState other = a;
    other.kind = BallKind::HardFirst;
    EXPECT_EQ(ball_position(a, other, 8, 0), other.position);
}
TEST(Mines, TouchTheTurningPointAndFallStraight) {
    const MineState a{{0.500f, 0, 0.603f}, 0.0002f, 0.0003f}, b{{0.5016f, 0, 0.6026f}, 0.0002f, -0.0003f};
    EXPECT_NEAR(mine_position(a, b, 8, 0.5f).x, 0.5008f, 1e-6f);
    const float turn = (0.6026f + 0.0003f * 8 - 0.603f) / 0.0006f;     // ms
    EXPECT_NEAR(mine_position(a, b, 8, turn / 8).z, 0.603f + 0.0003f * turn, 1e-6f);
    const MineState landed{{0.5f, 0, 0.6f}, 0, 0}, next{{0.5f, 0.4f, 0.6f}, 0, 0};
    EXPECT_EQ(mine_position(landed, next, 8, 0.3f), next.position);
}
TEST(Player, TurnsInTheMiddleOfACell) {
    auto a = playing_state(), b = playing_state();
    a->player.from = {10, 10}; a->player.to = {11, 10}; a->player.position = cell_centre(10.9f, 10, kFilledHeight);
    b->player.from = {11, 10}; b->player.to = {11, 11}; b->player.position = cell_centre(11, 10.1f, kFilledHeight);
    EXPECT_NEAR(length(player_position(a.get(), *b, 0.5f) - cell_centre(11, 10, kFilledHeight)), 0, 1e-6f);
    EXPECT_NEAR(player_position(a.get(), *b, 0.25f).z, cell_centre(0, 10).z, 1e-6f);
    EXPECT_EQ(player_position(a.get(), *b, 1), b->player.position);
    EXPECT_EQ(player_position(nullptr, *b, 0.5f), b->player.position);
    b->player.position = cell_centre(40, 40);                  // a new attempt
    EXPECT_EQ(player_position(a.get(), *b, 0.5f), b->player.position);
}
TEST(Balls, KeepRadiusTextureAndAttitude) {
    FrameBuilder before, now;
    before.ball(DrawSite::Ball, {0.5f, 0.005f, 0.5f}, 0.2f);
    now.ball(DrawSite::Ball, {0.5f, 0.005f, 0.5f}, 0.4f);
    BallMeshes balls;
    render::Scene::Mesh coarse, m;
    const Vec3 centre{0.51f, 0.005f, 0.52f};
    ASSERT_TRUE(balls.build(*now.frame, now.frame->world_draws[0], nullptr, nullptr, 1, centre, 2, coarse));
    ASSERT_TRUE(balls.build(*now.frame, now.frame->world_draws[0], before.frame.get(), &before.frame->world_draws[0], 0.5f, centre, 2, m));
    EXPECT_EQ(m.indices.size(), 48u * 16);
    for (const auto& v : m.vertices) {
        EXPECT_NEAR(length(v.pos - centre), 0.005f, 1e-7f);
        EXPECT_NEAR(length(v.normal), 1, 1e-5f);
    }
    for (uint32_t i = 0; i < 12; ++i) {                       // the original's own points, texture included
        const auto& original = now.frame->world_vertices[i];
        EXPECT_NEAR(length(coarse.vertices[i].pos - centre - original.pos), 0, 1e-7f);
        EXPECT_EQ(coarse.vertices[i].u, original.u); EXPECT_EQ(coarse.vertices[i].v, original.v);
    }
    EXPECT_NEAR(m.vertices[1].normal.x, std::cos(0.3f), 1e-3f); // half way between the attitudes
    EXPECT_NEAR(m.vertices[1].normal.y, std::sin(0.3f), 1e-3f);
}
TEST(Balls, OtherShapesAreRefused) {
    FrameBuilder b;
    b.flat_square(DrawSite::Ball, 0, 1, 0, 0);
    render::Scene::Mesh m;
    EXPECT_FALSE(BallMeshes().build(*b.frame, b.frame->world_draws[0], nullptr, nullptr, 1, {}, 2, m));
}

// ---------------------------------------------------------------------------------------------- effects

namespace {
struct EffectRun {
    Effects effects;
    FieldMesh field;
    render::Scene scene;
    size_t meshes = 0;
    gfx::FramePtr last;
    uint64_t tick = 0;
    void step(const std::shared_ptr<const GameState>& s, const Settings& settings, float alpha = 1) {
        const auto f = play_frame(s, ++tick);
        scene.previous = last; scene.current = f;
        scene.lights.clear(); scene.hidden.clear(); scene.meshes.clear();
        meshes = 0;
        field.update(nullptr, *s, 1, field_shape(Level::High), {});
        effects.observe(*f, s.get(), settings);
        effects.draw(*f, *s, alpha, settings, field, 0, scene, meshes);
        last = f;
    }
    float brightest() const { float l = 0; for (const auto& v : vertices_of(scene, Surface::Glow)) l = std::max(l, v.light); return l; }
};
std::shared_ptr<GameState> captured(const GameState& before) {
    auto s = std::make_shared<GameState>(before);
    fill(*s, 1, 1, 20, 62, 5);
    s->rising_heights[5] = 0.001f;
    s->filled_cells = 1240; s->trail_count = 0; s->player.drawing_trail = false;
    return s;
}
std::shared_ptr<GameState> with_trail(uint32_t cells) {
    auto s = playing_state();
    s->player.drawing_trail = true; s->trail_count = cells;
    for (uint32_t i = 0; i < cells; ++i) s->trail[i] = {21, 100, uint8_t(i + 1), 0};
    s->player.position = cell_centre(21, float(cells + 1), 0.014f);
    return s;
}
} // namespace

TEST(Effects, NoticeWhatHappens) {
    EffectRun run;
    const Settings settings = enhanced();
    auto a = playing_state();
    a->ball_count = 1; a->balls[0] = {BallKind::SoftFirst, {0.5f, 0.005f, 0.5f}, 0.0001f, 0.0001f};
    a->mine_count = 1; a->mines[0] = {{0.5f, 0.0004f, 0.604f}, 0, 0};
    a->bonuses[2] = {true, 0, {32, 2}, cell_centre(32, 2)};
    run.step(a, settings);
    EXPECT_TRUE(run.effects.events().empty());
    auto b = std::make_shared<GameState>(*a);
    b->balls[0].velocity_x = -0.0001f;
    b->mines[0].position.y = 0;
    b->bonuses[2].visible = false;
    fill(*b, 0, 30, 0, 30, uint8_t(FieldCell::Open));
    run.step(b, settings);
    std::set<Effects::Kind> kinds;
    for (const auto& e : run.effects.events()) kinds.insert(e.kind);
    EXPECT_EQ(kinds, (std::set{Effects::Kind::Bounce, Effects::Kind::Landing, Effects::Kind::Pickup, Effects::Kind::Crumble}));
    EXPECT_FALSE(run.scene.lights.empty());
    const size_t count = run.effects.events().size();
    run.effects.observe(*run.last, b.get(), settings);         // the same step once more, as for every picture between two steps
    EXPECT_EQ(run.effects.events().size(), count);
    for (int i = 0; i < 200; ++i) run.step(b, settings);
    EXPECT_TRUE(run.effects.events().empty());
}
TEST(Effects, NothingIsCarriedOverACut) {
    EffectRun run;
    const Settings settings = enhanced();
    auto a = with_trail(10);
    run.step(a, settings);
    auto b = captured(*a);
    b->level = 2;
    run.step(b, settings);
    EXPECT_TRUE(run.effects.captures().empty());
    EXPECT_TRUE(run.effects.events().empty());
}
TEST(Effects, AreTheSameEveryTime) {
    std::vector<gfx::WorldVertex> first;
    for (int round = 0; round < 2; ++round) {
        EffectRun run;
        auto a = with_trail(40);
        run.step(a, enhanced());
        GameState caught = *captured(*a);
        caught.died = true;
        run.step(std::make_shared<GameState>(caught), enhanced());
        caught.died = false;
        for (int i = 0; i < 12; ++i) run.step(std::make_shared<GameState>(caught), enhanced(), 0.4f);
        const auto now = vertices_of(run.scene, Surface::Glow);
        ASSERT_FALSE(now.empty());
        if (!round) { first = now; continue; }
        ASSERT_EQ(first.size(), now.size());
        for (size_t i = 0; i < now.size(); ++i) { ASSERT_EQ(first[i].pos, now[i].pos); ASSERT_EQ(first[i].light, now[i].light); }
    }
}
TEST(Effects, ACaptureLightsTheNewCellsAndOnlyThem) {
    EffectRun run;
    const Settings settings = enhanced();
    const auto a = with_trail(61);
    run.step(a, settings);
    const auto b = captured(*a);
    run.step(b, settings);
    ASSERT_EQ(run.effects.captures().size(), 1u);
    const auto& c = run.effects.captures()[0];
    EXPECT_FALSE(c.level_end);
    EXPECT_EQ(std::count(c.cells.begin(), c.cells.end(), 1), 20 * 62);
    EXPECT_EQ(c.border.size(), 62u);                           // one long side; the others touch the filled edge
    bool lit = false;
    for (int i = 0; i < 100; ++i) {
        run.step(b, settings);
        for (const auto& m : run.scene.meshes) if (m.surface == Surface::Glow) for (const auto& v : m.vertices) {
            if (v.light <= 0.01f) continue;
            lit = true;
            ASSERT_LE(v.pos.x, kFieldMinimum + 21 * kCellSize + 0.0003f);
            ASSERT_LE(v.pos.y, 0.001f + 0.0003f);              // at the height of the rising area, below every ball's middle
        }
    }
    EXPECT_TRUE(lit);
    for (int i = 0; i < 100; ++i) run.step(b, settings);
    EXPECT_TRUE(run.effects.captures().empty());
}
TEST(Effects, TheTrailShinesOnItsCellsAndKeepsLow) {
    EffectRun run;
    const auto s = with_trail(30);
    for (int i = 0; i < 60; ++i) {
        run.step(s, enhanced());
        const auto glow = vertices_of(run.scene, Surface::Glow);
        ASSERT_FALSE(glow.empty());
        for (const auto& v : glow) {
            ASSERT_LE(v.light, Effects::kMostGlow);
            ASSERT_LT(v.pos.y, 0.001f);
            if (v.light > 0.2f) { ASSERT_NEAR(v.pos.x, cell_centre(21, 0).x, kCellSize); }
        }
    }
    Settings off = enhanced();
    off.trail = Level::Off;
    run.step(s, off);
    EXPECT_TRUE(vertices_of(run.scene, Surface::Glow).empty());
}
TEST(Effects, ReducedFlashingLeavesNoFastChanges) {
    Settings settings = enhanced();
    settings.graphics.reduced_flashing = true;
    EffectRun run;
    const auto a = with_trail(61);
    run.step(a, settings);
    const float still = run.brightest();
    for (int i = 0; i < 40; ++i) { run.step(a, settings); ASSERT_NEAR(run.brightest(), still, 1e-4f); }
    auto b = captured(*a);
    b->player.trail_hit = b->died = true;
    run.step(b, settings);
    float last = run.brightest();
    for (int i = 0; i < 170; ++i) {
        run.step(b, settings);
        EXPECT_TRUE(run.scene.lights.empty());
        float area = 0;
        for (const auto& m : run.scene.meshes) if (m.texture != gfx::kNoTexture) for (const auto& v : m.vertices) area = std::max(area, v.light);
        if (i) { ASSERT_NEAR(area, last, 0.03f); }
        last = area;
    }
}
TEST(Effects, ReducedEffectsLeaveNothingFlying) {
    Settings settings = enhanced();
    settings.graphics.reduced_effects = true;
    EffectRun run;
    const auto a = with_trail(20);
    run.step(a, settings);
    auto b = captured(*a);
    b->died = b->player.trail_hit = true;
    b->bonuses[0].visible = false;
    run.step(b, settings);
    EXPECT_TRUE(run.effects.events().empty());
}
TEST(Effects, HaveACeiling) {
    EffectRun run;
    const Settings settings = enhanced();
    auto s = playing_state();
    s->ball_count = kBallCapacity;
    for (uint32_t i = 0; i < kBallCapacity; ++i) s->balls[i] = {BallKind::SoftFirst, cell_centre(float(3 * i + 2), 30, 0.005f), 0.0001f, 0.0001f};
    for (int i = 0; i < 100; ++i) {                            // everything bounces in every step, more captures than one can see
        run.step(s, settings);
        ASSERT_LE(run.effects.events().size(), Effects::kMaxEvents);
        ASSERT_LE(run.effects.captures().size(), Effects::kMaxCaptures);
        s = std::make_shared<GameState>(*s);
        for (uint32_t k = 0; k < kBallCapacity; ++k) s->balls[k].velocity_x *= -1;
        fill(*s, 1 + i % 60, 40, 1 + i % 60, 60);
    }
    EXPECT_EQ(run.effects.events().size(), Effects::kMaxEvents);
}
TEST(Effects, CrumbsKeepTheirPlace) {
    auto s = playing_state();
    FrameBuilder b;
    b.field();
    b.particles(DrawSite::Crumbs, {{0.5f, 0.01f, 0.5f}, {0, -0.5f, 0}, {0.45f, 0.02f, 0.55f}}, 0.001f);
    const auto f = b.with(s, 1);
    render::Scene scene;
    build_scene(nullptr, f, 1, 0, enhanced(), scene);
    const auto pieces = vertices_of(scene, Surface::Generic);
    ASSERT_EQ(pieces.size(), 12u);                             // two octahedrons; the free slot below the field is not shown
    for (const auto& v : pieces) EXPECT_LT(std::min(length(v.pos - Vec3{0.5f, 0.01f, 0.5f}), length(v.pos - Vec3{0.45f, 0.02f, 0.55f})), 0.001f);
    EXPECT_TRUE(std::ranges::find(scene.hidden, 2u) != scene.hidden.end());
}

// ---------------------------------------------------------------------------------------------- scene

TEST(Scene, ClassicAddsAndHidesNothing) {
    const auto s = with_trail(10);
    s->ball_count = 1; s->balls[0].position = {0.5f, 0.005f, 0.5f};
    const auto a = play_frame(s, 1), b = play_frame(s, 2);
    render::Scene scene;
    build_scene(a, b, 0.5f, 0, enhanced(), scene);
    EXPECT_FALSE(scene.meshes.empty());
    build_scene(a, b, 0.5f, 0, Settings{}, scene);
    EXPECT_TRUE(scene.meshes.empty() && scene.hidden.empty() && scene.lights.empty() && scene.spheres.empty() && scene.mirrors.empty());
    EXPECT_EQ(scene.surfaces.size(), b->world_draws.size());
    EXPECT_FLOAT_EQ(scene.alpha, 0.5f);
}
TEST(Scene, BallsMoveBetweenTheStepsAndTheirSpheresWithThem) {
    auto a = playing_state(), b = playing_state();
    a->ball_count = b->ball_count = 2;
    a->balls[0] = {BallKind::SoftFirst, {0.5f, 0.005f, 0.5f}, 0.0005f, 0}; b->balls[0] = {BallKind::SoftFirst, {0.504f, 0.005f, 0.5f}, 0.0005f, 0};
    a->balls[1] = b->balls[1] = {BallKind::HardFirst, {0.55f, 0.005f, 0.55f}, 0, 0};
    render::Scene scene;
    build_scene(play_frame(a, 1), play_frame(b, 2), 0.25f, 0, enhanced(), scene);
    ASSERT_EQ(scene.spheres.size(), 2u);
    EXPECT_NEAR(scene.spheres[0].centre.x, 0.501f, 1e-6f);
    EXPECT_NEAR(scene.spheres[1].centre.x, 0.55f, 1e-6f);
    EXPECT_EQ(std::ranges::count(scene.meshes, Surface::Ball, &render::Scene::Mesh::surface), 2);
}
TEST(Scene, NothingGlidesAcrossACut) {
    auto a = playing_state(), b = playing_state();
    a->ball_count = b->ball_count = 1;
    a->balls[0] = {BallKind::SoftFirst, {0.5f, 0.005f, 0.5f}, 0.0005f, 0}; b->balls[0] = {BallKind::SoftFirst, {0.504f, 0.005f, 0.5f}, 0.0005f, 0};
    auto cut = std::const_pointer_cast<gfx::Frame>(play_frame(b, 2));
    cut->discontinuity = true;
    render::Scene scene;
    build_scene(play_frame(a, 1), cut, 0.25f, 0, enhanced(), scene);
    EXPECT_EQ(scene.previous, nullptr);
    ASSERT_EQ(scene.spheres.size(), 1u);
    EXPECT_FLOAT_EQ(scene.spheres[0].centre.x, 0.504f);
}
TEST(Scene, TheWaterStandsStillWhenAsked) {
    Settings settings = enhanced(), calm = settings, reduced = settings;
    calm.calm_water = true; reduced.graphics.reduced_effects = true;
    const auto s = playing_state();
    auto paused = playing_state();
    paused->screen = Screen::Pause;
    const auto moved = [&](const Settings& with, const std::shared_ptr<GameState>& state) {
        static uint64_t tick = 1000;
        render::Scene scene;
        gfx::FramePtr last = play_frame(state, ++tick);
        build_scene(nullptr, last, 1, 0, with, scene);
        const double begin = scene.water_seconds;
        for (int i = 0; i < 10; ++i) { const auto next = play_frame(state, ++tick); build_scene(last, next, 1, i, with, scene); last = next; }
        return scene.water_seconds - begin;
    };
    EXPECT_NEAR(moved(settings, s), 0.08, 1e-6);
    EXPECT_EQ(moved(settings, paused), 0);
    EXPECT_EQ(moved(calm, s), 0);
    EXPECT_EQ(moved(reduced, s), 0);
}
TEST(Scene, MinesAndTheDeviceGetTheirPlaceBetweenTheSteps) {
    auto a = playing_state(), b = playing_state();
    a->mine_count = b->mine_count = 1;
    a->mines[0] = {{0.500f, 0, 0.603f}, 0.0002f, 0}; b->mines[0] = {{0.5016f, 0, 0.603f}, 0.0002f, 0};
    a->player.from = {10, 0}; a->player.to = {11, 0}; a->player.position = cell_centre(10.9f, 0, kFilledHeight);
    b->player.from = {11, 0}; b->player.to = {11, 1}; b->player.position = cell_centre(11, 0.1f, kFilledHeight);
    const auto frame = [](const std::shared_ptr<GameState>& s, uint64_t tick) {
        FrameBuilder f;
        f.field();
        f.ball(DrawSite::Mine, s->mines[0].position + Vec3{0, 0.01f, 0});
        f.ball(DrawSite::DeviceBody, s->player.position, 0, 0.004f, 0x2100);
        return f.with(s, tick);
    };
    render::Scene scene;
    build_scene(frame(a, 1), frame(b, 2), 0.5f, 0, enhanced(), scene);
    ASSERT_EQ(scene.placed.size(), 2u);
    EXPECT_NEAR(length(scene.placed[0].origin - Vec3{0.5008f, 0.01f, 0.603f}), 0, 1e-6f);
    EXPECT_NEAR(length(scene.placed[1].origin - cell_centre(11, 0, kFilledHeight)), 0, 1e-6f);
}
TEST(Scene, FlatShadowsStayOnlyWithoutRealOnes) {
    const auto s = playing_state();
    FrameBuilder b;
    b.field();
    const uint32_t shadow = b.flat_square(DrawSite::BallShadow, 0.5f, 0.502f, 0, 1);
    const auto f = b.with(s, 1);
    render::Scene scene;
    Settings settings = enhanced();
    build_scene(nullptr, f, 1, 0, settings, scene);
    EXPECT_EQ(scene.surfaces[shadow].surface, Surface::Shadow);
    const size_t meshes = scene.meshes.size();
    settings.graphics.shadows = Level::Off;
    build_scene(nullptr, f, 1, 0, settings, scene);
    ASSERT_EQ(scene.meshes.size(), meshes + 1);
    EXPECT_TRUE(std::ranges::find(scene.hidden, shadow) != scene.hidden.end());
}
TEST(Scene, AmbienceTakesTheColourOfTheSurroundings) {
    const auto s = playing_state();
    const auto with_surroundings = [&](uint32_t color, uint32_t id) {
        FrameBuilder b;
        b.field();
        b.frame->textures[2] = plain_texture(id, color);
        b.flat_square(DrawSite::Background, 0, 1, kBackdropHeight, 2);
        return b.with(s, 1);
    };
    const Ambience red = ambience(*with_surroundings(0xff2020c0u, 90), s.get()), blue = ambience(*with_surroundings(0xffc02020u, 91), s.get());
    EXPECT_GT(red.sky.x, blue.sky.x);
    EXPECT_GT(blue.sky.z, red.sky.z);
}
TEST(Scene, NoStateOrAnEmptyFrameIsFine) {
    render::Scene scene;
    build_scene(nullptr, nullptr, 1, 0, enhanced(), scene);
    build_scene(nullptr, std::make_shared<gfx::Frame>(), 1, 0, enhanced(), scene);
    FrameBuilder b;
    b.field();
    build_scene(nullptr, b.frame, 1, 0, enhanced(), scene);
    EXPECT_TRUE(scene.meshes.empty());
    auto title = playing_state();                              // "level n" on black: no field
    title->screen = Screen::Intro;
    FrameBuilder empty;
    build_scene(nullptr, empty.with(title, 1), 1, 0, enhanced(), scene);
    EXPECT_TRUE(scene.meshes.empty());
}
