// Guest-memory map of the AirXonix 1.37 simulation (program.exe, Milka English build, image base
// 0x400000, no relocations). Other builds are shifted; see builds.h.
//
// Every k… address constant is a guest virtual address, never a host pointer. The structs mirror the
// guest's own records, so they may be laid over guest memory directly.
//
// Units and axes
//   world units   the field is the square 0.4 … 0.6 in x and z; y is up, y = 0 is the open floor and
//                 y = 0.008 the top of the filled area. +x is right, +z is away from the viewer.
//   cells         64 x 64, one cell is 1 / 320 = 0.003125 world units. Balls and mines keep their
//                 position as fractional cells, the player as whole cells plus a fraction.
//   time          whole milliseconds of step_length_ms, which already contains the speed option.
//   ball speed    cells per 2 ms sub-step (level byte * 0.002); the same for mines.
//   other speeds  units or cells per ms, as noted.
//   angles        "2048" = 2048 units per turn; otherwise radians.
//
// Static analysis; the evidence is in docs/simulation-analysis.md and the documents it names.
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
    FirstRising = 0x01,  // 1 … 15: captured, still rising (kRisingHeights); blocks the player
    LastRising = 0x0F,
    Filled = 0x20,
    Trail = 0x40,
};
// The program counts a cell as filled when (value & kFilledMask) != 0, so rising cells count, the trail does not.
inline constexpr uint8_t kFilledMask = 0x3F;

// Room before the next global. The program checks none of them; a trail of 513 cells really does overwrite
// kBrightnessRecovery and then kBalls[0] (docs/territory-capture.md).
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

// Index into kBonuses. ApplyBonus is called with the same numbers, except that Surprise becomes 6.
enum class BonusKind : uint32_t {
    Score = 0,        // + 1000 points
    Time = 1,         // + 15 000 ms
    Life = 2,         // + 1 life
    Slow = 3,         // balls, mines, digger and chaser at 0.3 of their speed, back to 1.0 in 7 s
    Accelerator = 4,  // player speed limit 0.043, back to 0.03 in 8.1 s
    Surprise = 5,     // random effect
};

// Index into kBonusLabels: the first five as BonusKind, the last one is the "time over" sign.
inline constexpr uint32_t kTimeOverLabel = 5;

enum class ObstacleShape : int8_t { None = 0, Rectangle = 1, Circle = 2 };

// ---------------------------------------------------------------------------------------------
// Records
// ---------------------------------------------------------------------------------------------
#pragma pack(push, 1)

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

#pragma pack(pop)

// ---------------------------------------------------------------------------------------------
// Field
// ---------------------------------------------------------------------------------------------
inline constexpr uint32_t kFieldGrid = 0x57EE3C;        // FieldCell[kFieldRows][kFieldCells], [z][x]
inline constexpr uint32_t kRisingHeights = 0x579948;    // float[16], index = cell value; 0 = free; 0.0001 … 0.008
inline constexpr uint32_t kCurrentFillValue = 0x578D28; // value given to the area captured last
inline constexpr uint32_t kFilledCellCount = 0x577E58;  // filled cells of all 4096
inline constexpr uint32_t kInitialFilledCells = 0x577E54;
inline constexpr uint32_t kRequiredCells = 0x577E50;    // new cells that make 100 percent

// ---------------------------------------------------------------------------------------------
// Player and trail
// ---------------------------------------------------------------------------------------------
inline constexpr uint32_t kPlayerFromCellX = 0x577E7C;  // int; the player moves from here ...
inline constexpr uint32_t kPlayerFromCellZ = 0x577E80;
inline constexpr uint32_t kPlayerToCellX = 0x577E84;    // ... to here
inline constexpr uint32_t kPlayerToCellZ = 0x577E88;
inline constexpr uint32_t kPlayerCellRemainder = 0x577E8C;  // float, 1 = still in "from", 0 = arrived
inline constexpr uint32_t kPlayerSpeed = 0x577E90;      // float, cells per ms
inline constexpr uint32_t kPlayerSpeedLimit = 0x577F34; // float, normally 0.03; bonuses 0.043 or 0.012
inline constexpr uint32_t kPlayerX = 0x577E98;          // float, world units, derived from the cells
inline constexpr uint32_t kPlayerY = 0x577E9C;
inline constexpr uint32_t kPlayerZ = 0x577EA0;
inline constexpr uint32_t kPlayerTargetY = 0x577EA4;    // 0.008 on filled ground, 0.014 while drawing a trail
inline constexpr uint32_t kPlayerKnockbackX = 0x577F20; // float, units per ms, used by the death sequence
inline constexpr uint32_t kPlayerKnockbackZ = 0x577F24;
inline constexpr uint32_t kRotorTurn = 0x577ED4;        // float, radians per step
inline constexpr uint32_t kRotorAngle = 0x5AFF78;       // float, radians
inline constexpr uint32_t kLampOrbitAngle = 0x577EE4;   // float, radians; four lamps circle the player
inline constexpr uint32_t kLampOrbitRadius = 0x577EE8;

inline constexpr uint32_t kTrailActive = 0x577EC4;      // int, 1 while the player crosses open ground
inline constexpr uint32_t kTrailCells = 0x578020;       // TrailCell[kTrailCapacity], oldest first
inline constexpr uint32_t kTrailLength = 0x544608;      // cells in use
inline constexpr uint32_t kTrailHit = 0x577F14;         // a ball or the digger touched the trail in this step
inline constexpr uint32_t kTrailHitCellX = 0x577F18;
inline constexpr uint32_t kTrailHitCellZ = 0x577F1C;
inline constexpr uint32_t kTrailFireTimer = 0x579930;   // ms; the fire moves one cell every 17 ms

inline constexpr uint32_t kPlayerDied = 0x577F10;       // set by the step, consumed at the start of the next one
inline constexpr uint32_t kPlayerDiedByContact = 0x579994;  // mine or chaser; asks for the shock wave

// ---------------------------------------------------------------------------------------------
// Enemies
// ---------------------------------------------------------------------------------------------
inline constexpr uint32_t kEnemySpeedFactor = 0x577E4C; // float, 0.3 after the slow bonus, + 0.0001 per ms up to 1

inline constexpr uint32_t kBalls = 0x578828;            // Ball[]
inline constexpr uint32_t kBallCount = 0x547E18;

inline constexpr uint32_t kMines = 0x547D38;            // Mine[]
inline constexpr uint32_t kMineCount = 0x544728;

// The digger runs in straight lines over the whole field and removes 4 x 4 filled cells around it.
inline constexpr uint32_t kDiggerX = 0x5446D8;          // float, world units
inline constexpr uint32_t kDiggerZ = 0x5446DC;
inline constexpr uint32_t kDiggerSpeed = 0x5446E0;      // float, units per ms; 0 = no digger
inline constexpr uint32_t kDiggerVelocityX = 0x5446E4;
inline constexpr uint32_t kDiggerVelocityZ = 0x5446E8;
inline constexpr uint32_t kDiggerDistanceLeft = 0x5446EC;  // float, units until it picks a new direction
inline constexpr uint32_t kDiggerSpin = 0x5446F0;       // int, 2048
inline constexpr uint32_t kDiggerBobPhase = 0x5446F4;   // float, radians
inline constexpr uint32_t kDiggerMustTurn = 0x5446FC;   // set when a ball bounces off it

// The chaser flies towards the player and kills on contact. It ignores the field.
inline constexpr uint32_t kChaserX = 0x544700;          // float, world units
inline constexpr uint32_t kChaserY = 0x544704;          // sinks from 0.25 to 0.022
inline constexpr uint32_t kChaserZ = 0x544708;
inline constexpr uint32_t kChaserSpeed = 0x54470C;      // float, units per ms; 0 = no chaser
inline constexpr uint32_t kChaserDirectionSign = 0x544710;  // float, 1 = towards the player; -1 = away, while dying or after a clear
inline constexpr uint32_t kChaserSpin = 0x544714;       // float, radians
inline constexpr uint32_t kChaserPulsePhase = 0x544718; // float, radians; beeps once per turn
inline constexpr uint32_t kChaserDirectionX = 0x54471C; // float, unit vector * enemy speed factor
inline constexpr uint32_t kChaserDirectionZ = 0x544720;
inline constexpr uint32_t kChaserClock = 0x544724;      // int ms, never reset; aims for 4096 ms, then keeps its course for 4096 ms

// ---------------------------------------------------------------------------------------------
// Bonuses and temporary effects
// ---------------------------------------------------------------------------------------------
inline constexpr uint32_t kBonuses = 0x544640;          // Bonus[kBonusCount], index = BonusKind
inline constexpr uint32_t kBonusLabels = 0x577F58;      // BonusLabel[kBonusLabelCount]
inline constexpr uint32_t kBonusSpin = 0x577EEC;        // int, 2048
inline constexpr uint32_t kLifeBonusProgress = 0x577E74;  // int, net captured cells since the last life bonus

inline constexpr uint32_t kPictureBrightness = 0x535C20;  // float, 1 = normal; 0 after the darkness surprise
inline constexpr uint32_t kBrightnessRecovery = 0x578820; // float per ms
inline constexpr uint32_t kCameraPullBack = 0x577F2C;   // float, units
inline constexpr uint32_t kCameraPullBackRate = 0x577F30;  // float per ms, 0 = effect off
inline constexpr uint32_t kCameraSwayAmplitude = 0x577F38; // float, 2048; 0 = effect off
inline constexpr uint32_t kCameraSwayPhase = 0x577F3C;  // float, radians
inline constexpr uint32_t kCameraSwayRoll = 0x577F40;   // int, 2048

// ---------------------------------------------------------------------------------------------
// Clock, session and progress
// ---------------------------------------------------------------------------------------------
inline constexpr uint32_t kStepLengthMs = 0x577ECC;     // int, mean frame time * speed factor, truncated
inline constexpr uint32_t kSpeedFactor = 0x577E38;      // float, 0.8 … 1.05; 1 at option 800
inline constexpr uint32_t kTimeLeftMs = 0x577E64;       // int; the counter shows it divided by 1024
inline constexpr uint32_t kLevelTimeSeconds = 0x577E48; // int, always 60 ("seconds" of 1024 ms)
inline constexpr uint32_t kRandomState = 0x43F5E0;      // C runtime generator, shared by everything

inline constexpr uint32_t kLives = 0x577E60;            // int, starts at 3
inline constexpr uint32_t kScore = 0x577E70;            // int, never below 0
inline constexpr uint32_t kScorePerCell = 0x577E40;     // float
inline constexpr uint32_t kPercent = 0x577E6C;          // int, may pass 100
inline constexpr uint32_t kLevelNumber = 0x577E68;      // int, 1-based inside the mode
inline constexpr uint32_t kLevelsInMode = 0x577E3C;     // int
inline constexpr uint32_t kRoundStartLives = 0x577F44;
inline constexpr uint32_t kRoundStartScore = 0x577F48;
inline constexpr uint32_t kGameMode = 0x5B1DE0;         // int, index of the level group; -1 = left the choice
inline constexpr uint32_t kRestartsLeft = 0x5AFFA8;     // int, 5 at the start of a game
inline constexpr uint32_t kLevelCounts = 0x5B0074;      // uint32 per mode
inline constexpr uint32_t kFirstLevelIndexes = 0x5B0094;  // uint32 per mode
inline constexpr uint32_t kLevelTable = 0x5B00B4;       // LevelRecord[]

// ---------------------------------------------------------------------------------------------
// Input (written by read_play_input, 0x417800)
// ---------------------------------------------------------------------------------------------
inline constexpr uint32_t kInputForward = 0x577EF0;     // int, +z
inline constexpr uint32_t kInputBackward = 0x577EF4;    // -z
inline constexpr uint32_t kInputLeft = 0x577EF8;        // -x
inline constexpr uint32_t kInputRight = 0x577EFC;       // +x
inline constexpr uint32_t kLeaveRequested = 0x577F00;   // leave the round
inline constexpr uint32_t kLeaveConfirmed = 0x577F28;   // … without asking
inline constexpr uint32_t kPauseRequested = 0x577F04;   // also set together with the next two
inline constexpr uint32_t kSaveRequested = 0x577F08;
inline constexpr uint32_t kLoadRequested = 0x577F0C;
inline constexpr uint32_t kKeyForward = 0x5B1CD4;       // configured virtual keys, beside the arrows
inline constexpr uint32_t kKeyBackward = 0x5B1CD8;
inline constexpr uint32_t kKeyLeft = 0x5B1CDC;
inline constexpr uint32_t kKeyRight = 0x5B1CE0;

// ---------------------------------------------------------------------------------------------
// Camera. There is one view and no camera mode; scripted sequences move the same variables.
// ---------------------------------------------------------------------------------------------
inline constexpr uint32_t kCameraX = 0x577EA8;          // float, world units
inline constexpr uint32_t kCameraY = 0x577EAC;          // 0.103 in play
inline constexpr uint32_t kCameraZ = 0x577EB0;
inline constexpr uint32_t kCameraYaw = 0x577EB8;        // int, 2048
inline constexpr uint32_t kCameraPitch = 0x577EBC;      // int, 2048; -302 in play
inline constexpr uint32_t kCameraRoll = 0x577EC0;       // int, 2048; the sway is added when it is used

// ---------------------------------------------------------------------------------------------
// Particles. Decoration, but every one of them draws from kRandomState when it is created.
// ---------------------------------------------------------------------------------------------
inline constexpr uint32_t kBurstParticles = 0x547E28;       // Particle[512]: burned trail, exploded mine or chaser
inline constexpr uint32_t kBurstParticleCount = 0x579988;
inline constexpr uint32_t kBurstTimeLeftMs = 0x57998C;      // int
inline constexpr uint32_t kBurstColour = 0x54463C;          // 0xRRGGBB
inline constexpr uint32_t kWallParticles = 0x547438;        // Particle[96]: broken filled cells; y < 0 = free
inline constexpr uint32_t kPlayerWreckParticles = 0x544738; // Particle[480], three colours
inline constexpr uint32_t kDiggerParticles = 0x578D30;      // Particle[128]
inline constexpr uint32_t kDiggerParticleCursor = 0x5446F8;
inline constexpr uint32_t kBonusParticles = 0x53FE08;       // Particle[kBonusCount][128]
inline constexpr uint32_t kBonusParticleAges = 0x544624;    // uint32[kBonusCount], ms; >= 2500 = finished

}  // namespace airxonix
