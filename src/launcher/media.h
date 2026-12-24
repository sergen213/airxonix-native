#pragma once
// What the game-neutral installer needs to know about AirXonix. No Qt.
#include "installer/installer.h"

namespace airxonix {
inline constexpr const char* kAppName = "airxonix-native";

// The six known editions of 1.37 are told apart by program.exe.
axy::installer::GameDescription game_description();
bool has_music(const std::filesystem::path& game_dir);
} // namespace airxonix
