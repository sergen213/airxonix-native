#pragma once
// AxySoft's "Proton" engine (V2.06 in AirXonix 1.19). The original engine code runs unchanged; this layer watches its
// calls to record the scene before projection, and widens its view.
//
// Every address that depends on the engine build is in EngineMap, so another Proton game needs a map, not new code.
#include <cstdint>
#include <functional>
#include <string>
#include "gfx/frame.h"
#include "guest/guest.h"

namespace axy::win32 { struct Dialog; }
namespace axy::proton {
using guest::addr;

// An engine function. `prologue`: length of the whole instructions at its start that cover at least five bytes and hold
// no relative jump or call, read from the disassembly of exactly this build. Only Linkage::Internal needs it.
struct Function {
    addr at = 0;
    uint8_t prologue = 0;
    operator addr() const { return at; }
};

// How RenderObject finds an object's vertices.
enum class ObjectLayout {
    Header,     // it gets the object: count, source, pointer to the drawn vertices
    List,       // it gets the drawn list itself: count, then the vertices; the object points at the list from its fourth word
};

// Guest addresses after loading (base already added). 0 = this build has no such thing.
struct EngineMap {
    // functions, cdecl
    Function start, render_end, render_object, render_squares, process_blk, process_particles, transform_object, full_lit;
    Function light_object;      // List only: lights a copy whose normals were rotated before; the copy is the object's third word
    Function projection_setup;  // (width, height), for builds whose start function does not return before the game runs
    addr set_camera = 0, border = 0;
    // data
    addr x_res = 0, y_res = 0;
    addr view = 0;              // float[9]: rows right, down, forward in the engine's component order; then position
    addr projection = 0;        // left, right, top, bottom clip slopes
    addr scale = 0, half_w = 0, half_h = 0;
    addr rgb = 0;               // float[3], already multiplied by 255
    addr light_vector = 0, diffuse = 0;
    addr particle = 0;          // particle type block
    addr blk_object = 0;
    addr particle_limits = 0;   // float[2]: largest screen x and y of a particle; follows the wide view when given
    ObjectLayout layout = ObjectLayout::Header;
    float projection_unit = 100; // `scale` per pixel of focal length; the vertices' rhw is 1 / (unit * depth)
};
EngineMap map_v206_dll(addr base);

struct Options {
    double aspect = 4.0 / 3.0;  // of the visible picture; 4:3 leaves the engine's own view untouched
    bool capture_world = true;
    // May move an object before the engine draws it (and before it is captured): return true after changing xyz.
    std::function<bool(uint32_t caller, uint32_t source, float (&xyz)[3])> adjust;
    // Games with several builds: turns a return address of the running build into the one the game's tables use. It is
    // applied to every `caller` that leaves this module. Empty = addresses stay as they are.
    std::function<uint32_t(uint32_t)> name_caller;
};
// How original functions are replaced: AirXonix imports them from proton.dll, AirXonix has them inside its executable.
enum class Linkage { Imported, Internal };

// Call after the engine image is loaded and, for Imported, before the game executable is.
void install(const EngineMap&, const Options&, Linkage);

// Runs on the guest's main thread right before a frame is handed out; attaches game state.
void set_frame_hook(std::function<void(gfx::Frame&)>);

// The dialog policy for Proton's start dialog: picks the video mode and sound, then starts the game.
struct StartSettings { int width = 1280, height = 960; bool sound = true, mipmaps = true, high_quality = true, joystick = false; };
void set_start_settings(const StartSettings&);
void answer_dialog(win32::Dialog&);        // for win32::Options::run_dialog

// Hands a name and code typed by the user to the game's own registration dialog. The game alone decides and stores the
// result; the start dialog is then left without playing. Call before the game starts.
enum class RegistrationResult { NotAsked, Accepted, Refused };
void request_registration(std::string name, std::string code);
RegistrationResult registration_result();
} // namespace axy::proton
