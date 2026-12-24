#pragma once
// The state of one round and of the game it belongs to: everything the original's simulation keeps between two steps.
// A plain value, so a checkpoint is a copy and two worlds can be compared.
#include <array>
#include <cstdint>
#include <span>
#include "engine/canvas.h"
#include "engine/vector.h"
#include "game/records.h"

namespace airxonix::game {
using engine::Vector;

// The bytes of World::field that the rules write.
inline constexpr uint8_t kOpenCell = uint8_t(FieldCell::Open), kFilledCell = uint8_t(FieldCell::Filled), kTrailCell = uint8_t(FieldCell::Trail);

struct Player {
    int from_x = 0, from_z = 0, to_x = 0, to_z = 0;     // cells; the player moves from the one to the other
    float cell_remainder = 0;                           // 1 = still in "from", 0 = arrived
    float speed = 0, speed_limit = 0;                   // cells per ms
    Vector position;
    float knockback_x = 0, knockback_z = 0;             // units per ms, for the crash
    float rotor_turn = 0, rotor_angle = 0;
    float lamp_orbit_angle = 0, lamp_orbit_radius = 0;
    int engine_voice = 0;                               // 0 = none
    bool died = false, died_by_contact = false;         // set by the step, read at the start of the next one
};
struct Trail {
    std::array<TrailCell, kTrailCapacity> cells{};      // oldest first
    uint32_t length = 0;
    bool active = false;
    bool hit = false;                                   // touched in this step
    uint32_t hit_x = 0, hit_z = 0;
    int fire_timer = 0;
};
struct Input {                                          // what read_play_input made of the keys
    bool forward = false, backward = false, left = false, right = false;
    bool leave = false, leave_confirmed = false, pause = false, save = false, load = false;
};
struct Chaser {
    Vector position;
    float speed = 0, direction_sign = 1, spin = 0, pulse_phase = 0, direction_x = 0, direction_z = 0;
    uint32_t clock = 0;                                 // never reset
};
struct Digger {
    float x = 0, z = 0, speed = 0, velocity_x = 0, velocity_z = 0, distance_left = 0, bob_phase = 0;
    uint32_t spin = 0;
    bool must_turn = false;
    std::array<engine::Particle, 128> particles{};
    uint32_t particle_cursor = 0;
};
struct ShockWave {
    bool active = false;
    Vector position, colour;
    float shade = 0;
    std::array<engine::LitVertex, 4> corners{};
};
struct Effects {
    static constexpr uint32_t kBurstParticlesPerCell = 10;                              // at least, on a long trail
    std::array<engine::Particle, kTrailCapacity * kBurstParticlesPerCell> burst{};      // burned trail, exploded mine or chaser
    uint32_t burst_count = 0, burst_colour = 0;
    int burst_time_left_ms = 0;
    std::array<engine::Particle, 96> wall{};            // pieces of broken cells; y < 0 = free
    std::array<engine::Particle, 480> player_wreck{};
    std::array<std::array<engine::Particle, 128>, kBonusCount> bonus{};
    std::array<uint32_t, kBonusCount> bonus_ages{};
    ShockWave shock_wave;
    uint32_t last_break_sound = 0, break_sound_variant = 0, last_mine_sound = 0; // clock times
};
struct Camera {
    Vector position;
    int yaw = 0, pitch = 0, roll = 0;
    float pull_back = 0, pull_back_rate = 0;
    float sway_amplitude = 0, sway_phase = 0;
    int sway_roll = 0;
};

struct World {
    // ---- the field ----
    std::array<uint8_t, size_t(kFieldCells * kFieldRows)> field{};  // FieldCell, [z * 64 + x]; rows 64 and 65 are always filled
    std::array<float, kRisingHeightCount> rising_heights{};         // by cell value; 0 = free
    int current_fill_value = 0;
    uint32_t filled_cells = 0, initial_filled_cells = 0, required_cells = 0;
    std::array<uint8_t, 8> broken_neighbours{};     // east, west, north, south, NE, SE, NW, SW: found by the last bounce test

    Player player;
    Trail trail;
    Input input;

    // ---- enemies ----
    std::array<Ball, kBallCapacity> balls{};
    uint32_t ball_count = 0;
    std::array<Mine, kMineCapacity> mines{};
    uint32_t mine_count = 0;
    float mine_tumble_angle = 0;
    Chaser chaser;
    Digger digger;
    float enemy_speed_factor = 1;                   // 0.3 after the slow bonus, back to 1

    // ---- bonuses ----
    std::array<Bonus, kBonusCount> bonuses{};       // index = BonusKind
    std::array<int, kBonusCount> bonus_fall_voices{-1, -1, -1, -1, -1, -1};
    std::array<BonusLabel, kBonusLabelCount> labels{};
    uint32_t bonus_spin = 0;
    int life_bonus_progress = 0;

    Effects effects;
    Camera camera;
    float brightness_recovery = 0;                  // per ms, towards Canvas::brightness = 1

    // ---- clock and score ----
    uint32_t step_ms = 0;                           // step_length_ms: of the current step, speed option included
    float speed_factor = 1;
    int time_left_ms = 0;
    uint32_t level_time_seconds = 60;               // "seconds" of 1024 ms
    int time_warning_voice = -1;
    int lives = 0, score = 0;
    float score_per_cell = 0;
    uint32_t percent = 0, level_number = 0, levels_in_mode = 0;
    int round_start_lives = 0, round_start_score = 0;
    int shown_score = 0, shown_time_left_ms = 0;    // the panel runs after the real values
    uint32_t counter_blink_phase = 0;
    int level_start_comment = 0, level_clear_comment = 0, life_lost_comment = 0; // which spoken comment comes next

    uint8_t& cell(int x, int z) { return field[size_t(z * kFieldCells + x)]; }
    uint8_t cell(int x, int z) const { return field[size_t(z * kFieldCells + x)]; }
};

// From world units to the cell under the digger, and from a cell of the trail back to world units.
inline int digger_cell(float place) { return engine::truncate((place - 0.40156f) * 320.0f); }
inline float trail_cell_centre(uint32_t cell) { return float(cell) * kCellSize + 0.40156f; }
} // namespace airxonix::game
