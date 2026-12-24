#pragma once
// Levels as data: the campaign in the user's program.exe, and user-authored levels with their own file format. No guest code
// here, so tools can use it alone; only install_custom_level() and its neighbours (level_install.cpp) need the runtime.
#include <array>
#include <bitset>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include "formats/pe.h"
#include "game/field_state.h"
#include "game/flow_state.h"

namespace airxonix {
// ---- places on the field -----------------------------------------------------------------------------
// Cells count from the near left corner: x to the right, z away from the viewer.
struct FieldPoint { float x = 0, z = 0; bool operator==(const FieldPoint&) const = default; };   // fractional cells, 0 ... 64
struct FieldCellIndex { int x = 0, z = 0; bool operator==(const FieldCellIndex&) const = default; };
inline constexpr int kFieldArea = kFieldCells * kFieldCells;
constexpr bool on_field(int x, int z) { return x >= 0 && z >= 0 && x < kFieldCells && z < kFieldCells; }
constexpr size_t cell_index(int x, int z) { return size_t(z * kFieldCells + x); }
using CellSet = std::bitset<size_t(kFieldArea)>; // by cell_index()

// ---- the original campaign ---------------------------------------------------------------------------
struct CampaignMode { std::string name; uint32_t levels = 0, first_record = 0; };  // the name in the edition's own language
struct Campaign {
    std::vector<CampaignMode> modes;
    std::vector<LevelRecord> records;   // only those a mode uses
    bool empty() const { return records.empty(); }
};
struct CampaignLevel { uint32_t mode, number, record; };                             // mode from 0, number from 1
std::vector<CampaignLevel> campaign_levels(const Campaign&);
// From the resource BIN/SOUNDINF, which holds the level table in every edition; empty with an error when it is unusable.
Campaign read_campaign(const formats::PeImage& program, std::string& error);

// ---- fixed by the game's code ------------------------------------------------------------------------
namespace rules {
inline constexpr int kObstacles = 5;
inline constexpr int kOriginalTimeLimit = 60;              // in the panel's "seconds" of 1024 ms
inline constexpr int kMinimumTimeLimit = 5, kMaximumTimeLimit = 99; // the panel has two digits
inline constexpr FieldCellIndex kOriginalStart{32, -3};    // outside the near edge
inline constexpr int kPlayerCellsPerSecond = 30;
inline constexpr float kBallSpacing = 5, kBallClearance = 4; // cells kept by the original's random placement (0x414230)
inline constexpr int kFirstBallCell = 4, kLastBallCell = 59;
inline constexpr float kBallContact = 3;                   // balls closer than this exchange their speeds
inline constexpr int kCellsPerSoftBall = 100, kCellsPerHardBall = 120, kCellsForDigger = 100; // taken off the goal
inline constexpr int kMinimumBonusDelay = 100, kMaximumBonusDelay = 1'000'000; // ms; the original's "not yet" is the latter
inline constexpr int kEnvironments = 12;                   // sets of three pictures the game draws one of
inline constexpr float kRoverSpeedUnit = 0.64f;            // cells per second for one unit of chaser_speed and digger_speed
}
// Cells the game fills for an obstacle, written the way start_round (0x417190) does it.
void fill_obstacle(CellSet&, ObstacleShape, int centre_x, int centre_z, int half_size);
void fill_border(CellSet&);

// ---- user-authored levels ----------------------------------------------------------------------------
struct BallStart {
    FieldPoint at;
    float heading = 45;                 // degrees: 0 = to the right, 90 = away from the viewer
    bool hard = false;
    bool operator==(const BallStart&) const = default;
};
struct CustomLevel {
    std::string name = "Untitled", author, description;
    LevelRecord record{};
    // Values no record can hold. They go into the game's state during and after its own set-up of the round.
    CellSet filled_cells;               // ground besides border and obstacles
    std::vector<BallStart> ball_starts; // at most as many of each kind as the record has; the game places the others at random
    std::optional<FieldCellIndex> player_start; // on filled ground; empty = the original's place
    int time_limit = rules::kOriginalTimeLimit;
    int required_percent = 100;         // of the original's own goal; the panel then counts to 100 for this part
    std::array<int, kBonusCount> first_bonus_delays{}; // ms from the start of play, index = BonusKind; 0 = drawn by the game
    int environment = 0;                // 1 ... kEnvironments, 0 = drawn by the game

    static CustomLevel blank();
};
bool operator==(const CustomLevel&, const CustomLevel&);
bool is_empty_obstacle(const LevelRecord&, int index);
CellSet ground_at_start(const CustomLevel&); // border, obstacles and own cells

inline constexpr int kLevelFormatVersion = 1;
inline constexpr const char *kLevelExtension = ".axxlevel", *kPackExtension = ".axxpack";
std::string to_text(const CustomLevel&);     // *.axxlevel, JSON
std::optional<CustomLevel> parse_level(std::string_view text, std::string& error);
bool save_level(const CustomLevel&, const std::filesystem::path&, std::string& error);

// *.axxpack: a zip with pack.json and levels/*.axxlevel. Only text written by this program goes in, never game data.
struct LevelPack {
    std::string name = "Untitled", author, description;
    std::vector<CustomLevel> levels;
};
// Refuses levels that cannot be played, and copies of `originals`.
bool save_pack(const LevelPack&, const std::filesystem::path&, std::span<const LevelRecord> originals, std::string& error);
std::optional<LevelPack> load_pack(const std::filesystem::path&, std::string& error);
// Either kind of file; a pack gives its first level.
std::optional<CustomLevel> load_level(const std::filesystem::path&, std::string& error);

// ---- checks ------------------------------------------------------------------------------------------
enum class Severity { Info, Warning, Error };   // an error means the level must not be started
struct Problem {
    Severity severity;
    std::string code, text;                     // code is stable, for tools and tests
    std::optional<FieldPoint> where;
};
struct Regions {                                // open ground connected over the four sides, as the capture sees it
    std::vector<uint16_t> number = std::vector<uint16_t>(size_t(kFieldArea)); // by cell, 0 = filled
    std::vector<int> cells;                     // size of region 1, 2, ...
};
Regions find_regions(const CellSet& filled);
struct FieldAnalysis {
    CellSet filled;                             // at the start
    CellSet ball_places;                        // where the original may put a ball at random
    Regions regions;
    int filled_count = 0, open_count = 0;
    int full_goal = 0, goal = 0;                // cells for 100 percent in the original, and with required_percent
};
FieldAnalysis analyse(const CustomLevel&);
std::vector<Problem> validate(const CustomLevel&); // errors first
bool playable(std::span<const Problem>);        // no errors
// True when the ground at the start is that of an original level, or everything the record says is.
bool copies_original(const CustomLevel&, std::span<const LevelRecord> originals);

// ---- in the running game (level_install.cpp) ------------------------------------------------------------
// Makes the original load `level` in place of the first level of whichever mode the player starts. Menus and everything else
// stay the game's own; later levels of the mode are the original ones. Call after start_game(). False when the level has
// errors (some would hang the game) or the game's code is not as expected. Calling again replaces the level.
bool install_custom_level(const CustomLevel& level, std::string& error);
void remove_custom_level();
bool custom_level_active();                     // the round being played is the installed level
} // namespace airxonix
