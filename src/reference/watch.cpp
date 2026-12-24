#include "reference/watch.h"
#include "reference/adapter.h"
#include "reference/engine_access.h"
#include "reference/model_map.h"
#include "reference/picture.h"
#include "reference/prologue.h"

namespace airxonix::reference {
using namespace axy;
namespace {
struct { uint32_t mix_single_sound, transform_object, light_object, set_texture; } g_original;
uint32_t g_main_thread = 0;

void on_single_sound(guest::Call& c) {                  // (samples, length, left, right)
    if (on_main_thread()) single_sounds().push_back({original_sound_number(c.args[0]), int(c.args[2]), int(c.args[3])});
    c.r.eax = guest::call(g_original.mix_single_sound, {c.args[0], c.args[1], c.args[2], c.args[3]});
}
void on_transform(guest::Call& c) {
    c.r.eax = guest::call(g_original.transform_object, {c.args[0], c.args[1]});
    watch_transform(c.args[0], c.args[1]);
}
void on_light(guest::Call& c) {
    c.r.eax = guest::call(g_original.light_object, {c.args[0]});
    watch_light(c.args[0]);
}
void on_set_texture(guest::Call& c) {
    c.r.eax = guest::call(g_original.set_texture, {c.args[0]});
    watch_page(c.args[0]);
}
} // namespace

uint32_t hook_original(uint32_t reference, const char* name, guest::Handler handler) {
    constexpr uint8_t kJump = 0xe9;
    const uint32_t function = guest_address(reference);
    if (!function) return 0;
    if (guest::ref<uint8_t>(function) == kJump) return guest::hook(function, name, handler, 0, 5);    // hooked before: the new one goes in front
    const Prologue p = prologue_of({guest::ptr<uint8_t>(function), 32});
    if (!p.length) return 0;
    const uint32_t moved = guest::hook(function, name, handler, 0, p.length);
    if (moved && p.call) guest::ref<uint32_t>(moved + p.call) += function - moved;
    return moved;
}

void install_watches() {
    g_original.mix_single_sound = hook_original(0x40a2a0, "single sounds", on_single_sound);
    g_original.transform_object = hook_original(0x401610, "transformed models", on_transform);
    g_original.light_object = hook_original(0x401570, "lit models", on_light);
    g_original.set_texture = hook_original(0x4056b0, "texture pages", on_set_texture);
}
bool on_main_thread() {
    const uint32_t now = guest::current_thread_id();
    if (!g_main_thread) g_main_thread = now;            // it is the first to do anything
    return now == g_main_thread;
}
std::vector<SingleSoundCall>& single_sounds() { static std::vector<SingleSoundCall> v; return v; }
} // namespace airxonix::reference
