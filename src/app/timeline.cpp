#include "app/timeline.h"
#include <algorithm>

namespace airxonix {
bool Timeline::submit(axy::gfx::FramePtr frame) {
    std::unique_lock lock(mutex_);
    const auto now = Clock::now();
    const double took = std::chrono::duration<double, std::milli>(now - started_).count();
    // Follow slow steps at once and forget them slowly: a picture that is late is worse than half a millisecond of delay.
    compute_ms_ = took > compute_ms_ ? took : compute_ms_ * 0.98 + took * 0.02;
    delay_ = std::min(std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double, std::milli>(compute_ms_ + 0.3)), step_);
    ring_[count_ % ring_.size()] = {std::move(frame), started_};
    ++count_;
    const auto period = std::chrono::duration_cast<Clock::duration>(step_ / speed_);
    auto due = started_ + period;
    if (due < now - 4 * period) due = now;                 // after a stall go on from here instead of catching up
    if (notify_) { lock.unlock(); notify_(); lock.lock(); }
    while (!closed_) {
        if (single_ > 0) { --single_; due = Clock::now(); break; }
        if (paused_) { cv_.wait(lock); due = std::max(due, Clock::now()); continue; }
        if (unlimited_ || Clock::now() >= due) break;
        cv_.wait_until(lock, due);
    }
    started_ = unlimited_ ? Clock::now() : due;
    return !closed_;
}
Timeline::View Timeline::view(Clock::time_point now, bool newest_only) const {
    std::lock_guard lock(mutex_);
    if (!count_) return {};
    const auto at = [&](uint64_t back) -> const Entry& { return ring_[(count_ - 1 - back) % ring_.size()]; };
    if (newest_only || count_ == 1 || paused_) return {count_ > 1 ? at(1).frame : nullptr, at(0).frame, 1};
    const double period = std::chrono::duration<double>(step_ / speed_).count();
    // The state of step n is that of its end, one period after its start.
    shown_ = std::max(shown_, now - std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(period)) - delay_);
    const auto shown = shown_;
    const uint64_t available = std::min<uint64_t>(count_, ring_.size());
    for (uint64_t back = 0; back + 1 < available; ++back) {
        const double alpha = std::chrono::duration<double>(shown - at(back).start).count() / period;
        if (alpha >= 0 || back + 2 == available) return {at(back + 1).frame, at(back).frame, float(std::clamp(alpha, 0.0, 1.0))};
    }
    return {nullptr, at(0).frame, 1};
}
void Timeline::set_paused(bool p) { { std::lock_guard l(mutex_); paused_ = p; } cv_.notify_all(); }
bool Timeline::paused() const { std::lock_guard l(mutex_); return paused_; }
void Timeline::set_speed(double s) { { std::lock_guard l(mutex_); speed_ = std::clamp(s, 0.05, 64.0); } cv_.notify_all(); }
void Timeline::step_once() { { std::lock_guard l(mutex_); ++single_; } cv_.notify_all(); }
void Timeline::set_unlimited(bool u) { { std::lock_guard l(mutex_); unlimited_ = u; } cv_.notify_all(); }
void Timeline::close() { { std::lock_guard l(mutex_); closed_ = true; } cv_.notify_all(); }
void Timeline::on_frame(std::function<void()> f) { std::lock_guard l(mutex_); notify_ = std::move(f); }
uint64_t Timeline::steps() const { std::lock_guard l(mutex_); return count_; }
double Timeline::compute_ms() const { std::lock_guard l(mutex_); return compute_ms_; }
} // namespace airxonix
