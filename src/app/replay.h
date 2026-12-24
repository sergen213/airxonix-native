#pragma once
// A replay is the recorded input of one session plus everything that input depended on: the step length, the clock's
// start, the screen shape and the player's own small save files. The game is deterministic under these conditions, which
// the periodic state hashes verify. No original resource is stored.
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>
#include "app/input.h"

namespace airxonix {
struct ReplayEvent { uint64_t step; InputEvent input; };
struct ReplayMark { uint64_t step; std::string kind; int value = 0; };   // "level", "capture", "bonus", "score", "death", "time over", "clear"
struct Replay {
    static constexpr int kVersion = 2;
    std::string game = "airxonix", edition, application, created;         // edition: Build::id
    int step_ms = 8, screen_height = 960;
    double aspect = 4.0 / 3.0;
    uint32_t clock_start = 60'000;
    bool sound = true;                                                    // the game keeps this switch in its own data
    uint64_t steps = 0;
    int mode = -1, level = 0, score = 0;                                  // of the session's last state
    std::string profile;
    std::string custom_level;                                             // text of the level that was played instead of the first one
    // The player's options and high scores at the start: both change what happens. The game reads no other file of the
    // profile; a setup.bin taken over from the original has a private part and must never get in here.
    static constexpr const char* kFiles[] = {"gameinf.bin", "hscore.bin"};
    std::map<std::string, std::string> files;                             // name -> contents
    std::vector<ReplayEvent> events;
    std::vector<ReplayMark> marks;
    std::vector<std::pair<uint64_t, uint64_t>> hashes;                    // step -> fingerprint of the state

    bool save(const std::filesystem::path&, std::string& error) const;
    static bool load(const std::filesystem::path&, Replay&, std::string& error);
};
} // namespace airxonix
