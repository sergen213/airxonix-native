// The start of a game and of a level, the length of a step, and the counting of the filled cells.
#include <algorithm>
#include "game/custom_round.h"
#include "game/game.h"

namespace airxonix::game {
namespace {
constexpr int kCameraPitch = -302;
constexpr uint32_t kInnerCells = kFieldCells * kFieldCells;

void fill_border(World& world) {
    world.field.fill(kOpenCell);
    for (int i = 0; i < kFieldCells; ++i) world.cell(i, 0) = world.cell(i, kFieldCells - 1) = world.cell(0, i) = world.cell(kFieldCells - 1, i) = kFilledCell;
    std::ranges::fill(std::span(world.field).subspan(kInnerCells), kFilledCell); // the two rows behind the field
}

// As in the original: a rectangle that begins left of or before the field is not built at all, and one that reaches over the
// right edge goes on at the left edge, one row further.
void fill_rectangle(World& world, int centre_x, int centre_z, int half_size) {
    const int begin_x = centre_x - half_size, begin_z = centre_z - half_size;
    if (begin_x < 0 || begin_z < 0) return;
    for (int z = begin_z; z < centre_z + half_size; ++z)
        for (int x = begin_x; x < centre_x + half_size; ++x)
            if (const int cell = z * kFieldCells + x; cell < int(kInnerCells)) world.field[size_t(cell)] = kFilledCell;
}
void fill_circle(World& world, int centre_x, int centre_z, int radius) {
    for (int z = 1; z < kFieldCells - 1; ++z)
        for (int x = 1; x < kFieldCells - 1; ++x)
            if ((centre_z - z) * (centre_z - z) + (centre_x - x) * (centre_x - x) < radius * radius) world.cell(x, z) = kFilledCell;
}
void build_field(World& world, const LevelRecord& level) {
    fill_border(world);
    for (size_t i = 0; i < std::size(level.obstacle_shape); ++i) {
        const int x = level.obstacle_centre_x[i], z = level.obstacle_centre_z[i], size = level.obstacle_half_size[i];
        if (ObstacleShape(level.obstacle_shape[i]) == ObstacleShape::Rectangle) fill_rectangle(world, x, z, size);
        if (ObstacleShape(level.obstacle_shape[i]) == ObstacleShape::Circle) fill_circle(world, x, z, size);
    }
}

// Balls start where there is room. A custom level that names a place for every ball may have none, so then they are first
// placed on an empty field.
void place_level_balls(Game& game, const LevelRecord& level, const CustomLevel* custom) {
    World& world = game.world;
    const float speed = float(level.ball_speed) * 0.001f;
    if (custom && custom->ball_starts.size() == size_t(level.soft_ball_count + level.hard_ball_count)) {
        const auto field = world.field;
        world.field.fill(kOpenCell);
        place_balls(game, level.soft_ball_count, level.hard_ball_count, speed);
        world.field = field;
    } else {
        place_balls(game, level.soft_ball_count, level.hard_ball_count, speed);
    }
    if (custom) place_custom_balls(game, *custom);
}

// More and faster enemies make every cell worth more.
float value_of_a_cell(const LevelRecord& level, float speed_factor) {
    const float enemies = float(level.mine_count * level.mine_speed) * 0.7f + float(level.hard_ball_count * level.ball_speed) * 1.5f
                        + float(level.chaser_speed + level.digger_speed) * 3.0f + float(level.soft_ball_count * level.ball_speed) + 10.0f;
    return enemies * speed_factor * speed_factor * 0.05f;
}
} // namespace

// 0x4170c0
void start_game(Game& game, float speed_factor, uint32_t level_count) {
    World& world = game.world;
    hide_bonus_labels(game);
    world.speed_factor = speed_factor;
    world.levels_in_mode = level_count;
    world.level_number = 0;
    world.life_bonus_progress = 0;
    world.lives = 3;
    world.score = 0;
    world.level_time_seconds = 60;
    world.player.speed = 0.03f;
    world.camera.position = {0.5f, 0.103f, 0.35f};
    world.camera.yaw = 0;
    world.camera.pitch = kCameraPitch;
    world.input.leave = world.input.pause = world.input.save = world.input.load = false;
    game.sound.set_listener(3.1415927f, 1.5f, 0.1f);
    game.sound.turn_listener(0, kCameraPitch, 0);
}

// 0x417190
void start_round(Game& game, const LevelRecord& level) {
    World& world = game.world;
    world.round_start_lives = world.lives;
    world.round_start_score = world.score;
    ++world.level_number;
    const CustomLevel* custom = custom_level_of(game);
    world.camera.pull_back = 0;
    world.camera.pull_back_rate = 0;
    world.camera.roll = 0;
    world.score_per_cell = value_of_a_cell(level, world.speed_factor);

    build_field(world, level);
    if (custom) fill_custom_cells(world, *custom);
    place_level_balls(game, level, custom);
    place_mines(game, level.mine_count, float(level.mine_speed) * 0.001f);

    const auto filled = uint32_t(kInnerCells - std::ranges::count(std::span(world.field).first(kInnerCells), kOpenCell));
    world.initial_filled_cells = world.filled_cells = filled;
    // Every enemy that needs room of its own lowers the demand.
    world.required_cells = kInnerCells - filled - uint32_t(100 * level.soft_ball_count + 120 * level.hard_ball_count + (level.digger_speed != 0 ? 100 : 0));
    world.time_left_ms = int(world.level_time_seconds << 10);
    if (custom) adjust_custom_round(world, *custom);
    world.enemy_speed_factor = 1;
    world.percent = 0;
    // Only two thirds of the crumbs of the last level are cleared away, a slip of the original.
    for (engine::Particle& crumb : std::span(world.effects.wall).first(64)) crumb.position.y = -1;

    Player& player = world.player;
    player.from_x = player.to_x = kFieldCells / 2;
    player.from_z = player.to_z = -2;
    player.cell_remainder = 0;
    player.died = false;
    player.rotor_turn = 0;
    player.lamp_orbit_angle = 0;
    world.trail.active = false;
    world.trail.length = 0;
    world.trail.hit = false;
    world.mine_tumble_angle = 0;
    world.bonus_spin = 0;
    world.input.leave = false;
    for (int kind = 0; kind < int(kBonusCount); ++kind) {
        respawn_bonus(game, kind);
        world.effects.bonus_ages[size_t(kind)] = 5000; // no sparks
    }
    reset_chaser(game, level.chaser_speed);
    place_digger(game, level.digger_speed);
    player.speed_limit = 0.03f;
    game.canvas.brightness = 1;
    world.camera.sway_amplitude = 0;
    world.camera.sway_roll = 0;
}

// 0x417a10
void compute_step_length(Game& game) {
    game.world.step_ms = uint32_t(engine::truncate(float(game.clock.mean_picture_ms()) * game.world.speed_factor));
}

// 0x417a40  Also moves the music to the side where the player is not.
void update_percent_and_score(Game& game) {
    World& world = game.world;
    const auto filled = uint32_t(std::ranges::count_if(std::span(world.field).first(kInnerCells), [](uint8_t cell) { return (cell & kFilledMask) != 0; }));
    const int gained = int(filled - world.filled_cells);
    world.filled_cells = filled;
    world.life_bonus_progress = std::max(world.life_bonus_progress + gained, 0);
    const uint64_t captured = filled < world.initial_filled_cells ? 0 : filled - world.initial_filled_cells;
    world.percent = uint32_t(captured * 100 / world.required_cells);
    // Broken cells cost what they have brought.
    world.score = std::max(engine::round_to_nearest(engine::add(float(gained) * world.score_per_cell, double(world.score))), 0);

    int& life_delay = world.bonuses[size_t(BonusKind::Life)].delay_ms;
    if (uint32_t(world.life_bonus_progress) > uint32_t(world.lives * 400)) {
        world.life_bonus_progress = 0;
        life_delay = std::min(life_delay, 1000);
    }
    const float to_the_right = (world.player.position.x - 0.5f) * 3.0f;
    game.sound.set_music_balance(to_the_right + 0.8f, 0.8f - to_the_right);
}
} // namespace airxonix::game
