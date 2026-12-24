#pragma once
// Where the native data file of an installation is, and how it gets there.
#include <filesystem>
#include <memory>
#include <string>
#include "data/game_data.h"

namespace airxonix::data {
inline constexpr const char* kFileName = "airxonix.data";       // beside the music

// Import: takes the data out of program.exe and writes the file. False with a reason when the edition is unknown.
bool prepare(const std::filesystem::path& game_dir, std::string& error);
// The data of an installation. When the file is missing, damaged or of an older version, it is taken from program.exe once
// more. It is only written where our own import has been; a copy used in place is read that way at every start.
std::shared_ptr<const GameData> load_installed(const std::filesystem::path& game_dir, std::string& error);
} // namespace airxonix::data
