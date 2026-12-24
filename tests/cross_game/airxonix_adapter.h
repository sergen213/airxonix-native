#pragma once
// AirXonix 1.37 on the shared runtime, for the tests that keep the runtime neutral. Not a playable product: no window,
// no settings, no launcher. All addresses belong to exactly one build of program.exe, which is checked before use.
#include <filesystem>
#include <string>
#include "win32/host.h"

namespace airxonix {
struct StartOptions {
    std::filesystem::path game_dir, save_dir, registry_file;
    double aspect = 4.0 / 3.0;
    int height = 960;
    bool sound = false, capture_world = true, joystick = false;
    uint32_t step_ms = 8;            // at least 6: the engine's frame clock waits for that much
    bool sleep_really = false;
    uint32_t clock_start = 60'000;   // seeds the engine's random numbers
};
bool start_game(const StartOptions&, axy::win32::Host&, std::string& error);
} // namespace airxonix
