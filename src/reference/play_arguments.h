#pragma once
// Arguments that say how the original is played; the same for every program here.
#include <cstdlib>
#include <string>
#include "reference/original_player.h"

namespace airxonix::reference {
inline constexpr const char* kPlayUsage = "[--steps n] [--mode 0...4 | --all-modes] [--menus] [--reckless] [--keys schedule] [--save folder] [--low-quality] [--border] [--height n] [--aspect x] [--step-ms n] [--clock ms]";
// True when argv[i] is one of them; `i` is then its last word.
inline bool read_play_argument(PlayOptions& play, int argc, char** argv, int& i) {
    const std::string a = argv[i];
    const auto value = [&]() -> const char* { return i + 1 < argc ? argv[++i] : ""; };
    if (a == "--steps") play.steps = std::strtoull(value(), nullptr, 10);
    else if (a == "--mode") play.mode = std::atoi(value());
    else if (a == "--all-modes") play.all_modes = true;
    else if (a == "--menus") play.menus = true;
    else if (a == "--reckless") play.reckless = true;
    else if (a == "--keys") play.schedule = value();
    else if (a == "--save") play.profile = value();
    else if (a == "--low-quality") play.high_quality = false;
    else if (a == "--border") play.screen_border = true;
    else if (a == "--clock") play.clock_start = uint32_t(std::strtoul(value(), nullptr, 10));
    else if (a == "--height") play.height = std::atoi(value());
    else if (a == "--aspect") play.aspect = std::atof(value());
    else if (a == "--step-ms") play.step_ms = uint32_t(std::atoi(value()));
    else if (a[0] != '-' && play.game_dir.empty()) play.game_dir = a;
    else return false;
    return true;
}
} // namespace airxonix::reference
