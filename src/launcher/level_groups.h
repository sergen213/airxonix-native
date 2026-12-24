#pragma once
// What the launcher shows about an installed edition without running it. No Qt and no game code.
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace airxonix {
struct LevelGroup { std::string name; uint32_t levels = 0; }; // name: UTF-8, as the edition spells it
// The groups of levels ("types of game") from the level table in airxonix.data or, without it, in program.exe. Empty when it cannot be read.
std::vector<LevelGroup> read_level_groups(const std::filesystem::path& game_dir);

// Every edition writes text in this code page; control characters are left out.
std::string from_windows_1250(std::string_view);
} // namespace airxonix
