#pragma once
// Finds the user's own copies for the tests that run the original program:
//   AIRXONIX_GAMES_DIR=<folder>   every folder below it (at most three deep) with a known program.exe, one per build
//   AIRXONIX_GAME_DIR=<folder with program.exe>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <string>
#include "core/paths.h"
#include "formats/builds.h"

namespace airxonix::test {
inline const std::map<std::string, std::filesystem::path>& games() {
    static const auto found = [] {
        namespace fs = std::filesystem;
        std::map<std::string, fs::path> out;
        const auto add = [&](const fs::path& dir) {
            if (const auto program = axy::resolve_nocase(dir, "program.exe"))
                if (const Build* build = identify_build(*program)) out.emplace(build->id, dir);
        };
        if (const char* one = std::getenv("AIRXONIX_GAME_DIR")) add(one);
        if (const char* many = std::getenv("AIRXONIX_GAMES_DIR")) {
            std::error_code ec;
            for (auto it = fs::recursive_directory_iterator(many, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
                if (it.depth() >= 2) it.disable_recursion_pending();
                if (it->is_directory(ec)) add(it->path());
            }
        }
        return out;
    }();
    return found;
}
inline const std::filesystem::path* game_of(const std::string& build) {
    const auto it = games().find(build);
    return it == games().end() ? nullptr : &it->second;
}
} // namespace airxonix::test
