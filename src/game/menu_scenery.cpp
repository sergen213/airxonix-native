// The moving picture behind the main menu and the options: ground and sky, the word XONIX, and the things that circle around it.
#include <algorithm>
#include "game/game.h"

namespace airxonix::game {
using engine::Canvas;
using engine::Light;
using engine::LitVertex;
using engine::Matrix;
using engine::Model;
using engine::Page;

namespace {
constexpr float kTurn = 6.2831855f, kHalfTurn = 3.1415927f, kQuarterTurn = 1.5707964f, kEighthTurn = 0.7853982f;
constexpr float kStepsPerRadian = 325.9493f;    // 2048 / 2 pi

Light title_light(float strength, float ambient) { return engine::make_light(kEighthTurn, -kEighthTurn, strength, ambient); }

float advance_phase(float phase, uint32_t elapsed_ms, float per_ms) {
    phase = float(elapsed_ms) * per_ms + phase;
    return phase > kTurn ? phase - kTurn : phase;
}

// The word stands upright around the origin and sways as one body.
class Title {
public:
    Title(Game& game, float yaw, float pitch)
        : game_(game), yaw_steps_(engine::truncate(yaw * kStepsPerRadian)), pitch_steps_(engine::truncate(pitch * kStepsPerRadian)), pitch_(pitch),
          cosine_yaw_(float(engine::cosine(yaw))), sine_yaw_(float(engine::sine(yaw))), cosine_pitch_(float(engine::cosine(pitch))), sine_pitch_(float(engine::sine(pitch))) {}

    void draw_letters() {
        Model& stroke = part(LogoPart::SlantedStroke);
        pose(stroke, rolled(-256));
        draw_on_line(stroke, -0.2f);            // X
        draw_on_line(stroke, 0.2f);             // X
        pose(stroke, rolled(256));
        draw_on_line(stroke, -0.2f);
        draw_on_line(stroke, 0.2f);
        draw_on_line(stroke, 0.015f);           // N

        Model& ring = part(LogoPart::RingOfO);
        Matrix upright;                         // the ring was built lying; its quarter turn goes into the same rotation as the pitch
        upright.rotate_x(engine::truncate(pitch_ * kStepsPerRadian - 512.0f));
        upright.rotate_y(yaw_steps_);
        ring.transform(upright, game_.canvas.light());
        draw_on_line(ring, -0.1f);

        Model& post = part(LogoPart::PostOfN);
        pose(post, {});
        draw_on_line(post, -0.016f);
        draw_on_line(post, 0.046f);

        Model& i = part(LogoPart::PostOfI);
        pose(i, {});
        draw_on_line(i, 0.11f);
    }

    // The two discs with the letters A and R that run around the head of the I, opposite each other.
    void draw_letter_discs(int turn) {
        constexpr float kRadius = 0.04f;
        const auto [sine, cosine] = engine::sine_cosine(turn);
        draw_letter_disc(turn, 0.11f + cosine * kRadius, sine * kRadius);
        draw_letter_disc(turn + 1024, 0.11f - cosine * kRadius, -(sine * kRadius));
    }

    void draw_ball_in_the_o(int turn) {
        Matrix matrix;
        matrix.rotate_x(turn * 2);
        matrix.rotate_z(turn);
        sway(matrix);
        matrix.scale = 3;
        Model& ball = game_.models.balls[size_t(BallKind::HardFirst)];
        ball.transform(matrix, game_.canvas.light());
        draw_on_line(ball, -0.1f);
    }

    void draw_mine_above_the_i(int turn) {
        constexpr float kAlong = 0.11f, kAbove = 0.07f;
        Matrix matrix;
        matrix.rotate_y(-turn);
        sway(matrix);
        matrix.scale = 3.5f;
        Model& mine = game_.models.mine;
        mine.transform(matrix, game_.canvas.light());
        draw(mine, {cosine_yaw_ * kAlong - sine_pitch_ * sine_yaw_ * kAbove, cosine_pitch_ * kAbove, sine_pitch_ * cosine_yaw_ * kAbove + sine_yaw_ * kAlong});
    }

private:
    Model& part(LogoPart p) { return game_.models.logo[p]; }
    static Matrix rolled(int angle) {
        Matrix matrix;
        matrix.rotate_z(angle);
        return matrix;
    }
    void sway(Matrix& matrix) const {
        matrix.rotate_x(pitch_steps_);
        matrix.rotate_y(yaw_steps_);
    }
    void pose(Model& model, Matrix matrix) {
        sway(matrix);
        model.transform(matrix, game_.canvas.light());
    }
    void draw(const Model& model, Vector at) { game_.canvas.draw(engine::Site(DrawSite::MenuTitle), model, at); }
    void draw_on_line(const Model& model, float along) { draw(model, {cosine_yaw_ * along, 0, sine_yaw_ * along}); }

    // `along` the word from its middle, `depth` in front of and behind it.
    void draw_letter_disc(int turn, float along, float depth) {
        constexpr float kAbove = 0.05f;
        Matrix matrix;
        matrix.rotate_x(512);
        matrix.rotate_y(turn);
        Model& disc = part(LogoPart::LetterDisc);
        pose(disc, matrix);
        const float swayed_depth = depth * cosine_pitch_ + sine_pitch_ * kAbove;
        draw(disc, {along * cosine_yaw_ - swayed_depth * sine_yaw_, cosine_pitch_ * kAbove - depth * sine_pitch_, swayed_depth * cosine_yaw_ + along * sine_yaw_});
    }

    Game& game_;
    int yaw_steps_, pitch_steps_;
    float pitch_;
    float cosine_yaw_, sine_yaw_, cosine_pitch_, sine_pitch_;
};

constexpr float kBelowTitle = -0.15f;           // height of what circles below the word

void draw_mine_below_title(Game& game, float swing_phase) {
    Matrix matrix;
    matrix.rotate_z(engine::truncate(swing_phase * 3183.0989f));    // ten turns while the title swings once
    matrix.rotate_x(-500);
    Model& mine = game.models.mine;
    mine.transform(matrix, game.canvas.light());
    const float angle = swing_phase + swing_phase;
    const float x = float(engine::cosine(angle) * 0.03f), z = float(engine::sine(angle) * 0.03f) - 0.25f;
    game.canvas.draw(engine::Site(DrawSite::MenuTitle), mine, {x, kBelowTitle, z});
}

// Four bonuses on a flat ellipse, a quarter turn apart.
void draw_bonuses_below_title(Game& game, float swing_phase) {
    const int turn = engine::truncate(swing_phase * 9549.296f);     // thirty turns while the title swings once
    const auto draw = [&](BonusKind kind, const Matrix& matrix, float angle) {
        Model& bonus = game.models.bonuses[size_t(kind)];
        bonus.transform(matrix, game.canvas.light());
        const float x = float(engine::cosine(angle) * 0.14f), z = float(engine::sine(angle) * 0.07f) - 0.15f;
        game.canvas.draw(engine::Site(DrawSite::MenuTitle), bonus, {x, kBelowTitle, z});
    };
    Matrix coin;
    coin.rotate_z(turn);
    coin.rotate_x(500);
    draw(BonusKind::Score, coin, swing_phase * -3.0f);
    draw(BonusKind::Time, coin, kQuarterTurn - swing_phase * 3.0f);
    draw(BonusKind::Slow, coin, 4.712389f /* three quarters */ - swing_phase * 3.0f);
    Matrix heart;
    heart.rotate_y(turn);
    draw(BonusKind::Life, heart, kHalfTurn - swing_phase * 3.0f);
}

constexpr float kGroundRepeats = 8, kSkyRepeats = 4;    // of the pictures between the viewer and the horizon

void shift_pictures(engine::Mesh& plane, float near_v, float repeats, std::array<int, 2> shifted, std::array<int, 2> opposite) {
    for (int corner : shifted) plane.vertices[size_t(corner)].v = near_v;
    for (int corner : opposite) plane.vertices[size_t(corner)].v = near_v + repeats;
}
} // namespace

// 0x412f60
void init_menu_backdrop(Game& game) {
    MenuScenery& menu = game.menu;
    menu.rolls_in = (game.clock.now() >> 8 & 1) != 0;
    // Corners: near left, far left, far right, near right for the ground; the sky begins at the far side. It gets dark far away.
    menu.ground.vertices = {{{0, 0, 0}, 0, 0, 1}, {{0, 0, 1}, 0, kGroundRepeats, 0}, {{2, 0, 1}, 16, kGroundRepeats, 0}, {{2, 0, 0}, 16, 0, 1}};
    menu.sky.vertices = {{{0, 0, 1}, 0, 0, 0}, {{0, 0.5f, 0}, 0, 1, 1}, {{2, 0.5f, 0}, 4, 1, 1}, {{2, 0, 1}, 4, 0, 0}};
    menu.ground.polygons = menu.sky.polygons = {{.corners = {0, 1, 2, 3}, .count = 4}};
}

// 0x40e6f0
uint32_t measure_menu_frame(Game& game) {
    constexpr uint32_t kLongestFrame = 100;
    MenuScenery& menu = game.menu;
    const uint32_t now = game.clock.now();
    menu.frame_ms = std::min(now - menu.frame_began, kLongestFrame);
    menu.frame_began = now;
    return menu.frame_ms;
}

// 0x411200
void draw_menu_backdrop(Game& game, uint32_t elapsed_ms) {
    MenuScenery& menu = game.menu;
    Canvas& canvas = game.canvas;
    const float elapsed = float(elapsed_ms);
    menu.arrival = std::min(elapsed * menu.drift + menu.arrival, 0.0f);
    menu.camera_roll = engine::truncate(float(menu.rolls_in) * menu.arrival * float(engine::kFullTurn));
    canvas.set_camera({}, 0, 0, menu.camera_roll);

    float ground_v = elapsed * 0.0003f + menu.ground.vertices[0].v;
    if (ground_v > 1) ground_v -= 1;
    shift_pictures(menu.ground, ground_v, kGroundRepeats, {0, 3}, {1, 2});
    float sky_v = menu.sky.vertices[0].v - elapsed * 0.0001f;
    if (sky_v < 0) sky_v += 1;
    shift_pictures(menu.sky, sky_v, kSkyRepeats, {0, 3}, {1, 2});

    constexpr Vector kPlace{-1, -0.05f, -0.05f};
    canvas.set_page(Page::Floor);
    canvas.draw(engine::Site(DrawSite::MenuGround), menu.ground, kPlace);
    canvas.set_page(Page::Background);
    canvas.draw(engine::Site(DrawSite::MenuSky), menu.sky, kPlace);
    canvas.draw_screen_border();
}

// 0x411370
void draw_menu_title(Game& game, uint32_t elapsed_ms) {
    MenuScenery& menu = game.menu;
    Canvas& canvas = game.canvas;
    menu.title_yaw_phase = advance_phase(menu.title_yaw_phase, elapsed_ms, 0.001f);
    menu.title_pitch_phase = advance_phase(menu.title_pitch_phase, elapsed_ms, 0.0015f);
    menu.swing_phase = advance_phase(menu.swing_phase, elapsed_ms, 0.0002f);
    // How far the word sways grows and shrinks slowly.
    const float swing = float(engine::cosine(menu.swing_phase) + 1.0f) * 0.25f;
    const float half_yaw = float(engine::cosine(menu.title_yaw_phase) * swing);
    Title title(game, half_yaw + half_yaw, float(engine::sine(menu.title_pitch_phase) * swing));

    canvas.set_camera({0, -0.13f, menu.arrival - 0.3f}, 0, 0, menu.camera_roll);
    canvas.set_light(title_light(0.7f, 0.3f));
    title.draw_letters();

    canvas.set_additive(true);
    menu.title_turn = (menu.title_turn + int(elapsed_ms)) & engine::kAngleMask;
    title.draw_letter_discs(menu.title_turn);
    title.draw_ball_in_the_o(menu.title_turn);
    title.draw_mine_above_the_i(menu.title_turn);
    draw_mine_below_title(game, menu.swing_phase);
    canvas.set_light(title_light(0.5f, 0.2f));
    draw_bonuses_below_title(game, menu.swing_phase);
    canvas.set_light(title_light(0.7f, 0.3f));
    canvas.set_page(Page::Atlas);
    canvas.set_additive(false);

    if (!game.data->has_brand_picture) return;
    Matrix facing;
    facing.rotate_x(-512);
    Model& brand = game.models.logo[LogoPart::BrandPicture];
    brand.transform(facing, canvas.light());
    canvas.draw(engine::Site(DrawSite::BrandPicture), brand, {0.0079f, -0.1365f, -0.29f});
}
} // namespace airxonix::game
