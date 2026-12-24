// The two functions of the flow that are not screens. The screens themselves are compared by airxonix-lockstep.
#include "game/flow_level.h"
#include "reference/shadows.h"

namespace airxonix::reference {
void shadow_level_flow(Shadows& s) {
    s.add("set_resumed_progress", 0x4175d0, [](Call& c) { game::set_resumed_progress(c.game.world, c.word(0), c.integer(1), c.integer(2)); });
}
} // namespace airxonix::reference
