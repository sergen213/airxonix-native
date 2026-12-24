#pragma once
// Input between the window and the simulation. Events are queued by the presenting thread, stamped, and delivered on the
// game thread at the start of a step. The delivered form is what replays store.
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>
#include "engine/keys.h"

namespace airxonix {
struct InputEvent {
    enum Type : uint8_t { Key, Text } type = Key;
    int a = 0, b = 0, c = 0;             // Key: virtual key, 0 up / 1 down / 2 repeated, scancode | extended << 8
    std::string text;
    bool operator==(const InputEvent&) const = default;
};
class InputQueue {
public:
    void push(InputEvent, double now_ms);
    void release_all();                  // focus lost: every held key goes up
    // Game thread, after a checkpoint was restored: what makes the game's idea of the keys match the player's fingers.
    std::vector<InputEvent> reconcile(const engine::Keys&);
    // Game thread. `hold_ms`: a key stays down at least this long, so that a tap shorter than a step is still seen.
    std::vector<InputEvent> take(double now_ms, double hold_ms, double& oldest_age_ms);
private:
    struct Pending { InputEvent event; double time; };
    std::mutex mutex_;
    std::deque<Pending> pending_;
    double down_since_[256]{};           // delivery time, 0 = up
};
std::string to_code_page(std::string_view utf8); // 1252, which the game types in; characters it lacks are dropped
} // namespace airxonix
