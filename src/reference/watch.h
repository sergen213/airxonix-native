#pragma once
// Hooks on the running original that serve every tool here: single sounds, turned models, chosen texture pages.
#include <cstdint>
#include <vector>
#include "guest/guest.h"

namespace airxonix::reference {
struct SingleSoundCall { int sound = 0, left = 0, right = 0; bool operator==(const SingleSoundCall&) const = default; };

// Hooks a function of the reference build in the running one. Returns the address that runs the original, 0 = impossible.
uint32_t hook_original(uint32_t reference_address, const char* name, axy::guest::Handler);

void install_watches();                                 // after the program is loaded, before it runs
bool on_main_thread();                                  // of the program; the engine has another one for the sound
std::vector<SingleSoundCall>& single_sounds();          // since the last picture; the owner of the pictures empties it
} // namespace airxonix::reference
