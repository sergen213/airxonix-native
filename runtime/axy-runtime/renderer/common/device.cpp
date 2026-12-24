#include "common/device.h"

namespace axy::render {
void PassTimes::collect(std::span<const char* const> names, std::span<const uint64_t> ticks, uint64_t mask, double ms_per_tick) {
    const auto ms = [&](uint64_t a, uint64_t b) { return float(double((b - a) & mask) * ms_per_tick); };
    size_t used = 0;
    for (size_t i = 1; i < ticks.size(); ++i) {
        const float time = ms(ticks[i - 1], ticks[i]);
        size_t k = 0;
        while (k < used && passes_[k].name != names[i]) ++k;
        if (k < used) { passes_[k].ms += time; continue; }
        if (used == passes_.size()) passes_.emplace_back();
        if (passes_[used].name != names[i]) passes_[used].name = names[i];
        passes_[used++].ms = time;
    }
    passes_.resize(used);
    total_ = ms(ticks.front(), ticks.back());
}
} // namespace axy::render
