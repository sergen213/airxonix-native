#include "engine/clock.h"
#include <algorithm>

namespace airxonix::engine {
// 0x405bf0
void Clock::end_picture() {
    now_ += kShortestPicture - std::min(now_ - last_picture_, kShortestPicture);
    std::shift_right(times_.begin(), times_.end(), 1);
    times_[0] = now_ - last_picture_;
    last_picture_ = now_;
}
// 0x405bb0
uint32_t Clock::mean_picture_ms() const { return std::min((times_[0] + times_[1] + times_[2] + times_[3]) / 4, kLongestMean); }
} // namespace airxonix::engine
