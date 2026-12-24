#pragma once
#include "core/log.h"
#include "guest/guest.h"
#include "guest/sync.h"
#include "win32/host.h"

namespace axy::win32 {
using namespace axy::guest;
using log::Cat;
extern Options g_options;
extern Host* g_host;

constexpr uint32_t kInvalidHandle = 0xffffffff;

void register_kernel32();
void register_files();
void register_locale();
void register_user32();
void register_dialogs();    // dialog boxes and their controls
bool destroy_dialog(uint32_t hwnd);
void register_misc();       // gdi32, advapi32, ole32, winmm, comctl32, comdlg32, shell32
void register_ddraw7();
addr create_direct_sound(); // new IDirectSound object
void shutdown_audio();
void flush_registry();

uint32_t real_ms();         // wall clock with the same epoch as now_ms()
void sleep_ms(uint32_t);    // Sleep(): moves the simulated clock on the guest's main thread

#define AXY_EXPORT(dll, fn) export_symbol(dll, #fn, stdcall_thunk<fn>(#fn))
void centre_pointer();                  // until the guest has moved the pointer itself
} // namespace axy::win32
