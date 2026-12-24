#include "game/custom_round.h"
#include <cmath>
#include <numbers>
#include "game/game.h"

namespace airxonix::game {
const CustomLevel* custom_level_of(const Game& g) { return g.world.level_number == 1 ? g.custom_level.get() : nullptr; }

void fill_custom_cells(World& w, const CustomLevel& level) {
    for (size_t i = 0; i < level.filled_cells.size(); ++i) if (level.filled_cells[i]) w.field[i] = kFilledCell;
}

void place_custom_balls(Game& g, const CustomLevel& level) {
    World& w = g.world;
    uint32_t next[] = {0, uint32_t(level.record.soft_ball_count)};      // soft balls come first
    const float cells_per_sub_step = float(level.record.ball_speed) * 0.002f;
    for (const BallStart& start : level.ball_starts) {
        const float heading = start.heading * std::numbers::pi_v<float> / 180;
        Ball& b = w.balls[next[start.hard]++];
        b.cell_x = start.at.x; b.cell_z = start.at.z;
        b.velocity_x = std::cos(heading) * cells_per_sub_step; b.velocity_z = std::sin(heading) * cells_per_sub_step;
        b.world_x = kFieldMinimum + b.cell_x * kCellSize; b.world_z = kFieldMinimum + b.cell_z * kCellSize;
        refresh_ball_rolling(g, b);
    }
}

void adjust_custom_round(World& w, const CustomLevel& level) {
    w.level_time_seconds = uint32_t(level.time_limit);
    w.time_left_ms = level.time_limit << 10;
    w.required_cells = uint32_t(std::max(1, int(int64_t(int32_t(w.required_cells)) * level.required_percent / 100)));
}

void hold_custom_start(World& w, const CustomLevel& level, uint32_t step_ms, bool landing) {
    if (landing && level.player_start) {
        const auto [x, z] = *level.player_start;
        Player& p = w.player;
        p.from_x = p.to_x = x; p.from_z = p.to_z = z;
        p.position.x = kFirstCellCentre + float(x) * kCellSize;
        p.position.z = kFirstCellCentre + float(z) * kCellSize;
    }
    // The step that follows takes its time off the delays, so it is given back in advance.
    for (size_t i = 0; i < level.first_bonus_delays.size(); ++i)
        if (const int delay = level.first_bonus_delays[i]) w.bonuses[i].delay_ms = delay + int(step_ms);
}
bool balls_wait(const CustomLevel& level) { return !level.ball_starts.empty(); }
} // namespace airxonix::game
