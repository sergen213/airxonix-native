#include "airxonix_adapter.h"
#include <algorithm>
#include <span>
#include "core/paths.h"
#include "guest/guest.h"
#include "proton/proton.h"

namespace fs = std::filesystem;
using namespace axy;
namespace airxonix {
namespace {
// Where each function starts (program.exe, base 0x400000) and the instructions the hook moves. Doubles as the check that
// this is the build the addresses were read from.
struct Verified { guest::addr at; std::initializer_list<uint8_t> code; };
const Verified kRenderEnd{0x405ce0, {0xa1, 0x6c, 0xb1, 0x44, 0x00}};
const Verified kRenderObject{0x40bea0, {0x55, 0x8b, 0xec, 0xa1, 0x9c, 0xb1, 0x44, 0x00}};
const Verified kRenderSquares{0x40cd30, {0x55, 0x8b, 0xec, 0xa1, 0x9c, 0xb1, 0x44, 0x00}};
const Verified kProcessBlk{0x405290, {0x55, 0x8b, 0xec, 0x56, 0x57}};
const Verified kParticles{0x40dc70, {0x55, 0x8b, 0xec, 0xa1, 0x9c, 0xb1, 0x44, 0x00}};
const Verified kTransform{0x401610, {0x55, 0x8b, 0xec, 0x83, 0xec, 0x14}};
const Verified kLight{0x401570, {0x55, 0x8b, 0xec, 0x51, 0x53}};
const Verified kProjection{0x40bc90, {0x55, 0x8b, 0xec, 0x83, 0xec, 0x08}};
const Verified kBorder{0x405b00, {0x55, 0x8b, 0xec, 0x51}};

bool matches(const Verified& v) { return std::ranges::equal(v.code, std::span(guest::ptr<uint8_t>(v.at), v.code.size())); }
proton::Function function(const Verified& v) { return {v.at, uint8_t(v.code.size())}; }

proton::EngineMap engine_map() {
    proton::EngineMap m;
    m.render_end = function(kRenderEnd); m.render_object = function(kRenderObject); m.render_squares = function(kRenderSquares);
    m.process_blk = function(kProcessBlk); m.process_particles = function(kParticles); m.transform_object = function(kTransform);
    m.light_object = function(kLight); m.projection_setup = function(kProjection);
    m.set_camera = 0x40bda0; m.border = kBorder.at;
    m.x_res = 0x44abd8; m.y_res = 0x44accc;
    m.view = 0x535c38; m.projection = 0x535c28; m.scale = 0x535c70; m.half_w = 0x535c9c; m.half_h = 0x535ca0;
    m.rgb = 0x535c7c; m.light_vector = 0x537d48; m.diffuse = 0x537d58; m.particle = 0x43d11c; m.blk_object = 0x4404c8;
    m.particle_limits = 0x43d144;
    m.layout = proton::ObjectLayout::List;
    m.projection_unit = 1;
    return m;
}
bool ends_with_nocase(std::string_view s, std::string_view tail) {
    return s.size() >= tail.size() && std::ranges::equal(s.substr(s.size() - tail.size()), tail, {}, [](char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; });
}
} // namespace

bool start_game(const StartOptions& o, win32::Host& host, std::string& error) {
    if (!guest::init_memory()) { error = "The memory below 4 GiB that the game needs is not available."; return false; }
    // AirXonix.exe only starts this file.
    const auto exe = resolve_nocase(o.game_dir, "program.exe");
    if (!exe) { error = "program.exe was not found in " + o.game_dir.string(); return false; }
    std::error_code ec;
    fs::create_directories(o.save_dir, ec);
    if (ec) { error = "cannot create " + o.save_dir.string() + ": " + ec.message(); return false; }

    win32::Options w;
    w.game_dir = o.game_dir; w.overlay_dir = o.save_dir; w.registry_file = o.registry_file;
    w.guest_dir = "C:\\AirXonix"; w.exe_name = "program.exe"; w.title = "AirXonix";
    w.run_dialog = [](win32::Dialog& d) {
        if (d.name == "DIALOG2") { d.command(0x3e8, 0); d.command(0x3ef, 0); } // start dialog: options, then start
        else proton::answer_dialog(d);
    };
    w.is_save = [](const std::string& name) { return ends_with_nocase(name, ".bin"); };
    win32::install(w, host);
    win32::set_time_step(o.step_ms, o.sleep_really, o.clock_start);

    const auto game = guest::load_module(*exe, false, error);
    if (!game) return false;
    for (const Verified* v : {&kRenderEnd, &kRenderObject, &kRenderSquares, &kProcessBlk, &kParticles, &kTransform, &kLight, &kProjection, &kBorder})
        if (!matches(*v)) { error = "This is not AirXonix 1.37: the engine code differs."; return false; }
    proton::StartSettings s;
    s.height = o.height; s.width = o.height * 4 / 3; s.sound = o.sound; s.joystick = o.joystick;
    proton::set_start_settings(s);
    proton::install(engine_map(), {o.aspect, o.capture_world, {}}, proton::Linkage::Internal);
    return guest::start_main(*game, 0x100000, error);
}
} // namespace airxonix
