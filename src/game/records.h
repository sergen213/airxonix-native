// Constants and records of the simulation: the field, the level table, everything that moves. The records have the layout of
// the original's, which the files need and which lets the reference tests compare them byte for byte. There are no
// gaps between their members, which the assertions check.
//
// Units and axes
//   world units   the field is the square 0.4 … 0.6 in x and z; y is up, y = 0 is the open floor and
//                 y = 0.008 the top of the filled area. +x is right, +z is away from the viewer.
//   cells         64 x 64, one cell is 1 / 320 = 0.003125 world units. Balls and mines keep their
//                 position as fractional cells, the player as whole cells plus a fraction.
//   time          whole milliseconds of the step, which already contain the speed option.
//   ball speed    cells per 2 ms sub-step (level byte * 0.002); the same for mines.
//   other speeds  units or cells per ms, as noted.
//   angles        "2048" = 2048 units per turn; otherwise radians.
#pragma once

#include <cstddef>
#include <cstdint>

namespace airxonix {

// ---------------------------------------------------------------------------------------------
// Constants of the field
// ---------------------------------------------------------------------------------------------
inline constexpr int kFieldCells = 64;            // cells along x and along z
inline constexpr int kFieldRows = 66;             // rows in memory; 64 and 65 are always filled
inline constexpr float kFieldMinimum = 0.4f;      // world position of the outer edge of cell 0
inline constexpr float kCellSize = 0.003125f;     // world units per cell
inline constexpr float kFirstCellCentre = 0.4015625f;
inline constexpr float kFilledHeight = 0.008f;    // top of the filled area, world units
inline constexpr int kPlayerMinimumCell = -4;     // the player and the mines may leave the field
inline constexpr int kPlayerMaximumCell = 67;     // by four cells on every side

// Value of one byte of the field, index z * 64 + x.
enum class FieldCell : uint8_t {
    Open = 0x00,         // balls live here; crossing it draws the trail
    FirstRising = 0x01,  // 1 … 15: captured, still rising (rising heights); blocks the player
    LastRising = 0x0F,
    Filled = 0x20,
    Trail = 0x40,
};
// The program counts a cell as filled when (value & kFilledMask) != 0, so rising cells count, the trail does not.
inline constexpr uint8_t kFilledMask = 0x3F;

// Room before the next global. The program checks none of them; a trail of 513 cells really does overwrite
// the brightness recovery and then the first ball (docs/territory-capture.md).
inline constexpr uint32_t kBallCapacity = 16;
inline constexpr uint32_t kMineCapacity = 8;
inline constexpr uint32_t kTrailCapacity = 512;
inline constexpr uint32_t kBonusCount = 6;
inline constexpr uint32_t kBonusLabelCount = 6;
inline constexpr uint32_t kRisingHeightCount = 16;

// ---------------------------------------------------------------------------------------------
// Enumerations
// ---------------------------------------------------------------------------------------------
enum class BallKind : uint32_t {  // two looks for each behaviour
    SoftFirst = 0,
    SoftSecond = 1,
    HardFirst = 2,  // hard balls break filled cells
    HardSecond = 3,
};
constexpr bool is_hard_ball(BallKind kind) { return kind >= BallKind::HardFirst; }

// Index into the bonuses. apply_bonus is called with the same numbers, except that Surprise becomes 6.
enum class BonusKind : uint32_t {
    Score = 0,        // + 1000 points
    Time = 1,         // + 15 000 ms
    Life = 2,         // + 1 life
    Slow = 3,         // balls, mines, digger and chaser at 0.3 of their speed, back to 1.0 in 7 s
    Accelerator = 4,  // player speed limit 0.043, back to 0.03 in 8.1 s
    Surprise = 5,     // random effect
};

// Index into the labels: the first five as BonusKind, the last one is the "time over" sign.
inline constexpr uint32_t kTimeOverLabel = 5;

enum class ObstacleShape : int8_t { None = 0, Rectangle = 1, Circle = 2 };

// ---------------------------------------------------------------------------------------------
// Records
// ---------------------------------------------------------------------------------------------

// One level, 28 signed bytes, as stored in the level table.
struct LevelRecord {
    int8_t ball_speed;     // cells per second at speed factor 1
    int8_t soft_ball_count;
    int8_t hard_ball_count;
    int8_t mine_speed;     // cells per second
    int8_t mine_count;
    int8_t chaser_speed;   // 0 = no chaser; * 2e-6 world units per ms
    int8_t digger_speed;   // 0 = no digger; * 2e-6 world units per ms
    int8_t unused;         // not read by the simulation
    int8_t obstacle_shape[5];     // ObstacleShape; filled area present at the start
    int8_t obstacle_centre_x[5];  // cells
    int8_t obstacle_centre_z[5];
    int8_t obstacle_half_size[5]; // rectangle: centre - size … centre + size - 1; circle: radius
};
static_assert(sizeof(LevelRecord) == 28);
static_assert(offsetof(LevelRecord, obstacle_shape) == 8);
static_assert(offsetof(LevelRecord, obstacle_half_size) == 23);

struct Ball {
    float cell_x, cell_z;          // fractional cells
    float velocity_x, velocity_z;  // cells per 2 ms sub-step, before enemy_speed_factor
    BallKind kind;
    int32_t heading;               // direction of motion, 2048
    int32_t roll_angle;            // since the last bounce, 2048, runs backwards
    int32_t roll_rate;             // 2048 units per ms, at least 1
    float world_x, world_z;        // derived from the cells after every step; the height is 0.005
    float rotation[10];            // attitude at the last bounce: engine matrix 3 x 3 and scale
};
static_assert(sizeof(Ball) == 0x50);
static_assert(offsetof(Ball, kind) == 0x10);
static_assert(offsetof(Ball, world_x) == 0x20);
static_assert(offsetof(Ball, rotation) == 0x28);

struct Mine {
    float cell_x, cell_z;          // fractional cells; starts at 32, 65 beyond the far edge
    float velocity_x, velocity_z;  // cells per 2 ms sub-step
    float drop_height;             // world units; falls 0.0001 per ms, the mine moves once it is 0
    float world_x, world_z;
};
static_assert(sizeof(Mine) == 28);

struct Bonus {
    int32_t delay_ms;        // counts down; the bonus is visible and falls when it is below 1
    int32_t cell_x, cell_z;  // 0 … 63
    float world_x, height, world_z;  // height starts at 0.105 and falls 0.0001 per ms
};
static_assert(sizeof(Bonus) == 24);

// Rising sign shown after a pick-up. height >= 0.11 = not shown.
struct BonusLabel {
    float x, height, z;
    uint32_t voice_pending;  // the spoken word follows when the sign passes 0.03
};
static_assert(sizeof(BonusLabel) == 16);

struct TrailCell {
    uint8_t cell_x;
    uint8_t age_ms;   // 0 … 100, only for the picture; advanced while drawing
    uint8_t cell_z;
    uint8_t burning;  // 1 after a ball or the digger touched it or the fire reached it
};
static_assert(sizeof(TrailCell) == 4);

struct Particle {
    float x, y, z, velocity_x, velocity_y, velocity_z;  // world units, per ms
};
static_assert(sizeof(Particle) == 24);

}  // namespace airxonix
