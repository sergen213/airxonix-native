#pragma once
// Keys as the engine sees them: which are down, and two queues, one of pressed keys and one of typed characters. Key numbers
// are the virtual keys of Windows, which the options file stores too; the engine adds the joysticks from 0x100 on.
//
// Between two pictures the window only notes what happened. The game learns of it when it begins its next picture and calls
// deliver(): keys that are asked for before that are those of the picture before.
#include <array>
#include <cstdint>
#include <vector>

namespace airxonix::reference { struct EngineAccess; }
namespace airxonix::engine {
namespace key {
inline constexpr uint32_t Backspace = 0x08, Tab = 0x09, Enter = 0x0d, Control = 0x11, Alt = 0x12, Pause = 0x13, Escape = 0x1b, Space = 0x20,
                          Left = 0x25, Up = 0x26, Right = 0x27, Down = 0x28, F2 = 0x71, F3 = 0x72, FirstJoystick = 0x100;
}
class Keys {
public:
    // ---- from the window ----
    void press(uint32_t key);           // also for every repetition of a held key: the queue gets them all
    void release(uint32_t key);
    void type(uint32_t character);      // printable ones, in the code page of the edition; Enter and the like follow from press()
    void activate();                    // the window comes to the front

    // ---- for the game ----
    void deliver();                     // PumpMessages
    uint32_t next_key();                // GetKey: 0 = none
    uint32_t next_character();          // GetChar: 0 = none
    bool is_down(uint32_t key) const { return key < down_.size() && down_[key] != 0; }
    void reset();                       // ResetKey: everything up, both queues empty; what the window has noted remains
    void read_characters(bool on) { characters_on_ = on; }  // characters typed while this is off are lost
    bool operator==(const Keys&) const = default;
private:
    friend struct airxonix::reference::EngineAccess;
    // Eight places, of which one always stays free. When it is full, new entries are lost.
    struct Queue {
        std::array<uint32_t, 8> items{};
        uint32_t read = 0, write = 0;
        void push(uint32_t);
        uint32_t next();
        void clear() { read = write = 0; }
        bool operator==(const Queue&) const = default;
    };
    struct Event {
        enum Kind : uint8_t { Press, Release, Character, Activate } kind;
        uint32_t code;
        bool operator==(const Event&) const = default;
    };
    std::array<uint8_t, 288> down_{};   // 0xff = down
    Queue keys_, characters_;
    bool characters_on_ = false;
    std::vector<Event> noted_;
    bool alt_held_ = false, control_held_ = false; // as the system sees them; reset() does not touch them
};
} // namespace airxonix::engine
