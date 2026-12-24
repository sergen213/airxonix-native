#pragma once
// Follows the measured GPU time with the resolution of the scene. Slow on purpose: a few fixed sizes, down after a third of
// a second above the target, up only after three seconds and only when the larger size is expected to fit with room to spare.
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace axy::render {
class DynamicScale {
public:
    static constexpr float kStep = 0.1f;        // of the full scale
    void reset() { *this = {}; }
    // One displayed picture. Returns the factor for the scene's size, `lowest`..1.
    float update(float gpu_ms, float target_ms, float lowest) {
        const int most = std::max(int(std::floor((1 - std::clamp(lowest, 0.1f, 1.f)) / kStep + 0.01f)), 0);
        steps_ = std::min(steps_, most);
        if (gpu_ms <= 0 || target_ms <= 0) return factor(steps_);
        if (waiting_) { --waiting_; return factor(steps_); } // measurements of the size before
        gpu_ms = std::min(gpu_ms, target_ms * 2);  // one slow picture is no reason
        average_ = average_ > 0 ? average_ + (gpu_ms - average_) * 0.1f : gpu_ms;
        over_ = average_ > target_ms * 0.95f ? over_ + 1 : 0;
        const auto cost = [&](int steps) { const float r = factor(steps) / factor(steps_); return average_ * r * r; };
        under_ = steps_ > 0 && cost(steps_ - 1) < target_ms * 0.8f ? under_ + 1 : 0;
        if (over_ > kDown && steps_ < most) change(steps_ + 1);
        else if (under_ > kUp) change(steps_ - 1);
        return factor(steps_);
    }

private:
    static constexpr int kDown = 20, kUp = 180, kSettle = 6; // pictures
    static float factor(int steps) { return 1 - kStep * float(steps); }
    void change(int steps) { steps_ = steps; over_ = under_ = 0; average_ = 0; waiting_ = kSettle; }
    int steps_ = 0, over_ = 0, under_ = 0, waiting_ = 0;
    float average_ = 0;
};
} // namespace axy::render
