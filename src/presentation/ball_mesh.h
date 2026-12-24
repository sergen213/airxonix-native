#pragma once
// Balls with many more triangles than the original's: same centre, radius, attitude and texture mapping, and a path between
// two steps that touches the wall at a bounce.
#include <array>
#include <vector>
#include "presentation/snapshot.h"
#include "renderer/renderer.h"

namespace airxonix {
namespace render = axy::render;

// The place at `alpha` between two steps. Velocities are in world units per ms. A ball that turned around in between goes on to
// the turning point and comes back from it, on each axis for itself; one that could not have come here in this time jumps.
gfx::Vec3 ball_position(const BallState& before, const BallState& now, float step_ms, float alpha);

struct Attitude { gfx::Vec3 x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1}; }; // images of the axes

class BallMeshes {
public:
    // Fills `mesh` from the ball drawn by `draw`, seen at `centre`. `before` (may be null) is the same ball one step earlier in
    // the frame `previous`. False when the draw is not a ball.
    bool build(const gfx::Frame& current, const gfx::WorldDraw& draw, const gfx::Frame* previous, const gfx::WorldDraw* before, float alpha,
               gfx::Vec3 centre, int subdivisions, render::Scene::Mesh& mesh);
    static constexpr float kRadius = 0.005f;
private:
    struct Point { gfx::Vec3 direction; float u, v; };
    struct Shape {                              // one per look, in the attitude in which it was seen first
        uint32_t source = 0, vertex_count = 0;
        int subdivisions = 0;
        float radius = 0;
        uint32_t first = 0, second = 0;         // two original vertices that tell the attitude
        std::vector<Point> points;
        std::vector<uint32_t> indices;
        Attitude attitude;                      // at that moment
    };
    const Shape* shape_of(const gfx::Frame&, const gfx::WorldDraw&, int subdivisions);
    std::vector<Shape> shapes_;
};
int ball_subdivisions(render::Level geometry);
} // namespace airxonix
