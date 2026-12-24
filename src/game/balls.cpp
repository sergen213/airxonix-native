// The balls: where they start, how they roll, bounce and break the filled area.
#include <algorithm>
#include <bit>
#include <utility>
#include "game/game.h"
#include "game/sounds.h"
#include "game/world_motion.h"

namespace airxonix::game {
namespace {
constexpr float kSoundHeight = 0.004f;

struct Neighbour { int x, z; };
constexpr std::array<Neighbour, 8> kNeighbours{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}}}; // order of World::broken_neighbours

Vector sound_place(const Ball& ball) { return {ball.world_x, kSoundHeight, ball.world_z}; }

// All bits of the eight cells around (x, z): 0 = the ball has room there. Remembers a trail among them as hit.
uint8_t look_around(World& world, int x, int z) {
    uint8_t surroundings = 0;
    for (const auto [dx, dz] : kNeighbours) surroundings |= world.cell(x + dx, z + dz);
    if (surroundings & kTrailCell) {
        world.trail.hit = true;
        world.trail.hit_x = uint32_t(x);
        world.trail.hit_z = uint32_t(z);
    }
    return surroundings;
}

// 0x4145a0
bool touches_wall_or_trail(Game& game, int x, int z) {
    if (look_around(game.world, x, z) == 0) return false;
    game.sound.play(sounds::BallHitsWall);
    return true;
}

// 0x414630  Opens the eight cells around (x, z), but never the border of the field; the cell itself stays.
void erode_neighbour_cells(Game& game, int x, int z) {
    World& world = game.world;
    x = std::clamp(x, 2, kFieldCells - 3);
    z = std::clamp(z, 2, kFieldCells - 3);
    for (size_t i = 0; i < kNeighbours.size(); ++i)
        world.broken_neighbours[i] = std::exchange(world.cell(x + kNeighbours[i].x, z + kNeighbours[i].z), kOpenCell);
    for (size_t i = 0; i < kNeighbours.size(); ++i)
        if (world.broken_neighbours[i] != kOpenCell) burst_broken_cell(game, x + kNeighbours[i].x, z + kNeighbours[i].z);
}

// At least four cells from everything filled and five from the balls that are already there.
bool is_free_start(const World& world, int x, int z) {
    if (x < 4 || x >= kFieldCells - 4 || z < 4 || z >= kFieldCells - 4) return false;
    for (int row = 1; row < kFieldCells - 1; ++row)
        for (int column = 1; column < kFieldCells - 1; ++column)
            if (world.cell(column, row) != kOpenCell && (column - x) * (column - x) + (row - z) * (row - z) < 4 * 4) return false;
    for (const Ball& other : std::span(world.balls).first(world.ball_count)) {
        const float apart_x = other.cell_x - float(x), apart_z = other.cell_z - float(z);
        if (apart_x * apart_x + apart_z * apart_z < 25.0f) return false;
    }
    return true;
}

// As in the original this looks for a place until there is one: a field without room never starts.
void place_ball(Game& game, BallKind first_look, float cells_per_sub_step) {
    World& world = game.world;
    engine::Random& random = game.random;
    Ball& ball = world.balls[world.ball_count];

    // 22.5 to 66 degrees within one of the four quarters: never nearly along an axis.
    const float within_quarter = float(random.next() & 0x1f) * 0.024543693f + 0.3926991f;
    const float direction = float(random.next() & 3) * 1.5707964f + within_quarter;
    ball.velocity_x = float(engine::cosine(direction) * cells_per_sub_step);
    ball.velocity_z = float(engine::sine(direction) * cells_per_sub_step);

    int x, z;
    do {
        x = random.next() & 0x3f;
        z = random.next() & 0x3f;
    } while (!is_free_start(world, x, z));
    ball.cell_x = float(x);
    ball.cell_z = float(z);

    random.next(); // the original chooses the look twice; the second choice counts
    ball.kind = BallKind(uint32_t(first_look) + uint32_t(random.next() & 1));
    std::ranges::copy(std::bit_cast<std::array<float, 10>>(engine::Matrix{}), ball.rotation);
    ball.heading = 0;
    ball.roll_angle = 0;
    refresh_ball_rolling(game, ball);
    ++world.ball_count;
}

// A ball that touches the digger flies off on its side of it and makes it turn.
void bounce_off_digger(Game& game, Ball& ball) {
    Digger& digger = game.world.digger;
    const float apart_x = ball.world_x - digger.x, apart_z = ball.world_z - digger.z;
    if (!(apart_x * apart_x + apart_z * apart_z < 0.0001f)) return;
    // |velocity| with the sign of the distance, in the original's roundabout way
    ball.velocity_x = std::sqrt(ball.velocity_x * ball.velocity_x) * apart_x / std::sqrt(apart_x * apart_x);
    ball.velocity_z = std::sqrt(ball.velocity_z * ball.velocity_z) * apart_z / std::sqrt(apart_z * apart_z);
    digger.must_turn = true;
    refresh_ball_rolling(game, ball);
}

void bounce_off_later_balls(Game& game, uint32_t number) {
    World& world = game.world;
    Ball& ball = world.balls[number];
    for (uint32_t i = number + 1; i < world.ball_count; ++i) {
        Ball& other = world.balls[i];
        if (!are_nearer(ball, other, 9.0f)) continue;
        push_apart(ball, other);
        game.sound.play_at(sounds::BallsMeet, sound_place(ball), 1.0f);
        refresh_ball_rolling(game, ball);
        refresh_ball_rolling(game, other);
    }
}

void bounce_off_walls(Game& game, Ball& ball) {
    const CellStep step = next_step(ball, game.world.enemy_speed_factor);
    if (!step.changes_cell() || look_around(game.world, step.to_x, step.to_z) == 0) return;
    game.sound.play_at(sounds::BallHitsWall, sound_place(ball), 1.0f);
    bounce(ball, step, [&](int x, int z) { return touches_wall_or_trail(game, x, z); });
    refresh_ball_rolling(game, ball);
    // A hard ball breaks what is around the cell it wanted to enter. A soft one only clears the cells around its own, which
    // matters when the wall has grown right beside it.
    if (is_hard_ball(ball.kind)) erode_neighbour_cells(game, step.to_x, step.to_z);
    else erode_neighbour_cells(game, step.from_x, step.from_z);
}
} // namespace

// 0x414230  `speed` in cells per ms.
void place_balls(Game& game, int soft, int hard, float speed) {
    const float cells_per_sub_step = speed + speed;
    game.world.ball_count = 0;
    for (int i = 0; i < soft; ++i) place_ball(game, BallKind::SoftFirst, cells_per_sub_step);
    for (int i = 0; i < hard; ++i) place_ball(game, BallKind::HardFirst, cells_per_sub_step);
}

// 0x414160  After a change of direction: what the ball has rolled so far becomes part of its attitude, and it begins to roll
// the new way.
void refresh_ball_rolling(Game&, Ball& ball) {
    std::array<float, 10> elements;
    std::ranges::copy(ball.rotation, elements.begin());
    auto attitude = std::bit_cast<engine::Matrix>(elements);
    attitude.rotate_y(-ball.heading);
    attitude.rotate_z(ball.roll_angle);
    attitude.rotate_y(ball.heading);
    std::ranges::copy(std::bit_cast<std::array<float, 10>>(attitude), ball.rotation);
    ball.roll_angle = 0;

    engine::Extended heading = std::atan(engine::Extended(ball.velocity_z / ball.velocity_x));
    if (ball.velocity_x < 0) heading = float(heading + 3.1415927f);
    ball.heading = engine::truncate(float(heading * 325.9493f)); // radians to 2048 steps
    const float speed = std::sqrt(ball.velocity_z * ball.velocity_z + ball.velocity_x * ball.velocity_x);
    ball.roll_rate = std::max(engine::truncate(speed * 250.0f * 0.5f), 1);
}

// 0x4147a0
void update_balls(Game& game, uint32_t step_ms) {
    World& world = game.world;
    const auto balls = std::span(world.balls).first(world.ball_count);
    if (world.digger.speed != 0)
        for (Ball& ball : balls) bounce_off_digger(game, ball);
    for (uint32_t number = 0; number < balls.size(); ++number) {
        Ball& ball = balls[number];
        bounce_off_later_balls(game, number);
        for (uint32_t elapsed = 0; elapsed < step_ms; elapsed += kSubStepMs) {
            bounce_off_walls(game, ball);
            advance(ball, world.enemy_speed_factor);
        }
        ball.world_x = world_of(ball.cell_x);
        ball.world_z = world_of(ball.cell_z);
        const float rolled = float(step_ms * uint32_t(ball.roll_rate)) * world.enemy_speed_factor;
        ball.roll_angle = engine::truncate(float(ball.roll_angle) - rolled);
    }
}
} // namespace airxonix::game
