#pragma once
// The one friend of the engine's classes: reads and writes their private state from the original's memory.
#include <memory>
#include "reference/state_map.h"

namespace airxonix::reference {
struct EngineAccess {
    static std::span<const Field> fields();             // private members that have the original's form
    // What has another form here: queues instead of pointers, sound numbers instead of addresses of samples.
    static void load(game::Game&);
    static void differences(const game::Game&, Differences&);
    // Lets the canvas draw into an empty picture, and takes that picture away again, before the border and all else is added.
    static void begin_capture(engine::Canvas&);
    static std::shared_ptr<axy::gfx::Frame> end_capture(engine::Canvas&);
    static void record_world(engine::Canvas& canvas, bool on) { canvas.shape_.record_world = on; }
};
// The program's clock. Asking often within one picture would move it, as the original itself waits by asking: so the answer is
// kept after the first questions until the next picture.
uint32_t original_clock();
void original_clock_new_picture();
// The sounds of the running original as the native game holds them, and their numbers. -1 = not a sound of the bank.
std::shared_ptr<const engine::SoundBank> original_sound_bank();
int original_sound_number(uint32_t samples);
int same_sound(int number);                             // several numbers share one recording: the first of them
} // namespace airxonix::reference
