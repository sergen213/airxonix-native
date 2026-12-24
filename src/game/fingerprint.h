#pragma once
// One number for the whole state of a game: two runs are equal as long as their fingerprints are. Replays store it.
#include <cstdint>

namespace airxonix::game {
struct Game;
uint64_t fingerprint(const Game&);
} // namespace airxonix::game
