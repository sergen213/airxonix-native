// The player: keys, the way from cell to cell, the trail behind the device, and what it runs into.
#include <algorithm>
#include "game/game.h"
#include "game/sounds.h"

namespace airxonix::game {
namespace {
constexpr uint32_t kFireStepMs = 17;                // the fire takes one cell of the trail in this time
constexpr uint8_t kPostGrownMs = 100;

enum Direction { kNone, kForward, kBackward, kLeft, kRight };

// ---- keys ----
bool is_held(const Game& game, uint32_t arrow, uint32_t own_key) { return game.keys.is_down(arrow) || game.keys.is_down(own_key); }

void leave_at_once(World& world) { world.input.leave = world.input.leave_confirmed = true; }

void read_control_keys(Game& game, uint32_t pressed) {
    if (!game.keys.is_down(engine::key::Control)) return;
    if (pressed == 'M') {
        game.sound.stop_music(0.001f);
        const int track = pick_next_music_track(game);
        game.sound.start_music(track, 0.0005f);
    }
    if (game.keys.is_down('Q')) leave_at_once(game.world);
    if (game.keys.is_down('R')) {
        game.progress.start_again = true;
        leave_at_once(game.world);
        game.progress.restarts_left = 5;
    }
}

// On the ground the device moves while a key is held. In the open field one press is enough and holds until the next.
void read_directions(Game& game, uint32_t pressed) {
    Input& input = game.world.input;
    const GameOptions& own = game.options;
    if (!game.world.trail.active) {
        input.forward = is_held(game, engine::key::Up, own.key_forward);
        input.backward = is_held(game, engine::key::Down, own.key_backward);
        input.left = is_held(game, engine::key::Left, own.key_left);
        input.right = is_held(game, engine::key::Right, own.key_right);
        return;
    }
    const auto turn_to = [&](bool Input::*direction, uint32_t arrow, uint32_t own_key) {
        if (pressed != arrow && pressed != own_key) return;
        input.forward = input.backward = input.left = input.right = false;
        input.*direction = true;
    };
    turn_to(&Input::forward, engine::key::Up, own.key_forward);
    turn_to(&Input::backward, engine::key::Down, own.key_backward);
    turn_to(&Input::left, engine::key::Left, own.key_left);
    turn_to(&Input::right, engine::key::Right, own.key_right);
}

// ---- movement ----
bool is_inside_border(int x, int z) { return x > 0 && x < kFieldCells - 1 && z > 0 && z < kFieldCells - 1; }

void take_off(Game& game) {
    World& world = game.world;
    world.trail.fire_timer = 0;
    world.trail.active = true;
    world.player.engine_voice = game.sound.start_loop(sounds::PlayerEngine, world.player.position, 1.0f);
    game.sound.play_at(sounds::TrailBegins, world.player.position, 0.5f);
}

// The next cell on filled ground, where the device speeds up and slides. Forward and backward win over
// left and right.
void choose_cell_on_ground(Game& game, float step) {
    World& world = game.world;
    Player& player = world.player;
    Input& input = world.input;
    const float gained = step * 0.0015f;
    if (input.forward) {
        player.to_z = std::min(player.to_z + 1, kPlayerMaximumCell);
        input.left = input.right = false;
        player.speed = gained + player.speed;
    }
    if (input.backward) {
        player.to_z = std::max(player.to_z - 1, kPlayerMinimumCell);
        input.left = input.right = false;
        player.speed = gained + player.speed;
    }
    if (input.left) {
        player.to_x = std::max(player.to_x - 1, kPlayerMinimumCell);
        player.speed = gained + player.speed;
    }
    if (input.right) {
        player.to_x = std::min(player.to_x + 1, kPlayerMaximumCell);
        player.speed = gained + player.speed;
    }
    player.speed = player.speed - step * 0.0002f;
    if (player.speed < 0.001f) player.speed = 0.0001f;
    player.speed = std::min(player.speed, player.speed_limit);

    if (!is_inside_border(player.to_x, player.to_z)) return;
    if (world.cell(player.to_x, player.to_z) & 0x0f) { // ground that is still rising is a wall
        player.to_x = player.from_x;
        player.to_z = player.from_z;
    }
    if (world.cell(player.to_x, player.to_z) == kOpenCell) take_off(game);
}

// One cell further along an axis. The device cannot turn back: against its own direction it goes on as before.
void fly(int& cell, float& knockback, int& last_direction, int way, Direction direction, Direction opposite) {
    if (last_direction == opposite) {
        cell -= way;
        return;
    }
    cell += way;
    knockback = float(way) * 3e-05f;
    last_direction = direction;
}

void choose_cell_in_open_field(World& world, TrailDirection& direction) {
    Player& player = world.player;
    player.speed = player.speed_limit;
    if (world.input.forward) fly(player.to_z, player.knockback_z, direction.last, 1, kForward, kBackward);
    if (world.input.backward) fly(player.to_z, player.knockback_z, direction.last, -1, kBackward, kForward);
    if (world.input.left) fly(player.to_x, player.knockback_x, direction.last, -1, kLeft, kRight);
    if (world.input.right) fly(player.to_x, player.knockback_x, direction.last, 1, kRight, kLeft);
    if (world.cell(player.to_x, player.to_z) == kTrailCell) player.died = true;
}

// The trail reaches filled ground: it becomes ground itself, except where it burns.
void close_trail(Game& game) {
    World& world = game.world;
    Player& player = world.player;
    Trail& trail = world.trail;
    game.sound.play_at(sounds::PlayerLands, player.position, 0.35f);
    game.sound.stop_loop(player.engine_voice);
    player.engine_voice = 0;
    for (const TrailCell& cell : std::span(trail.cells).first(trail.length)) world.cell(cell.cell_x, cell.cell_z) = cell.burning ? kOpenCell : kFilledCell;
    if (trail.length == trail.cells.size()) std::ranges::replace(world.field, kTrailCell, kFilledCell); // cells the list had no room for
    world.cell(player.from_x, player.from_z) = kFilledCell;
    burst_burning_trail(game);
    capture_enclosed_regions(game);
    trail.active = false;
    trail.length = 0;
}

// The original writes the 513th cell of a trail over other variables. Here the list just ends: such cells are part of the
// trail on the field, but have no post and do not burn.
void lengthen_trail(World& world) {
    const Player& player = world.player;
    Trail& trail = world.trail;
    if (trail.length < trail.cells.size()) trail.cells[trail.length++] = {uint8_t(player.from_x), 0, uint8_t(player.from_z), 0};
    world.cell(player.from_x, player.from_z) = kTrailCell;
}

// As many cells as the device passes in this step.
void travel(Game& game, TrailDirection& direction, uint32_t step_ms) {
    World& world = game.world;
    Player& player = world.player;
    uint32_t time_left = step_ms;
    const auto time_to_next_cell = [&] { return uint32_t(engine::truncate(player.cell_remainder / player.speed)); };
    for (uint32_t needed = time_to_next_cell(); needed < time_left; needed = time_to_next_cell()) {
        time_left -= needed;
        player.cell_remainder = 1;
        player.knockback_x = player.knockback_z = 0;
        player.from_x = player.to_x;
        player.from_z = player.to_z;
        const auto stands_still = [&] { return player.from_x == player.to_x && player.from_z == player.to_z; };
        if (!world.trail.active) {
            direction.last = kNone;
            world.trail.length = 0;
            choose_cell_on_ground(game, float(step_ms));
        } else {
            choose_cell_in_open_field(world, direction);
            if (!stands_still()) {
                if (world.cell(player.to_x, player.to_z) == kFilledCell) close_trail(game);
                else lengthen_trail(world);
            }
        }
        if (stands_still()) {
            player.cell_remainder = 0;
            return;
        }
    }
    player.cell_remainder = player.cell_remainder - float(time_left) * player.speed;
}

float position_between(int from, int to, float arrived) { return (float(to - from) * arrived + float(from)) * kCellSize + kFirstCellCentre; }

// The player flies off, away from what has hit it.
void crash_into(Player& player, float enemy_x, float enemy_z, float units_per_ms) {
    const float apart_x = player.position.x - enemy_x, apart_z = player.position.z - enemy_z;
    const float distance = std::sqrt(apart_z * apart_z + apart_x * apart_x);
    player.died = true;
    player.died_by_contact = true;
    player.knockback_x = apart_x / distance * units_per_ms;
    player.knockback_z = apart_z / distance * units_per_ms;
}

// ---- the burning trail ----
void light_trail(Game& game) {
    Trail& trail = game.world.trail;
    game.sound.play_at(sounds::TrailCatchesFire, {trail_cell_centre(trail.hit_x), 0.008f, trail_cell_centre(trail.hit_z)}, 1.0f);
    trail.hit = false;
    // Unsigned as in the original: a hit in the first two columns or rows lights nothing.
    const auto is_beside = [](uint32_t cell, uint32_t hit) { return cell > hit - 2 && cell < hit + 2; };
    for (TrailCell& cell : std::span(trail.cells).first(trail.length))
        if (is_beside(cell.cell_x, trail.hit_x) && is_beside(cell.cell_z, trail.hit_z)) cell.burning = 1;
}

// One cell further in both directions. The player is lost when the fire has reached the end behind the device.
void spread_fire(World& world) {
    const auto cells = std::span(world.trail.cells).first(world.trail.length);
    if (cells.size() < 2) return;
    for (size_t i = 0; i + 1 < cells.size(); ++i) cells[i].burning |= cells[i + 1].burning;
    if (cells[cells.size() - 2].burning) world.player.died = true;
    for (size_t i = cells.size() - 1; i > 0; --i) cells[i].burning |= cells[i - 1].burning;
}

// A fresh post stands high and sinks into the ground within a tenth of a second.
void draw_posts(Game& game, uint32_t step_ms) {
    Trail& trail = game.world.trail;
    for (TrailCell& cell : std::span(trail.cells).first(trail.length)) {
        cell.age_ms = std::min(uint8_t(cell.age_ms + step_ms), kPostGrownMs);
        const float height = (cell.burning ? 0.01f : 0.008f) - float(cell.age_ms) * 8e-05f;
        const Vector at{trail_cell_centre(cell.cell_x), height, trail_cell_centre(cell.cell_z)};
        if (cell.burning) game.canvas.draw(engine::Site(DrawSite::BurningTrailPost), game.models.burning_trail_post, at);
        else game.canvas.draw(engine::Site(DrawSite::TrailPost), game.models.trail_post, at);
    }
}
} // namespace

// 0x417800
void read_play_input(Game& game) {
    Input& input = game.world.input;
    const uint32_t pressed = game.keys.next_key();
    if (pressed == engine::key::Escape) {
        input.leave_confirmed = false;
        input.leave = true;
    } else if (pressed == engine::key::Backspace) {
        request_level_restart(game);
    } else if (pressed == engine::key::F2) {
        input.pause = input.save = true;
    } else if (pressed == engine::key::F3) {
        input.pause = input.load = true;
    }
    read_control_keys(game, pressed);
    if (pressed == 'P' || pressed == engine::key::Pause) input.pause = true;
    read_directions(game, pressed);
}

// 0x4175f0
void request_level_restart(Game& game) {
    if (game.progress.restarts_left == 0) return;
    const World& world = game.world;
    game.progress.start_again = true;
    game.progress.resume = true;
    game.progress.resumed_level = world.level_number - 1;
    game.progress.resumed_score = world.round_start_score;
    game.progress.resumed_lives = world.round_start_lives;
    leave_at_once(game.world);
}

void move_player(Game& game, TrailDirection& direction, uint32_t step_ms) {
    World& world = game.world;
    Player& player = world.player;
    travel(game, direction, step_ms);
    touch_enemies(game); // still where the last picture showed the player
    const float arrived = 1.0f - player.cell_remainder;
    player.position.x = position_between(player.from_x, player.to_x, arrived);
    player.position.z = position_between(player.from_z, player.to_z, arrived);
    world.camera.position.x = (player.position.x - 0.4f) * 0.5f + 0.45f;
    world.camera.position.z = (player.position.z - 0.4f) * 0.5f + 0.35f;
    if (player.engine_voice != 0) game.sound.move_loop(player.engine_voice, player.position);
}

void touch_enemies(Game& game) {
    World& world = game.world;
    Player& player = world.player;
    for (Mine& mine : std::span(world.mines).first(world.mine_count)) {
        if (!engine::is_nearer(player.position.x, player.position.z, mine.world_x, mine.world_z, 4.225e-05f) || !(mine.drop_height < 0.015f)) continue;
        burst_explosion(game, {mine.world_x, 0.008f, mine.world_z});
        crash_into(player, mine.world_x, mine.world_z, 7e-05f);
        mine.cell_x = 32; // back to the start, from high above
        mine.cell_z = 65;
        mine.drop_height = 1.7f;
    }
    Vector& chaser = world.chaser.position;
    if (world.chaser.speed != 0 && engine::is_nearer(player.position.x, player.position.z, chaser.x, chaser.z, 0.0001f) && chaser.y < 0.025f) {
        burst_explosion(game, chaser);
        crash_into(player, chaser.x, chaser.z, 0.0001f);
        chaser = {0.5f, 0.25f, 0.6f};
    }
}

void update_trail(Game& game, uint32_t step_ms) {
    Trail& trail = game.world.trail;
    if (trail.length == 0) return;
    if (trail.hit) light_trail(game);
    trail.fire_timer += int(step_ms);
    for (; uint32_t(trail.fire_timer) >= kFireStepMs; trail.fire_timer -= int(kFireStepMs)) spread_fire(game.world);
    draw_posts(game, step_ms);
}

void remove_trail(Game& game) {
    std::ranges::replace(game.world.field, kTrailCell, kOpenCell);
    game.world.trail.length = 0;
    game.world.trail.active = false;
}
} // namespace airxonix::game
