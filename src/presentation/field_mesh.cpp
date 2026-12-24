#include "presentation/field_mesh.h"
#include <cstring>
#include "presentation/vectors.h"

namespace airxonix {
namespace {
constexpr float kSame = 1e-6f;                             // heights closer than this are one level
constexpr float kTopLight = 0.8f, kWallLight = 0.5f, kWallLightSlope = -0.1f; // the original's: front 0.5, facing right 0.4, facing left 0.6
constexpr uint32_t kNoVertex = ~0u;
constexpr float edge(int cell) { return kFieldMinimum + float(cell) * kCellSize; }
constexpr float texture_of(float world) { return (world - kFieldMinimum) * kFieldTextureRepeats; }
constexpr bool in_field(int x, int z) { return x >= 0 && z >= 0 && x < kFieldCells && z < kFieldCells; }
constexpr bool in_border(int x, int z) { return x >= -kBorderCells && z >= -kBorderCells && x < kFieldCells + kBorderCells && z < kFieldCells + kBorderCells; }
} // namespace

FieldShape field_shape(render::Level geometry) {
    switch (geometry) {
    case render::Level::Off: return {};
    case render::Level::Low: return {0.08f, 0, 0};
    case render::Level::Medium: return {0.1f, 0.22f, 2};
    case render::Level::High: return {0.1f, 0.24f, 4};
    default: return {0.1f, 0.24f, 6};
    }
}

void FieldMesh::update(const GameState* previous, const GameState& current, float alpha, const FieldShape& shape) {
    const bool moving = previous && alpha < 1 && (previous->field != current.field || previous->rising_heights != current.rising_heights);
    size_t at = 0;
    for (int z = -kMargin; z < kFieldCells + kMargin; ++z) for (int x = -kMargin; x < kFieldCells + kMargin; ++x, ++at) {
        float h = kBorderBottom;
        if (in_field(x, z)) {
            h = current.cell_height(x, z);
            if (moving) h = mix(previous->cell_height(x, z), h, alpha);
        } else if (in_border(x, z)) h = kFilledHeight;
        wanted_[at] = h;
    }
    const bool same_shape = shape.bevel == shape_.bevel && shape.corner == shape_.corner && shape.corner_steps == shape_.corner_steps;
    if (version_ && same_shape && wanted_ == heights_) return;
    heights_ = wanted_;
    shape_ = shape;
    ++version_;
    rebuild();
}

uint32_t FieldMesh::add(Vec3 p, Vec3 n, float depth) {
    const float light = n.y > 0.5f ? kTopLight : kWallLight + kWallLightSlope * n.x;
    vertices_.push_back({p, light, n, texture_of(p.x + n.x * depth), texture_of(p.z + n.z * depth)});
    return uint32_t(vertices_.size() - 1);
}

void FieldMesh::rebuild() {
    vertices_.clear(); indices_.clear();
    shared_.fill(kNoVertex);
    for (int z = -kBorderCells; z < kFieldCells + kBorderCells; ++z) for (int x = -kBorderCells; x < kFieldCells + kBorderCells; ++x) {
        const size_t at = index(x, z);
        const float h = heights_[at];
        if (h <= kSame) continue;                          // open floor
        bool flat = true;
        for (int dz = -1; dz <= 1 && flat; ++dz) for (int dx = -1; dx <= 1; ++dx) flat &= std::fabs(heights_[index(x + dx, z + dz)] - h) < kSame;
        if (flat) flat_cell(x, z, h); else edge_cell(x, z, h);
    }
}

void FieldMesh::flat_cell(int x, int z, float h) {
    const auto corner = [&](int cx, int cz) {
        uint32_t& v = shared_[index(cx, cz)];
        if (v == kNoVertex) v = add({edge(cx), h, edge(cz)}, {0, 1, 0}, 0);
        return v;
    };
    const uint32_t a = corner(x, z), b = corner(x, z + 1), c = corner(x + 1, z + 1), d = corner(x + 1, z);
    for (const uint32_t k : {a, b, c, a, c, d}) indices_.push_back(k);
}

// A cell with a neighbour of another height. At each corner the outline of the top moves away from whatever is lower there, so
// that all cells of one level that meet at a corner agree on the place.
void FieldMesh::edge_cell(int x, int z, float h) {
    struct Step { int x, z; };
    constexpr Step kCorners[4] = {{-1, -1}, {-1, 1}, {1, 1}, {1, -1}};      // counterclockwise seen from above
    constexpr int kMaxSteps = 8;
    struct Corner {
        Vec3 top[kMaxSteps + 1], wall[kMaxSteps + 1], normal[kMaxSteps + 1]; // on the way round the cell
        int count = 1;
        float bevel = 0, floor = 0;                                          // height of the bevel, lowest neighbour
        bool rounded = false;
    } corners[4];
    const auto lower = [&](int cx, int cz) { return heights_[index(cx, cz)] < h - kSame; };
    const auto normal_of_side = [&](int side) { return side == 0 ? Vec3{-1, 0, 0} : side == 1 ? Vec3{0, 0, 1} : side == 2 ? Vec3{1, 0, 0} : Vec3{0, 0, -1}; }; // side i lies between corner i and corner i + 1

    for (int i = 0; i < 4; ++i) {
        const Step s = kCorners[i];
        Corner& c = corners[i];
        const Vec3 p{edge(x + (s.x > 0)), h, edge(z + (s.z > 0))}, side_x{float(s.x), 0, 0}, side_z{0, 0, float(s.z)};
        const bool a = lower(x + s.x, z), b = lower(x, z + s.z), d = lower(x + s.x, z + s.z);
        float highest = -1;
        c.floor = h;
        for (const auto& [is_lower, n] : {std::pair{a, heights_[index(x + s.x, z)]}, std::pair{b, heights_[index(x, z + s.z)]}, std::pair{d, heights_[index(x + s.x, z + s.z)]}})
            if (is_lower) { highest = std::max(highest, n); c.floor = std::min(c.floor, n); }
        const float bevel = a || b || d ? std::min(shape_.bevel * kCellSize, (h - highest) / 2) : 0;
        c.bevel = bevel;
        const Vec3 down{0, -bevel, 0};
        if (a && b) {
            const float radius = shape_.corner * kCellSize;
            c.rounded = radius > bevel && shape_.corner_steps > 0;
            const Vec3 before = normal_of_side((i + 3) % 4), after = normal_of_side(i); // of the sides that meet here
            if (c.rounded) {
                const Vec3 centre = p - (side_x + side_z) * radius;
                c.count = shape_.corner_steps + 1;
                for (int k = 0; k < c.count; ++k) {
                    const float angle = kPi / 2 * float(k) / float(shape_.corner_steps);
                    const Vec3 n = k == 0 ? before : k == shape_.corner_steps ? after : before * std::cos(angle) + after * std::sin(angle);
                    c.normal[k] = n; c.top[k] = centre + n * (radius - bevel); c.wall[k] = centre + n * radius + down;
                }
            } else {
                c.top[0] = p - (side_x + side_z) * bevel; c.wall[0] = p + down;
            }
        } else {
            c.wall[0] = p + down;
            if (a) c.top[0] = p - side_x * bevel + (d ? Vec3{} : side_z * bevel);
            else if (b) c.top[0] = p - side_z * bevel + (d ? Vec3{} : side_x * bevel);
            else c.top[0] = d ? p - (side_x + side_z) * bevel : p;
        }
    }

    uint32_t first[4];
    for (int i = 0; i < 4; ++i) {
        first[i] = uint32_t(vertices_.size());
        for (int k = 0; k < corners[i].count; ++k) add(corners[i].top[k], {0, 1, 0}, 0);
    }
    const uint32_t end = uint32_t(vertices_.size());
    for (uint32_t k = first[0] + 1; k + 1 < end; ++k) for (const uint32_t v : {first[0], k, k + 1}) indices_.push_back(v);

    // One upright piece of the outline: the bevel between the top's vertices and the wall, then the wall itself.
    const auto strip = [&](uint32_t top_a, uint32_t top_b, Vec3 wall_a, Vec3 wall_b, Vec3 normal_a, Vec3 normal_b, float bottom) {
        const uint32_t v = add(wall_a, normal_a, h - wall_a.y);
        add(wall_b, normal_b, h - wall_b.y);
        add({wall_a.x, bottom, wall_a.z}, normal_a, h - bottom);
        add({wall_b.x, bottom, wall_b.z}, normal_b, h - bottom);
        if (shape_.bevel > 0) for (const uint32_t k : {top_a, v, v + 1, top_a, v + 1, top_b}) indices_.push_back(k);
        for (const uint32_t k : {v, v + 2, v + 3, v, v + 3, v + 1}) indices_.push_back(k);
    };
    for (int i = 0; i < 4; ++i) {
        const Corner &c = corners[i], &next = corners[(i + 1) % 4];
        for (int k = 0; k + 1 < c.count; ++k)
            strip(first[i] + uint32_t(k), first[i] + uint32_t(k) + 1, c.wall[k], c.wall[k + 1], c.normal[k], c.normal[k + 1], c.floor);
        const Vec3 n = normal_of_side(i);
        const int nx = x + int(n.x), nz = z + int(n.z);
        if (!lower(nx, nz)) continue;
        strip(first[i] + uint32_t(c.count) - 1, first[(i + 1) % 4], c.wall[c.count - 1], next.wall[0], n, n, heights_[index(nx, nz)]);
    }
}

void build_floor(render::Scene::Mesh& m) {
    constexpr float kLight = 0.69f;
    const float low = kFieldMinimum, high = edge(kFieldCells);
    m.vertices.clear();
    for (const auto& [x, z] : {std::pair{low, low}, {low, high}, {high, high}, {high, low}}) m.vertices.push_back({{x, 0, z}, kLight, {0, 1, 0}, texture_of(x), texture_of(z)});
    m.indices.assign({0, 1, 2, 0, 2, 3});
}
} // namespace airxonix
