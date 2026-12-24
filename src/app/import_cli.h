#pragma once
#include <optional>
#include <string>
#include <vector>

namespace airxonix {
enum class ImportExit { Ok = 0, Failed = 1, Usage = 2, NotFound = 3, BadMedia = 4, NoSpace = 5, AlreadyImported = 6, Invalid = 7, Unsupported = 8, WrongGame = 9, SeveralEditions = 10, Cancelled = 130 };

// Runs --import-media, --import-iso, --import-cue, --import-archive, --import-installer, --import-dir,
// --list-installations, --verify-installation, --validate-assets and --repair-installation, and returns the exit
// status. nullopt when none of them is present. `args` is without argv[0].
std::optional<int> import_cli_main(const std::vector<std::string>& args);
} // namespace airxonix
