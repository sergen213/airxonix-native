#pragma once
// What makes the shared runtime AirXonix: files, engine map, dialogs and where the game keeps its state.
#include <filesystem>
#include <functional>
#include <string>
#include "audio/scene.h"
#include "formats/builds.h"
#include "proton/proton.h"
#include "win32/host.h"

namespace airxonix {
struct StartOptions {
    std::filesystem::path game_dir, save_dir, registry_file;
    double aspect = 4.0 / 3.0;
    int height = 960;                       // the engine's screen height: 480, 600, 768, 864, 960, 1200
    bool sound = true, capture_world = true, joystick = false;
    uint32_t step_ms = 8;                   // 0 = real time; the engine waits for at least 6 ms between two frames
    bool sleep_really = true;
    uint32_t clock_start = 60'000;          // seeds the engine's random numbers
    int master_volume = 100, music_volume = 100, effects_volume = 100;
    std::string audio_device;
    axy::audio::Output sound_output = axy::audio::Output::Original;
    std::function<bool(uint32_t, uint32_t, float (&)[3])> adjust; // see proton::Options::adjust
    bool high_quality = true;               // of the engine's settings: more corners and particles, additive blending
    std::function<void()> before_start;     // the program is loaded and hooked, but has not run yet: for hooks of one's own
};
// Loads the user's files and starts the game's own code. One game per process.
bool start_game(const StartOptions&, axy::win32::Host&, std::string& error);

// The build that was started; nullptr before.
const Build* running_build();
// Guest address in the running build of something the reference build has at `reference_address`; 0 = unknown there.
axy::guest::addr guest_address(uint32_t reference_address);
// The other way round, for return addresses. Everything outside src/game sees reference addresses only.
uint32_t reference_address(axy::guest::addr running_address);

// Percent on top of the volumes chosen in the game's own options. Any thread; takes effect with the next step.
void set_volumes(int master, int music, int effects);
void apply_volumes();                       // guest main thread, once per step
} // namespace airxonix
