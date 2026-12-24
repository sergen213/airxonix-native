#pragma once
// The game's writable data as a whole: to prove that two runs are equal, and to find where they are not.
#include <cstdint>
#include <string_view>

namespace airxonix {
// Guest main thread, between two steps. Leaves out the sound mixer, which runs in real time beside the game, and what depends on
// the machine or the wall clock.
uint64_t state_hash();
std::string_view writable_data();
inline constexpr uint32_t kWritableDataBegin = 0x43c000, kWritableDataEnd = 0x5b4000; // .data and .bss; every build has them in this place, though the variables inside may lie elsewhere
} // namespace airxonix
