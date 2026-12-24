#include "presentation/motion.h"
#include "presentation/vectors.h"

namespace airxonix {
namespace {
// One axis: from `a` with speed `va`, to `b` with speed `vb`, after `time` of `step`.
float along_axis(float a, float va, float b, float vb, float step, float time) {
    if (va * vb < 0) {
        const float turn = (b - vb * step - a) / (va - vb);  // when the two straight lines meet
        if (turn >= 0 && turn <= step) return time < turn ? a + va * time : b - vb * (step - time);
    }
    return mix(a, b, time / step);
}
template <class Body> Vec3 glide(const Body& before, const Body& now, float step_ms, float alpha) {
    if (alpha >= 1 || step_ms <= 0) return now.position;
    const float reach = (std::max(std::fabs(before.velocity_x), std::fabs(now.velocity_x)) + std::max(std::fabs(before.velocity_z), std::fabs(now.velocity_z))) * step_ms;
    if (distance_on_ground(before.position, now.position) > reach * 1.5f + kCellSize / 2) return now.position;
    const float time = alpha * step_ms;
    return {along_axis(before.position.x, before.velocity_x, now.position.x, now.velocity_x, step_ms, time), mix(before.position.y, now.position.y, alpha),
            along_axis(before.position.z, before.velocity_z, now.position.z, now.velocity_z, step_ms, time)};
}
} // namespace

Vec3 ball_position(const BallState& before, const BallState& now, float step_ms, float alpha) { return before.kind == now.kind ? glide(before, now, step_ms, alpha) : now.position; }
Vec3 mine_position(const MineState& before, const MineState& now, float step_ms, float alpha) {
    return std::fabs(before.position.y - now.position.y) > 0.02f ? now.position : glide(before, now, step_ms, alpha); // a new mine starts high above the far edge
}
Vec3 player_position(const GameState* before, const GameState& now, float alpha) {
    if (!before || alpha >= 1) return now.player.position;
    const Vec3 a = before->player.position, b = now.player.position;
    if (distance_on_ground(a, b) > 6 * kCellSize) return b;
    const Vec3 straight = mix(a, b, alpha);
    if (before->player.to != now.player.from) return straight;
    const Vec3 corner = cell_centre(float(now.player.from.x), float(now.player.from.z));
    const float first = distance_on_ground(a, corner), second = distance_on_ground(corner, b), all = first + second;
    if (all > distance_on_ground(a, b) + 1.5f * kCellSize || all < 1e-9f) return straight;
    const float gone = alpha * all;
    Vec3 p = gone < first ? mix(a, corner, gone / first) : second > 0 ? mix(corner, b, (gone - first) / second) : b;
    p.y = straight.y;
    return p;
}
} // namespace airxonix
