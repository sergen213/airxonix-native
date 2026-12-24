#pragma once
// What the game-neutral installer needs to know about AirXonix. No Qt.
#include <string>
#include "installer/installer.h"

namespace airxonix {
inline constexpr const char* kAppName = "airxonix-native";

// The six known editions of 1.37 are told apart by program.exe. The argument is unused.
axy::installer::GameDescription game_description(const std::filesystem::path& program = {});
// Beside the running program, or in the build tree's src/app directory.
std::filesystem::path find_game_program();
bool has_music(const std::filesystem::path& game_dir);

// People often keep their registration as a text ("...registration....txt" with a "Name:" and a "Code:" line) beside the
// medium or inside the archive. Says only whether there is one; nothing of it is kept, logged or shown.
bool has_registration_note(const std::filesystem::path& source);
// Only after the user has explicitly agreed: hands name and code to the game's own registration dialog, through the
// standard input of `program --register`. Returns a problem for the user, or an empty string.
std::string submit_registration_note(const std::filesystem::path& program, const std::filesystem::path& source, const std::filesystem::path& game_dir, const axy::Paths&);
} // namespace airxonix
