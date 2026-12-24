// Dialog boxes without a window. The guest's dialog procedure runs unchanged against stored control states; the
// application's policy (Options::run_dialog) plays the user: it reads and sets controls and sends commands.
#include "win32/internal.h"
#include <algorithm>
#include <memory>
#include <vector>

namespace axy::win32 {
namespace {
struct Open { uint32_t hwnd; addr proc; Dialog dialog; bool ended = false; uint32_t result = 0; };
std::vector<std::unique_ptr<Open>> g_open; // guest main thread only
uint32_t g_next = 0x60000;

Open* find(uint32_t hwnd) { const auto it = std::ranges::find(g_open, hwnd, [](const auto& o) { return o->hwnd; }); return it == g_open.end() ? nullptr : it->get(); }

Open& create(const char* name, addr proc, uint32_t param) {
    const uint32_t id = to_guest(name);
    Open& o = *g_open.emplace_back(std::make_unique<Open>());
    o.hwnd = g_next += 0x10; o.proc = proc;
    o.dialog.name = id < 0x10000 ? "#" + std::to_string(id) : std::string(name);
    o.dialog.command = [&o](uint32_t command, uint32_t notification) { call(o.proc, {o.hwnd, 0x111, command | notification << 16, o.hwnd + 1}); };
    log::debug(Cat::Compat, "dialog {}", o.dialog.name);
    call(proc, {o.hwnd, 0x110, 0, param});
    return o;
}
void destroy(uint32_t hwnd) { std::erase_if(g_open, [&](const auto& o) { return o->hwnd == hwnd; }); }

uint32_t DialogBoxParamA(uint32_t, const char* name, uint32_t, addr proc, uint32_t param) {
    Open& o = create(name, proc, param);
    if (!o.ended && g_options.run_dialog) g_options.run_dialog(o.dialog);
    if (!o.ended) o.dialog.command(2, 0);       // IDCANCEL: nobody answered
    if (!o.ended) log::warn(Cat::Compat, "dialog {} did not end", o.dialog.name);
    const uint32_t r = o.result;
    destroy(o.hwnd);
    return r;
}
uint32_t CreateDialogParamA(uint32_t, const char* name, uint32_t, addr proc, uint32_t param) { return create(name, proc, param).hwnd; }
uint32_t EndDialog(uint32_t hwnd, uint32_t result) { if (Open* o = find(hwnd)) { o->ended = true; o->result = result; return 1; } return 0; }
uint32_t IsDialogMessageA(uint32_t, uint32_t) { return 0; }

uint32_t control_message(Control& c, uint32_t m, uint32_t w, uint32_t l) {
    const auto text = [&] { return l >= 0x10000 ? to_utf8(ptr<char>(l)) : std::string(); };
    switch (m) {
    case 0xf0: return c.checked;                                             // BM_GETCHECK
    case 0xf1: c.checked = w; return 0;                                      // BM_SETCHECK
    case 0x143: c.items.push_back(text()); return uint32_t(c.items.size() - 1); // CB_ADDSTRING
    case 0x144: if (w >= c.items.size()) return ~0u; c.items.erase(c.items.begin() + w); return uint32_t(c.items.size());
    case 0x146: return uint32_t(c.items.size());                             // CB_GETCOUNT
    case 0x147: return uint32_t(c.selected);                                 // CB_GETCURSEL
    case 0x14b: c.items.clear(); c.selected = -1; return 0;                  // CB_RESETCONTENT
    case 0x14e: c.selected = w < c.items.size() ? int(w) : -1; return uint32_t(c.selected);
    case 0xc: c.text = text(); return 1;                                     // WM_SETTEXT
    case 0xc2: c.text = text(); return 1;                                    // EM_REPLACESEL, always after select-all here
    default: return 0;
    }
}
uint32_t SendDlgItemMessageA(uint32_t hwnd, uint32_t id, uint32_t m, uint32_t w, uint32_t l) { Open* o = find(hwnd); return o ? control_message(o->dialog.controls[id], m, w, l) : 0; }
uint32_t GetDlgItemTextA(uint32_t hwnd, uint32_t id, char* out, uint32_t size) {
    Open* o = find(hwnd);
    if (!size) return 0;
    const std::string s = o ? to_cp1252(o->dialog.controls[id].text) : "";
    const uint32_t n = std::min<uint32_t>(uint32_t(s.size()), size - 1);
    std::memcpy(out, s.data(), n); out[n] = 0;
    return n;
}
uint32_t SetDlgItemTextA(uint32_t hwnd, uint32_t id, const char* text) { Open* o = find(hwnd); if (o) o->dialog.controls[id].text = to_utf8(text); return o != nullptr; }
} // namespace

bool destroy_dialog(uint32_t hwnd) { if (!find(hwnd)) return false; destroy(hwnd); return true; }

void register_dialogs() {
    constexpr const char* u = "user32";
    AXY_EXPORT(u, DialogBoxParamA); AXY_EXPORT(u, CreateDialogParamA); AXY_EXPORT(u, EndDialog); AXY_EXPORT(u, IsDialogMessageA);
    AXY_EXPORT(u, SendDlgItemMessageA); AXY_EXPORT(u, GetDlgItemTextA); AXY_EXPORT(u, SetDlgItemTextA);
}
} // namespace axy::win32
