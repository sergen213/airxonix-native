#pragma once
// Boundary between the guest's Windows API (guest threads) and the application (main thread).
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
#include "gfx/frame.h"

namespace axy::win32 {
// Implemented by the application. Called on guest threads.
class Host {
public:
    virtual ~Host() = default;
    // One simulation step is complete. May block to pace the guest; on return the next step starts, so input posted
    // from here (post_key, ...) is seen by exactly that step.
    virtual void present(std::shared_ptr<gfx::Frame>) = 0;
    // Directly after present(), with nothing of the runtime's own on the stack: the place for guest snapshots.
    virtual void between_steps() {}
    virtual int message_box(std::string_view text, std::string_view caption, uint32_t flags) = 0; // blocks; UTF-8
};

// A dialog the guest opened. There is no window: the policy below sees the controls and answers with a command.
struct Control { bool checked = false; std::vector<std::string> items; int selected = -1; std::string text; };
struct Dialog {
    std::string name;                               // resource name, or "#id"
    std::map<uint32_t, Control> controls;           // filled by the dialog procedure's WM_INITDIALOG
    std::function<void(uint32_t command, uint32_t notification)> command; // sends WM_COMMAND to the dialog procedure
};

struct Options {
    std::filesystem::path game_dir;    // read-only original data
    std::filesystem::path overlay_dir; // everything the game writes; shadows game_dir
    std::filesystem::path registry_file;
    std::string guest_dir = "C:\\Game", exe_name = "game.exe", title = "Game";
    int screen_width = 1280, screen_height = 960;
    uint32_t windows_major = 5, windows_minor = 0, windows_platform = 2;
    int master_volume = 100, music_volume = 100, effects_volume = 100;
    std::string audio_device;
    // Runs a modal dialog: change controls, call command(), until the dialog procedure ends the dialog.
    std::function<void(Dialog&)> run_dialog;
    std::function<void(std::string_view command_line)> run_program; // WinExec
    std::function<bool(const std::string& relative)> is_save; // replaced atomically, with a .bak of the previous version
};

void install(const Options&, Host&);   // registers every export; call before loading the executable
void shutdown();                       // stops audio and flushes the registry
void set_volumes(int master, int music, int effects);
void set_audio_paused(bool);

// ---- time ------------------------------------------------------------------------------------------
// The guest's main thread reads a clock that only moves when a frame is presented (by step_ms) or when it sleeps.
// The simulation therefore sees identical frame times whatever the display does. Other threads see real time.
void set_time_step(uint32_t step_ms, bool sleep_really = true, uint32_t start_ms = 60'000); // 0 = real time everywhere
uint32_t time_step();
void advance_time(uint32_t ms);
uint32_t now_ms();                     // what the calling guest thread's timeGetTime returns

// ---- input -----------------------------------------------------------------------------------------
enum class Button { Left, Right, Middle };
void post_mouse_move(int x, int y);
void post_mouse_delta(double dx, double dy); // guest screen pixels; fractions accumulate
void post_mouse_button(Button, bool down);
void post_key(uint32_t vk, uint32_t scancode, bool extended, bool down, bool repeat);
void post_text(std::string_view utf8);
void post_focus(bool focused);
void post_close();
void release_all_keys();
bool window_ready();
bool key_down(uint32_t vk);
void mouse_position(int& x, int& y);
int cursor_warps();                    // how often the guest moved the pointer; it steers relatively while this grows

struct Joystick { bool present = false; uint32_t buttons = 0; float x = 0, y = 0; }; // -1..1
void set_joystick(int index, const Joystick&);

// Text conversion between the game's code page 1252 and UTF-8.
std::string to_utf8(std::string_view cp1252);
std::string to_cp1252(std::string_view utf8);                // unmappable characters are dropped

// Guest path ("music\\x", "C:\\Game\\...") to a host path; empty when outside the game drive.
std::filesystem::path host_path(std::string_view guest_path, bool for_write);
} // namespace axy::win32
