#pragma once
// Plays the game by itself, through its own menus and keys: for the self-test, the benchmark and the level tour.
// It looks for cuts that are closed before a ball touches them, so it clears levels rather than imitating a person.
#include <array>
#include <cstdint>
#include <memory>
#include <vector>
#include "presentation/snapshot.h"

namespace airxonix {
struct AutoKey { uint32_t vk; bool down; };

class Autopilot { // reads GameState only, never writes; deterministic: no clock, no random numbers
public:
    // Which game to choose in the menu: 0 Easy … 4 Extreme. `then_the_next`: after each game the next mode, round and round.
    explicit Autopilot(int mode = 0, bool then_the_next = false);
    ~Autopilot();
    Autopilot(Autopilot&&) noexcept;
    Autopilot& operator=(Autopilot&&) noexcept;
    // Once per simulation step on the guest thread; returns the key changes of this step.
    std::vector<AutoKey> update(const GameState&, uint64_t step);
    bool mode_refused() const { return refused_; }    // the menu does not offer the mode
    void set_steering(bool on) { steering_ = on; }    // off: walks through the menus but leaves the player where he is
private:
    struct Pilot;
    void tap(std::vector<AutoKey>&, uint32_t vk, uint64_t step, uint64_t pause);
    std::unique_ptr<Pilot> pilot_;
    int mode_, menu_step_ = 0;
    Screen screen_ = Screen::Unknown;
    uint64_t screen_since_ = 0, release_at_ = 0, wait_until_ = 0;
    uint32_t held_ = 0;                               // menu key being pressed
    std::array<bool, 4> down_{};                      // steering keys: left, up, right, down
    bool steering_ = true, refused_ = false, then_the_next_ = false;
};
} // namespace airxonix
