#pragma once
#include <functional>
#include <memory>
#include "core/paths.h"
#include "installer/installer.h"

namespace airxonix::launcher {
// The installer as values, so tests can run every wizard state without media.
struct InstallerApi {
    std::function<axy::installer::MediaInfo(const std::filesystem::path& source, const std::atomic<bool>& cancel)> inspect;
    std::function<axy::installer::Result(const std::filesystem::path& source, const std::filesystem::path& root, const axy::installer::ProgressFn&, const std::atomic<bool>& cancel)> import_media;
    std::function<axy::installer::Result(const axy::installer::Installation&, const std::filesystem::path& source, const axy::installer::ProgressFn&, const std::atomic<bool>& cancel)> repair;
    std::function<axy::installer::Validation(const std::filesystem::path& game_dir, bool full_hash)> validate;
    std::function<std::vector<axy::installer::Installation>()> list, detect_external;
    std::function<std::vector<std::filesystem::path>()> find_media;
    std::function<axy::installer::Result(const std::filesystem::path& dir)> register_directory;
    std::function<std::filesystem::path(const axy::installer::Installation&)> source_of;
};
InstallerApi native_installer(const axy::Paths&, const std::filesystem::path& game_binary);

struct Services {
    axy::Paths paths;
    InstallerApi installer;
    std::filesystem::path game_binary, editor_binary;
    std::vector<std::string> directory_arguments; // --config-dir and --data-dir as given to the launcher; for every run of the game
};
} // namespace airxonix::launcher
