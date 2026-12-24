#include "engine/vector.h"

namespace airxonix::engine {
namespace {
// Turns two columns of the matrix against each other, row by row.
void turn_columns(float (&r)[9], int first, int second, int angle) {
    const auto [sine, cosine] = sine_cosine(angle);
    for (int row = 0; row < 9; row += 3) {
        const float a = r[row + first], b = r[row + second];
        r[row + first] = a * cosine - b * sine;
        r[row + second] = a * sine + b * cosine;
    }
}
} // namespace

void Matrix::rotate_x(int angle) { turn_columns(r, 1, 2, angle); }     // 0x4012f0
void Matrix::rotate_y(int angle) { turn_columns(r, 0, 2, angle); }     // 0x401380
void Matrix::rotate_z(int angle) { turn_columns(r, 0, 1, angle); }     // 0x401400

// 0x408e10
bool is_nearer(float ax, float az, float bx, float bz, float limit_squared) {
    return (az - bz) * (az - bz) + (ax - bx) * (ax - bx) < limit_squared;
}
} // namespace airxonix::engine
