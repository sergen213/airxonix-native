#pragma once
// Arithmetic as the original does it. AxySoft's engine switches the x87 unit to single precision: every single addition,
// multiplication, division and square root is rounded to 24 bits. Plain `float` operations of C++ on x86-64 give exactly the
// same results, provided that
//   * intermediate results stay float: no double literals (0.5f, not 0.5), no std::fma, no -ffast-math, no contraction,
//   * the order of the operations is the original's: a + (b + c) is not (a + b) + c,
//   * constants that the program keeps as 64-bit numbers take part with all their digits: use the functions with `double` below,
//   * sine, cosine and the like, which the x87 computes to 64 bits, are rounded where the original stores or uses them.
#include <cmath>
#include <cstdint>

namespace airxonix::engine {
// One operation with a constant the program holds in 64 bits. The intermediate has 64 bits of mantissa, so the result is the
// correctly rounded one except in ties that need more digits than the constants of this game have.
inline float add(float a, double b) { return float((long double)a + b); }
inline float subtract(float a, double b) { return float((long double)a - b); }
inline float subtract(double a, float b) { return float((long double)a - b); }
inline float multiply(float a, double b) { return float((long double)a * b); }
inline float divide(float a, double b) { return float((long double)a / b); }
// Conversion to an integer as the compiler's helper does it: cut towards zero.
inline int32_t truncate(float a) { return int32_t(int64_t(a)); }
// Conversion with the x87's default rounding: to the nearest, halves to even (FISTP).
inline int32_t round_to_nearest(float a) { return int32_t(std::lrint(a)); }

// Sine and cosine as they stand in the unit before anything rounds them: 64-bit mantissa. The unit reduces its angle with a pi
// of 66 bits. Where the exact result is almost zero, as for half a turn, that shows even in a float, and such numbers are
// in the original's sine table. So the processor's own instruction is used and not the more exact library.
using Extended = long double;
#if defined(__x86_64__) || defined(__i386__)
inline Extended sine(Extended x) { asm("fsin" : "+t"(x)); return x; }
inline Extended cosine(Extended x) { asm("fcos" : "+t"(x)); return x; }
#else
inline Extended sine(Extended x) { return std::sin(x); }
inline Extended cosine(Extended x) { return std::cos(x); }
#endif

inline constexpr int kFullTurn = 2048;                  // the engine's integer angles
inline constexpr int kAngleMask = kFullTurn - 1;
struct SineCosine { float sine, cosine; };
const SineCosine& sine_cosine(int angle_2048);          // table lookup; any integer, taken modulo a full turn
} // namespace airxonix::engine
