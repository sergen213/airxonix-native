// The mines: they live on the filled area and beyond the edge of the field.
#include "game/game.h"
#include "game/sounds.h"
#include "game/world_motion.h"

namespace airxonix::game {
namespace {
constexpr uint32_t kShortestSoundPause = 50; // ms
constexpr float kStartCellX = 32.0f, kStartCellZ = 65.0f; // beyond the far edge

void send_to_start(Mine& mine, uint32_t number) {
    mine.cell_x = kStartCellX;
    mine.cell_z = kStartCellZ;
    mine.drop_height = float(number) * 0.2f + 0.1f;
}

// 0x414f70
bool is_blocked_for_mine(const World& world, int x, int z) {
    const auto is_outside = [](int c) { return c < kPlayerMinimumCell || c > kPlayerMaximumCell; };
    const auto is_inner = [](int c) { return c > 0 && c < kFieldCells - 1; };
    if (is_outside(x) || is_outside(z)) return true;
    return is_inner(x) && is_inner(z) && world.cell(x, z) != kFilledCell;
}

// Many contacts in a row make one sound. Every contact starts the pause again.
void play_contact_sound(Game& game, int sound, const Mine& mine, float loudness) {
    uint32_t& last = game.world.effects.last_mine_sound;
    const uint32_t now = game.clock.now();
    if (now - last > kShortestSoundPause) game.sound.play_at(sound, {mine.world_x, 0.009f, mine.world_z}, loudness);
    last = now;
}

void bounce_off_later_mines(Game& game, uint32_t number) {
    World& world = game.world;
    Mine& mine = world.mines[number];
    for (uint32_t i = number + 1; i < world.mine_count; ++i) {
        Mine& other = world.mines[i];
        if (other.drop_height != 0 || !are_nearer(mine, other, 6.0f)) continue;
        push_apart(mine, other);
        play_contact_sound(game, sounds::MinesMeet, mine, 1.0f);
    }
}

void move_mine(Game& game, uint32_t number, uint32_t step_ms) {
    World& world = game.world;
    Mine& mine = world.mines[number];
    const auto is_blocked = [&](int x, int z) { return is_blocked_for_mine(world, x, z); };
    mine.drop_height = 0;
    bounce_off_later_mines(game, number);
    int x = cell_of(mine.cell_x), z = cell_of(mine.cell_z); // where the last sub-step began
    for (uint32_t elapsed = 0; elapsed < step_ms; elapsed += kSubStepMs) {
        const CellStep step = next_step(mine, world.enemy_speed_factor);
        x = step.from_x;
        z = step.from_z;
        if (step.changes_cell() && is_blocked(step.to_x, step.to_z)) {
            bounce(mine, step, is_blocked);
            play_contact_sound(game, sounds::MineTurns, mine, 0.5f);
        }
        advance(mine, world.enemy_speed_factor);
    }
    if (is_blocked(x, z)) { // a hard ball or the digger has taken the ground away
        send_to_start(mine, number);
        burst_explosion(game, {mine.world_x, 0.01f, mine.world_z});
    }
}
} // namespace

// 0x414e60  `speed` in cells per ms. The mines come down one after the other and set off to the left and right in turn.
void place_mines(Game& game, int count, float speed) {
    World& world = game.world;
    const float cells_per_sub_step = speed + speed;
    world.mine_count = uint32_t(count);
    float side = 1;
    for (uint32_t number = 0; number < world.mine_count; ++number) {
        Mine& mine = world.mines[number];
        side = -side;
        mine.cell_x = kStartCellX;
        mine.cell_z = kStartCellZ;
        mine.drop_height = float(number) * 0.2f + 0.5f;
        const float direction = float((game.random.next() & 0x1f) - 15) * 0.02f + 0.7853982f;
        mine.velocity_x = float(engine::cosine(direction)) * side * cells_per_sub_step;
        mine.velocity_z = float(engine::sine(direction) * cells_per_sub_step);
        mine.world_x = 1;
        mine.world_z = 0;
    }
}

// 0x414f20
void send_mines_to_start(Game& game) {
    for (uint32_t number = 0; number < game.world.mine_count; ++number) send_to_start(game.world.mines[number], number);
}

// 0x414fe0
void update_mines(Game& game, uint32_t step_ms) {
    World& world = game.world;
    for (uint32_t number = 0; number < world.mine_count; ++number) {
        Mine& mine = world.mines[number];
        if (mine.drop_height > 0) mine.drop_height = mine.drop_height - float(step_ms) * 0.0001f;
        else move_mine(game, number, step_ms);
        mine.world_x = world_of(mine.cell_x);
        mine.world_z = world_of(mine.cell_z);
    }
    world.mine_tumble_angle = float(step_ms) * 0.005f * world.enemy_speed_factor + world.mine_tumble_angle;
    if (world.mine_tumble_angle > 6.2831855f) world.mine_tumble_angle = world.mine_tumble_angle - 6.2831855f;
    game.models.mine.turn_y(world.mine_tumble_angle);
    game.models.mine.light(game.canvas.light());
}
} // namespace airxonix::game
