// The running game as the presentation sees it: a copy of what matters, taken after every picture.
#include "presentation/snapshot.h"
#include <algorithm>
#include "game/custom_round.h"
#include "game/game.h"

namespace airxonix {
namespace {
constexpr float kBallHeight = 0.005f, kLabelHidden = 0.11f;
constexpr float kSubStepMs = 2;                        // ball and mine velocities are cells per sub-step

Screen screen_of(const game::Game& g, const game::Shown& shown) {
    if (!shown.screen) return Screen::Unknown;
    switch (*shown.screen) {
    case FlowScreen::MainMenu: return shown.closing ? Screen::Closing : Screen::MainMenu;
    case FlowScreen::Options: return Screen::Options;
    case FlowScreen::Controls: return Screen::Controls;
    case FlowScreen::GameSelect: return Screen::GameSelect;
    case FlowScreen::SaveGame: return Screen::SaveGame;
    case FlowScreen::LoadGame: return Screen::LoadGame;
    case FlowScreen::HighScores: return Screen::HighScores;
    case FlowScreen::HelpRules: case FlowScreen::HelpObjects: return Screen::Help;
    case FlowScreen::LevelTitle: case FlowScreen::LevelTitlePlain: case FlowScreen::LevelStart: return Screen::Intro;
    case FlowScreen::Play: return Screen::Play;
    case FlowScreen::LifeLost: return g.world.lives == 0 ? Screen::GameOver : Screen::Death;
    case FlowScreen::LevelClear: return Screen::LevelClear;
    case FlowScreen::ModeComplete: return Screen::ModeComplete;
    case FlowScreen::Pause: return Screen::Pause;
    case FlowScreen::GameMenu: return Screen::GameMenu;
    }
    return Screen::Unknown;
}
void copy_field(GameState& s, const game::World& w) {
    std::copy_n(w.field.begin(), s.field.size(), s.field.begin());
    s.rising_heights = w.rising_heights;
    s.fill_value = w.current_fill_value; s.filled_cells = int(w.filled_cells);
    s.initial_filled_cells = int(w.initial_filled_cells); s.required_cells = int(w.required_cells);
    s.trail_count = std::min(w.trail.length, kTrailCapacity);
    std::copy_n(w.trail.cells.begin(), s.trail_count, s.trail.begin());
}
void copy_player(GameState& s, const game::World& w) {
    const game::Player& p = w.player;
    s.player = {{p.from_x, p.from_z}, {p.to_x, p.to_z}, p.cell_remainder, p.speed, p.speed_limit, p.position, p.rotor_angle, p.lamp_orbit_angle, p.lamp_orbit_radius,
                w.trail.active, w.trail.hit, {int(w.trail.hit_x), int(w.trail.hit_z)}};
}
void copy_enemies(GameState& s, const game::World& w) {
    const float to_units = kCellSize / kSubStepMs * s.enemy_speed_factor;
    s.ball_count = w.ball_count;
    for (uint32_t i = 0; i < s.ball_count; ++i) {
        const Ball& b = w.balls[i];
        s.balls[i] = {b.kind, {b.world_x, kBallHeight, b.world_z}, b.velocity_x * to_units, b.velocity_z * to_units};
    }
    s.mine_count = w.mine_count;
    for (uint32_t i = 0; i < s.mine_count; ++i) {
        const Mine& m = w.mines[i];
        s.mines[i] = {{m.world_x, m.drop_height, m.world_z}, m.velocity_x * to_units, m.velocity_z * to_units};
    }
    if (const game::Digger& d = w.digger; d.speed != 0) s.digger = {true, {d.x, kFilledHeight, d.z}, d.velocity_x * s.enemy_speed_factor, d.velocity_z * s.enemy_speed_factor};
    if (const game::Chaser& c = w.chaser; c.speed * c.direction_sign != 0) {
        const float speed = c.speed * c.direction_sign;
        s.chaser = {true, c.position, c.direction_x * speed, c.direction_z * speed};
    }
}
void copy_bonuses(GameState& s, const game::World& w) {
    for (size_t i = 0; i < w.bonuses.size(); ++i) {
        const Bonus& b = w.bonuses[i];
        s.bonuses[i] = {b.delay_ms < 1, b.delay_ms, {b.cell_x, b.cell_z}, {b.world_x, b.height, b.world_z}};
    }
    for (size_t i = 0; i < w.labels.size(); ++i) s.labels[i] = {w.labels[i].height < kLabelHidden, {w.labels[i].x, w.labels[i].height, w.labels[i].z}};
}
} // namespace

std::shared_ptr<const GameState> observe(const game::Game& g) {
    auto state = std::make_shared<GameState>();
    GameState& s = *state;
    const game::World& w = g.world;
    const game::Shown shown = g.shown();
    s.screen = screen_of(g, shown);
    s.menu_line = shown.line; s.takes_keys = shown.takes_keys; s.entering_name = shown.entering_name;
    s.custom_level = game::custom_level_of(g) != nullptr;
    s.mode = g.progress.mode; s.level = int(w.level_number); s.levels_in_mode = int(w.levels_in_mode);
    s.lives = w.lives; s.score = w.score; s.percent = int(w.percent);
    s.round_start_lives = w.round_start_lives; s.round_start_score = w.round_start_score;
    s.time_left_ms = w.time_left_ms; s.step_ms = int(w.step_ms);
    s.speed_factor = w.speed_factor; s.enemy_speed_factor = w.enemy_speed_factor;
    s.brightness = g.canvas.brightness;
    s.camera_sways = w.camera.sway_amplitude != 0; s.camera_pulls_back = w.camera.pull_back_rate != 0;
    s.camera = w.camera.position;
    s.burst_time_left_ms = w.effects.burst_time_left_ms; s.burst_colour = w.effects.burst_colour;
    s.wants_forward = w.input.forward; s.wants_backward = w.input.backward; s.wants_left = w.input.left; s.wants_right = w.input.right;
    if (!in_level(s.screen)) return state;
    s.died = s.screen == Screen::Play && w.player.died;
    s.time_over = s.died && s.time_left_ms <= 0;
    copy_field(s, w); copy_player(s, w); copy_enemies(s, w); copy_bonuses(s, w);
    return state;
}
} // namespace airxonix
