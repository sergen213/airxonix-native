// The painted highlight of balls and mines: six triangles around a bright middle, always on the side of the ball where a
// mirror would show the light to the viewer.
#include <cmath>
#include "engine/canvas.h"
#include "engine/numbers.h"

namespace airxonix::engine {
namespace {
// 0x405020
Vector direction(float yaw, float pitch) {
    const float level = float(cosine(pitch));
    return {float(cosine(yaw) * level), float(sine(pitch)), float(sine(yaw) * level)};
}
} // namespace

// 0x405060
void Canvas::prepare_glint(float yaw, float pitch, float u, float v) {
    constexpr float kWide = 0.5235988f, kNarrow = 0.17453294f, kHigh = 0.34906587f; // 30, 10 and 20 degrees
    const float left = yaw + kWide, right = yaw - kWide, up = pitch + kHigh, down = pitch - kHigh;
    glint_directions_ = {
        direction(left, pitch), direction(left - kNarrow, up), direction(right + kNarrow, up),
        direction(right, pitch), direction(yaw - kNarrow, down), direction(yaw + kNarrow, down),
        direction(yaw, pitch),
    };
    constexpr uint16_t kMiddle = kGlintDirections;
    glint_.vertices.resize(kGlintDirections + 1);       // the positions stay until the next glint is drawn
    for (LitVertex& corner : glint_.vertices) corner = {.position = corner.position, .u = u, .v = v, .shade = 0};
    glint_.vertices[kMiddle].shade = 1;
    glint_.polygons.clear();
    for (uint16_t corner = 1; corner < kMiddle; ++corner)
        glint_.polygons.push_back({{kMiddle, corner, uint16_t(corner == 1 ? kMiddle - 1 : corner - 1)}, 3});
}

// 0x405290
void Canvas::draw_glint(Site site, Vector at, float size) {
    Vector to_viewer{glint_camera_.x - at.x, glint_camera_.y - at.y, glint_camera_.z - at.z};
    const float inverse_distance = 1 / std::sqrt(to_viewer.x * to_viewer.x + to_viewer.y * to_viewer.y + to_viewer.z * to_viewer.z);
    to_viewer = {to_viewer.x * inverse_distance, to_viewer.y * inverse_distance, to_viewer.z * inverse_distance};
    for (size_t i = 0; i < glint_directions_.size(); ++i) {
        const Vector& light = glint_directions_[i];
        const Vector halfway{light.x + to_viewer.x, light.y + to_viewer.y, light.z + to_viewer.z};
        const float scale = size / std::sqrt(halfway.x * halfway.x + halfway.y * halfway.y + halfway.z * halfway.z);
        glint_.vertices[i + 1].position = {halfway.x * scale, halfway.y * scale, halfway.z * scale};
    }
    if (shape_.record_world) record_object(site, glint_, nullptr, at, false);
    draw_polygons(glint_.vertices, glint_.polygons, at);
    open_world_ = -1;
}
} // namespace airxonix::engine
