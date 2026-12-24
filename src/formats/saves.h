#pragma once
// The three small files the game and the engine write. They are memory images; a file of any other length is rejected
// by these readers although the original would load what is there.
#include <array>
#include <optional>
#include <string>
#include <vector>
#include "formats/reader.h"
#include "game/state.h"

namespace airxonix::formats {
// gameinf.bin: options, keys and save slots. `problems` lists values the game's own menus cannot produce.
std::optional<GuestSettings> read_settings(Bytes, std::string& error);
std::vector<std::string> check(const GuestSettings&);

// hscore.bin: eight tables, the first six used (indexed by GameMode).
using HighScores = std::array<HighScoreTable, 8>;
std::optional<HighScores> read_high_scores(Bytes, std::string& error);
std::vector<std::string> check(const HighScores&);
std::string score_name(const HighScoreTable&, size_t row);

// setup.bin: choices of the engine's start dialog. The last 0x68 bytes belong to the engine and are not interpreted.
struct SetupDevice { uint32_t id = 0, screen_width = 0; std::array<uint32_t, 4> options{}; };
struct Setup {
    uint32_t sound = 0, joystick = 0, dialog_choice = 0, system_keys = 0, selected_device = 0;
    std::vector<SetupDevice> devices;
};
inline constexpr size_t kSetupSize = 0x380, kSetupOpaque = 0x68, kSetupMaxDevices = 32;
std::optional<Setup> read_setup(Bytes, std::string& error);
} // namespace airxonix::formats
