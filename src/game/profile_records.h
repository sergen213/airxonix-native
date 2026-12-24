#pragma once
// Screens, menu lines and the files of the player. The records are the files' own layout: plain memory images without
// version, checksum or terminator. See docs/menu-flow.md, docs/save-compatibility.md and docs/level-format.md.
#include <array>
#include <cstddef>
#include <cstdint>
#include "game/records.h"

namespace airxonix {
// Each screen is a loop of its own that ends its picture itself.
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

// The text layer: 15 rows of 40 cells, each (character - 0x20) << 24 | 0xRRGGBB.
inline constexpr int kTextColumns = 40;
inline constexpr int kTextRows = 15;
// The prompt for a name stands in these cells of the high-score screen.
inline constexpr int kNamePromptCell = 14 * kTextColumns + 12, kNamePromptLength = 15;

enum class MainMenuLine : uint32_t { NewGame, Options, HighScores, Information, Exit };
enum class OptionsLine : uint32_t { Speed, Sound, Music, Speech, Controls, Return };
// The lines of GameSelect are the groups, then "load game". SaveGame and LoadGame have nine slots, then "return".
enum class GameMenuLine : uint32_t { Quit, Save, Load, Return };  // Escape marks Load for the fade-out, but means Return
inline constexpr uint32_t kMainMenuLineCount = 5;
inline constexpr uint32_t kOptionsLineCount = 6;
inline constexpr uint32_t kGameMenuLineCount = 4;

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

// The level table: the resource SOUNDINF of the program.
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
}  // namespace airxonix
