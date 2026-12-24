#pragma once
// Time as the engine measures it: whole milliseconds, and the mean length of the last four pictures. The clock stands still
// unless pass() moves it, so a game depends on nothing but what it is told.
#include <array>
#include <cstdint>

namespace airxonix::reference { struct EngineAccess; }
namespace airxonix::engine {
class Clock {
public:
    static constexpr uint32_t kShortestPicture = 6; // the original waits until this much time has passed
    static constexpr uint32_t kLongestMean = 100;   // slower than ten pictures per second, the game itself slows down

    explicit Clock(uint32_t now = 0) : now_(now) {}
    uint32_t now() const { return now_; }           // GetTickCount
    void pass(uint32_t ms) { now_ += ms; }
    void end_picture();                             // FrameClock
    uint32_t last_picture_ms() const { return times_[0]; }
    uint32_t mean_picture_ms() const;               // GetMiddleDTM
    bool operator==(const Clock&) const = default;
private:
    friend struct airxonix::reference::EngineAccess;
    uint32_t now_, last_picture_ = 0;               // when the last picture ended; the first one seems to have taken forever
    std::array<uint32_t, 4> times_{10, 10, 10, 10}; // lengths of the last pictures, newest first
};
} // namespace airxonix::engine
