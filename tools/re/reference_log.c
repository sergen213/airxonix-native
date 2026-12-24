/* Win32 helper for reference runs of the original game under Wine: starts the program, operates its plain start dialog,
 * posts keys and writes one record per drawn frame. It only reads the memory of the process it started; the program is
 * not changed. Records are turned into a comparison by reference_replay.cpp. See docs/reference-baseline.md.
 *
 *   i686-w64-mingw32-gcc -O2 -o reference_log.exe reference_log.c -luser32 -lwinmm
 *   reference_log.exe <game folder> <WIDTHxHEIGHT> <output prefix> <action>...
 *
 * Actions: shot:<name>            asks for a picture: creates <prefix><name>.req and waits for <prefix><name>.ok
 *          key:<vk hex>:<frames>  presses a key for that many frames
 *          centre                 puts the mouse pointer into the middle, where the game expects a resting mouse
 *          down:<vk hex>, up:<vk hex>
 *          frames:<n>             lets n frames pass
 *          ms:<n>                 the same for n milliseconds
 *          hunt:<n>               steers towards the nearest food (or the key) for n frames, faster now and then
 *          until:<addr hex>:<op><value>   waits (<, >, = or ! ; 32-bit integer) while frames are recorded
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <mmsystem.h>

#define PROTON 0x10000000u
enum { FRAME_TIMES = PROTON + 0x2c084, LAST_FRAME = PROTON + 0x3fbbc, KEY_STATE = PROTON + 0x3fd2c, HIGH_QUALITY = PROTON + 0x3fb50, WINDOW = PROTON + 0x3fe54, POINTER = PROTON + 0x3fc8c };
static const struct { uint32_t at, bytes; } kRanges[] = { /* game data stored with every frame; keep in step with reference_replay.cpp */
    {0x42913c, 4}, {0x42ba80, 0x380}, {0x446200, 0x710}, {0x446cf0, 0x10}, {0x4472a0, 0x250}, {0x448380, 0x120},
    {0x4784a0, 0x800}, {0x479ba0, 0x80}, {0x479da8, 0x170}, {0x4de40c, 4},
};
struct Frame { uint32_t magic, index, lost, time, times[4]; int32_t pointer; uint8_t keys[0x120]; }; /* pointer: x that the step used for steering */

static HANDLE g_process, g_thread;
static DWORD g_pid;
static FILE *g_log, *g_text;
static uint32_t g_index, g_last;
static const char* g_prefix;
static HWND g_game;

static int peek(uint32_t at, void* to, uint32_t n) { SIZE_T got = 0; return ReadProcessMemory(g_process, (void*)(uintptr_t)at, to, n, &got) && got == n; }
static uint32_t word(uint32_t at) { uint32_t v = 0; peek(at, &v, 4); return v; }
static void say(const char* f, ...) { va_list a; va_start(a, f); fprintf(g_text, "%8lu ", GetTickCount()); vfprintf(g_text, f, a); fputc('\n', g_text); fflush(g_text); va_end(a); }
static int running(void) { return WaitForSingleObject(g_process, 0) == WAIT_TIMEOUT; }
static void leave(const char* why) { say("%s", why); if (g_log) fclose(g_log); if (running()) TerminateProcess(g_process, 0); ExitProcess(why[0] == '!'); }

/* Waits for the next drawn frame and records it. The engine keeps the last four frame times and the clock of the last
 * frame: the times that add up to the time since the previous record tell how many frames were drawn since. Up to three
 * missed frames are counted this way and can be reconstructed. */
static void next_frame(void) {
    static uint8_t data[0x2000];
    const DWORD begin = GetTickCount();
    uint32_t last, t[4];
    while ((last = word(LAST_FRAME)) == g_last) {
        if (!running()) leave("the game ended");
        if (GetTickCount() - begin > 90000) leave("! no frame for 90 s");
        Sleep(0);
    }
    SuspendThread(g_thread);
    struct Frame f = {0x4e525846, 0, 0, word(LAST_FRAME), {0}, 0, {0}};
    peek(FRAME_TIMES, t, sizeof t);
    if (g_index) for (uint32_t sum = t[0]; f.lost < 3 && sum != f.time - g_last; sum += t[f.lost]) f.lost++;
    else for (int k = 1; k < 4 && t[k] != 10; ++k) f.lost++;
    g_index += f.lost + 1;
    f.index = g_index;
    memcpy(f.times, t, sizeof t);
    peek(POINTER, &f.pointer, 4);
    peek(KEY_STATE, f.keys, sizeof f.keys);
    uint32_t n = 0;
    for (unsigned i = 0; i < sizeof kRanges / sizeof *kRanges; ++i) { peek(kRanges[i].at, data + n, kRanges[i].bytes); n += kRanges[i].bytes; }
    ResumeThread(g_thread);
    g_last = f.time;
    fwrite(&f, sizeof f, 1, g_log); fwrite(data, 1, n, g_log);
}
static void key(uint32_t vk, int down) {
    const LPARAM l = 1 | MapVirtualKeyA(vk, 0) << 16 | (vk >= 0x25 && vk <= 0x28 ? 1u << 24 : 0) | (down ? 0 : 3u << 30);
    PostMessageA(g_game, down ? WM_KEYDOWN : WM_KEYUP, vk, l);
}
static void shot(const char* name) {
    char path[600];
    snprintf(path, sizeof path, "%s%s.req", g_prefix, name);
    fclose(fopen(path, "w"));
    snprintf(path, sizeof path, "%s%s.ok", g_prefix, name);
    say("shot %s at frame %u", name, g_index);
    /* The game stands still meanwhile; it then sees one long frame, which it limits to 100 ms itself. */
    if (g_index) SuspendThread(g_thread);
    for (int i = 0; i < 1200 && GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES; ++i) Sleep(50);
    if (g_index) ResumeThread(g_thread);
}

/* Not clever: no evasion, so the snake also bites, collides and dies, which the comparison needs as well. */
static void hunt(int frames) {
    static const uint32_t keys[4] = {0x25, 0x27, 0x26, 0x28};
    int held[4] = {0};
    const int distant = word(0x446208) >= 3; /* there the arrows are directions on the ground */
    for (int n = 0; n < frames; ++n) {
        struct { float x, y, z; uint32_t object, flags; float unused[3]; } food[40];
        float x, z, heading, best = 1e9f, turn = 0, to_x = 0, to_z = 0;
        peek(0x478660, &x, 4); peek(0x478668, &z, 4); peek(0x478674, &heading, 4); peek(0x4462f0, food, sizeof food);
        for (int i = 0; i < 40; ++i) {
            const uint32_t type = food[i].flags & 7;
            const float dx = food[i].x - x, dz = food[i].z - z, d = dx * dx + dz * dz;
            if (type < 2 || type > 6 || !food[i].object || d >= best) continue;
            best = d; to_x = dx; to_z = dz; turn = remainderf(atan2f(dz, dx) - heading, 6.2831853f);
        }
        if (fabsf(turn) > 0.9f && best < 0.045f * 0.045f) turn = 0;   /* inside the turning circle: first get away from it */
        int want[4] = {turn > 0.12f, turn < -0.12f, fabsf(turn) < 0.3f && g_index / 50 % 3 == 0, 0};
        if (distant) { want[0] = to_x < -0.004f; want[1] = to_x > 0.004f; want[2] = to_z > 0.004f; want[3] = to_z < -0.004f; }
        for (int k = 0; k < 4; ++k) if (want[k] != held[k]) { key(keys[k], want[k]); held[k] = want[k]; }
        next_frame();
    }
    for (int k = 0; k < 4; ++k) if (held[k]) key(keys[k], 0);
    next_frame(); next_frame();
}

static HWND g_found;
static BOOL CALLBACK look(HWND w, LPARAM control) {
    DWORD pid;
    GetWindowThreadProcessId(w, &pid);
    if (pid == g_pid && IsWindowVisible(w) && GetDlgItem(w, (int)control)) { g_found = w; return FALSE; }
    return TRUE;
}
static HWND dialog_with(int control) {
    for (int i = 0; i < 2400; ++i) { g_found = 0; EnumWindows(look, control); if (g_found) return g_found; if (!running()) leave("! ended before its dialog"); Sleep(50); }
    leave("! dialog not found");
    return 0;
}

int main(int argc, char** argv) {
    if (argc < 4) return 2;
    char path[600];
    g_prefix = argv[3];
    snprintf(path, sizeof path, "%slog.txt", g_prefix); g_text = fopen(path, "w");
    snprintf(path, sizeof path, "%sframes.bin", g_prefix); g_log = fopen(path, "wb");
    if (!g_text || !g_log) return 3;
    timeBeginPeriod(1);
    SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
    STARTUPINFOA s = {sizeof s};
    PROCESS_INFORMATION p;
    snprintf(path, sizeof path, "%s\\AirXonix.exe", argv[1]);
    if (!CreateProcessA(path, 0, 0, 0, FALSE, 0, 0, argv[1], &s, &p)) { say("! cannot start %s: %lu", path, GetLastError()); return 4; }
    g_process = p.hProcess; g_thread = p.hThread; g_pid = p.dwProcessId;

    int next = 4;
    HWND start = dialog_with(0x3e8);                    /* 1 play, 0x3e8 settings */
    say("start dialog");
    Sleep(500);
    for (; next < argc && !strncmp(argv[next], "dialog:", 7); ++next) shot(argv[next] + 7);
    PostMessageA(start, WM_COMMAND, 0x3e8, (LPARAM)GetDlgItem(start, 0x3e8));
    HWND settings = dialog_with(0x427);                 /* only the settings dialog has this one */
    Sleep(300);
    const LRESULT mode = SendDlgItemMessageA(settings, 0x3eb, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)argv[2]);
    say("mode %s is entry %ld of %ld", argv[2], (long)mode, (long)SendDlgItemMessageA(settings, 0x3eb, CB_GETCOUNT, 0, 0));
    if (mode < 0) leave("! mode not offered");
    SendDlgItemMessageA(settings, 0x3eb, CB_SETCURSEL, mode, 0);
    SendDlgItemMessageA(settings, 0x42b, BM_SETCHECK, 0, 0);   /* no sound */
    SendDlgItemMessageA(settings, 0x42a, BM_SETCHECK, 0, 0);   /* no waiting for the vertical blank */
    PostMessageA(settings, WM_COMMAND, 1, (LPARAM)GetDlgItem(settings, 1));
    while (IsWindow(settings)) Sleep(20);
    Sleep(200);
    PostMessageA(start, WM_COMMAND, 1, (LPARAM)GetDlgItem(start, 1));
    say("started");
    g_last = 0;
    next_frame();
    g_game = (HWND)(uintptr_t)word(WINDOW);
    say("first frame, lost %u, window %p, high quality %u", g_index - 1, g_game, word(HIGH_QUALITY));
    for (; next < argc; ++next) {
        char* a = argv[next];
        say("%s at frame %u, clock %u, random %08x", a, g_index, word(0x478728), word(0x42913c));
        if (!strncmp(a, "shot:", 5)) shot(a + 5);
        else if (!strncmp(a, "frames:", 7)) for (int n = atoi(a + 7); n > 0; --n) next_frame();
        else if (!strncmp(a, "ms:", 3)) { const DWORD begin = GetTickCount(); while (GetTickCount() - begin < (DWORD)atoi(a + 3)) next_frame(); }
        else if (!strncmp(a, "hunt:", 5)) hunt(atoi(a + 5));
        else if (!strcmp(a, "centre")) { int w = 0, h = 0; sscanf(argv[2], "%dx%d", &w, &h); SetCursorPos(w / 2, h / 2); next_frame(); }
        else if (!strncmp(a, "down:", 5)) { key(strtoul(a + 5, 0, 16), 1); next_frame(); }
        else if (!strncmp(a, "up:", 3)) { key(strtoul(a + 3, 0, 16), 0); next_frame(); }
        else if (!strncmp(a, "key:", 4)) {
            char* e; const uint32_t vk = strtoul(a + 4, &e, 16);
            key(vk, 1);
            for (int n = *e ? atoi(e + 1) : 4; n > 0; --n) next_frame();
            key(vk, 0);
            for (int n = 0; n < 3; ++n) next_frame();
        } else if (!strncmp(a, "until:", 6)) {
            char* e; const uint32_t at = strtoul(a + 6, &e, 16); const char op = e[1]; const int32_t want = strtol(e + 2, 0, 0);
            for (int n = 0;; ++n) {
                const int32_t v = (int32_t)word(at);
                if (op == '<' ? v < want : op == '>' ? v > want : op == '=' ? v == want : v != want) break;
                if (n > 20000) leave("! condition never met");
                next_frame();
            }
        } else say("unknown action");
    }
    leave("done");
}
