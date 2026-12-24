#pragma once
// The three small files the game and the engine write; layouts in game/flow_state.h. They are memory images; a file of any
// other length is rejected by these readers although the original would load what is there.
#include <array>
#include <optional>
#include <span>
#include <string>
#include <vector>
#include "formats/reader.h"
#include "game/profile_records.h"

namespace airxonix::formats {
// gameinf.bin: options, keys and saved games. `check` lists values the game's own menus cannot produce.
std::optional<GameOptions> read_options(Bytes, std::string& error);
std::vector<std::string> check(const GameOptions&);

// hscore.bin: eight tables, the first five used.
std::optional<HighScoreFile> read_high_scores(Bytes, std::string& error);
std::vector<std::string> check(const HighScoreFile&);
std::string score_name(const HighScoreTable&, size_t row);

// setup.bin: choices of the engine's start dialog. The registration block at its end is private: read_setup() leaves it out, and
// whoever keeps the file in memory calls hide_registration() first, which overwrites it with zeros.
struct Setup {
    bool sound = false, joystick = false;
    uint32_t selected_device = 0;
    std::vector<SetupDevice> devices;
};
void hide_registration(std::span<uint8_t> file);
std::optional<Setup> read_setup(Bytes, std::string& error);
} // namespace airxonix::formats
