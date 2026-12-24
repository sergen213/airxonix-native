#include "game/models.h"
#include "game/game.h"

namespace airxonix::game {
namespace {
using engine::Extended;
using engine::Light;
using engine::Matrix;
using engine::MeshBuilder;
using engine::Model;
using Outline = MeshBuilder::Outline;
using Point = MeshBuilder::OutlinePoint;
using Texture = MeshBuilder::Texture;

// Angles of the outlines' normals: 0 looks away from the axis, a quarter turn looks up.
constexpr float kHalfTurn = 3.1415927f, kQuarterTurn = 1.5707964f, kEighthTurn = 0.7853982f, kSixthOfHalfTurn = 0.5235988f;
constexpr float kOutwards = 0, kUpwards = kQuarterTurn, kDownwards = -kQuarterTurn;
constexpr float kThreeEighthsOfTurn = 2.3561945f;
constexpr int kQuarterTurnSteps = engine::kFullTurn / 4, kEighthTurnSteps = engine::kFullTurn / 8;

// Places in the pictures are given in pixels; all pictures with models on them have 256 x 256.
constexpr float pixel(float p) { return p / 256; }
constexpr Texture pixels(float left, float right, float top, float bottom) { return {pixel(left), pixel(right), pixel(top), pixel(bottom)}; }
constexpr Texture colour_at(float x, float y) { return pixels(x, x, y, y); }

// The number of segments: round things have more corners in high quality.
struct Quality {
    bool high;
    int operator()(int coarse, int fine) const { return high ? fine : coarse; }
};

// ---- things that fly and roll ----

// 0x41e780
void build_player(Models& models, const Light& light, Quality segments) {
    constexpr Texture kHull = pixels(32.5f, 39.5f, 0.5f, 7.5f), kMast = pixels(32.5f, 39.5f, 8.5f, 15.5f), kRing = pixels(40.5f, 47.5f, 0.5f, 7.5f);
    constexpr float kScale = 0.005f;
    MeshBuilder builder;
    builder.begin();
    builder.add_half_sphere(segments(12, 16), 0.005f, kHull);
    Model half = builder.finish();

    // The body: a mast on top of two halves with a gap between them, and a ring around the gap.
    constexpr Point kMastLine[]{{0.01f, 3.0f}, {0.2f, 2.9f}, {0.2f, 2.5f}};
    constexpr Point kRingWall[]{{0.7f, 1.5f}, {0.7f, 1.0f}};
    constexpr Point kRingTop[]{{0.7f, 1.0f}, {1.02f, 1.0f}};
    builder.begin();
    builder.add_spin_surface({kMastLine, kEighthTurn, kOutwards}, segments(6, 8), kMast, kScale);
    builder.add_model(half, {0, 0.0075f, 0});
    half.turn_x(kHalfTurn);
    builder.add_model(half, {0, 0.00505f, 0});
    builder.add_spin_surface({kRingWall, kOutwards, kOutwards}, segments(12, 14), kRing, kScale);
    builder.add_spin_surface({kRingTop, kUpwards, kUpwards}, segments(12, 14), kRing, kScale);
    models.player_body = builder.finish_lit(light);

    constexpr Point kBlade[]{{0.2f, 2.8f}, {1.6f, 2.8f}};
    constexpr float kBladeWidth = kSixthOfHalfTurn;
    builder.begin();
    builder.add_part_spin_surface({kBlade, kUpwards, kUpwards}, 0, kBladeWidth, 2, kMast, kScale);
    builder.add_part_spin_surface({kBlade, kUpwards, kUpwards}, kHalfTurn, 3.6651917f, 2, kMast, kScale);
    models.player_rotor = builder.finish_lit(light);

    builder.begin();
    builder.add_sphere(8, 0.0018f, colour_at(62, 9));
    models.player_lamp = builder.finish_lit(light);
}

// A circle of spikes that stick out of a body: at `elevation` over its middle, tilted from upright by `tilt` steps.
struct SpikeCircle { int count; float turn_between; float elevation; int tilt; };
void add_spikes(MeshBuilder& builder, Model& spike, const SpikeCircle& circle, float distance) {
    const Extended height = engine::sine(circle.elevation);
    const auto width = double(engine::cosine(circle.elevation));
    for (int i = 0; i < circle.count; ++i) {
        const float turn = float(i) * circle.turn_between;
        Matrix matrix;
        matrix.rotate_z(circle.tilt);
        matrix.rotate_y(i * engine::kFullTurn / circle.count);
        spike.turn_by(matrix);
        builder.add_model(spike, {float(engine::cosine(turn) * width) * distance, float(height * distance), float(engine::sine(turn) * width) * distance});
    }
}
constexpr Texture kSpikeColour = pixels(58, 58, 0.5f, 7.5f);

// 0x41ec50
Model build_mine(Quality segments) {
    constexpr Point kSpikeLine[]{{0.01f, 1.2f}, {0.3f, 0}};
    constexpr float kSpikeDistance = 0.003f;
    constexpr SpikeCircle kCircles[]{
        {4, kQuarterTurn, kEighthTurn, -kEighthTurnSteps},
        {8, kEighthTurn, 0, -kQuarterTurnSteps},
        {4, kQuarterTurn, -kEighthTurn, -kQuarterTurnSteps - kEighthTurnSteps},
    };
    MeshBuilder builder;
    builder.begin();
    builder.add_spin_surface({kSpikeLine, kSixthOfHalfTurn, kSixthOfHalfTurn}, segments(3, 4), kSpikeColour, 0.002f);
    Model spike = builder.finish();

    builder.begin();
    builder.add_sphere(8, 0.0033f, pixels(48.5f, 55.5f, 0.5f, 7.5f));
    builder.add_model(spike, {0, kSpikeDistance, 0});
    for (const SpikeCircle& circle : kCircles) add_spikes(builder, spike, circle, kSpikeDistance);
    return builder.finish();
}

// 0x41ef80
void build_chaser(Models& models, const Light& light, Quality segments) {
    constexpr Point kSpikeLine[]{{0.01f, 1.0f}, {0.3f, 0}};
    constexpr float kScale = 0.003f;
    MeshBuilder builder;
    builder.begin();
    builder.add_spin_surface({kSpikeLine, kSixthOfHalfTurn, kSixthOfHalfTurn}, segments(3, 4), kSpikeColour, kScale);
    Model spike = builder.finish();

    // The disc is a circle drawn out to twice its width.
    std::array<Point, 7> disc;
    for (size_t i = 0; i < disc.size(); ++i) {
        const float angle = kQuarterTurn - float(i) * 0.3926991f;
        const Extended half_width = engine::cosine(angle - 0.012271847f);
        disc[i] = {float(half_width + half_width), float(engine::sine(angle - 0.049087387f))};
    }
    builder.begin();
    builder.add_spin_surface({disc, kUpwards, kDownwards}, segments(10, 16), pixels(48.5f, 55.5f, 16.5f, 23.5f), kScale);
    add_spikes(builder, spike, {8, kEighthTurn, 0, -kQuarterTurnSteps}, 0.0056f);
    models.chaser = builder.finish();

    builder.begin();
    builder.add_half_sphere(segments(12, 16), 0.002f, colour_at(33, 17));
    models.chaser_dome = builder.finish_lit(light);
}

// 0x41f1d0
void build_digger(Models& models, const Light& light, Quality segments) {
    constexpr Point kSpikeLine[]{{0.01f, 2.0f}, {0.3f, 0}};
    constexpr int kSpikes = 8;
    MeshBuilder builder;
    builder.begin();
    builder.add_spin_surface({kSpikeLine, kSixthOfHalfTurn, kSixthOfHalfTurn}, segments(4, 6), pixels(63, 63, 0.5f, 7.5f), 0.003f);
    Model spike = builder.finish();
    builder.begin();
    for (int i = 0; i < kSpikes; ++i) {
        Matrix matrix;
        matrix.rotate_x(kQuarterTurnSteps);
        matrix.rotate_y(i * engine::kFullTurn / kSpikes);
        spike.turn_by(matrix);
        builder.add_model(spike, {0, 0, 0});
    }
    models.digger_spikes = builder.finish_lit(light);

    constexpr Point kDrum[]{
        {0.01f, 1.5f}, {1.0f, 1.0f}, {1.0f, 0.99f}, {1.0f, 0.5f}, {0.99f, 0.49f},   // lid and upper half
        {0.2f, 0},                                                                  // waist, where the spikes turn
        {1.0f, -0.49f}, {1.0f, -0.5f}, {0.7f, -1.0f},                               // lower half
    };
    builder.begin();
    builder.add_spin_surface({kDrum, kUpwards, -kEighthTurn}, segments(10, 16), pixels(48.5f, 55.5f, 24.5f, 31.5f), 0.004f);
    models.digger_body = builder.finish();
}

// 0x41f560
void build_balls(Models& models, Quality quality) {
    constexpr Texture kPictures[]{                      // a quarter of the picture ball each
        pixels(0.5f, 15.5f, 0.5f, 15.5f), pixels(0.5f, 15.5f, 16.5f, 31.5f),    // the soft ones
        pixels(16.5f, 31.5f, 0.5f, 15.5f), pixels(16.5f, 31.5f, 16.5f, 31.5f),  // the hard ones
    };
    std::array<Point, 8> half_circle;
    for (size_t i = 0; i < half_circle.size(); ++i) {
        const float angle = kQuarterTurn - float(i) * 0.4430847f - 0.02f;
        half_circle[i] = {float(engine::cosine(angle)), float(engine::sine(angle))};
    }
    MeshBuilder builder;
    for (size_t kind = 0; kind < models.balls.size(); ++kind) {
        builder.begin();
        if (quality.high) builder.add_spin_surface({half_circle, kUpwards, kDownwards}, 14, kPictures[kind], 0.005f);
        else builder.add_sphere(16, 0.0048f, kPictures[kind]);
        models.balls[kind] = builder.finish();
    }
}

// 0x41f3e0
void build_trail_posts(Models& models, const Light& light, Quality segments) {
    constexpr Point kPost[]{{0.01f, 1.0f}, {0.25f, 0.7f}, {0.25f, 0}};
    constexpr Point kBurningPost[]{{0.01f, 1.5f}, {0.35f, 1.2f}, {0.35f, 0}};
    const float scale = segments.high ? 0.006f : 0.0055f;
    MeshBuilder builder;
    builder.begin();
    builder.add_spin_surface({kPost, kEighthTurn, kOutwards}, segments(4, 6), pixels(40.5f, 41.5f, 8.5f, 15.5f), scale);
    models.trail_post = builder.finish_lit(light);
    builder.begin();
    builder.add_spin_surface({kBurningPost, kEighthTurn, kOutwards}, segments(4, 6), pixels(46.5f, 47.5f, 8.5f, 15.5f), scale);
    models.burning_trail_post = builder.finish_lit(light);
}

// ---- bonuses ----

// The coin and the slow-down disc: a flat cylinder with the same picture on both sides.
Model build_coin(int segments, Texture rim_colour, float picture_x, float picture_y) {
    constexpr float kRadius = 0.005f, kHalfThickness = 0.000625f, kPictureRadius = pixel(15.5f);
    constexpr Point kRim[]{{kRadius, kHalfThickness}, {kRadius, -kHalfThickness}};
    MeshBuilder builder;
    builder.begin();
    builder.add_spin_surface({kRim, kOutwards, kOutwards}, segments, rim_colour, 1);
    builder.add_circle_up(segments, {0, kHalfThickness, 0}, kRadius, pixel(picture_x), pixel(picture_y), kPictureRadius);
    builder.add_circle_down(segments, {0, -kHalfThickness, 0}, kRadius, pixel(picture_x), pixel(picture_y), kPictureRadius);
    return builder.finish();
}

// A closed square as an outline: turned around the axis it becomes a ring.
constexpr std::array<Point, 5> ring_section(float inner_radius, float outer_radius, float half_height) {
    return {{{inner_radius, half_height}, {outer_radius, half_height}, {outer_radius, -half_height}, {inner_radius, -half_height}, {inner_radius, half_height}}};
}

Model build_clock(Quality segments) {
    constexpr Point kHand[]{{0.0003125f, 0.004f}, {0.00125f, 0}};
    constexpr auto kRing = ring_section(0.0045f, 0.0055f, 0.00075f);
    MeshBuilder builder;
    builder.begin();
    builder.add_spin_surface({kHand, kOutwards, kOutwards}, 4, colour_at(51, 15), 1);
    Model hand = builder.finish();

    builder.begin();
    hand.turn_x(-kQuarterTurn);
    builder.add_model(hand, {0, 0, 0});
    hand.turn_z(kQuarterTurn);
    builder.add_model(hand, {0, 0, 0});
    builder.add_spin_surface({kRing, kThreeEighthsOfTurn, kThreeEighthsOfTurn}, segments(10, 12), pixels(48.5f, 60.5f, 9, 9), 1);
    return builder.finish();
}

Model build_heart() {
    constexpr Point kHeart[]{
        {0, 3}, {2, 5}, {4, 5}, {5, 3}, {4, 0}, {0.1f, -5},     // from the notch down the right side
        {-0.1f, -5}, {-4, 0}, {-5, 3}, {-4, 5}, {-2, 5}, {0, 3},
    };
    MeshBuilder builder;
    builder.begin();
    builder.add_flat_figure({kHeart, kThreeEighthsOfTurn, kEighthTurn}, -1, 1, pixel(62), pixel(14), 0.0011f);
    return builder.finish();
}

// The gauge that makes the player faster: two needles and a pointer in a ring.
Model build_speed_gauge(Quality segments) {
    constexpr Point kNeedle[]{{0.0008333333f, 0.0075f}, {0.0008333333f, 0}};
    constexpr auto kRing = ring_section(0.0045f, 0.0055f, 0.0005f);
    MeshBuilder builder;
    builder.begin();
    builder.add_spin_surface({kNeedle, kOutwards, kOutwards}, segments(4, 6), colour_at(57, 15), 1);
    Model needle = builder.finish();

    builder.begin();
    Matrix matrix;
    matrix.rotate_x(-kQuarterTurnSteps);
    matrix.rotate_y(844);
    needle.turn_by(matrix);
    builder.add_model(needle, {-0.0002f, 0, -0.004f});
    matrix.rotate_y(360);
    needle.turn_by(matrix);
    builder.add_model(needle, {0.0002f, 0, -0.004f});
    matrix = {};
    matrix.rotate_z(-kQuarterTurnSteps);
    matrix.scale = 0.7f;
    needle.turn_by(matrix);
    builder.add_model(needle, {-0.00235f, 0, 0.0005f});
    builder.add_spin_surface({kRing, kThreeEighthsOfTurn, kThreeEighthsOfTurn}, segments(10, 12), colour_at(57, 12), 1);
    return builder.finish();
}

Model build_question_mark(Quality segments) {
    constexpr Texture kColour = colour_at(60, 15);
    constexpr auto kHookSection = ring_section(0.003f, 0.0045f, 0.0005f);
    constexpr Point kDropLine[]{{6.2499996e-05f, 0.0021f}, {0.000625f, 0.002f}, {0.0016666666f, 0}};
    MeshBuilder builder;
    builder.begin();
    builder.add_part_spin_surface({kHookSection, kThreeEighthsOfTurn, kThreeEighthsOfTurn}, -2.5132742f, kQuarterTurn, segments(6, 8), kColour, 1);
    const Model hook = builder.finish();
    builder.begin();
    builder.add_spin_surface({kDropLine, kOutwards, kOutwards}, segments(5, 8), kColour, 1);
    Model drop = builder.finish();

    builder.begin();
    Matrix lying;
    lying.rotate_x(-kQuarterTurnSteps);
    Matrix lying_smaller = lying;
    lying_smaller.scale = 0.8f;
    drop.turn_by(lying_smaller);
    builder.add_model(drop, {0, 0, 0.00145f});
    drop.turn_by(lying);
    builder.add_model(drop, {0, 0, 0.006f});
    builder.add_model(hook, {0, 0, -0.0034999999f});
    return builder.finish();
}

// 0x41f750
void build_bonuses(Models& models, Quality segments) {
    const auto bonus = [&](BonusKind kind) -> Model& { return models.bonuses[size_t(kind)]; };
    bonus(BonusKind::Score) = build_coin(segments(12, 14), colour_at(32.5f, 32.5f), 48, 48);
    bonus(BonusKind::Time) = build_clock(segments);
    bonus(BonusKind::Life) = build_heart();
    bonus(BonusKind::Slow) = build_coin(segments(10, 14), colour_at(0.5f, 32.5f), 16, 48);
    bonus(BonusKind::Accelerator) = build_speed_gauge(segments);
    bonus(BonusKind::Surprise) = build_question_mark(segments);
}

// ---- signs, buttons and the logo ----

struct Sign {
    float width, depth;
    Texture picture;
    float bevel = 0.001f;
    enum Kind { Flat, Solid } kind = Flat;
    float half_thickness = 0;
};
Model build_sign(const Sign& sign) {
    const MeshBuilder::Plate plate{-sign.width / 2, -sign.depth / 2, sign.width, sign.depth, sign.bevel};
    MeshBuilder builder;
    builder.begin();
    if (sign.kind == Sign::Solid) builder.add_solid_plate(plate, sign.half_thickness, sign.picture);
    else builder.add_plate(plate, 0, sign.picture);
    return builder.finish();
}

// 0x41ffd0
void build_bonus_labels(Models& models) {
    constexpr Sign kLabels[kBonusLabelCount]{
        {0.015f, 0.006f, pixels(0.5f, 63.5f, 64.5f, 87.5f)},
        {0.015f, 0.006f, pixels(64.5f, 127.5f, 64.5f, 87.5f)},
        {0.015f, 0.006f, pixels(128.5f, 191.5f, 64.5f, 87.5f)},
        {0.015f, 0.006f, pixels(192.5f, 255.5f, 64.5f, 87.5f)},
        {0.015f, 0.006f, pixels(0.5f, 63.5f, 112.5f, 135.5f)},
        {0.04f, 0.008f, pixels(0.5f, 127.5f, 88.5f, 111.5f)},       // time is over
    };
    for (size_t i = 0; i < models.labels.size(); ++i) models.labels[i] = build_sign(kLabels[i]);
}

// 0x420170
void build_banners(Models& models, const Light& light, std::string_view edition) {
    // The Bosnian and the Serbian edition cut less from the corners of the signs in the menus.
    const float bevel = edition == "milka-bs" || edition == "milka-sr" ? 0.0005f : 0.001f;
    ModelSet<Banner>& banners = models.banners;
    banners[Banner::Complete] = build_sign({0.03f, 0.006f, pixels(128.5f, 255.5f, 88.5f, 111.5f)});
    banners[Banner::Level] = build_sign({0.014f, 0.006f, pixels(128.5f, 191.5f, 32.5f, 55.5f), 0.0001f, Sign::Solid, 0});
    banners[Banner::Pause] = build_sign({0.016f, 0.006f, pixels(64.5f, 127.5f, 112.5f, 135.5f), 0.001f, Sign::Solid, 0.001f});
    banners[Banner::GameOver] = build_sign({0.03f, 0.006f, pixels(131.5f, 252.5f, 112.5f, 133.5f), 0.001f, Sign::Solid, 0.001f});
    banners[Banner::QuitGame] = build_sign({0.02f, 0.004f, pixels(0.5f, 127.5f, 136.5f, 159.5f), bevel});
    banners[Banner::Game] = build_sign({0.014f, 0.006f, pixels(0.5f, 63.5f, 184.5f, 207.5f)});
    banners[Banner::SaveGame] = build_sign({0.02f, 0.004f, pixels(128.5f, 255.5f, 136.5f, 159.5f), bevel});
    banners[Banner::Return] = build_sign({0.02f, 0.004f, pixels(0.5f, 127.5f, 160.5f, 183.5f), bevel});
    banners[Banner::LoadGame] = build_sign({0.02f, 0.004f, pixels(64.5f, 191.5f, 184.5f, 207.5f), bevel});
    for (Model& banner : banners) banner.light(light);
}

// 0x4203d0. The letters of the title are put together from these parts.
void build_logo(Models& models, const Light& light, Quality segments, std::string_view edition) {
    constexpr Texture kMetal = pixels(32.5f, 39.5f, 24.5f, 31.5f);
    constexpr Point kStroke[]{{0.01f, 0.5f}, {0.07f, 0.4f}, {0.07f, 0.39f}, {0.07f, -0.39f}, {0.07f, -0.4f}, {0.01f, -0.5f}};
    constexpr Point kPostOfN[]{{0.01f, 0.5f}, {0.09f, 0.4f}, {0.09f, 0.39f}, {0.09f, -0.39f}, {0.09f, -0.4f}, {0.01f, -0.5f}};
    constexpr Point kPostOfI[]{{0.01f, 0.6f}, {0.07f, 0.5f}, {0.07f, 0.49f}, {0.07f, -0.34f}, {0.07f, -0.35f}, {0.01f, -0.4f}};
    ModelSet<LogoPart>& logo = models.logo;
    MeshBuilder builder;
    const auto build_stroke = [&](std::span<const Point> line, float scale) {
        builder.begin();
        builder.add_spin_surface({line, kUpwards, kDownwards}, segments(8, 16), kMetal, scale);
        return builder.finish_lit(light);
    };
    logo[LogoPart::SlantedStroke] = build_stroke(kStroke, 0.1f);
    logo[LogoPart::PostOfN] = build_stroke(kPostOfN, 0.08f);
    logo[LogoPart::PostOfI] = build_stroke(kPostOfI, 0.1f);

    std::array<Point, 6> pentagon;                      // the section of the ring; the last point closes it
    for (size_t i = 0; i < pentagon.size(); ++i) {
        const float angle = float(i) * -1.2566371f;
        pentagon[i] = {float(engine::cosine(angle) * 0.0007f) + 0.0035f, float(engine::sine(angle) * 0.0007f)};
    }
    builder.begin();
    builder.add_spin_surface({pentagon, kOutwards, kOutwards}, segments(18, 26), kMetal, 10);
    logo[LogoPart::RingOfO] = builder.finish_lit(light);

    constexpr float kDiscRadius = 0.023f, kHalfThickness = 0.002875f, kLetterRadius = pixel(15.5f);
    constexpr Point kDiscRim[]{{kDiscRadius, kHalfThickness}, {kDiscRadius, -kHalfThickness}};
    builder.begin();
    builder.add_spin_surface({kDiscRim, kOutwards, kOutwards}, 16, colour_at(80, 1), 1);
    builder.add_circle_up(16, {0, kHalfThickness, 0}, kDiscRadius, pixel(80), pixel(16), kLetterRadius);
    builder.add_circle_down(16, {0, -kHalfThickness, 0}, kDiscRadius, pixel(80), pixel(48), kLetterRadius);
    logo[LogoPart::LetterDisc] = builder.finish_lit(light);

    logo[LogoPart::Cube] = build_sign({0.04f, 0.04f, pixels(0.5f, 255.5f, 0.5f, 255.5f), 0.005f, Sign::Solid, 0.001f});
    logo[LogoPart::Cube].light(light);

    builder.begin();
    if (edition == "greenstreet-en") builder.add_rectangle_up({-0.003f, 0.0001f, -0.0004f}, 0.006f, 0.0008f, pixels(128.5f, 255.5f, 144.5f, 159.5f));
    else builder.add_rectangle_up({-0.002f, 0.0001f, -0.001f}, 0.004f, 0.002f, pixels(128.5f, 255.5f, 144.5f, 207.5f));
    logo[LogoPart::BrandPicture] = builder.finish_lit(light);
}

// 0x4207c0
void build_menu_buttons(Models& models, const Light& light) {
    constexpr float kWide = 0.006f, kNarrow = 0.002f, kHalfDepth = 0.001f, kBevel = 0.0002f;
    struct Button { MenuButton button; float half_width; Texture picture; };
    // The main menu and the options have a picture of their own each, hence the same places twice.
    constexpr Button kButtons[]{
        {MenuButton::NewGame, kWide, pixels(128.5f, 255.5f, 0.5f, 23.5f)},
        {MenuButton::OptionsTitle, kWide, pixels(128.5f, 255.5f, 24.5f, 47.5f)},
        {MenuButton::HighScores, kWide, pixels(128.5f, 255.5f, 48.5f, 71.5f)},
        {MenuButton::Information, kWide, pixels(128.5f, 255.5f, 72.5f, 95.5f)},
        {MenuButton::SetControlsUnused, kWide, pixels(128.5f, 255.5f, 96.5f, 119.5f)},
        {MenuButton::Exit, kWide, pixels(128.5f, 255.5f, 120.5f, 143.5f)},
        {MenuButton::GameSpeed, kWide, pixels(0.5f, 127.5f, 64.5f, 87.5f)},
        {MenuButton::SoundVolume, kWide, pixels(0.5f, 127.5f, 88.5f, 111.5f)},
        {MenuButton::MusicVolume, kWide, pixels(0.5f, 127.5f, 112.5f, 135.5f)},
        {MenuButton::Speech, kWide, pixels(128.5f, 255.5f, 120.5f, 143.5f)},
        {MenuButton::SetControls, kWide, pixels(128.5f, 255.5f, 96.5f, 119.5f)},
        {MenuButton::Return, kWide, pixels(0.5f, 127.5f, 136.5f, 159.5f)},
        {MenuButton::SpeechOn, kNarrow, pixels(128.5f, 167.5f, 48.5f, 71.5f)},
        {MenuButton::SpeechOff, kNarrow, pixels(168.5f, 207.5f, 48.5f, 71.5f)},
    };
    MeshBuilder builder;
    for (const Button& b : kButtons) {
        builder.begin();
        builder.add_menu_button({0, 0, 0}, b.half_width, kHalfDepth, kBevel, b.picture);
        models.menu_buttons[b.button] = builder.finish_lit(light);
    }

    constexpr Point kRail[]{                            // a thin rod with a knob at both ends
        {0.001f, 0.5f}, {0.05f, 0.45f}, {0.05f, 0.44f}, {0.025f, 0.43f}, {0.025f, 0.42f},
        {0.025f, -0.42f}, {0.025f, -0.43f}, {0.05f, -0.44f}, {0.05f, -0.45f}, {0.001f, -0.5f},
    };
    builder.begin();
    builder.add_spin_surface({kRail, kUpwards, kDownwards}, 16, colour_at(0.5f, 64.5f), 0.08f);
    models.slider_rail = builder.finish_lit(light);
}

// ---- the surroundings of the field ----

void add_quad(engine::Mesh& mesh, int a, int b, int c, int d) {
    mesh.polygons.push_back({{uint16_t(a), uint16_t(b), uint16_t(c), uint16_t(d)}, 4});
}

// 0x41dfe0, first half: four lines of corners from near to far, two for the left side and two for the right one. The near
// and the far side of the frame are single quads between them.
engine::Mesh build_border() {
    constexpr int kRows = 19;
    constexpr float kHeight = 0.008f, kShade = 0.8f, kRowDepth = 0.0125f, kTextureStep = 0.25f;
    struct Line { float x, u; };
    constexpr Line kLines[]{{0.3874f, 0.75f}, {0.4001f, 1.0f}, {0.59900004f, 5.0f}, {0.6126f, 5.25f}};
    engine::Mesh mesh;
    for (const Line& line : kLines) {
        float z = 0.38750002f, v = 0.75f;
        for (int row = 0; row < kRows; ++row, z += kRowDepth, v += kTextureStep) mesh.vertices.push_back({{line.x, kHeight, z}, line.u, v, kShade});
    }
    const auto corner = [](int line, int row) { return line * kRows + row; };
    const auto add_between = [&](int line, int row) { add_quad(mesh, corner(line, row), corner(line, row + 1), corner(line + 1, row + 1), corner(line + 1, row)); };
    for (const int line : {0, 2})
        for (int row = 0; row + 1 < kRows; ++row) add_between(line, row);
    add_between(1, 0);
    add_between(1, kRows - 2);
    return mesh;
}

// 0x41dfe0, second half: the moving picture below the field, bright near and dark far away, with a hole for the field.
constexpr float kBackgroundRepeats = 9.6f;              // of the picture, from the near to the far edge
engine::Mesh build_background() {
    constexpr float kHeight = -0.04f, kDepth = 1.2f;
    engine::Mesh mesh;
    mesh.vertices = {
        {{0, kHeight, 0}, 0, 0, 1}, {{0, kHeight, kDepth}, 0, kBackgroundRepeats, 0},
        {{1, kHeight, kDepth}, 8, kBackgroundRepeats, 0}, {{1, kHeight, 0}, 8, 0, 1},
    };
    mesh.vertices.resize(8, {{0, kHeight, 0}, 0, 0, 0});
    add_quad(mesh, 0, 1, 5, 4);
    add_quad(mesh, 5, 1, 2, 6);
    add_quad(mesh, 7, 6, 2, 3);
    add_quad(mesh, 0, 4, 7, 3);
    return mesh;
}

// 0x420b70
engine::Mesh build_ball_shadow(const Light& light) {
    constexpr int kCorners = 14;
    constexpr float kRadius = 0.005f, kHeight = 0.0009f, kAngleBetween = 0.44879895f;
    const float floor_shade = (light.ambient - light.direction.y) * 0.9f;
    engine::Mesh mesh;
    for (int i = 0; i < kCorners; ++i) {
        const float angle = float(i) * kAngleBetween;
        mesh.vertices.push_back({{float(engine::cosine(angle) * kRadius), kHeight, float(engine::sine(angle) * kRadius)}, 0, 0, floor_shade * 0.5f});
    }
    for (int i = 0; i + 1 < kCorners / 2; ++i) add_quad(mesh, i + 1, i, kCorners - 1 - i, kCorners - 2 - i);
    return mesh;
}
} // namespace

Models build_models(const Light& light, bool high_quality, std::string_view edition) {
    const Quality quality{high_quality};
    Models models;
    models.border = build_border();
    models.background = build_background();
    build_logo(models, light, quality, edition);
    build_menu_buttons(models, light);
    build_player(models, light, quality);
    build_trail_posts(models, light, quality);
    models.mine = build_mine(quality);
    build_chaser(models, light, quality);
    build_digger(models, light, quality);
    build_balls(models, quality);
    build_bonuses(models, quality);
    build_bonus_labels(models);
    build_banners(models, light, edition);
    models.ball_shadow = build_ball_shadow(light);
    return models;
}

// 0x41df70
void scroll_background(Models& models, uint32_t step_ms) {
    auto& corners = models.background.vertices;
    auto &near_left = corners[0], &far_left = corners[1], &far_right = corners[2], &near_right = corners[3];
    near_left.v += float(step_ms) * 0.0001f;
    if (near_left.v > 1) near_left.v -= 1;
    near_right.v = near_left.v;
    far_left.v = far_right.v = near_left.v + kBackgroundRepeats;
}

// 0x41ebf0
void spin_player_rotor(Game& game, float angle) {
    float& rotor_angle = game.world.player.rotor_angle;
    rotor_angle -= angle;
    if (rotor_angle < 0) rotor_angle += 6.2831855f;
    Model& rotor = game.models.player_rotor;
    rotor.turn_y(rotor_angle);
    rotor.light(game.canvas.light());
}
} // namespace airxonix::game
