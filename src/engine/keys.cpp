#include "engine/keys.h"

namespace airxonix::engine {
void Keys::press(uint32_t key) { noted_.push_back({Event::Press, key}); }
void Keys::release(uint32_t key) { noted_.push_back({Event::Release, key}); }
void Keys::type(uint32_t character) { noted_.push_back({Event::Character, character}); }
void Keys::activate() { noted_.push_back({Event::Activate, 0}); }

// 0x409770 and 0x4095d0. Windows reports keys pressed together with Alt, and Alt itself, as commands for the system: the game
// does not see them, but forgets all its keys whenever one of them is released.
void Keys::deliver() {
    for (const auto [kind, code] : noted_) {
        const bool for_system = code == key::Alt || (alt_held_ && !control_held_);
        const bool pressed = kind == Event::Press;
        if (pressed || kind == Event::Release) {
            if (code == key::Alt) alt_held_ = pressed;
            if (code == key::Control) control_held_ = pressed;
        }
        switch (kind) {
        case Event::Press:
            if (for_system || code >= down_.size()) break;
            down_[code] = 0xff;
            keys_.push(code);
            if (characters_on_ && (code == key::Backspace || code == key::Tab || code == key::Enter || code == key::Escape)) characters_.push(code);
            break;
        case Event::Release:
            if (for_system) reset();
            else if (code < down_.size()) down_[code] = 0;
            break;
        case Event::Character:
            if (characters_on_) characters_.push(code);
            break;
        case Event::Activate:
            reset();
            break;
        }
    }
    noted_.clear();
}

uint32_t Keys::next_key() { return keys_.next(); }              // 0x4090e0
uint32_t Keys::next_character() { return characters_.next(); }  // 0x409150

// 0x4090b0
void Keys::reset() {
    down_.fill(0);
    keys_.clear();
    characters_.clear();
}

// 0x409110 and 0x409180
void Keys::Queue::push(uint32_t item) {
    items[write] = item;
    const uint32_t next_write = (write + 1) % items.size();
    if (next_write != read) write = next_write;
}
uint32_t Keys::Queue::next() {
    if (read == write) return 0;
    const uint32_t item = items[read];
    read = (read + 1) % items.size();
    return item;
}
} // namespace airxonix::engine
