#include "game/game.h"
#include <algorithm>
#include "game/field_view.h"
#include "game/sounds.h"

namespace airxonix::game {
namespace {
constexpr uint32_t kProcessorTest = 500;                                // ms the engine takes to measure the processor
void skip_random_numbers(engine::Random& random, uint32_t count) {
    for (; count != 0; --count) random.next();
}
engine::Canvas::Shape canvas_shape(const Setup& setup) {
    engine::Canvas::Shape shape = setup.screen;
    shape.blending = setup.high_quality;                                // the original's setting for coarse objects also stops all blending
    return shape;
}
} // namespace

// What the original does before its first picture. The generator of random numbers always begins with the same number; only
// the clock decides how many are thrown away, first by the engine and then by the game (SeedRandom).            // 0x422360
Game::Game(const Setup& setup)
    : data(setup.data), files(setup.files), high_quality(setup.high_quality), clock(setup.clock_start), canvas(canvas_shape(setup)) {
    skip_random_numbers(random, clock.now() >> 4);
    clock.pass(kProcessorTest);
    skip_random_numbers(random, (clock.now() >> 8 & 0x3f) + 13);

    std::fill(world.field.begin() + kFieldCells * kFieldCells, world.field.end(), uint8_t(FieldCell::Filled));
    if (data->characters.own_page) textures.set_size(engine::Page::Characters, 256, 256);
    sound.connect(data->sounds, setup.music, setup.sound_output);
    read_game_options(*this);
    sound.effects_volume = loudness(options.sound_volume);
    sound.music_volume = loudness(options.music_volume);
    light_field(*this);
    models = build_models(canvas.light(), high_quality, data->edition);
    init_menu_backdrop(*this);
    build_counter_panel(*this);
    clock.pass(800);                                                    // a pause for the eye, between the dialog and the menu
    sound.set_listener(3.1415927f, 1.5f, 0.1f);
    sound.set_music_balance(1, 1);
    sound.start_music(music::MainMenu, 0.0005f);
    if (options.speech) sound.play(sounds::Welcome);
    flow.stack.emplace_back(Program{});
}

std::shared_ptr<axy::gfx::Frame> Game::step(uint32_t elapsed_ms) {
    clock.pass(elapsed_ms);
    if (!run_until_picture(*this)) return nullptr;
    auto picture = canvas.end_picture();
    clock.end_picture();
    sound.end_picture(clock.last_picture_ms());
    return picture;
}

void begin_picture(Game& g) {
    g.keys.deliver();
    g.canvas.begin_picture();
}
} // namespace airxonix::game
