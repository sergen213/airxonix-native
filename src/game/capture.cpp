// Capturing: what the closed trail cuts off from every ball and from the digger rises and becomes filled ground.
#include <algorithm>
#include <vector>
#include "game/game.h"
#include "game/sounds.h"

namespace airxonix::game {
namespace {
constexpr float kFirstRisingHeight = 0.0001f;
constexpr float kNormalSpeedLimit = 0.03f;

std::span<uint8_t> inner_field(World& world) { return std::span(world.field).first(size_t(kFieldCells * kFieldCells)); }

// 0x4167f0  Gives the region around a ball back to the open field, over the four sides of the cells. The original calls
// itself for every cell; which cells it reaches does not depend on the order.
void release_connected_region(World& world, int x, int z) {
    const auto captured = uint8_t(world.current_fill_value);
    struct Place { int x, z; };
    std::vector<Place> waiting{{x, z}};
    while (!waiting.empty()) {
        const Place place = waiting.back();
        waiting.pop_back();
        if (world.cell(place.x, place.z) != captured) continue;
        world.cell(place.x, place.z) = kOpenCell;
        waiting.insert(waiting.end(), {{place.x + 1, place.z}, {place.x - 1, place.z}, {place.x, place.z + 1}, {place.x, place.z - 1}});
    }
}

void recover_player_speed(Player& player, float step_ms) {
    if (player.speed_limit > kNormalSpeedLimit) player.speed_limit = std::max(player.speed_limit - step_ms * 1.6e-06f, kNormalSpeedLimit);
    else if (player.speed_limit < kNormalSpeedLimit) player.speed_limit = std::min(step_ms * 1.8e-06f + player.speed_limit, kNormalSpeedLimit);
}

// The camera goes away quickly and comes back slowly.
void move_pulled_camera(Camera& camera, float step_ms) {
    if (camera.pull_back_rate == 0) return;
    camera.pull_back = step_ms * camera.pull_back_rate + camera.pull_back;
    if (camera.pull_back > 0.042f) camera.pull_back_rate = -2e-06f;
    if (camera.pull_back < 0) {
        camera.pull_back = 0;
        camera.pull_back_rate = 0;
    }
}

void sway_camera(Camera& camera, float step_ms) {
    if (!(camera.sway_amplitude > 0)) return;
    camera.sway_amplitude = std::max(camera.sway_amplitude - step_ms * 0.01f, 0.0f);
    camera.sway_phase = step_ms * 0.002f + camera.sway_phase;
    if (camera.sway_phase > 6.2831855f) camera.sway_phase = camera.sway_phase - 6.2831855f;
    camera.sway_roll = engine::truncate(float(engine::sine(camera.sway_phase) * camera.sway_amplitude));
}
} // namespace

// 0x416860  Called when the trail has been closed. Mines, the chaser, bonuses and the size of a region do not matter.
void capture_enclosed_regions(Game& game) {
    World& world = game.world;
    // Every capture that is still rising needs a number of its own. A region rises for 400 ms at most, so one is always free.
    int number = 1;
    while (number < int(kRisingHeightCount) - 1 && world.rising_heights[size_t(number)] != 0) ++number;
    world.rising_heights[size_t(number)] = kFirstRisingHeight;
    world.current_fill_value = number;

    const auto captured = uint8_t(number);
    std::ranges::replace(inner_field(world), kOpenCell, captured);
    for (const Ball& ball : std::span(world.balls).first(world.ball_count))
        release_connected_region(world, engine::truncate(ball.cell_x), engine::truncate(ball.cell_z));
    if (world.digger.speed != 0) release_connected_region(world, digger_cell(world.digger.x), digger_cell(world.digger.z));

    if (std::ranges::contains(inner_field(world), captured)) game.sound.play(sounds::AreaCaptured);
}

// 0x4169a0
void update_rising_cells_and_effects(Game& game, uint32_t step_ms) {
    World& world = game.world;
    const auto step = float(step_ms);
    for (size_t number = 1; number < kRisingHeightCount; ++number) {
        float& height = world.rising_heights[number];
        if (height == 0) continue;
        height = step * 2e-05f + height;
        if (height > kFilledHeight) {
            height = 0;
            std::ranges::replace(inner_field(world), uint8_t(number), kFilledCell);
        }
    }
    move_pulled_camera(world.camera, step);
    recover_player_speed(world.player, step);
    float& brightness = game.canvas.brightness;
    if (brightness < 1) brightness = std::min(step * world.brightness_recovery + brightness, 1.0f);
    sway_camera(world.camera, step);
}
} // namespace airxonix::game
