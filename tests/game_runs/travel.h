#pragma once
// From a running round to any level, the way the game itself does it after loading a saved game in the middle of a round.
#include "game/game.h"

namespace airxonix {
// Game thread, while the screen is Play. The round is left without a question, and the level begins with 3 lives and no points.
inline void travel_to(game::Game& g, int mode, int level) {
    g.progress.mode = mode;
    g.progress.restarts_left = 6;                       // leaving takes one off
    g.progress.start_again = g.progress.resume = true;
    g.progress.resumed_level = uint32_t(level - 1);
    g.progress.resumed_score = 0;
    g.progress.resumed_lives = 3;
    g.world.input.leave = g.world.input.leave_confirmed = true;
}
} // namespace airxonix
