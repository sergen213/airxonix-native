#pragma once
#include <filesystem>
#include <string>
#include <vector>
#include "app/settings.h"
#include "core/paths.h"

namespace airxonix {
struct CommandLine {
    enum class Action { Play, Help, Version, Launcher, Editor, SelfTest, Benchmark, BenchmarkSimulation, RuntimeInfo, Diagnostics, ListProfiles } action = Action::Play;
    std::string error;
    axy::Paths paths;
    Settings settings;                            // configuration file, then command line
    std::filesystem::path self_test_json, export_to, replay, record, custom_level, output;
    std::vector<std::string> editor_args;
    bool skip_launcher = false, safe_mode = false, headless = false, no_sound = false, record_requested = false, save_dir_given = false;
    uint64_t seek = 0, steps = 0;                 // replay step to jump to; stop after so many steps
    int benchmark_seconds = 10;
    int autopilot = -1;                           // play this mode without a player
    bool autopilot_all = false;                   // and then the others
    int present_fps = 0;                          // headless: also build and draw the presentation at this rate; -1 = as fast as possible
    std::vector<std::string> shots;               // "<step>:<file.png|file.frame>", for tests
};
CommandLine parse_command_line(const std::vector<std::string>& args);
extern const char* const kHelp;
} // namespace airxonix
