/* Records reference runs of the original game under Wine: starts program.exe as a debugger, operates its start dialogs, and
 * stops it after every picture (at the end of RenderEnd). There it stores the state of the game, sets the clock for the next
 * step and posts the keys of the schedule. The file on disk is not changed. In memory it changes only what is listed here:
 *   - an int3 on the four returns of RenderEnd,
 *   - with "draw … 0": six entries in the method tables of the Direct3D device and its vertex buffer,
 *   - with "clock": the imports GetTickCount and Sleep lead to a counter, which advances by the length of the step.
 * reference_replay.cpp plays the same schedule on the native runtime and compares. See docs/reference-baseline.md.
 *
 *   i686-w64-mingw32-gcc -O2 -o reference_log.exe reference_log.c -luser32 -lgdi32
 *   reference_log.exe <game folder> <output prefix> <schedule>
 *
 * Schedule, one entry per line, steps counted from the first picture of the program:
 *   clock <start ms>              controlled clock; without it the program keeps the real one
 *   dt <step> <ms>                length of the steps after this one
 *   key <step> <vk hex> <1|0>     key down or up, seen by the step after this one
 *   poke <step> <address hex> <value hex>   writes 32 bits, for example to bring the end of the time closer
 *   draw <step> <1|0>             0: Direct3D's draw calls and vertex buffer locks do nothing, which is ten times faster and leaves
 *                                 the program itself alone;
 *                                 switch on at least one step before a picture
 *   shot <step> <name>            picture of the window: <prefix><name>.bmp
 *   dump <step> <name>           all writable data of the program: <prefix><name>.data
 *   stop <step>
 * Addresses: Milka English build. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include "reference_format.h"

enum { WINDOW = 0x44b444, DEVICE = 0x44b16c, VERTEX_BUFFER = 0x44b19c, SETTINGS = 0x3e8, START = 0x3ef, MODES = 0x3eb, HIGH_QUALITY = 0x427, HIGH_TEXTURES = 0x428, MIPMAPS = 0x429, WAIT_BLANK = 0x42a, SOUND = 0x42b, JOYSTICK = 0x42c };
static const uint32_t kReturns[] = {0x405cf1, 0x405d2a, 0x405d63, 0x405d71};

enum What { DT, KEY, POKE, SHOT, DUMP, DRAW, STOP };
struct Entry { uint32_t step; enum What what; uint32_t a, b; char name[64]; };
static struct Entry g_entries[20000];
static uint32_t g_count, g_next, g_step, g_dt = 8, g_clock_start, g_clock_at, g_main_id;
static HANDLE g_process, g_main;
static DWORD g_pid;
static FILE *g_log, *g_text;
static const char* g_prefix;
static uint8_t* g_data;
static const char* g_shot;            /* picture to take before the program goes on */

static int peek(uint32_t at, void* to, uint32_t n) { SIZE_T got = 0; return ReadProcessMemory(g_process, (void*)(uintptr_t)at, to, n, &got) && got == n; }
static uint32_t word(uint32_t at) { uint32_t v = 0; peek(at, &v, 4); return v; }
static int poke(uint32_t at, const void* from, uint32_t n) {
    DWORD old;
    SIZE_T done = 0;
    VirtualProtectEx(g_process, (void*)(uintptr_t)at, n, PAGE_EXECUTE_READWRITE, &old);
    WriteProcessMemory(g_process, (void*)(uintptr_t)at, from, n, &done);
    FlushInstructionCache(g_process, (void*)(uintptr_t)at, n);
    return done == n;
}
static void say(const char* f, ...) { va_list a; va_start(a, f); fprintf(g_text, "%8lu ", GetTickCount()); vfprintf(g_text, f, a); fputc('\n', g_text); fflush(g_text); va_end(a); }
static void leave(const char* why) { say("%s at step %u", why, g_step); if (g_log) fclose(g_log); TerminateProcess(g_process, 0); ExitProcess(why[0] == '!'); }

static int by_step(const void* a, const void* b) { const struct Entry *x = a, *y = b; return x->step != y->step ? (x->step < y->step ? -1 : 1) : x < y ? -1 : 1; }
static int read_schedule(const char* path) {
    char line[200], what[16];
    FILE* f = fopen(path, "r");
    if (!f) return 0;
    while (fgets(line, sizeof line, f) && g_count < sizeof g_entries / sizeof *g_entries) {
        struct Entry e = {0};
        if (sscanf(line, "%15s", what) != 1 || what[0] == '#') continue;
        if (!strcmp(what, "clock")) { sscanf(line, "%*s %u", &g_clock_start); continue; }
        if (!strcmp(what, "dt") && sscanf(line, "%*s %u %u", &e.step, &e.a) == 2) e.what = DT;
        else if (!strcmp(what, "key") && sscanf(line, "%*s %u %x %u", &e.step, &e.a, &e.b) == 3) e.what = KEY;
        else if (!strcmp(what, "poke") && sscanf(line, "%*s %u %x %x", &e.step, &e.a, &e.b) == 3) e.what = POKE;
        else if (!strcmp(what, "shot") && sscanf(line, "%*s %u %63s", &e.step, e.name) == 2) e.what = SHOT;
        else if (!strcmp(what, "draw") && sscanf(line, "%*s %u %u", &e.step, &e.a) == 2) e.what = DRAW;
        else if (!strcmp(what, "dump") && sscanf(line, "%*s %u %63s", &e.step, e.name) == 2) e.what = DUMP;
        else if (!strcmp(what, "stop") && sscanf(line, "%*s %u", &e.step) == 1) e.what = STOP;
        else { fprintf(stderr, "bad line: %s", line); return 0; }
        g_entries[g_count++] = e;
    }
    fclose(f);
    qsort(g_entries, g_count, sizeof *g_entries, by_step);
    return g_count > 0;
}

/* The clock counter lives in memory of our own inside the process; two tiny functions replace the imports. */
static void control_clock(void) {
    const uint32_t base = 0x400000;
    IMAGE_DOS_HEADER dos;
    IMAGE_NT_HEADERS32 nt;
    IMAGE_IMPORT_DESCRIPTOR d;
    uint8_t* page = VirtualAllocEx(g_process, 0, 4096, MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    g_clock_at = (uint32_t)(uintptr_t)page;
    uint8_t get[] = {0xa1, 0, 0, 0, 0, 0xc3};                                        /* mov eax, [clock]; ret */
    uint8_t rest[] = {0x8b, 0x44, 0x24, 0x04, 0x01, 0x05, 0, 0, 0, 0, 0xc2, 0x04, 0}; /* mov eax, [esp+4]; add [clock], eax; ret 4 */
    memcpy(get + 1, &g_clock_at, 4); memcpy(rest + 6, &g_clock_at, 4);
    poke(g_clock_at, &g_clock_start, 4); poke(g_clock_at + 16, get, sizeof get); poke(g_clock_at + 32, rest, sizeof rest);
    peek(base, &dos, sizeof dos); peek(base + dos.e_lfanew, &nt, sizeof nt);
    int found = 0;
    for (uint32_t at = base + nt.OptionalHeader.DataDirectory[1].VirtualAddress; peek(at, &d, sizeof d) && d.Name; at += sizeof d)
        for (uint32_t i = 0; word(base + d.OriginalFirstThunk + i * 4); ++i) {
            const uint32_t name_at = word(base + d.OriginalFirstThunk + i * 4);
            char name[16] = {0};
            if (name_at >> 31) continue;
            peek(base + name_at + 2, name, 15);
            const uint32_t to = !strncmp(name, "GetTickCount", 13) ? g_clock_at + 16 : !strcmp(name, "Sleep") ? g_clock_at + 32 : 0;
            if (to) { poke(base + d.FirstThunk + i * 4, &to, 4); ++found; }
        }
    say("clock controlled, %d imports", found);
}

/* DrawPrimitive, DrawIndexedPrimitive, DrawPrimitiveVB, DrawIndexedPrimitiveVB of IDirect3DDevice7; Lock and Unlock of
 * IDirect3DVertexBuffer7. Each picture locks the buffer some hundred times, and with drawing by the processor every lock waits. */
static void draw(int on) {
    static const struct { uint32_t object; uint8_t slot, arguments; } calls[6] = {{DEVICE, 25, 24}, {DEVICE, 26, 32}, {DEVICE, 29, 24}, {DEVICE, 30, 32}, {VERTEX_BUFFER, 3, 16}, {VERTEX_BUFFER, 4, 4}};
    static uint32_t original[6], entry[6], nothing;
    if (!nothing) {
        nothing = (uint32_t)(uintptr_t)VirtualAllocEx(g_process, 0, 0x20000, MEM_COMMIT, PAGE_EXECUTE_READWRITE);
        for (int i = 0; i < 6; ++i) {
            uint8_t code[] = {0x31, 0xc0, 0xc2, calls[i].arguments, 0};            /* return DD_OK */
            entry[i] = word(word(calls[i].object)) + calls[i].slot * 4;
            original[i] = word(entry[i]);
            poke(nothing + i * 32, code, sizeof code);
        }
        uint8_t lock[] = {0x8b, 0x44, 0x24, 0x0c, 0xc7, 0x00, 0, 0, 0, 0, 0x31, 0xc0, 0xc2, 16, 0};   /* mov eax, [esp+12]; mov [eax], scratch; return DD_OK */
        const uint32_t scratch = nothing + 0x1000;
        memcpy(lock + 6, &scratch, 4);
        poke(nothing + 4 * 32, lock, sizeof lock);
    }
    for (int i = 0; i < 6; ++i) { const uint32_t to = on ? original[i] : nothing + i * 32; poke(entry[i], &to, 4); }
}

static void picture(const char* name) {
    char path[600];
    const HWND w = (HWND)(uintptr_t)word(WINDOW);
    RECT r;
    GetClientRect(w, &r);
    const HDC from = GetDC(0), to = CreateCompatibleDC(from);
    POINT corner = {0, 0};
    ClientToScreen(w, &corner);
    BITMAPINFO info = {{sizeof(BITMAPINFOHEADER), r.right, -r.bottom, 1, 24, BI_RGB, 0, 0, 0, 0, 0}};
    void* pixels = 0;
    const HBITMAP b = CreateDIBSection(from, &info, DIB_RGB_COLORS, &pixels, 0, 0);
    SelectObject(to, b);
    BitBlt(to, 0, 0, r.right, r.bottom, from, corner.x, corner.y, SRCCOPY);
    GdiFlush();
    const uint32_t bytes = ((r.right * 3 + 3) & ~3u) * r.bottom;
    BITMAPFILEHEADER h = {0x4d42, sizeof h + sizeof info.bmiHeader + bytes, 0, 0, sizeof h + sizeof info.bmiHeader};
    snprintf(path, sizeof path, "%s%s.bmp", g_prefix, name);
    FILE* f = fopen(path, "wb");
    if (f) { fwrite(&h, sizeof h, 1, f); fwrite(&info.bmiHeader, sizeof info.bmiHeader, 1, f); fwrite(pixels, bytes, 1, f); fclose(f); }
    DeleteDC(to); DeleteObject(b); ReleaseDC(0, from);
    say("picture %s, %ld x %ld, of step %u", name, r.right, r.bottom, g_step);
}

static void after_picture(uint32_t return_address) {
    const DWORD entered = GetTickCount();
    static DWORD busy;
    struct ReferenceStep s = {REFERENCE_MAGIC, ++g_step, g_dt, return_address};
    peek(REFERENCE_FRAME_TIMES, s.frame_times, sizeof s.frame_times);
    if (!peek(REFERENCE_DATA_BEGIN, g_data, REFERENCE_DATA_END - REFERENCE_DATA_BEGIN)) leave("! cannot read the state");
    reference_hash_pages(g_data, s.pages);
    fwrite(&s, sizeof s, 1, g_log);
    for (unsigned i = 0; i < sizeof kReferenceRanges / sizeof *kReferenceRanges; ++i)
        fwrite(g_data + kReferenceRanges[i].at - REFERENCE_DATA_BEGIN, 1, kReferenceRanges[i].bytes, g_log);
    if (g_step == 1) say("first picture");
    if (g_step % 200 == 0) { say("step %u, return address %x, %lu ms in the recorder", g_step, return_address, busy); busy = 0; }
    for (; g_next < g_count && g_entries[g_next].step <= g_step; ++g_next) {
        const struct Entry* e = &g_entries[g_next];
        if (e->what == DT) g_dt = e->a;
        if (e->what == POKE) poke(e->a, &e->b, 4);
        if (e->what == SHOT) g_shot = e->name;
        if (e->what == DRAW) draw(e->a != 0);
        if (e->what == DUMP) {
            char path[600];
            snprintf(path, sizeof path, "%s%s.data", g_prefix, e->name);
            FILE* f = fopen(path, "wb");
            if (f) { fwrite(g_data, 1, REFERENCE_DATA_END - REFERENCE_DATA_BEGIN, f); fclose(f); }
        }
        if (e->what == STOP) leave("done");
        if (e->what == KEY) {
            const LPARAM l = 1 | MapVirtualKeyA(e->a, 0) << 16 | (e->a >= 0x25 && e->a <= 0x28 ? 1u << 24 : 0) | (e->b ? 0 : 3u << 30);
            PostMessageA((HWND)(uintptr_t)word(WINDOW), e->b ? WM_KEYDOWN : WM_KEYUP, e->a, l);
        }
    }
    if (g_clock_at) { const uint32_t now = word(g_clock_at) + g_dt; poke(g_clock_at, &now, 4); }
    busy += GetTickCount() - entered;
}

/* ---- the two dialogs, from a thread of our own ---- */
struct Search { int control; HWND found; };
static BOOL CALLBACK look(HWND w, LPARAM p) {
    struct Search* s = (struct Search*)p;
    DWORD pid;
    GetWindowThreadProcessId(w, &pid);
    if (pid == g_pid && IsWindowVisible(w) && GetDlgItem(w, s->control)) { s->found = w; return FALSE; }
    return TRUE;
}
static HWND dialog_with(int control) {
    for (int i = 0; i < 1200; ++i) { struct Search s = {control, 0}; EnumWindows(look, (LPARAM)&s); if (s.found) return s.found; Sleep(50); }
    leave("! dialog not found");
    return 0;
}
static DWORD WINAPI dialogs(void* unused) {
    (void)unused;
    const HWND start = dialog_with(START);
    say("start dialog");
    Sleep(300);
    PostMessageA(start, WM_COMMAND, SETTINGS, (LPARAM)GetDlgItem(start, SETTINGS));
    const HWND settings = dialog_with(HIGH_QUALITY);
    Sleep(300);
    const LRESULT mode = SendDlgItemMessageA(settings, MODES, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM) "640x480");
    say("mode 640x480 is entry %ld of %ld", (long)mode, (long)SendDlgItemMessageA(settings, MODES, CB_GETCOUNT, 0, 0));
    SendDlgItemMessageA(settings, MODES, CB_SETCURSEL, mode, 0);
    PostMessageA(settings, WM_COMMAND, MODES | CBN_SELCHANGE << 16, (LPARAM)GetDlgItem(settings, MODES));
    Sleep(200);
    static const struct { int id, on; } checks[] = {{HIGH_QUALITY, 1}, {HIGH_TEXTURES, 1}, {MIPMAPS, 1}, {WAIT_BLANK, 0}, {SOUND, 0}, {JOYSTICK, 0}};
    for (unsigned i = 0; i < 6; ++i) SendDlgItemMessageA(settings, checks[i].id, BM_SETCHECK, checks[i].on, 0);
    PostMessageA(settings, WM_COMMAND, 1, (LPARAM)GetDlgItem(settings, 1));
    while (IsWindow(settings)) Sleep(20);
    Sleep(300);
    PostMessageA(start, WM_COMMAND, START, (LPARAM)GetDlgItem(start, START));
    say("started");
    return 0;
}

int main(int argc, char** argv) {
    char path[600];
    if (argc != 4 || !read_schedule(argv[3])) { fputs("usage: reference_log <game folder> <output prefix> <schedule>\n", stderr); return 2; }
    g_prefix = argv[2];
    snprintf(path, sizeof path, "%slog.txt", g_prefix); g_text = fopen(path, "w");
    snprintf(path, sizeof path, "%ssteps.bin", g_prefix); g_log = fopen(path, "wb");
    g_data = malloc(REFERENCE_DATA_END - REFERENCE_DATA_BEGIN);
    if (!g_text || !g_log || !g_data) return 3;
    STARTUPINFOA s = {sizeof s};
    PROCESS_INFORMATION p;
    snprintf(path, sizeof path, "%s\\program.exe", argv[1]);
    if (!CreateProcessA(path, 0, 0, 0, FALSE, DEBUG_ONLY_THIS_PROCESS, 0, argv[1], &s, &p)) { say("! cannot start %s: %lu", path, GetLastError()); return 4; }
    g_process = p.hProcess; g_main = p.hThread; g_pid = p.dwProcessId; g_main_id = p.dwThreadId;
    int prepared = 0;
    for (;;) {
        DEBUG_EVENT e;
        DWORD answer = DBG_CONTINUE;
        if (!WaitForDebugEvent(&e, 100000)) leave("! no picture for 100 s");
        if (e.dwDebugEventCode == EXIT_PROCESS_DEBUG_EVENT) { say("the game ended, code %lu, step %u", e.u.ExitProcess.dwExitCode, g_step); fclose(g_log); return 0; }
        if (e.dwDebugEventCode == CREATE_PROCESS_DEBUG_EVENT && e.u.CreateProcessInfo.hFile) CloseHandle(e.u.CreateProcessInfo.hFile);
        if (e.dwDebugEventCode == EXCEPTION_DEBUG_EVENT) {
            const EXCEPTION_RECORD* x = &e.u.Exception.ExceptionRecord;
            const uint32_t at = (uint32_t)(uintptr_t)x->ExceptionAddress;
            int ours = 0;
            for (unsigned i = 0; i < 4; ++i) ours |= at == kReturns[i];
            if (x->ExceptionCode != EXCEPTION_BREAKPOINT) { answer = DBG_EXCEPTION_NOT_HANDLED; if (!e.u.Exception.dwFirstChance) say("! exception %lx at %x", x->ExceptionCode, at); }
            else if (!prepared) {                          /* the loader is done, the program has not started */
                const uint8_t stop = 0xcc;
                prepared = 1;
                for (unsigned i = 0; i < 4; ++i) { uint8_t old = 0; peek(kReturns[i], &old, 1); if (old != 0xc3) leave("! not the reference build"); poke(kReturns[i], &stop, 1); }
                if (g_clock_start) control_clock();
                CreateThread(0, 0, dialogs, 0, 0, 0);
            } else if (ours) {
                CONTEXT c = {.ContextFlags = CONTEXT_CONTROL};
                GetThreadContext(g_main, &c);
                const uint32_t back = word(c.Esp);         /* what the ret under the int3 would have done */
                c.Eip = back; c.Esp += 4;
                SetThreadContext(g_main, &c);
                after_picture(back);
            }
        }
        if (g_shot) SuspendThread(g_main);
        ContinueDebugEvent(e.dwProcessId, e.dwThreadId, answer);
        if (g_shot) {                                      /* Direct3D presents from a thread of its own, which stood still until now */
            Sleep(300);
            picture(g_shot);
            g_shot = 0;
            ResumeThread(g_main);
        }
    }
}
