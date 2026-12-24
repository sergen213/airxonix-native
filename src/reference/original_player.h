#pragma once
// Plays the original by itself, as fast as possible: through all menus when asked for, then levels with the autopilot, or a
// schedule of keys. No window, no GPU; sound runs into SDL's dummy device.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include "reference/adapter.h"
#include "presentation/autopilot.h"

namespace airxonix::reference {
// Keys that lead through places the autopilot never visits.
class Tour {
public:
    explicit Tour(bool menus);
    // The keys of this step; `busy` afterwards tells that the autopilot has to leave the keyboard alone.
    std::vector<AutoKey> update(const GameState&, uint64_t step);
    bool busy() const { return !stops_.empty(); }
private:
    struct Stop { Screen screen; uint32_t key; int hold = 4, pause = 60; }; // the key, once the screen has taken keys for `pause` steps
    void begin(std::vector<Stop>);
    std::vector<Stop> stops_;                   // the next one last
    uint64_t ready_since_ = 0, release_at_ = 0, waiting_since_ = 0;
    uint32_t held_ = 0;
    Screen screen_ = Screen::Unknown;
    bool taking_ = false;
    uint64_t play_steps_ = 0;
};

// What a player does between two pictures, and what a schedule changes to reach rare situations.
struct KeyEvent {
    enum Kind : uint8_t { Release, Press, Type, Poke } kind = Press;
    uint32_t code = 0;                          // virtual key; for Type a character in the edition's code page
    uint32_t value = 0;                         // Poke: written into the variable at `code`, an address of the reference build
};
struct PlayOptions {
    std::filesystem::path game_dir;
    std::filesystem::path profile;              // folder with gameinf.bin and hscore.bin to begin with, or one of them; empty = none
    std::filesystem::path schedule;             // of keys and picture lengths (tools/re/schedules) instead of the autopilot
    uint64_t steps = 20'000;
    int mode = 0, height = 480;
    double aspect = 4.0 / 3.0;
    bool all_modes = false, menus = false, reckless = false, high_quality = true, sound = true;
    bool screen_border = false;                 // the dark border, which our runtime leaves out otherwise
    uint32_t step_ms = 8, clock_start = 60'000;
};
// Runs about without looking, so that lives are lost in every way, games end and names are entered.
class RecklessPlayer {
public:
    std::vector<KeyEvent> update(const GameState&, uint64_t step);
private:
    uint32_t held_ = 0, turns_ = 0;
    uint64_t next_turn_ = 0, next_letter_ = 0;
    size_t typed_ = 0;
    bool restarted_ = false;
};

struct Step {
    uint64_t number;                            // from 1
    const axy::gfx::Frame& frame;               // the original's picture
    const GameState* state;
};
// Copies the known files of a profile from `from` (a folder, or one file) into a folder.
bool copy_profile(const std::filesystem::path& from, const std::filesystem::path& to, std::string& error);

class OriginalPlayer final : public axy::win32::Host {
public:
    explicit OriginalPlayer(PlayOptions);
    ~OriginalPlayer() override;                 // removes the scratch folder with the profile
    // Runs to the end and returns false with `error` when the program did not start, asked something or crashed.
    bool play(std::string& error);

    std::function<void()> before_start;         // see StartOptions
    std::function<void(const Step&)> on_step;   // guest thread; a picture is finished, the next step has not begun
    // Guest thread, just before the next step begins: the keys it gets. The clock already shows the time it begins at.
    std::function<void(const std::vector<KeyEvent>&)> on_input;
    void stop();                                // from on_step

    void present(std::shared_ptr<axy::gfx::Frame>) override;
    void between_steps() override;
    int message_box(std::string_view, std::string_view, uint32_t) override;
    uint64_t steps() const { return step_; }
    uint32_t clock_start() const { return options_.clock_start; }   // a schedule may set it
    uint32_t picture_time() const;              // in on_step: the program's clock when it finished the picture
    const std::filesystem::path& save_dir() const { return save_dir_; }
private:
    bool read_schedule(std::string& error);
    std::vector<KeyEvent> keys_of_this_step();

    PlayOptions options_;
    std::filesystem::path scratch_, save_dir_;
    Autopilot pilot_;
    Tour tour_;
    RecklessPlayer reckless_;
    std::shared_ptr<axy::gfx::Frame> frame_;
    uint64_t step_ = 0;
    std::multimap<uint64_t, KeyEvent> scheduled_keys_;
    std::map<uint64_t, uint32_t> scheduled_lengths_;
    std::string complaint_;
};
} // namespace airxonix::reference
