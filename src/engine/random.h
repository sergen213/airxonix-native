#pragma once
// The generator of the C runtime the original was built with. One instance serves the whole game, drawing included: a particle
// that is drawn or not drawn changes everything that follows.
#include <cstdint>

namespace airxonix::engine {
class Random {
public:
    explicit constexpr Random(uint32_t state = 1) : state_(state) {}
    constexpr int next() { state_ = state_ * 214013u + 2531011u; return int(state_ >> 16 & 0x7fff); } // 0 .. 32767
    constexpr uint32_t state() const { return state_; }
    bool operator==(const Random&) const = default;
private:
    uint32_t state_;
};
} // namespace airxonix::engine
