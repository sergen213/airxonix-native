#pragma once
// The filled area as a solid with bevelled edges, rounded corners and real walls, and the open floor under it, built from the
// grid of cells. The original paints its floor through holes in the top instead, which has no depth of its own.
#include <array>
#include <vector>
#include "presentation/snapshot.h"
#include "renderer/renderer.h"

namespace airxonix {
namespace render = axy::render;

struct FieldShape {
    float bevel = 0;                 // width and height of the slanted edge, in cells
    float corner = 0;                // radius of an outer corner seen from above, in cells; more than `bevel`, or 0 = sharp
    int corner_steps = 0;            // straight pieces of that corner
};
// A border drawn at a corner of radius r stays within 0.42 r of the real corner, on its inner side; the bevel ends on the real
// border. Neither passes 0.1 cell.
FieldShape field_shape(render::Level geometry);

inline constexpr int kBorderCells = 4;           // width of the frame around the field
inline constexpr float kBorderBottom = -0.004f;  // where the front panel ends
inline constexpr float kPanelForward = 0.0035f;  // how far the front panel's lower edge stands out
inline constexpr float kFieldTextureRepeats = 20; // per world unit, on tops and floor alike

class FieldMesh {
public:
    // Computes the heights at `alpha` between the states (`previous` may be null) and rebuilds the mesh when they or the shape
    // changed. `version` counts the rebuilds.
    // `light` is the frame's: the renderer splits a vertex's light into what this light explains and a rest that darkens it.
    void update(const GameState* previous, const GameState& current, float alpha, const FieldShape&, const gfx::Light& light);
    const std::vector<gfx::WorldVertex>& vertices() const { return vertices_; }
    const std::vector<uint32_t>& indices() const { return indices_; }
    // The open floor, one flat piece under the whole field, darker at the foot of walls.
    const std::vector<gfx::WorldVertex>& floor_vertices() const { return floor_vertices_; }
    const std::vector<uint32_t>& floor_indices() const { return floor_indices_; }
    uint64_t version() const { return version_; }
    // Height of the shown surface in one cell, the frame included. Everything beyond is at kBorderBottom.
    float height(int x, int z) const { return heights_[index(x, z)]; }
private:
    static constexpr int kMargin = kBorderCells + 2, kSide = kFieldCells + 2 * kMargin; // two more rows, so that every cell has neighbours
    static constexpr size_t index(int x, int z) { return size_t((z + kMargin) * kSide + x + kMargin); }
    void rebuild();
    void flat_cell(int x, int z, float height);
    void edge_cell(int x, int z, float height);
    // depth: how far below the top, the texture goes on over the edge; share: of the light that belongs to the normal
    uint32_t add(gfx::Vec3 position, gfx::Vec3 normal, float depth, float share = 1);
    float light_at(gfx::Vec3 normal) const;
    void rebuild_floor();
    std::array<float, size_t(kSide * kSide)> heights_{}, wanted_{};
    std::array<uint32_t, size_t(kSide * kSide)> shared_{};           // vertex at a corner between four equal cells
    FieldShape shape_;
    gfx::Light light_;
    std::vector<gfx::WorldVertex> vertices_;
    std::vector<gfx::WorldVertex> floor_vertices_;
    std::vector<uint32_t> indices_, floor_indices_;
    uint64_t version_ = 0;
};
} // namespace airxonix
