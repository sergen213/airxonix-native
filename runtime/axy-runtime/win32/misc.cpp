// gdi32, advapi32 (registry file), ole32, winmm, comctl32 and comdlg32.
#include "core/config.h"
#include "win32/internal.h"
#include <mutex>

namespace axy::win32 {
namespace {
// ---- gdi32: only device facts matter; nothing visible is drawn through GDI ----------------------------------
uint32_t GetDeviceCaps(uint32_t, uint32_t i) {
    switch (i) { case 8: return uint32_t(g_options.screen_width); case 10: return uint32_t(g_options.screen_height); case 12: return 16; case 14: return 1; case 88: case 90: return 96; default: return 0; }
}
uint32_t GetStockObject(uint32_t i) { return 0x1900010 + i; }
uint32_t SelectObject(uint32_t, uint32_t) { return 0x1900011; }
uint32_t DeleteObject(uint32_t) { return 1; }
uint32_t CreateCompatibleDC(uint32_t) { return 0x31002; }
uint32_t DeleteDC(uint32_t) { return 1; }
uint32_t BitBlt(uint32_t, int32_t, int32_t, int32_t, int32_t, uint32_t, int32_t, int32_t, uint32_t) { return 1; }

// ---- registry: "key\value" -> type:hex bytes in an INI file ---------------------------------------------
constexpr uint32_t kHives = 0x80000000;
class KeyObject final : public Object { public: explicit KeyObject(std::string p) : path(std::move(p)) {} std::string path; };
std::mutex g_reg_mutex;
IniFile g_registry;
bool g_reg_loaded = false;

std::string clean(std::string s) { for (char& c : s) if (c == '=' || c == '.' || c == '\n' || c == '[' || c == ']' || c == ';' || c == '#') c = '_'; else c = char(tolower(uint8_t(c))); return s; }
std::string key_path(uint32_t root, const char* sub) {
    std::string base;
    if (root >= kHives) base = "hive" + std::to_string(root - kHives);
    else if (auto k = handles().as<KeyObject>(root)) base = k->path;
    return sub && *sub ? base + "/" + clean(sub) : base;
}
IniFile& registry() {
    if (!g_reg_loaded) { g_registry.load(g_options.registry_file); g_reg_loaded = true; }
    return g_registry;
}
uint32_t RegOpenKeyExA(uint32_t root, const char* sub, uint32_t, uint32_t, uint32_t* out) {
    std::lock_guard l(g_reg_mutex);
    const std::string p = key_path(root, sub);
    if (registry().get(p + "._key").empty()) return 2;
    *out = handles().add(new KeyObject(p));
    return 0;
}
uint32_t RegCreateKeyA(uint32_t root, const char* sub, uint32_t* out) {
    std::lock_guard l(g_reg_mutex);
    const std::string p = key_path(root, sub);
    registry().set(p + "._key", "1");
    *out = handles().add(new KeyObject(p));
    return 0;
}
uint32_t RegCloseKey(uint32_t k) { if (k < kHives) handles().close(k); return 0; }
uint32_t RegQueryValueExA(uint32_t k, const char* name, uint32_t, uint32_t* type, uint8_t* data, uint32_t* size) {
    std::lock_guard l(g_reg_mutex);
    const std::string v = registry().get(key_path(k, nullptr) + "." + clean(name ? name : "@"));
    const auto colon = v.find(':');
    if (colon == v.npos) return 2;
    const std::string_view hex = std::string_view(v).substr(colon + 1);
    const uint32_t n = uint32_t(hex.size() / 2);
    if (type) *type = uint32_t(std::atoi(v.c_str()));
    if (!data) { if (size) *size = n; return 0; }
    if (!size || *size < n) { if (size) *size = n; return 234; }
    const auto digit = [](char c) { return c <= '9' ? c - '0' : (c | 32) - 'a' + 10; };
    for (uint32_t i = 0; i < n; ++i) data[i] = uint8_t(digit(hex[i * 2]) << 4 | digit(hex[i * 2 + 1]));
    *size = n;
    return 0;
}
uint32_t RegSetValueExA(uint32_t k, const char* name, uint32_t, uint32_t type, const uint8_t* data, uint32_t size) {
    std::lock_guard l(g_reg_mutex);
    std::string v = std::to_string(type) + ":";
    for (uint32_t i = 0; i < size; ++i) v += std::format("{:02x}", data[i]);
    registry().set(key_path(k, nullptr) + "." + clean(name ? name : "@"), v);
    if (!g_registry.save(g_options.registry_file)) log::error(Cat::App, "cannot save {}", g_options.registry_file.string());
    return 0;
}

// ---- ole32 -------------------------------------------------------------------------------------------------
uint32_t CoInitialize(uint32_t) { return 0; }
void CoUninitialize() {}
uint32_t CoCreateInstance(const uint32_t* clsid, uint32_t, uint32_t, const uint32_t*, uint32_t* out) {
    if (clsid[0] == 0x47d4d946) { *out = create_direct_sound(); return 0; }
    *out = 0;
    log::warn(Cat::Compat, "CoCreateInstance of unknown class {:08x}", clsid[0]);
    return 0x80040154; // REGDB_E_CLASSNOTREG
}
uint32_t timeGetTime() { return now_ms(); }
uint32_t DirectSoundCreate(uint32_t, uint32_t* out, uint32_t) { *out = create_direct_sound(); return 0; }
uint32_t timeBeginPeriod(uint32_t) { return 0; }
uint32_t timeEndPeriod(uint32_t) { return 0; }
uint32_t timeGetDevCaps(uint32_t* c, uint32_t) { c[0] = 1; c[1] = 1'000'000; return 0; }
uint32_t sndPlaySoundA(uint32_t, uint32_t) { return 1; }

// ---- joysticks: the winmm view of the controllers the application reports ------------------------------------
std::mutex g_joy_mutex;
Joystick g_joys[2];
uint32_t joyGetNumDevs() { return 2; }
uint32_t joyGetDevCapsA(uint32_t i, uint8_t* c, uint32_t size) {
    if (i > 1 || size < 404) return 165;
    std::memset(c, 0, size);
    std::strcpy(reinterpret_cast<char*>(c) + 4, "Gamepad");
    // xmin, xmax, ymin, ymax, zmin, zmax, buttons, pmin, pmax, ..., axes at +0x60
    const uint32_t v[9] = {0, 65535, 0, 65535, 0, 65535, 32, 10, 1000};
    std::memcpy(c + 36, v, sizeof v);
    const uint32_t tail[4] = {0, 2, 2, 32}; // caps, max axes, axes, max buttons
    std::memcpy(c + 36 + 9 * 4 + 6 * 4, tail, sizeof tail);
    return 0;
}
uint32_t joyGetPosEx(uint32_t i, uint32_t* p) {
    std::lock_guard l(g_joy_mutex);
    if (i > 1 || !g_joys[i].present) return 167; // JOYERR_UNPLUGGED
    const auto axis = [](float v) { return uint32_t((v < -1 ? -1 : v > 1 ? 1 : v) * 32767.5f + 32767.5f); };
    p[2] = axis(g_joys[i].x); p[3] = axis(g_joys[i].y); p[4] = p[5] = p[6] = p[7] = 32767;
    p[8] = g_joys[i].buttons; p[9] = uint32_t(__builtin_popcount(g_joys[i].buttons)); p[10] = 0xffff;
    return 0;
}
uint32_t ShellExecuteA(uint32_t, uint32_t, const char* what, uint32_t, uint32_t, uint32_t) { log::info(Cat::Compat, "the game wants to open \"{}\"", what ? what : ""); return 33; }
uint32_t SetBkMode(uint32_t, uint32_t) { return 1; }
uint32_t SetTextColor(uint32_t, uint32_t) { return 0; }
uint32_t TextOutA(uint32_t, int32_t, int32_t, const char*, int32_t) { return 1; }
uint32_t StretchBlt(uint32_t, int32_t, int32_t, int32_t, int32_t, uint32_t, int32_t, int32_t, int32_t, int32_t, uint32_t) { return 1; }
uint32_t GetPaletteEntries(uint32_t, uint32_t, uint32_t n, uint8_t* out) { if (out) std::memset(out, 0, n * 4); return n; }
void InitCommonControls() {}
uint32_t GetSaveFileNameA(uint8_t* ofn) { // developer dialog behind a debug key; accept the proposed name
    const char* name = ptr<char>(ref<uint32_t>(to_guest(ofn) + 28));
    return name && *name;
}
} // namespace

void set_joystick(int i, const Joystick& j) { std::lock_guard l(g_joy_mutex); if (i >= 0 && i < 2) g_joys[i] = j; }
void flush_registry() { std::lock_guard l(g_reg_mutex); if (g_reg_loaded) g_registry.save(g_options.registry_file); }

void register_misc() {
    AXY_EXPORT("gdi32", GetDeviceCaps); AXY_EXPORT("gdi32", GetStockObject); AXY_EXPORT("gdi32", SelectObject); AXY_EXPORT("gdi32", DeleteObject);
    AXY_EXPORT("gdi32", CreateCompatibleDC); AXY_EXPORT("gdi32", DeleteDC); AXY_EXPORT("gdi32", BitBlt);
    AXY_EXPORT("advapi32", RegOpenKeyExA); AXY_EXPORT("advapi32", RegCreateKeyA); AXY_EXPORT("advapi32", RegCloseKey); AXY_EXPORT("advapi32", RegQueryValueExA); AXY_EXPORT("advapi32", RegSetValueExA);
    AXY_EXPORT("ole32", CoInitialize); AXY_EXPORT("ole32", CoUninitialize); AXY_EXPORT("ole32", CoCreateInstance);
    AXY_EXPORT("winmm", timeGetTime); AXY_EXPORT("winmm", timeBeginPeriod); AXY_EXPORT("winmm", timeEndPeriod); AXY_EXPORT("winmm", timeGetDevCaps); AXY_EXPORT("winmm", sndPlaySoundA);
    AXY_EXPORT("winmm", joyGetNumDevs); AXY_EXPORT("winmm", joyGetDevCapsA); AXY_EXPORT("winmm", joyGetPosEx); AXY_EXPORT("shell32", ShellExecuteA);
    AXY_EXPORT("gdi32", SetBkMode); AXY_EXPORT("gdi32", SetTextColor); AXY_EXPORT("gdi32", TextOutA); AXY_EXPORT("gdi32", StretchBlt); AXY_EXPORT("gdi32", GetPaletteEntries);
    export_ordinal("dsound", 1, stdcall_thunk<DirectSoundCreate>("DirectSoundCreate"));
    export_ordinal("comctl32", 17, stdcall_thunk<InitCommonControls>("InitCommonControls"));
    AXY_EXPORT("comdlg32", GetSaveFileNameA);
}
} // namespace axy::win32
