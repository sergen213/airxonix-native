#pragma once
#include "engine/numbers.h"
#include "gfx/frame.h"

namespace airxonix::engine {
using Vector = axy::gfx::Vec3;

// Rows are the images of the axes; `scale` is applied to positions only, not to normals.
struct Matrix {
    float r[9]{1, 0, 0, 0, 1, 0, 0, 0, 1};
    float scale = 1;                    // the original's ScaleMatrix just sets it
    // Each turns what the matrix does so far further around the axis. Angles in 2048 steps.
    void rotate_x(int angle);
    void rotate_y(int angle);
    void rotate_z(int angle);
    bool operator==(const Matrix&) const = default;
};
static_assert(sizeof(Matrix) == 40);

// The original's BRLess: true when the two points of the ground are closer than the root of `limit_squared`.
bool is_nearer(float ax, float az, float bx, float bz, float limit_squared);
} // namespace airxonix::engine
