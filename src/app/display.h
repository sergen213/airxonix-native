#pragma once
// The window: presents the newest pictures, translates input, runs notices and shortcuts. Main thread.
#include <atomic>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
#include "app/overlay.h"
#include "app/session.h"
#include "app/settings.h"
#include "renderer/renderer.h"

union SDL_Event;
struct SDL_Gamepad;

namespace airxonix {
struct FrameStats { std::vector<float> intervals, cpu, gpu; double seconds = 0; uint64_t presented = 0; }; // milliseconds

class Display {
public:
    Display(Settings, std::filesystem::path config_file, std::filesystem::path screenshot_dir);
    ~Display();
    bool open(bool hidden, std::string& error);
    double aspect() const;                        // of the picture the game should produce
    void attach(Session&);
    void run(const std::function<bool()>& keep_going, bool uncapped = false);
    void close();                                 // before the guest is released
    void on_picture(std::function<void(const Timeline::View&)> f) { picture_hook_ = std::move(f); } // main thread, after each picture; for measurements
    int message(const std::string& text, const std::string& caption, uint32_t flags); // any thread; blocks
    FrameStats take_stats();
    const axy::render::Stats& renderer_stats() const { return renderer_->stats(); }
    int width() const { return width_; }
    int height() const { return height_; }
private:
    void handle(const SDL_Event&);
    void key(const SDL_Event&);
    bool window_shortcut(const SDL_Event&);       // true when nobody else may see the key
    bool replay_control(const SDL_Event&);        // likewise
    void perform(Action, bool down, uint64_t source);
    void toggle_fullscreen();
    void pad_button(int button, bool down);
    void pad_steer();
    // `source` is the physical key, button or finger. What it pressed is what it releases, whatever the screen is by then.
    enum : uint64_t { kKeyboard = 1ull << 60, kPad = 2ull << 60, kFinger = 3ull << 60 };
    void press(uint64_t source, int vk, bool down, bool repeat = false, int scancode = 0, bool extended = false);
    void send_key(int vk, bool down, bool repeat = false, int scancode = 0, bool extended = false);
    void tap(int vk) { send_key(vk, true); send_key(vk, false); }
    void draw(double dt);
    void draw_ghost(const GameState&);
    void draw_developer_overlay(const Timeline::View&);
    void draw_simulation_lines(const GameState&);
    void update_cursor_and_typing();              // text input follows the game's screen
    void set_focus(bool);
    void notice(std::string);
    void screenshot();
    void apply_window_mode();
    const GameState* state() const;

    Settings settings_;
    std::filesystem::path config_file_, screenshots_;
    SDL_Window* window_ = nullptr;
    std::unique_ptr<axy::render::Renderer> renderer_;
    Session* session_ = nullptr;
    axy::render::Scene scene_;
    Overlay overlay_;
    gfx::FramePtr shown_;                         // what is on screen; keeps `state()` valid
    int width_ = 0, height_ = 0;
    bool focused_ = true, visible_ = true, user_paused_ = false, typing_ = false, fullscreen_ = false, quit_ = false;
    SDL_Gamepad* pad_ = nullptr;
    std::unordered_map<uint64_t, int> held_;      // source -> virtual key
    bool keep_stats_ = false, audio_set_ = false, classic_only_told_ = false;
    int stick_keys_ = 0;                          // what stick_direction() gave last
    double wall_ = 0;                             // for notices, runs on during a pause
    double seconds_ = 0, replay_speed_ = 1;
    FrameStats stats_;
    std::function<void(const Timeline::View&)> picture_hook_;
    std::atomic<int> rumble_{0};                  // Event + 1, set by the guest thread
    struct Note { std::string text; double until; };
    std::mutex mutex_;
    std::vector<std::string> incoming_;
    struct Question { std::string text, caption; uint32_t flags; std::promise<int> answer; };
    std::vector<std::shared_ptr<Question>> questions_;
    std::vector<Note> notes_;
};
} // namespace airxonix
