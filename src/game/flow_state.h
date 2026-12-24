// Guest-memory map of the AirXonix 1.37 program flow: screens, menus, saved games, options and scores
// (program.exe, Milka English build, image base 0x400000, no relocations). Other builds are shifted; see builds.h.
//
// Every k… address constant is a guest virtual address, never a host pointer. The structs mirror the guest's own
// records and files, so they may be laid over guest memory or over a file image directly.
// The field, the level record and the running round are in field_state.h.
//
// The evidence is in docs/menu-flow.md, docs/level-format.md and docs/save-compatibility.md.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "game/field_state.h"

namespace airxonix {

// ---------------------------------------------------------------------------------------------
// Screens
// ---------------------------------------------------------------------------------------------
// Each screen is a loop of its own that ends its picture with RenderEnd (0x405CE0). The program has exactly these 18
// calls, so the return address on the stack says which loop is running. kScreenSites holds them all.
enum class FlowScreen : uint8_t {
    MainMenu,          // also the fade to black before the program ends: is_closing()
    Options,
    Controls,
    GameSelect,
    SaveGame,          // from the menu and from a running round
    LoadGame,
    HighScores,        // also the entry of a name: is_entering_name()
    HelpRules,
    HelpObjects,
    LevelTitle,        // "level n" over the field; keys are not read
    LevelTitlePlain,   // the same on black, used when the device cannot blend
    LevelStart,        // the flying device comes down; no input
    Play,              // a frame with kPlayerDied set and kTimeLeftMs == 0 is the moment the time ran out
    LifeLost,          // game over when kLives == 0; the sign appears three seconds later
    LevelClear,
    ModeComplete,      // after the last level of a group
    Pause,
    GameMenu,          // Escape during play: leave, save, load, continue
};

// The chosen line and the "takes keys now" flag of a loop are local variables. The offsets lead from the stack pointer
// after the return of RenderEnd (Regs::esp in a hook of RenderEnd) to an int32; -1 = the loop has none.
// A key pressed before the flag is set is thrown away: every loop empties the key queue when its fade-in ends.
struct ScreenSite {
    uint32_t return_address;
    FlowScreen screen;
    int16_t line_offset;    // chosen line; for the high scores the table shown
    int16_t ready_offset;   // int, 1 = takes keys. The menus clear it when they start to fade out, HighScores and Help* do not
};
inline constexpr std::array<ScreenSite, 18> kScreenSites{{
    {0x40F502, FlowScreen::HighScores, 0xA8, 0x2C},
    {0x40F804, FlowScreen::HelpRules, -1, 0x14},
    {0x40FE8C, FlowScreen::HelpObjects, -1, 0x28},
    {0x410412, FlowScreen::Controls, -1, 0x14},
    {0x410978, FlowScreen::GameSelect, 0x14, 0x18},
    {0x410D89, FlowScreen::SaveGame, 0x10, 0x18},
    {0x4111C9, FlowScreen::LoadGame, 0x10, 0x18},
    {0x412483, FlowScreen::MainMenu, 0x14, 0x28},
    {0x412F20, FlowScreen::Options, 0x18, 0x20},
    {0x418D65, FlowScreen::Play, -1, -1},
    {0x41955E, FlowScreen::LevelClear, -1, -1},
    {0x419F65, FlowScreen::ModeComplete, -1, -1},
    {0x41AF6F, FlowScreen::LifeLost, -1, -1},
    {0x41B543, FlowScreen::LevelStart, -1, -1},
    {0x41BBB0, FlowScreen::LevelTitle, -1, -1},
    {0x41BE24, FlowScreen::LevelTitlePlain, -1, -1},
    {0x41C4C7, FlowScreen::Pause, -1, -1},
    {0x41CE08, FlowScreen::GameMenu, 0x14, -1},
}};

// float; the drift of the menu's background, + 0.0004. Choosing "Exit" makes it negative and nothing resets it.
inline constexpr uint32_t kMenuBackgroundDrift = 0x43DC4C;
constexpr bool is_closing(float menu_background_drift) { return menu_background_drift < 0; }

// ---------------------------------------------------------------------------------------------
// Text layer: 15 rows of 40 cells, each (character - 0x20) << 24 | 0xRRGGBB
// ---------------------------------------------------------------------------------------------
inline constexpr uint32_t kTextCells = 0x516AB0;
inline constexpr int kTextColumns = 40;
inline constexpr int kTextRows = 15;
// The prompt for a name stands in these cells of the high-score screen; they are blank while the tables are only shown.
inline constexpr uint32_t kNamePromptCells = kTextCells + (14 * kTextColumns + 12) * 4;
inline constexpr int kNamePromptLength = 15;
constexpr bool is_entering_name(const uint32_t* name_prompt_cells) {
    for (int i = 0; i < kNamePromptLength; ++i)
        if (name_prompt_cells[i] >> 24) return true;
    return false;
}

// ---------------------------------------------------------------------------------------------
// Menu lines
// ---------------------------------------------------------------------------------------------
enum class MainMenuLine : uint32_t { NewGame, Options, HighScores, Information, Exit };
enum class OptionsLine : uint32_t { Speed, Sound, Music, Speech, Controls, Return };
// The lines of GameSelect are the groups, then "load game". SaveGame and LoadGame have nine slots, then "return".
enum class GameMenuLine : uint32_t { Quit, Save, Load, Return };  // Escape marks Load for the fade-out, but means Return
inline constexpr uint32_t kMainMenuLineCount = 5;
inline constexpr uint32_t kOptionsLineCount = 6;
inline constexpr uint32_t kGameMenuLineCount = 4;

// Button sizes and brightness; the chosen button grows from 1.0 to 1.15 in 150 ms, the others shrink back.
inline constexpr uint32_t kMainMenuLineBrightness = 0x43DC58;  // float[kMainMenuLineCount], 0.6 … 1.0
inline constexpr uint32_t kMainMenuLineScale = 0x43DC70;       // float[kMainMenuLineCount], 1.0 … 1.15
inline constexpr uint32_t kOptionsLineBrightness = 0x43DC88;   // float[kOptionsLineCount]
inline constexpr uint32_t kOptionsLineScale = 0x43DCA0;        // float[kOptionsLineCount]

inline constexpr uint32_t kMenuFrameMs = 0x53F528;             // int, GetTickCount difference, at most 100

// ---------------------------------------------------------------------------------------------
// Files. Each is a plain memory image without version, checksum or terminator.
// ---------------------------------------------------------------------------------------------
#pragma pack(push, 1)

struct SaveSlot {
    uint32_t used;
    uint32_t mode;           // index of the level group
    uint32_t level;          // 1-based
    int32_t score;           // score and lives at the start of that level
    int32_t lives;
    int32_t restarts_left;   // may be below 0: see docs/save-compatibility.md
};
static_assert(sizeof(SaveSlot) == 24);

// gameinf.bin
struct GameOptions {
    float speed;             // 0 … 1000; speed factor = 1 + (speed - 800) * 0.00025
    float sound_volume;      // 0 … 1000; kSound = 0, or value * 0.00075 + 0.25
    float music_volume;      // 0 … 1000; the same for kMusic
    uint32_t game_select_line;   // last line confirmed in the game choice; mode count = "load game"
    uint32_t high_score_mode;    // table shown first: the group played last
    uint32_t key_forward;    // extra virtual keys beside the arrows
    uint32_t key_backward;
    uint32_t key_left;
    uint32_t key_right;
    uint32_t speech;         // spoken comments, 0 or 1
    SaveSlot slots[10];      // the menus reach the first nine
    uint32_t last_slot;      // last line confirmed in the save or load screen; 9 = "return"
};
static_assert(sizeof(GameOptions) == 284);
static_assert(offsetof(GameOptions, slots) == 0x28);
static_assert(offsetof(GameOptions, last_slot) == 0x118);

struct HighScoreTable {
    char names[10][16];      // not terminated, filled up with '.'
    uint32_t scores[10];     // falling
};
static_assert(sizeof(HighScoreTable) == 200);

// hscore.bin; index = level group, five are used
struct HighScoreFile {
    HighScoreTable tables[8];
};
static_assert(sizeof(HighScoreFile) == 1600);

struct SetupDevice {
    uint32_t identifier;     // derived from the device's description
    uint32_t screen_width;
    uint32_t mipmaps;
    uint32_t wait_for_vertical_blank;
    uint32_t high_quality_objects;
    uint32_t high_quality_textures;
};
static_assert(sizeof(SetupDevice) == 24);

// setup.bin, owned by the engine's start dialog
struct SetupFile {
    uint32_t show_software_warning;
    uint32_t sound;
    uint32_t joystick;       // bits 0 … 3 sensitivity 0 … 2, bit 4 in use
    uint32_t allow_alt_tab;
    uint32_t device_identifier;
    uint32_t device_count;
    SetupDevice devices[32];
    uint8_t registration[128];   // private; copy unchanged, never show or log
};
static_assert(sizeof(SetupFile) == 920);
static_assert(offsetof(SetupFile, registration) == 0x318);

#pragma pack(pop)

inline constexpr uint32_t kSaveSlotCount = 9;           // reachable in the menus
inline constexpr uint32_t kHighScoreRows = 10;
inline constexpr uint32_t kHighScoreNameLength = 16;

inline constexpr uint32_t kGameOptions = 0x5B1CC0;      // GameOptions, image of gameinf.bin
inline constexpr uint32_t kHighScoreFile = 0x53F530;    // HighScoreFile, image of hscore.bin
inline constexpr uint32_t kShownHighScores = 0x53FC08;  // HighScoreTable, working copy of the table on the screen
inline constexpr uint32_t kSetupFile = 0x44ADC8;        // SetupFile, image of setup.bin

inline constexpr uint32_t kNewKeys = 0x53FD84;          // uint32[4], keys chosen but not yet accepted in "controls"

// ---------------------------------------------------------------------------------------------
// Level table: the resource SOUNDINF, copied to 0x5B0010 once at the start and only read afterwards
// ---------------------------------------------------------------------------------------------
inline constexpr uint32_t kModeCapacity = 8;
inline constexpr uint32_t kModeNameSize = 12;           // 11 characters, padded with spaces, and a zero
inline constexpr uint32_t kLevelTableCapacity = 256;    // 82 are used, the rest is filler
#pragma pack(push, 1)
struct LevelTable {
    uint32_t mode_count;
    char mode_names[kModeCapacity][kModeNameSize];
    uint32_t level_counts[kModeCapacity];
    uint32_t first_levels[kModeCapacity];               // index into levels
    LevelRecord levels[kLevelTableCapacity];
};
#pragma pack(pop)
static_assert(sizeof(LevelTable) == 7332);
static_assert(offsetof(LevelTable, level_counts) == 0x64);
static_assert(offsetof(LevelTable, levels) == 0xA4);
inline constexpr uint32_t kLevelTableResource = 0x5B0010;  // LevelTable
static_assert(kLevelTableResource + offsetof(LevelTable, level_counts) == kLevelCounts);
static_assert(kLevelTableResource + offsetof(LevelTable, first_levels) == kFirstLevelIndexes);
static_assert(kLevelTableResource + offsetof(LevelTable, levels) == kLevelTable);

// ---------------------------------------------------------------------------------------------
// One session (0x422710)
// ---------------------------------------------------------------------------------------------
inline constexpr uint32_t kContinueFromRecord = 0x5B1DDC;  // int, 1 = start with the next three instead of level 1
inline constexpr uint32_t kResumeLevelIndex = 0x5AFF8C;    // 0-based
inline constexpr uint32_t kResumeScore = 0x5B1DE4;
inline constexpr uint32_t kResumeLives = 0x5AFF98;
inline constexpr uint32_t kStartAgain = 0x5AFFE4;          // int, 1 = begin again instead of returning to the menu

}  // namespace airxonix
