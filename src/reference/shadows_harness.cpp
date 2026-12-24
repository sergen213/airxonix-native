#include "reference/state_hash.h"
#include "reference/shadows.h"

namespace airxonix::reference {
namespace {
constexpr uint32_t kIsNearer = 0x408e10, kStepLength = 0x417a10, kSaveColour = 0x40bd40, kDrawBallShadow = 0x420c30;
bool nearer(const Call& c, float limit) { return engine::is_nearer(c.number(0), c.number(1), c.number(2), c.number(3), limit); }
uint32_t step_length(const game::Game& g, float rounding) { return uint32_t(engine::truncate(float(g.clock.mean_picture_ms()) * g.world.speed_factor + rounding)); }
// What load() takes out of the original's memory, store() puts back to the same place.
void load_and_store(Call& c, const Shadows::Original& original) {
    const uint64_t before = state_hash();
    store(c.game);
    c.equal("hash of the memory after load() and store()", state_hash(), before);
    c.check_state();
    original();
}
} // namespace

void shadow_harness(Shadows& s) {
    s.set_package("harness");
    s.add("right:is_nearer", kIsNearer, [](Call& c) { return nearer(c, c.number(4)); });
    s.add("right:step_length", kStepLength, [](Call& c) { c.game.world.step_ms = step_length(c.game, 0); });
    s.add("right:save_colour", kSaveColour, [](Call& c) { c.game.canvas.save_colour(); });
    s.add_custom("right:load_and_store", kStepLength, load_and_store);

    s.set_package("harness-wrong");
    s.add("wrong:is_nearer", kIsNearer, [](Call& c) { return !nearer(c, c.number(4)); });                                      // returned value
    s.add("wrong:step_length", kStepLength, [](Call& c) { c.game.world.step_ms = step_length(c.game, 1); });                   // state
    s.add("wrong:save_colour", kSaveColour, [](Call& c) { c.game.canvas.save_colour(); c.game.random.next(); c.game.sound.play(3); }); // random numbers, sounds
    s.add("wrong:draw_ball_shadow", kDrawBallShadow, [](Call& c) { for (int twice = 0; twice < 2; ++twice) game::draw_ball_shadow(c.game, c.number(0), c.number(1)); }); // picture
    s.add_custom("wrong:own_comparison", kStepLength, [](Call& c, const Shadows::Original& original) { original(); c.equal("answer", 41, 42); });
}

void shadow_all(Shadows& s) {
    s.set_package("geometry"); shadow_geometry(s);
    s.set_package("canvas"); shadow_canvas(s);
    s.set_package("field_view"); shadow_field_view(s);
    s.set_package("simulation"); shadow_simulation(s);
    s.set_package("level_flow"); shadow_level_flow(s);
    s.set_package("menu_flow"); shadow_menu_flow(s);
    s.set_package("data_sound"); shadow_data_sound(s);
}
} // namespace airxonix::reference
