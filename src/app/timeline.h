#pragma once
// Hands frames from the guest thread to the presenting thread and decides when the next simulation step may begin.
// Steps start on an even wall-clock grid; pictures are shown one step (plus the time a step takes) later, so that there
// are always two finished steps to interpolate between.
#include <array>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include "gfx/frame.h"

namespace airxonix {
class Timeline {
public:
    using Clock = std::chrono::steady_clock;
    explicit Timeline(int step_ms) : step_(std::chrono::milliseconds(step_ms)) {}

    // Guest thread: publishes the step and waits until the next one is due. False when the application is closing.
    bool submit(axy::gfx::FramePtr);

    struct View { axy::gfx::FramePtr previous, current; float alpha = 1; };
    View view(Clock::time_point now, bool newest_only) const;

    void set_paused(bool);
    bool paused() const;
    void set_speed(double);              // 1 = real time; replays use 0.25 .. 8
    void step_once();                    // while paused
    void set_unlimited(bool);            // no waiting at all: fast-forward, tests, benchmarks
    void close();                        // releases the guest thread
    void on_frame(std::function<void()>); // called on the guest thread after each publication

    uint64_t steps() const;
    double compute_ms() const;           // smoothed duration of a simulation step
private:
    struct Entry { axy::gfx::FramePtr frame; Clock::time_point start; }; // start: when the step's input was sampled
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::array<Entry, 4> ring_{};
    uint64_t count_ = 0;
    Clock::duration step_, delay_{std::chrono::milliseconds(1)};
    Clock::time_point started_ = Clock::now();
    double speed_ = 1, compute_ms_ = 0;
    mutable Clock::time_point shown_{};  // the moment last shown: a growing delay may hold it, never turn it back
    bool paused_ = false, unlimited_ = false, closed_ = false;
    int single_ = 0;
    std::function<void()> notify_;
};
} // namespace airxonix
