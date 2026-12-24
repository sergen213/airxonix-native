#pragma once
#include <filesystem>
#include <string>
#include "app/bindings.h"
#include "renderer/renderer.h"

namespace airxonix {
namespace render = axy::render;
enum class WindowMode { Windowed, Borderless, Fullscreen };
enum class Aspect { Original, Wide };                  // Original = 4:3 with bars; Wide = the window's shape
enum class SoundOutput { Original, Clean, Headphones }; // the game's own 8-bit mix; the same sounds mixed again at full quality; that for headphones
enum class Preset { Classic, EnhancedLow, EnhancedMedium, EnhancedHigh, EnhancedUltra, RayTracingHigh, RayTracingUltra, SteamDeck, Custom };

struct Settings {
    std::filesystem::path game_dir, save_dir;          // empty save_dir = <data>/profiles/<profile>
    std::string profile = "default";

    render::Backend renderer = render::Backend::Auto;
    WindowMode window_mode = WindowMode::Borderless;
    int width = 0, height = 0, display = 0;            // windowed size; 0 = from the desktop
    Aspect aspect = Aspect::Wide;
    bool vsync = true;
    int fps_limit = 0, background_fps = 15;            // 0 = no limit
    double ui_scale = 1;
    int cache_limit_mb = 512;                          // enlarged pictures kept on disk; 0 = no limit

    Preset preset = Preset::EnhancedHigh;
    render::Options graphics;                          // what the preset expanded to, then edited
    // Cosmetic additions of this game, drawn from the state of the simulation. Only used when graphics.enhanced is on.
    render::Level trail = render::Level::High;         // light and glow along the line being drawn
    bool clean_counters = true;                        // score, time and lives without the black plate behind them
    double counter_scale = 1;                          // their size, 0.75 .. 2
    bool calm_water = false;                           // the plane below the field stands still
    render::Level capture = render::Level::High;       // what a newly filled area looks like for a moment

    int step_ms = 8;                                   // length of a simulation step: even, 6 .. 20
    bool low_latency = false;                          // show the newest step instead of interpolating

    int master_volume = 100, music_volume = 100, effects_volume = 100;
    std::string audio_device;
    SoundOutput sound_output = SoundOutput::Clean;

    Bindings bindings;                                 // a key that is assigned to nothing goes to the game as it is
    bool wasd = false;                                 // W, A, S, D steer as well, unless they are assigned to something
    double pad_dead_zone = 0.25;
    double pad_snap = 0.2;                             // share of a direction by which the held one is wider: 0 .. 0.4
    bool rumble = true;
    int input_buffer_ms = 0;                           // keeps a short tap alive for at least this long

    bool record_replays = false, practice = false, ghost = false, checkpoints = true;
    bool skip_launcher = false;
    std::string launcher_language, launcher_theme;     // "", "en", "de", "tr"; "", "light", "dark"
    std::string log_level = "info";
    bool overlay = false;

    static Settings load(const std::filesystem::path&);
    bool save(const std::filesystem::path&) const;     // keeps unknown keys already in the file
    bool set(std::string_view key, std::string_view value); // "display.vsync"; false when unknown or invalid
    void apply(Preset);                                // sets graphics, trail, capture, aspect and sound output; nothing else
};
std::string_view preset_name(Preset);                  // "enhanced-high"
std::string_view preset_title(Preset);                 // "Enhanced High"
bool parse_preset(std::string_view, Preset&);
} // namespace airxonix
