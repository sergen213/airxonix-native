#include "engine/numbers.h"
#include <array>

namespace airxonix::engine {
namespace {
// 0x40bbf0. The original fills its table before it switches to single precision, hence `double`.
std::array<SineCosine, kFullTurn> make_table() {
    std::array<SineCosine, kFullTurn> table;
    for (int step = 0; step < kFullTurn; ++step) {
        const double angle = 3.141592653589793 * step / (kFullTurn / 2);
        table[size_t(step)] = {float(sine(angle)), float(cosine(angle))};
    }
    return table;
}
} // namespace

const SineCosine& sine_cosine(int angle_2048) {
    static const auto table = make_table();
    return table[size_t(angle_2048 & kAngleMask)];
}
} // namespace airxonix::engine
