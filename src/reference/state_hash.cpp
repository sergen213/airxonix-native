#include "reference/state_hash.h"
#include "reference/adapter.h"
#include "guest/guest.h"

namespace airxonix {
namespace {
struct Range { uint32_t begin, end; };
constexpr Range kNotSimulation[] = { // ascending
    {0x43cbc8, 0x43cc48},   // volumes, which the application scales, and flags and pointers of the sound mixer
    {0x44bf68, 0x516ab0},   // the engine's sound state, written by its mixer thread in real time; then the measured processor speed
    {0x5b2140, 0x5b2260},   // the C runtime's time zone and calendar
};
} // namespace

uint64_t state_hash() {
    uint64_t hash = 1469598103934665603ull;
    uint32_t at = kWritableDataBegin;
    const auto add_until = [&](uint32_t end) { for (; at < end; at += 8) hash = (hash ^ axy::guest::ref<uint64_t>(at)) * 1099511628211ull; };
    for (const Range& skipped : kNotSimulation) {
        const uint32_t begin = guest_address(skipped.begin) & ~7u;
        add_until(begin);
        at = begin + ((skipped.end - skipped.begin + 15) & ~7u);
    }
    add_until(kWritableDataEnd);
    return hash;
}
std::string_view writable_data() { return {axy::guest::ptr<char>(kWritableDataBegin), kWritableDataEnd - kWritableDataBegin}; }
} // namespace airxonix
