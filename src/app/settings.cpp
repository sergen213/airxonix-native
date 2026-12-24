#include "app/settings.h"
#include "core/fields.h"

using namespace axy;
using render::AntiAliasing;
using render::Level;
template <> struct fields::Names<render::Backend> { static constexpr std::string_view v[] = {"auto", "vulkan", "opengl"}; };
template <> struct fields::Names<Level> { static constexpr std::string_view v[] = {"off", "low", "medium", "high", "ultra"}; };
template <> struct fields::Names<AntiAliasing> { static constexpr std::string_view v[] = {"off", "msaa2", "msaa4", "msaa8", "fxaa", "smaa", "taa"}; };
template <> struct fields::Names<render::Upscaler> { static constexpr std::string_view v[] = {"bilinear", "fsr1"}; };
template <> struct fields::Names<render::DebugView> { static constexpr std::string_view v[] = {"none", "albedo", "normals", "wireframe", "ambient_occlusion", "sun_shadow", "indirect", "reflections", "light_influence", "depth"}; };
template <> struct fields::Names<airxonix::WindowMode> { static constexpr std::string_view v[] = {"windowed", "borderless", "fullscreen"}; };
template <> struct fields::Names<airxonix::Aspect> { static constexpr std::string_view v[] = {"original", "wide"}; };
template <> struct fields::Names<airxonix::SoundOutput> { static constexpr std::string_view v[] = {"original", "clean", "headphones"}; };
template <> struct fields::Names<airxonix::Preset> { static constexpr std::string_view v[] = {"classic", "enhanced-low", "enhanced-medium", "enhanced-high", "enhanced-ultra", "rt-high", "rt-ultra", "steam-deck", "custom"}; };

namespace airxonix {
namespace {
template <class S, class V> void visit(S& s, V&& f) {
    f("game.directory", s.game_dir); f("game.saves", s.save_dir); f("game.profile", s.profile);
    f("game.step_ms", s.step_ms, 6, 20); f("game.low_latency", s.low_latency);
    f("game.record_replays", s.record_replays); f("game.practice", s.practice); f("game.ghost", s.ghost); f("game.checkpoints", s.checkpoints);
    f("display.renderer", s.renderer); f("display.window_mode", s.window_mode); f("display.width", s.width, 0, 16384); f("display.height", s.height, 0, 16384);
    f("display.display", s.display, 0, 64); f("display.aspect", s.aspect); f("display.vsync", s.vsync); f("display.fps_limit", s.fps_limit, 0, 1000);
    f("display.background_fps", s.background_fps, 1, 1000); f("display.ui_scale", s.ui_scale, 0.5, 3); f("graphics.cache_limit_mb", s.cache_limit_mb, 0, 65536);
    auto& g = s.graphics;
    f("graphics.preset", s.preset); f("graphics.enhanced", g.enhanced); f("graphics.smooth", g.smooth); f("graphics.trail", s.trail); f("graphics.capture", s.capture);
    f("graphics.clean_counters", s.clean_counters); f("graphics.counter_scale", s.counter_scale, 0.75, 2); f("graphics.calm_water", s.calm_water);
    f("graphics.textures", g.textures); f("graphics.geometry", g.geometry); f("graphics.materials", g.materials); f("graphics.lighting", g.lighting);
    f("graphics.max_lights", g.max_lights, 0, 64); f("graphics.ambient", g.ambient, 0, 2); f("graphics.emissive", g.emissive, 0, 4);
    f("graphics.shadows", g.shadows); f("graphics.contact_shadows", g.contact_shadows); f("graphics.ambient_occlusion", g.ambient_occlusion);
    f("graphics.indirect", g.indirect); f("graphics.reflections", g.reflections); f("graphics.particles", g.particles);
    f("graphics.reduced_effects", g.reduced_effects); f("graphics.reduced_flashing", g.reduced_flashing);
    f("graphics.bloom", g.bloom, 0, 2); f("graphics.sharpening", g.sharpening, 0, 1); f("graphics.saturation", g.saturation, 0, 2);
    f("graphics.contrast", g.contrast, 0.5, 2); f("graphics.exposure", g.exposure, 0.25, 4);
    f("graphics.anti_aliasing", g.aa); f("graphics.render_scale", g.render_scale, 0.5, 2); f("graphics.upscaler", g.upscaler);
    f("graphics.dynamic_resolution", g.dynamic_resolution); f("graphics.target_frame_ms", g.target_frame_ms, 4, 50); f("graphics.lowest_scale", g.lowest_scale, 0.4, 1);
    f("raytracing.shadows", g.rt_shadows); f("raytracing.reflections", g.rt_reflections); f("raytracing.ambient_occlusion", g.rt_ambient_occlusion);
    f("raytracing.indirect", g.rt_indirect); f("raytracing.quality", g.rt_quality); f("raytracing.denoise", g.denoise);
    f("hdr.enabled", g.hdr); f("hdr.reference_white", g.reference_white, 0, 500); f("hdr.peak_white", g.peak_white, 0, 10000); f("hdr.ui_brightness", g.ui_brightness, 0.25, 4);
    f("audio.master", s.master_volume, 0, 100); f("audio.music", s.music_volume, 0, 100); f("audio.effects", s.effects_volume, 0, 100); f("audio.device", s.audio_device); f("audio.output", s.sound_output);
    for (const ActionInfo& a : all_actions()) {
        f("keys." + std::string(a.id), s.bindings[a.action].key, 0, 255);
        f("pad." + std::string(a.id), s.bindings[a.action].button, -1, 25);
    }
    f("input.wasd", s.wasd);
    f("input.pad_dead_zone", s.pad_dead_zone, 0, 0.9); f("input.pad_snap", s.pad_snap, 0, 0.4); f("input.rumble", s.rumble); f("input.buffer_ms", s.input_buffer_ms, 0, 250);
    f("launcher.skip", s.skip_launcher); f("launcher.language", s.launcher_language); f("launcher.theme", s.launcher_theme);
    f("debug.log_level", s.log_level); f("debug.overlay", s.overlay); f("debug.view", s.graphics.debug_view);
}
constexpr std::string_view kTitles[] = {"Classic", "Enhanced Low", "Enhanced Medium", "Enhanced High", "Enhanced Ultra", "Ray Tracing High", "Ray Tracing Ultra", "Steam Deck", "Custom"};
} // namespace

Settings Settings::load(const std::filesystem::path& p) {
    IniFile ini;
    ini.load(p);
    Settings s;
    s.apply(s.preset);
    if (Preset preset; fields::parse(ini.get("graphics.preset"), preset)) s.apply(preset); // keys missing from the file follow the preset
    visit(s, fields::Reader{ini});
    s.graphics.low_latency = s.low_latency;
    s.step_ms &= ~1;                                   // an odd step would make balls faster than everything else
    return s;
}
bool Settings::save(const std::filesystem::path& p) const {
    IniFile ini;
    ini.load(p);
    visit(*this, fields::Writer{ini});
    return ini.save(p);
}
bool Settings::set(std::string_view key, std::string_view value) {
    bool ok = false;
    visit(*this, [&]<class T>(std::string_view k, T& field, double lo = 0, double hi = 0) { if (k == key) ok = fields::parse(value, field, lo, hi); });
    return ok;
}

void Settings::apply(Preset p) {
    preset = p;
    if (p == Preset::Custom) return;
    render::Options g;                                 // the defaults are Enhanced High without the texture cache
    const auto all = [&](Level l) { g.geometry = g.materials = g.lighting = g.shadows = g.ambient_occlusion = g.indirect = g.reflections = g.particles = trail = capture = l; };
    g.enhanced = true;
    trail = capture = Level::High;
    if (sound_output == SoundOutput::Original) sound_output = SoundOutput::Clean; // headphones stay chosen
    aspect = Aspect::Wide;
    switch (p) {
    case Preset::Classic:
        g.enhanced = false; g.smooth = false; g.aa = AntiAliasing::Off; g.textures = Level::Off; g.bloom = 0;
        trail = capture = Level::Off; aspect = Aspect::Original; sound_output = SoundOutput::Original;
        break;
    case Preset::EnhancedLow:
        all(Level::Low); g.indirect = g.reflections = g.ambient_occlusion = Level::Off; g.contact_shadows = false; g.textures = Level::Low; g.bloom = 0; g.aa = AntiAliasing::Fxaa; g.max_lights = 4;
        break;
    case Preset::EnhancedMedium:
        all(Level::Medium); g.reflections = Level::Low; g.textures = Level::Low; g.aa = AntiAliasing::Msaa2; g.max_lights = 8; g.bloom = 0.25f;
        break;
    case Preset::EnhancedHigh: case Preset::RayTracingHigh:
        all(Level::High); g.textures = Level::High;
        break;
    case Preset::EnhancedUltra: case Preset::RayTracingUltra:
        all(Level::Ultra); g.textures = Level::Ultra; g.aa = AntiAliasing::Msaa8; g.max_lights = 32;
        break;
    case Preset::SteamDeck:
        all(Level::Low); g.shadows = g.geometry = g.materials = Level::Medium; g.ambient_occlusion = Level::Low; g.reflections = Level::Off; g.textures = Level::Low; g.aa = AntiAliasing::Msaa2; g.max_lights = 4; g.bloom = 0.2f;
        fps_limit = 60;
        g.dynamic_resolution = true; g.target_frame_ms = 15; g.lowest_scale = 0.6f;
        break;
    case Preset::Custom: break;
    }
    if (p == Preset::RayTracingHigh || p == Preset::RayTracingUltra) {
        g.rt_shadows = g.rt_reflections = g.rt_ambient_occlusion = true;
        g.rt_indirect = p == Preset::RayTracingUltra;
        g.rt_quality = p == Preset::RayTracingUltra ? Level::Ultra : Level::High;
    }
    g.hdr = graphics.hdr; g.reference_white = graphics.reference_white; g.peak_white = graphics.peak_white; g.ui_brightness = graphics.ui_brightness;
    g.low_latency = graphics.low_latency; g.debug_view = graphics.debug_view;
    g.reduced_effects = graphics.reduced_effects; g.reduced_flashing = graphics.reduced_flashing;
    graphics = g;
}
std::string_view preset_name(Preset p) { return fields::Names<Preset>::v[size_t(p)]; }
std::string_view preset_title(Preset p) { return kTitles[size_t(p)]; }
bool parse_preset(std::string_view s, Preset& p) { return fields::parse(s, p); }
} // namespace airxonix
