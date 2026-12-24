#include <gtest/gtest.h>
#include <bit>
#include <set>
#include <span>
#include "game/models.h"

using namespace airxonix;
using engine::Model;

namespace {
const engine::Light kPlayLight = engine::make_light(0.7853982f, -0.7853982f, 0.8f, 0.2f);

// FNV-1a over the bits of floats and corner numbers.
struct Fingerprint {
    uint64_t value = 14695981039346656037u;
    void add(uint32_t word) { value = (value ^ word) * 1099511628211u; }
    template <class Record> void add_floats(const std::vector<Record>& records) {
        for (const Record& r : records)
            for (const uint32_t word : std::bit_cast<std::array<uint32_t, sizeof(Record) / 4>>(r)) add(word);
    }
    void add(const engine::Mesh& m) {
        add_floats(m.vertices);
        for (const engine::Polygon& p : m.polygons)
            for (int i = 0; i < p.count; ++i) add(p.corners[size_t(i)]);
    }
};
template <class Visit> void for_each_model(const game::Models& m, Visit visit) {
    for (const auto* one : {&m.player_body, &m.player_rotor, &m.player_lamp, &m.mine, &m.chaser, &m.chaser_dome, &m.digger_body, &m.digger_spikes,
                            &m.trail_post, &m.burning_trail_post, &m.slider_rail}) visit(*one);
    const auto visit_all = [&](std::span<const Model> models) { for (const Model& one : models) visit(one); };
    visit_all(m.balls); visit_all(m.bonuses); visit_all(m.labels); visit_all(m.banners); visit_all(m.logo); visit_all(m.menu_buttons);
}
uint64_t fingerprint(const game::Models& m) {
    Fingerprint f;
    for_each_model(m, [&](const Model& one) { f.add_floats(one.corners); f.add(one.mesh); });
    f.add(m.border); f.add(m.background); f.add(m.ball_shadow);
    return f.value;
}
} // namespace

// The numbers were taken when airxonix-shadow had found every bit of these models equal to the original's. Another compiler
// or flag that changes one rounding shows here, without the original.
TEST(Geometry, ModelsKeepTheBitsThatWereProven) {
    const auto of = [](bool high_quality, const char* edition) { return fingerprint(game::build_models(kPlayLight, high_quality, edition)); };
    EXPECT_EQ(of(true, "milka-en"), 18208861319725907490u);
    EXPECT_EQ(of(false, "milka-en"), 17072985205499219221u);
    EXPECT_EQ(of(true, "greenstreet-en"), 547762478533391354u);
    EXPECT_EQ(of(true, "milka-bs"), 5089812578303761730u);
    EXPECT_EQ(of(true, "milka-sr"), of(true, "milka-bs"));
    EXPECT_EQ(of(true, "milka-hr"), of(true, "milka-en"));
}

TEST(Geometry, SineTableHasThePiOfTheOriginalsProcessor) {
    EXPECT_EQ(std::bit_cast<uint32_t>(engine::sine_cosine(1024).sine), 0x250d3000u);
    EXPECT_EQ(std::bit_cast<uint32_t>(engine::sine_cosine(-512).cosine), 0xa553c800u);
    EXPECT_EQ(&engine::sine_cosine(-1), &engine::sine_cosine(2047));
}

TEST(Geometry, PolygonsNameExistingCornersAndEveryMeshHasItsOwnNumber) {
    const game::Models models = game::build_models(kPlayLight, true, "milka-en");
    std::set<uint32_t> ids;
    size_t meshes = 0;
    for_each_model(models, [&](const Model& m) {
        ++meshes;
        ids.insert(m.mesh.id);
        ASSERT_FALSE(m.mesh.polygons.empty());
        for (const engine::Polygon& p : m.mesh.polygons)
            for (int i = 0; i < p.count; ++i) ASSERT_LT(p.corners[size_t(i)], m.corners.size());
    });
    EXPECT_EQ(ids.size(), meshes);
    EXPECT_EQ(game::Models(models).mine.mesh.id, models.mine.mesh.id);  // a checkpoint shows the same things
}

// The original forgets one number when it turns a model around x; what the turn before left stays.
TEST(Geometry, TurningAroundXKeepsTheNormalsXOfTheTurnBefore) {
    engine::MeshBuilder builder;
    builder.begin();
    builder.add_menu_button({0, 0, 0}, 1, 1, 0.5f, {0, 1, 0, 1});
    Model m = builder.finish();
    m.turn_z(1);
    const float left = m.turned[0].normal.x;
    ASSERT_NE(left, m.corners[0].normal.x);
    m.turn_x(0);
    EXPECT_EQ(m.turned[0].normal.x, left);
    EXPECT_EQ(m.turned[0].normal.y, m.corners[0].normal.y);
}

TEST(Geometry, NormalsForTheModernRendererFollowTheLastTurn) {
    engine::MeshBuilder builder;
    builder.begin();
    builder.add_rectangle_up({0, 0, 0}, 1, 1, {0, 1, 0, 1});
    Model m = builder.finish();
    EXPECT_EQ(m.pose, Model::Pose::AsBuilt);
    engine::Matrix over;
    over.rotate_x(engine::kFullTurn / 2);
    over.scale = 3;
    m.transform(over, kPlayLight);
    EXPECT_FLOAT_EQ(m.normal(0).y, -1);                 // not scaled
    EXPECT_FLOAT_EQ(m.mesh.vertices[2].position.x, 3);
    EXPECT_FLOAT_EQ(m.mesh.vertices[0].shade, kPlayLight.ambient);  // turned away from the light
    m.turn_y(1);
    m.light(kPlayLight);
    EXPECT_FLOAT_EQ(m.normal(0).y, 1);
    EXPECT_GT(m.mesh.vertices[0].shade, kPlayLight.ambient);
}

TEST(Geometry, BackgroundScrollsAndStartsAgain) {
    game::Models models = game::build_models(kPlayLight, true, "milka-en");
    for (int i = 0; i < 11; ++i) game::scroll_background(models, 1000);
    const auto& corners = models.background.vertices;
    EXPECT_NEAR(corners[0].v, 0.1f, 1e-5f);
    EXPECT_EQ(corners[3].v, corners[0].v);
    EXPECT_FLOAT_EQ(corners[1].v, corners[0].v + 9.6f);
}
