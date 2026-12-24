#pragma once
// The game's state at the end of one simulation step, copied out of guest memory. Host data only.
#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include "game/flow_state.h"
#include "gfx/frame.h"

namespace airxonix {
namespace gfx = axy::gfx;

enum class Screen : uint8_t {
    Unknown, MainMenu, Options, Controls, GameSelect, SaveGame, LoadGame, HighScores, Help,
    Intro /* flight to the field */, Play, Death, LevelClear, ModeComplete, GameOver, Pause, GameMenu /* Escape: leave, save, load, continue */, Closing,
};
constexpr bool in_level(Screen s) { return s >= Screen::Intro && s <= Screen::GameMenu; }
std::string_view screen_name(Screen);                  // "main_menu", for logs, tests and the overlay

struct Cell { int x = 0, z = 0; bool operator==(const Cell&) const = default; };
constexpr gfx::Vec3 cell_centre(float x, float z, float height = 0) { return {kFirstCellCentre + x * kCellSize, height, kFirstCellCentre + z * kCellSize}; }

struct BallState { BallKind kind = BallKind::SoftFirst; gfx::Vec3 position; float velocity_x = 0, velocity_z = 0; }; // velocity in world units per ms, slow bonus included
struct MineState { gfx::Vec3 position; float velocity_x = 0, velocity_z = 0; };                                     // y > 0: still falling
struct RovingEnemy { bool present = false; gfx::Vec3 position; float velocity_x = 0, velocity_z = 0; };
struct BonusState { bool visible = false; int delay_ms = 0; Cell cell; gfx::Vec3 position; };
struct LabelState { bool visible = false; gfx::Vec3 position; };

struct GameState {
    Screen screen = Screen::Unknown;
    int menu_line = -1;                                // the chosen one, in screens that have lines; -1 = none
    bool takes_keys = true;                            // false while a menu fades: keys pressed now are thrown away
    int mode = 0, level = 0, levels_in_mode = 0;       // the level counts from 1
    int lives = 0, score = 0, percent = 0;
    int round_start_lives = 0, round_start_score = 0;
    int time_left_ms = 0;                              // the game shows it divided by 1024
    bool died = false, time_over = false;              // only in the step in which it happens
    bool entering_name = false;                        // Screen::HighScores reads characters
    int step_ms = 0;                                   // simulated length of the last step, speed option included; 0 = stood still
    float speed_factor = 1, enemy_speed_factor = 1;

    std::array<uint8_t, size_t(kFieldCells * kFieldCells)> field{}; // FieldCell, [z * 64 + x]
    std::array<float, kRisingHeightCount> rising_heights{};
    int fill_value = 0, filled_cells = 0, initial_filled_cells = 0, required_cells = 0;

    struct Player {
        Cell from, to;                                 // equal when standing
        float remainder = 0;                           // 1 = still in `from`, 0 = arrived
        float speed = 0, speed_limit = 0;              // cells per ms
        gfx::Vec3 position;
        float rotor_angle = 0, lamp_orbit_angle = 0, lamp_orbit_radius = 0;
        bool drawing_trail = false, trail_hit = false;
        Cell trail_hit_cell;
    } player;
    std::array<TrailCell, kTrailCapacity> trail;       // oldest first
    uint32_t trail_count = 0;

    std::array<BallState, kBallCapacity> balls;
    std::array<MineState, kMineCapacity> mines;
    uint32_t ball_count = 0, mine_count = 0;
    RovingEnemy digger, chaser;
    std::array<BonusState, kBonusCount> bonuses;       // index = BonusKind
    std::array<LabelState, kBonusLabelCount> labels;   // the last one is the sign for "time over"

    float brightness = 1;                              // drops with one of the surprises
    bool camera_sways = false, camera_pulls_back = false;
    gfx::Vec3 camera;
    int burst_time_left_ms = 0;
    uint32_t burst_colour = 0;
    bool wants_forward = false, wants_backward = false, wants_left = false, wants_right = false;

    uint8_t cell(int x, int z) const { return x < 0 || z < 0 || x >= kFieldCells || z >= kFieldCells ? uint8_t(FieldCell::Filled) : field[size_t(z * kFieldCells + x)]; }
    bool is_filled(int x, int z) const { return cell(x, z) & kFilledMask; }
    float cell_height(int x, int z) const {            // top of the cell in world units
        const uint8_t value = cell(x, z);
        return !(value & kFilledMask) ? 0 : value <= uint8_t(FieldCell::LastRising) ? rising_heights[value] : kFilledHeight;
    }
    std::span<const BallState> all_balls() const { return {balls.data(), ball_count}; }
    std::span<const MineState> all_mines() const { return {mines.data(), mine_count}; }
    std::span<const TrailCell> all_trail() const { return {trail.data(), trail_count}; }
};

// Guest main thread, while a frame is being finished. Safe in every screen; nullptr before the game has started.
std::shared_ptr<const GameState> read_state();

// For proton::set_frame_hook: attaches the state, marks discontinuities against the previous frame.
void finish_frame(gfx::Frame&);

const GameState* state_of(const gfx::Frame*);

// True when moving smoothly from `a` to `b` makes no sense: another screen, level, attempt or a teleport.
bool is_cut(const GameState& a, const GameState& b);

} // namespace airxonix
