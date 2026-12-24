#pragma once
// Input between the window and the simulation. Events are queued by the presenting thread, stamped, and delivered on the
// guest thread at the start of a step. The delivered form is what replays store.
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

namespace airxonix {
struct InputEvent {
    enum Type : uint8_t { Key, Mouse, Button, Text } type = Key;
    int a = 0, b = 0, c = 0;             // Key: vk, down, scancode | extended << 8; Mouse: dx, dy; Button: index, down
    std::string text;
    bool operator==(const InputEvent&) const = default;
};
class InputQueue {
public:
    void push(InputEvent, double now_ms);
    void mouse(double dx, double dy);    // accumulates until the next step
    void release_all();                  // focus lost: every held key goes up
    // Guest thread, after a checkpoint was restored: what makes the game's idea of the keys match the player's fingers.
    std::vector<InputEvent> reconcile();
    // Guest thread. `hold_ms`: a key stays down at least this long, so that a tap shorter than a step is still seen.
    std::vector<InputEvent> take(double now_ms, double hold_ms, double& oldest_age_ms);
private:
    struct Pending { InputEvent event; double time; };
    std::mutex mutex_;
    std::deque<Pending> pending_;
    double dx_ = 0, dy_ = 0;
    double down_since_[256]{};           // delivery time, 0 = up
    bool button_down_[3]{};
};
void deliver(const InputEvent&);         // posts it to the guest
} // namespace airxonix
