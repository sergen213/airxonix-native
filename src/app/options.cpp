#include "app/options.h"
#include <charconv>
#include <map>

namespace airxonix {
const char* const kHelp = R"(airxonix-native - plays your own copy of AirXonix (AxySoft, 1.37) natively on Linux

  airxonix-native                      open the launcher (or play at once, if chosen there)
  airxonix-native [options]            play; opens the launcher when no game has been imported yet

General
  --help, --version
  --launcher, --skip-launcher          show the launcher, or never show it
  --editor [arguments]                 open the editor
  --inspect-resources, --inspect-levels, --inspect-simulation, --inspect-graphics
                                       open one page of the editor

Installation
  --import-media FILE                  import from an installer, archive, disc image or directory
  --import-installer, --import-archive, --import-iso, --import-cue FILE, --import-dir DIR
      --edition ID                     which one, when the medium holds several; without it they are listed
      --with-saves                     also copy saved games and scores found beside the game into a new profile
  --list-installations, --verify-installation [DIR], --repair-installation MEDIA, --validate-assets
  --game-dir DIR                       play this installation; it is only read
  --data-dir, --config-dir, --save-dir DIR
                                       runs with --headless, --autopilot or --benchmark use a copy of the profile
                                       and throw it away, unless --save-dir is given

Picture
  --renderer auto|vulkan|opengl        --resolution WxH     --display N
  --windowed, --borderless, --fullscreen                    --aspect original|wide
  --vsync on|off    --fps-limit N      --low-latency
  --classic, --enhanced, --preset NAME classic, enhanced-low, -medium, -high, -ultra, rt-high, rt-ultra, steam-deck
  --render-scale X  --upscaler bilinear|fsr1  --anti-aliasing off|msaa2|msaa4|msaa8|fxaa|smaa|taa
  --lighting-quality, --shadow-quality, --reflection-quality, --ambient-occlusion, --particle-quality,
  --geometry-quality off|low|medium|high|ultra              --trail-quality off|low|medium|high|ultra
  --capture-quality off|low|medium|high|ultra
  --ray-tracing on|off  --rt-shadows, --rt-reflections, --rt-ao, --rt-indirect on|off
  --set KEY=VALUE                      any key of the configuration file, for this run only

Playing
  --profile NAME, --list-profiles      --practice          --controller (kept for scripts; pads are always detected)
  --record-replay [FILE]               --play-replay FILE [--seek STEP]
  --custom-level FILE                  play a level made with the editor

Diagnostics
  --runtime-info                       --diagnostics, --export-diagnostics FILE
  --self-test [--self-test-json FILE]
  --benchmark [SECONDS], --benchmark-gpu, --benchmark-simulation
  --debug, --log-level trace|debug|info|warn|error         --overlay
  --debug-view NAME                    none|albedo|normals|wireframe|ambient_occlusion|
                                       sun_shadow|indirect|reflections|light_influence|depth
  --safe-mode                          OpenGL, window, classic picture, no sound; settings are not changed
  --headless --steps N                 run without a window, as fast as possible, and print what happened
      --shot STEP:FILE                 write a picture (.png) or a frame file (.frame)
      --present-fps N|uncapped         also draw off-screen at this rate, eight times faster than real time
  --autopilot MODE|all                 the program plays mode 0 to 4 itself, or one after the other
  --language en|de|tr                  launcher language, with --launcher; it is remembered

Keys, unless changed in the launcher: arrows steer, P pause, Backspace restart the level, F2/F3 save/load, Esc game menu,
      F11 or Alt+Enter full screen, F12 screenshot, F10 developer overlay, F6 classic/enhanced picture,
      F5/F9 save/load a checkpoint in practice mode. Replays: Space pause, Up/Down speed, '.' single step, Esc leave.
)";

CommandLine parse_command_line(const std::vector<std::string>& args) {
    CommandLine c;
    c.paths = axy::Paths::from_environment("airxonix-native");
    // The directories decide which configuration the other options build on.
    for (size_t i = 0; i + 1 < args.size(); ++i) {
        if (args[i] == "--data-dir") c.paths.data = std::filesystem::absolute(args[i + 1]);
        if (args[i] == "--config-dir") c.paths.config = std::filesystem::absolute(args[i + 1]);
    }
    c.settings = Settings::load(c.paths.config_file());
    Settings& s = c.settings;
    using A = CommandLine::Action;
    static const std::map<std::string, std::string, std::less<>> keyed{ // option with a value -> configuration key
        {"--renderer", "display.renderer"}, {"--display", "display.display"}, {"--aspect", "display.aspect"}, {"--vsync", "display.vsync"}, {"--fps-limit", "display.fps_limit"},
        {"--render-scale", "graphics.render_scale"}, {"--upscaler", "graphics.upscaler"}, {"--anti-aliasing", "graphics.anti_aliasing"}, {"--lighting-quality", "graphics.lighting"},
        {"--shadow-quality", "graphics.shadows"}, {"--reflection-quality", "graphics.reflections"}, {"--ambient-occlusion", "graphics.ambient_occlusion"}, {"--particle-quality", "graphics.particles"},
        {"--geometry-quality", "graphics.geometry"}, {"--trail-quality", "graphics.trail"}, {"--capture-quality", "graphics.capture"}, {"--rt-shadows", "raytracing.shadows"}, {"--rt-reflections", "raytracing.reflections"},
        {"--rt-ao", "raytracing.ambient_occlusion"}, {"--rt-indirect", "raytracing.indirect"}, {"--profile", "game.profile"}, {"--language", "launcher.language"}, {"--log-level", "debug.log_level"}, {"--debug-view", "debug.view"}};
    // Presets first, so that the order on the command line does not matter for single settings.
    for (size_t i = 0; i < args.size(); ++i) {
        Preset p;
        if (args[i] == "--classic") s.apply(Preset::Classic);
        else if (args[i] == "--enhanced") { if (!s.graphics.enhanced) s.apply(Preset::EnhancedHigh); }
        else if (args[i] == "--preset" && i + 1 < args.size()) { if (parse_preset(args[i + 1], p)) s.apply(p); else c.error = "unknown preset " + args[i + 1]; }
    }
    for (size_t i = 0; i < args.size() && c.error.empty(); ++i) {
        const std::string& a = args[i];
        const auto value = [&](std::string& out) { if (i + 1 >= args.size()) { c.error = a + " needs a value"; return false; } out = args[++i]; return true; };
        const auto optional = [&](std::string& out) { if (i + 1 < args.size() && !args[i + 1].starts_with("--")) { out = args[++i]; return true; } return false; };
        const auto number = [&](uint64_t& out) { std::string t; if (!value(t)) return; const auto [p, ec] = std::from_chars(t.data(), t.data() + t.size(), out); if (ec != std::errc{} || p != t.data() + t.size()) c.error = a + ": not a number: " + t; };
        std::string v;
        if (const auto k = keyed.find(a); k != keyed.end()) { if (value(v) && !s.set(k->second, v)) c.error = a + ": invalid value " + v; }
        else if (a == "--help" || a == "-h") c.action = A::Help;
        else if (a == "--version") c.action = A::Version;
        else if (a == "--launcher") c.action = A::Launcher;
        else if (a == "--skip-launcher") c.skip_launcher = true;
        else if (a == "--editor") { c.action = A::Editor; c.editor_args.assign(args.begin() + long(i) + 1, args.end()); break; }
        else if (a == "--inspect-resources") { c.action = A::Editor; c.editor_args = {"--page", "resources"}; }
        else if (a == "--inspect-levels") { c.action = A::Editor; c.editor_args = {"--page", "levels"}; }
        else if (a == "--inspect-simulation") { c.action = A::Editor; c.editor_args = {"--page", "simulation"}; }
        else if (a == "--inspect-graphics") { c.action = A::Editor; c.editor_args = {"--page", "graphics"}; }
        else if (a == "--data-dir" || a == "--config-dir") value(v);
        else if (a == "--game-dir") { if (value(v)) s.game_dir = std::filesystem::absolute(v); }
        else if (a == "--save-dir") { if (value(v)) { s.save_dir = std::filesystem::absolute(v); c.save_dir_given = true; } }
        else if (a == "--resolution") { if (value(v)) { int w = 0, h = 0; char x = 0; if (std::sscanf(v.c_str(), "%d%c%d", &w, &x, &h) == 3 && x == 'x' && w >= 320 && h >= 240) { s.width = w; s.height = h; } else c.error = "--resolution: use WxH"; } }
        else if (a == "--windowed") s.window_mode = WindowMode::Windowed;
        else if (a == "--borderless") s.window_mode = WindowMode::Borderless;
        else if (a == "--fullscreen") s.window_mode = WindowMode::Fullscreen;
        else if (a == "--low-latency") s.low_latency = s.graphics.low_latency = true;
        else if (a == "--classic" || a == "--enhanced") {}
        else if (a == "--preset") value(v);
        else if (a == "--ray-tracing") {
            bool on = false;
            if (value(v)) { if (v == "on") on = true; else if (v != "off") c.error = "--ray-tracing: on or off"; }
            s.graphics.rt_shadows = s.graphics.rt_reflections = s.graphics.rt_ambient_occlusion = on;
            if (!on) s.graphics.rt_indirect = false;
        }
        else if (a == "--set") { if (value(v)) { const auto eq = v.find('='); if (eq == v.npos || !s.set(v.substr(0, eq), v.substr(eq + 1))) c.error = "--set: unknown key or invalid value: " + v; } }
        else if (a == "--list-profiles") c.action = A::ListProfiles;
        else if (a == "--practice") s.practice = true;
        else if (a == "--controller") {}
        else if (a == "--record-replay") { c.record_requested = true; if (optional(v)) c.record = std::filesystem::absolute(v); }
        else if (a == "--play-replay") { if (value(v)) c.replay = std::filesystem::absolute(v); }
        else if (a == "--seek") number(c.seek);
        else if (a == "--custom-level") { if (value(v)) c.custom_level = std::filesystem::absolute(v); }
        else if (a == "--runtime-info") c.action = A::RuntimeInfo;
        else if (a == "--diagnostics") c.action = A::Diagnostics;
        else if (a == "--export-diagnostics") { c.action = A::Diagnostics; if (value(v)) c.export_to = v; }
        else if (a == "--self-test") c.action = A::SelfTest;
        else if (a == "--self-test-json") { c.action = A::SelfTest; if (value(v)) c.self_test_json = v; }
        else if (a == "--benchmark" || a == "--benchmark-gpu") { c.action = A::Benchmark; if (optional(v)) c.benchmark_seconds = std::max(1, std::atoi(v.c_str())); }
        else if (a == "--benchmark-simulation") c.action = A::BenchmarkSimulation;
        else if (a == "--debug") s.log_level = "debug";
        else if (a == "--overlay") s.overlay = true;
        else if (a == "--safe-mode") c.safe_mode = true;
        else if (a == "--headless") c.headless = true;
        else if (a == "--steps") number(c.steps);
        else if (a == "--autopilot") {
            if (i + 1 < args.size() && args[i + 1] == "all") { ++i; c.autopilot = 0; c.autopilot_all = true; }
            else { uint64_t n = 0; number(n); if (n > 4) c.error = "--autopilot: mode 0 to 4, or all"; c.autopilot = int(n); }
        }
        else if (a == "--present-fps") { if (value(v)) c.present_fps = v == "uncapped" ? -1 : std::max(1, std::atoi(v.c_str())); }
        else if (a == "--shot") { if (value(v)) c.shots.push_back(v); }
        else c.error = "unknown option " + a;
    }
    if (c.error.empty()) {
        if (!c.headless && !c.shots.empty()) c.error = "--shot needs --headless";
        else if (!c.headless && c.present_fps) c.error = "--present-fps needs --headless";
        else if (c.seek && c.replay.empty()) c.error = "--seek needs --play-replay";
        else if (!c.custom_level.empty() && !c.replay.empty()) c.error = "--custom-level: a replay brings its own level";
    }
    if (c.safe_mode) {
        s.apply(Preset::Classic);
        s.renderer = render::Backend::OpenGL; s.window_mode = WindowMode::Windowed; s.fps_limit = 60;
        c.no_sound = true;
    }
    return c;
}
} // namespace airxonix
