#include "reference/adapter.h"
#include <algorithm>
#include <any>
#include <atomic>
#include <span>
#include <tuple>
#include <utility>
#include "core/log.h"
#include "core/paths.h"
#include "reference/sound_map.h"
#include "guest/guest.h"
#include "guest/snapshot.h"

namespace fs = std::filesystem;
using namespace axy;
namespace airxonix {
namespace {
const Build* g_build = nullptr;

// Where each hooked function starts in the reference build, and the instructions the hook moves. The bytes double as the
// check that the address translation for the user's build is right. `variable`: address held by the last four bytes.
struct HookPoint { uint32_t reference; std::initializer_list<uint8_t> code; uint32_t variable = 0; };
const HookPoint kRenderEnd{0x405ce0, {0xa1, 0x6c, 0xb1, 0x44, 0x00}, 0x44b16c};
const HookPoint kRenderObject{0x40bea0, {0x55, 0x8b, 0xec, 0xa1, 0x9c, 0xb1, 0x44, 0x00}, 0x44b19c};
const HookPoint kRenderSquares{0x40cd30, {0x55, 0x8b, 0xec, 0xa1, 0x9c, 0xb1, 0x44, 0x00}, 0x44b19c};
const HookPoint kProcessBlk{0x405290, {0x55, 0x8b, 0xec, 0x56, 0x57}};
const HookPoint kProcessParticles{0x40dc70, {0x55, 0x8b, 0xec, 0xa1, 0x9c, 0xb1, 0x44, 0x00}, 0x44b19c};
const HookPoint kTransformObject{0x401610, {0x55, 0x8b, 0xec, 0x83, 0xec, 0x14}};
const HookPoint kLightObject{0x401570, {0x55, 0x8b, 0xec, 0x51, 0x53}};
const HookPoint kSetProjection{0x40bc90, {0x55, 0x8b, 0xec, 0x83, 0xec, 0x08}};
const HookPoint kDrawScreenBorder{0x405b00, {0x55, 0x8b, 0xec, 0x51}};
constexpr uint32_t kSoundVolumeFactor = 0x43cbc8, kMusicVolumeFactor = 0x43cbcc; // the engine's kSound and kMusic

bool matches(const HookPoint& p) {
    const guest::addr at = guest_address(p.reference);
    if (!at) return false;
    const size_t opcodes = p.code.size() - (p.variable ? 4 : 0);
    return std::equal(p.code.begin(), p.code.begin() + opcodes, guest::ptr<uint8_t>(at)) &&
           (!p.variable || guest::ref<uint32_t>(at + uint32_t(opcodes)) == guest_address(p.variable));
}
proton::Function function(const HookPoint& p) { return {guest_address(p.reference), uint8_t(p.code.size())}; }

proton::EngineMap engine_map() {
    proton::EngineMap m;
    m.render_end = function(kRenderEnd); m.render_object = function(kRenderObject); m.render_squares = function(kRenderSquares);
    m.process_blk = function(kProcessBlk); m.process_particles = function(kProcessParticles); m.transform_object = function(kTransformObject);
    m.light_object = function(kLightObject); m.projection_setup = function(kSetProjection);
    m.set_camera = guest_address(0x40bda0); m.border = guest_address(kDrawScreenBorder.reference);
    m.x_res = guest_address(0x44abd8); m.y_res = guest_address(0x44accc);
    m.view = guest_address(0x535c38); m.projection = guest_address(0x535c28); m.scale = guest_address(0x535c70);
    m.half_w = guest_address(0x535c9c); m.half_h = guest_address(0x535ca0);
    m.rgb = guest_address(0x535c7c); m.light_vector = guest_address(0x537d48); m.diffuse = guest_address(0x537d58);
    m.particle = guest_address(0x43d11c); m.blk_object = guest_address(0x4404c8); m.particle_limits = guest_address(0x43d144);
    m.layout = proton::ObjectLayout::List;
    m.projection_unit = 1;
    return m;
}

// The engine mixes music and effects itself, scaled by two variables that the game sets from its options, or to zero while
// it is paused. It also saves and restores them, so a value we wrote may come back later.
struct Volume {
    guest::addr variable = 0;
    float scale = 1, written = -1, original = 0;
    void apply(float wanted) {
        float& now = guest::ref<float>(variable);
        if (now == written && now != 0) { if (wanted == scale) return; }
        else if (now == 0) return;
        else original = now;
        scale = wanted;
        now = written = original * scale;
    }
} g_music, g_effects;
std::atomic<int> g_music_percent{100}, g_effects_percent{100};

bool ends_with_nocase(std::string_view text, std::string_view tail) {
    constexpr auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; };
    return text.size() >= tail.size() && std::ranges::equal(text.substr(text.size() - tail.size()), tail, {}, lower, lower);
}
void answer_dialog(win32::Dialog& d) {
    enum : uint32_t { Settings = 0x3e8, Start = 0x3ef };
    if (d.name == "DIALOG2") { d.command(Settings, 0); d.command(Start, 0); }
    else proton::answer_dialog(d);
}
} // namespace

const Build* running_build() { return g_build; }
guest::addr guest_address(uint32_t reference) { return g_build ? translate(*g_build, reference) : 0; }
uint32_t reference_address(guest::addr running) { return g_build ? translate_back(*g_build, running) : 0; }

void set_volumes(int master, int music, int effects) {
    win32::set_volumes(master, 100, 100);
    g_music_percent = music; g_effects_percent = effects;
}
void apply_volumes() {
    if (!g_music.variable) return;
    // Never quite zero: zero is the game's own "off", which must stay distinguishable.
    g_music.apply(std::max(float(g_music_percent) / 100, 1e-6f));
    g_effects.apply(std::max(float(g_effects_percent) / 100, 1e-6f));
}

bool start_game(const StartOptions& o, win32::Host& host, std::string& error) {
    if (!guest::init_memory()) { error = "The memory below 4 GiB that the game needs is not available."; return false; }
    const auto program = resolve_nocase(o.game_dir, "program.exe"); // AirXonix.exe only starts this file
    if (!program) { error = "program.exe was not found in " + o.game_dir.string(); return false; }
    const Build* build = identify_build(*program);
    if (!build) { error = "This program.exe is not one of the known builds of AirXonix 1.37."; return false; }
    std::error_code ec;
    fs::create_directories(o.save_dir, ec);
    if (ec) { error = "cannot create " + o.save_dir.string() + ": " + ec.message(); return false; }

    win32::Options w;
    w.game_dir = o.game_dir; w.overlay_dir = o.save_dir; w.registry_file = o.registry_file;
    w.guest_dir = "C:\\AirXonix"; w.exe_name = "program.exe"; w.title = "AirXonix";
    w.master_volume = o.master_volume; w.audio_device = o.audio_device;
    w.run_dialog = answer_dialog;
    w.is_save = [](const std::string& name) { return ends_with_nocase(name, ".bin"); };
    win32::install(w, host);
    win32::set_time_step(o.step_ms, o.sleep_really, o.clock_start);

    const auto game = guest::load_module(*program, false, error);
    if (!game) return false;
    g_build = build;
    for (const HookPoint* p : {&kRenderEnd, &kRenderObject, &kRenderSquares, &kProcessBlk, &kProcessParticles, &kTransformObject, &kLightObject, &kSetProjection, &kDrawScreenBorder})
        if (!matches(*p)) { error = "The engine code of this program.exe is not where it is expected."; return false; }

    guest::add_snapshot_state([] { return std::any(std::pair(g_music, g_effects)); },
                              [](const std::any& v) { std::tie(g_music, g_effects) = std::any_cast<const std::pair<Volume, Volume>&>(v); });
    g_music_percent = o.music_volume; g_effects_percent = o.effects_volume;
    g_music.variable = guest_address(kMusicVolumeFactor); g_effects.variable = guest_address(kSoundVolumeFactor);
    proton::StartSettings s;
    s.height = o.height; s.width = o.height * 4 / 3; s.sound = o.sound; s.joystick = o.joystick; s.high_quality = o.high_quality;
    if (s.sound && !resolve_nocase(o.game_dir, "music/29.mus")) { // the game reads from address 0 at its first sound (0x40a317)
        log::warn(log::Cat::Audio, "music/29.mus with the sound effects is missing: the game runs without any sound");
        s.sound = false;
    }
    proton::set_start_settings(s);
    proton::install(engine_map(), {o.aspect, o.capture_world, o.adjust, reference_address}, proton::Linkage::Internal);
    proton::SoundMap sound;
    if (fill_sound_map(sound)) { proton::install_sound(sound); proton::set_sound_output(o.sound_output); }
    else log::warn(log::Cat::Audio, "the engine's sound calls are not where they are expected: only the original mix is available");
    if (o.before_start) o.before_start();
    return guest::start_main(*game, 0x100000, error);
}
} // namespace airxonix
