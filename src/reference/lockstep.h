#pragma once
// The whole native game beside the whole original. Both begin with the same clock and the same files of the player and get
// the same keys at the same pictures; after every picture everything is compared.
#include <filesystem>
#include <memory>
#include <string>
#include <vector>
#include "reference/original_player.h"
#include "reference/state_map.h"
#include "reference/watch.h"

namespace airxonix::reference {
struct LockstepOptions {
    PlayOptions play;
    std::filesystem::path dump;                 // folder for both pictures of the first difference
    std::vector<std::string> ignored;           // beginnings of field names
    uint32_t differing_steps = 1;               // stop after so many
    bool compare_pictures = true;
};
struct LockstepResult {
    uint64_t steps = 0, differing = 0, sounds = 0, draws = 0, file_changes = 0;
    Differences untouched;                      // variables that no side has written since the first picture, with other contents
    std::string error;                          // the run itself failed
    bool equal() const { return error.empty() && steps && !differing; }
};
LockstepResult run_lockstep(const LockstepOptions&);
} // namespace airxonix::reference
