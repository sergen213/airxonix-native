// What lives on the field, drawn the same way in all screens of a level. In the original every one of the eight screens has its
// own copy of these loops: play_level, run_pause, run_game_menu, run_life_lost, run_level_clear, run_mode_complete,
// run_level_start, show_level_title.
#include <bit>
#include "game/game.h"

namespace airxonix::game {
using engine::Matrix;
using engine::Site;

namespace {
constexpr float kBallHeight = 0.005f;           // of the centre above the floor
constexpr float kMineHeight = 0.013f;           // above the point where it stands
constexpr float kBonusHeight = 0.007f;
constexpr float kWaitingBonusHeight = 0.105f;   // where a bonus begins to fall
constexpr float kDiggerHeight = 0.005f;

Vector ball_place(const Ball& ball) { return {ball.world_x, kBallHeight, ball.world_z}; }
Vector mine_place(const Mine& mine) { return {mine.world_x, mine.drop_height + kMineHeight, mine.world_z}; }
std::span<const Ball> balls_of(const World& world) { return std::span(world.balls).first(world.ball_count); }
std::span<const Mine> mines_of(const World& world) { return std::span(world.mines).first(world.mine_count); }
} // namespace

void draw_bonuses(Game& game, Hidden waiting) {
    for (size_t i = 0; i < game.world.bonuses.size(); i++) {
        const Bonus& bonus = game.world.bonuses[i];
        if (waiting == Hidden::Skip && bonus.height == kWaitingBonusHeight) continue;
        game.canvas.draw(Site(DrawSite::Bonus), game.models.bonuses[i], {bonus.world_x, bonus.height + kBonusHeight, bonus.world_z});
    }
}

void draw_mines(Game& game) {
    for (const Mine& mine : mines_of(game.world)) game.canvas.draw(Site(DrawSite::Mine), game.models.mine, mine_place(mine));
}

// Balls of one kind share a model, which is turned anew for each of them: from its attitude at the last bounce it has rolled
// on in the direction it moves.
void draw_balls(Game& game) {
    for (const Ball& ball : balls_of(game.world)) {
        Matrix attitude = std::bit_cast<Matrix>(ball.rotation);
        attitude.rotate_y(-ball.heading);
        attitude.rotate_z(ball.roll_angle);
        attitude.rotate_y(ball.heading);
        engine::Model& model = game.models.balls[size_t(ball.kind)];
        model.transform(attitude, game.canvas.light());
        game.canvas.draw(Site(DrawSite::Ball), model, ball_place(ball));
    }
}

void draw_glints(Game& game, bool with_mines) {
    if (!game.high_quality) return;
    constexpr float kOnBall = 0.0055f, kOnMine = 0.003f;    // sizes
    game.canvas.set_additive(true);
    game.canvas.set_glint_camera(game.world.camera.position);   // the original forgets that the camera may be pulled back
    for (const Ball& ball : balls_of(game.world)) game.canvas.draw_glint(Site(DrawSite::Glint), ball_place(ball), kOnBall);
    if (with_mines)
        for (const Mine& mine : mines_of(game.world)) game.canvas.draw_glint(Site(DrawSite::Glint), mine_place(mine), kOnMine);
    game.canvas.set_additive(false);
}

void draw_ball_shadows(Game& game) {
    game.canvas.set_page(engine::Page::Floor);
    const Vector& light = game.canvas.light().direction;
    for (const Ball& ball : balls_of(game.world)) draw_ball_shadow(game, light.x * kBallHeight + ball.world_x, light.z * kBallHeight + ball.world_z);
}

// In the pause and in the menu of a level the trail does not burn, but new posts still sink to their place.
void draw_standing_trail(Game& game, uint32_t step_ms) {
    constexpr uint8_t kSettled = 100;           // ms
    constexpr float kTrailCellCentre = 0.40156f;// not quite kFirstCellCentre
    Trail& trail = game.world.trail;
    for (TrailCell& cell : std::span(trail.cells).first(trail.length)) {
        cell.age_ms = std::min(uint8_t(cell.age_ms + step_ms), kSettled);
        const Vector at{float(cell.cell_x) * kCellSize + kTrailCellCentre, kFilledHeight - float(cell.age_ms) * 0.00008f, float(cell.cell_z) * kCellSize + kTrailCellCentre};
        game.canvas.draw(Site(DrawSite::TrailPost), game.models.trail_post, at);
    }
}

// Chaser and digger as the last step left them.
void draw_standing_roamers(Game& game) {
    if (const Chaser& chaser = game.world.chaser; chaser.speed != 0) {
        const Vector& at = chaser.position;
        const float dome_y = float(engine::cosine(chaser.pulse_phase) * 0.001f) + at.y + 0.0017f;
        game.canvas.draw(Site(DrawSite::ChaserBody), game.models.chaser, at);
        game.canvas.draw(Site(DrawSite::ChaserDome), game.models.chaser_dome, {at.x, dome_y, at.z});
    }
    if (const Digger& digger = game.world.digger; digger.speed != 0) {
        const Vector at{digger.x, kDiggerHeight, digger.z};
        game.canvas.draw(Site(DrawSite::DiggerBody), game.models.digger_body, at);
        game.canvas.draw(Site(DrawSite::DiggerSpikes), game.models.digger_spikes, at);
    }
}
} // namespace airxonix::game
