#include "engine/mesh.h"
#include <algorithm>
#include <atomic>

namespace airxonix::engine {
namespace {
constexpr float kQuarterTurn = 1.5707964f, kWholeTurn = 6.2831855f;
constexpr Vector kUp{0, 1, 0}, kDown{0, -1, 0}, kLeft{-1, 0, 0}, kRight{1, 0, 0}, kFar{0, 0, 1}, kNear{0, 0, -1};

// Sine and cosine of an angle in radians, as they stand in the x87 unit before the first multiplication rounds them.
struct Direction {
    explicit Direction(float angle) : cosine(engine::cosine(angle)), sine(engine::sine(angle)) {}
    Extended cosine, sine;
};
float times(Extended a, float b) { return float(a * b); }

float shade(Vector normal, const Light& light) {
    const float brightness = normal.x * -light.direction.x + normal.y * -light.direction.y + normal.z * -light.direction.z;
    return (std::signbit(brightness) ? 0.0f : brightness) + light.ambient;
}

// One axis of the image of v: `column` 0, 1, 2 = x, y, z. The order of the additions is the original's, different for each.
float image_x(const float (&r)[9], Vector v) { return v.z * r[6] + v.x * r[0] + v.y * r[3]; }
float image_y(const float (&r)[9], Vector v) { return v.y * r[4] + v.x * r[1] + v.z * r[7]; }
float image_z(const float (&r)[9], Vector v) { return v.y * r[5] + v.x * r[2] + v.z * r[8]; }
Vector image(const float (&r)[9], Vector v) { return {image_x(r, v), image_y(r, v), image_z(r, v)}; }

// Turns the pair (a, b) by the angle: a towards b.
void turn_pair(const Direction& d, float a, float b, float& turned_a, float& turned_b) {
    turned_a = times(d.cosine, a) - times(d.sine, b);
    turned_b = times(d.cosine, b) + times(d.sine, a);
}
} // namespace

uint32_t Mesh::new_id() {
    static std::atomic<uint32_t> last{0};
    return ++last;
}

// 0x40ded0
Light make_light(float azimuth, float elevation, float strength, float ambient) {
    const Direction around(azimuth), up(elevation);
    return {{float(around.cosine * up.cosine) * strength, times(up.sine, strength), float(around.sine * up.cosine) * strength}, ambient};
}

// ---- turning and lighting ----------------------------------------------------------------------------

// 0x401610
void Model::transform(const Matrix& m, const Light& light) {
    for (size_t i = 0; i < corners.size(); ++i) {
        const ModelVertex& from = corners[i];
        const Vector at = image(m.r, from.position);
        mesh.vertices[i] = {{at.x * m.scale, at.y * m.scale, at.z * m.scale}, from.u, from.v, shade(image(m.r, from.normal), light)};
    }
    matrix = m;
    pose = Pose::Transformed;
}

// 0x4011d0. The original forgets the normal's x: it keeps what an earlier turn left there.
void Model::turn_x(float angle) {
    const Direction d(angle);
    for (size_t i = 0; i < corners.size(); ++i) {
        const ModelVertex& from = corners[i];
        ModelVertex& to = turned[i];
        to.position.x = from.position.x;
        turn_pair(d, from.position.y, from.position.z, to.position.y, to.position.z);
        turn_pair(d, from.normal.y, from.normal.z, to.normal.y, to.normal.z);
    }
}
// 0x401160
void Model::turn_y(float angle) {
    const Direction d(angle);
    for (size_t i = 0; i < corners.size(); ++i) {
        const ModelVertex& from = corners[i];
        ModelVertex& to = turned[i];
        to.position.y = from.position.y;
        to.normal.y = from.normal.y;
        turn_pair(d, from.position.x, from.position.z, to.position.x, to.position.z);
        turn_pair(d, from.normal.x, from.normal.z, to.normal.x, to.normal.z);
    }
}
// 0x401240
void Model::turn_z(float angle) {
    const Direction d(angle);
    for (size_t i = 0; i < corners.size(); ++i) {
        const ModelVertex& from = corners[i];
        ModelVertex& to = turned[i];
        to.position.z = from.position.z;
        to.normal.z = from.normal.z;
        turn_pair(d, from.position.x, from.position.y, to.position.x, to.position.y);
        turn_pair(d, from.normal.x, from.normal.y, to.normal.x, to.normal.y);
    }
}
// 0x401490
void Model::turn_by(const Matrix& m) {
    for (size_t i = 0; i < corners.size(); ++i) {
        const Vector at = image(m.r, corners[i].position);
        turned[i].position = {at.x * m.scale, at.y * m.scale, at.z * m.scale};
        turned[i].normal = image(m.r, corners[i].normal);
    }
}

// 0x401570
void Model::light(const Light& light) {
    for (size_t i = 0; i < turned.size(); ++i) {
        const ModelVertex& from = turned[i];
        mesh.vertices[i] = {from.position, from.u, from.v, shade(from.normal, light)};
    }
    pose = Pose::Turned;
}

Vector Model::normal(size_t corner) const {
    return pose == Pose::Transformed ? image(matrix.r, corners[corner].normal) : turned[corner].normal;
}

// ---- assembling --------------------------------------------------------------------------------------

void MeshBuilder::add_polygon(std::initializer_list<int> corners) {
    Polygon& p = polygons_.emplace_back();
    p.count = uint8_t(corners.size());
    std::ranges::transform(corners, p.corners.begin(), [](int corner) { return uint16_t(corner); });
}

// 0x401000
void MeshBuilder::begin() {
    corners_.clear();
    polygons_.clear();
}

// 0x401010
Model MeshBuilder::finish() const {
    Model model;
    model.corners = model.turned = corners_;
    model.mesh.vertices.assign(corners_.size(), LitVertex{{}, 0, 0, 0});
    model.mesh.polygons = polygons_;
    return model;
}
Model MeshBuilder::finish_lit(const Light& light) const {
    Model model = finish();
    model.light(light);
    return model;
}

// 0x403110
void MeshBuilder::add_model(const Model& model, Vector offset) {
    const auto first = uint16_t(next_corner());
    for (Polygon p : model.mesh.polygons) {
        for (int i = 0; i < p.count; ++i) p.corners[size_t(i)] = uint16_t(p.corners[size_t(i)] + first);
        polygons_.push_back(p);
    }
    for (ModelVertex v : model.turned) {
        v.position = {offset.x + v.position.x, offset.y + v.position.y, offset.z + v.position.z};
        corners_.push_back(v);
    }
}

// ---- spheres ----
// A sphere consists of rings of corners: the equator with one corner per segment and a last one that closes it, and towards
// each pole rings with four segments less every time, down to a single corner. Before them stands a corner nobody uses.

void MeshBuilder::add_equator(int segments, float radius, Texture t, float v) {
    add_corner({0, 0, 0}, kRight, 0, 0);
    for (int i = 0; i <= segments; ++i) {
        const Direction d(float(i) * kWholeTurn / float(segments));
        const auto x = float(d.cosine), z = float(d.sine);
        add_corner({times(d.cosine, radius), 0, z * radius}, {x, 0, z}, (t.right - t.left) * float(i) / float(segments) + t.left, v);
    }
}

// The rings from the equator to one pole; `turn` = a whole turn, negative for the lower half.
void MeshBuilder::add_rings(int segments, float radius, float turn, Texture t, float v_per_radian) {
    for (int ring = 1; ring <= segments / 4; ++ring) {
        const int ring_segments = segments - 4 * ring;
        const float latitude = float(ring) * turn / float(segments);
        const Direction up(latitude);
        const auto width = float(up.cosine), height = float(up.sine);
        const float v = (kQuarterTurn - latitude) * (t.bottom - t.top) * v_per_radian + t.top;
        for (int i = 0; i <= ring_segments; ++i) {
            const bool pole = ring_segments == 0;
            const Direction around(pole ? 0.0f : float(i) * kWholeTurn / float(ring_segments));
            const float x = width * float(around.cosine), z = times(around.sine, width);
            const float u = pole ? (t.left + t.right) * 0.5f : (t.right - t.left) * float(i) / float(ring_segments) + t.left;
            add_corner({x * radius, height * radius, z * radius}, {x, height, z}, u, v);
        }
    }
}

// The triangles between two rings. In each quarter the outer ring has one segment more than the inner one.
void MeshBuilder::add_upper_row(RingRow row) {
    auto [outer, inner, inner_per_quarter] = row;
    for (int quarter = 0; quarter < 4; ++quarter) {
        for (int i = 0; i < inner_per_quarter; ++i, ++outer, ++inner) {
            add_polygon({outer, inner, outer + 1});
            add_polygon({inner, inner + 1, outer + 1});
        }
        add_polygon({outer, inner, outer + 1});
        ++outer;
    }
}
void MeshBuilder::add_lower_row(RingRow row) {
    auto [outer, inner, inner_per_quarter] = row;
    for (int quarter = 0; quarter < 4; ++quarter) {
        for (int i = 0; i < inner_per_quarter; ++i, ++outer, ++inner) {
            add_polygon({outer, outer + 1, inner});
            add_polygon({inner, outer + 1, inner + 1});
        }
        add_polygon({outer, outer + 1, inner});
        ++outer;
    }
}

// 0x4020d0
void MeshBuilder::add_half_sphere(int segments, float radius, Texture t) {
    constexpr float kTwoByPi = 0.63661975f;
    int outer = next_corner() + 1;
    add_equator(segments, radius, t, t.bottom);
    add_rings(segments, radius, kWholeTurn, t, kTwoByPi);
    for (int row = 0; row < segments / 4; ++row) {
        const int inner = outer + segments - 4 * row + 1;
        add_upper_row({outer, inner, segments / 4 - 1 - row});
        outer = inner;
    }
}

// 0x401750
void MeshBuilder::add_sphere(int segments, float radius, Texture t) {
    constexpr float kOneByPi = 0.31830987f;
    const int equator = next_corner() + 1, quarter = segments / 4;
    add_equator(segments, radius, t, (t.top + t.bottom) * 0.5f);
    const int upper = next_corner();
    add_rings(segments, radius, kWholeTurn, t, kOneByPi);
    const int lower = next_corner();
    add_rings(segments, radius, -kWholeTurn, t, kOneByPi);

    // Around the equator the triangles of both halves alternate.
    int middle = equator, above = upper, below = lower;
    for (int q = 0; q < 4; ++q) {
        for (int i = 0; i < quarter - 1; ++i, ++middle, ++above, ++below) {
            add_polygon({middle, above, middle + 1});
            add_polygon({above, above + 1, middle + 1});
            add_polygon({below, middle, middle + 1});
            add_polygon({below, middle + 1, below + 1});
        }
        add_polygon({middle, above, middle + 1});
        add_polygon({middle, middle + 1, below});
        ++middle;
    }
    int outer = upper;
    for (int row = 1; row < quarter; ++row) {
        const int inner = outer + segments - 4 * row + 1;
        add_upper_row({outer, inner, quarter - 1 - row});
        outer = inner;
    }
    outer = lower;
    for (int row = 1; row < quarter; ++row) {
        const int inner = outer + segments - 4 * row + 1;
        add_lower_row({outer, inner, quarter - 1 - row});
        outer = inner;
    }
}

// ---- outlines ----
namespace {
struct OutlineCorner { float x, y, normal_x, normal_y, distance; };     // distance: along the outline from its first point

std::vector<OutlineCorner> measure(const MeshBuilder::Outline& outline, float scale) {
    std::vector<OutlineCorner> c;
    c.reserve(outline.points.size());
    for (const auto& p : outline.points) {
        OutlineCorner& corner = c.emplace_back(scale * p.radius, scale * p.height, 0.0f, 0.0f, 0.0f);
        if (c.size() == 1) continue;
        const OutlineCorner& before = c[c.size() - 2];
        const float dx = corner.x - before.x, dy = corner.y - before.y;
        corner.distance = std::sqrt(dy * dy + dx * dx) + before.distance;
    }
    const auto set_normal = [](OutlineCorner& corner, float angle) {
        const Direction d(angle);
        corner.normal_x = float(d.cosine);
        corner.normal_y = float(d.sine);
    };
    set_normal(c.front(), outline.first_normal);
    set_normal(c.back(), outline.last_normal);
    // Between the ends the normal stands on the sum of the directions of both neighbouring lines.
    for (size_t i = 1; i + 1 < c.size(); ++i) {
        const OutlineCorner &a = c[i - 1], &b = c[i + 1];
        OutlineCorner& corner = c[i];
        const float line_before = corner.distance - a.distance, line_after = b.distance - corner.distance;
        const float along_x = (corner.x - a.x) / line_before + (b.x - corner.x) / line_after;
        const float along_y = (b.y - corner.y) / line_after + (corner.y - a.y) / line_before;
        const float length = std::sqrt(along_y * along_y + along_x * along_x);
        corner.normal_x = -(along_y / length);
        corner.normal_y = along_x / length;
    }
    return c;
}
} // namespace

// 0x402a00
void MeshBuilder::add_spin_surface(const Outline& outline, int segments, Texture t, float scale) {
    add_part_spin_surface(outline, 0, kWholeTurn, segments, t, scale);
}

// 0x402d80
void MeshBuilder::add_part_spin_surface(const Outline& outline, float from, float to, int segments, Texture t, float scale) {
    const auto points = measure(outline, scale);
    const int first = next_corner(), count = int(points.size());
    for (int column = 0; column <= segments; ++column) {
        const Direction d(float(column) * (to - from) / float(segments) + from);
        const auto x = float(d.cosine), z = float(d.sine);
        const float u = (t.right - t.left) * float(column) / float(segments) + t.left;
        for (const OutlineCorner& p : points)
            add_corner({x * p.x, p.y, z * p.x}, {x * p.normal_x, p.normal_y, z * p.normal_x}, u,
                       (t.bottom - t.top) * p.distance / points.back().distance + t.top);
    }
    for (int column = 0; column < segments; ++column)
        for (int i = 0; i + 1 < count; ++i) {
            const int here = first + column * count + i, next = here + count;
            add_polygon({here, next, next + 1, here + 1});
        }
}

// 0x402510
void MeshBuilder::add_flat_figure(const Outline& outline, float near_z, float far_z, float u, float v, float scale) {
    const auto points = measure(outline, scale);
    const int side = next_corner(), count = int(points.size());
    const float z_near = near_z * scale, z_far = far_z * scale;
    for (const OutlineCorner& p : points) {
        add_corner({p.x, p.y, z_near}, {p.normal_x, p.normal_y, 0}, u, v);
        add_corner({p.x, p.y, z_far}, {p.normal_x, p.normal_y, 0}, u, v);
    }
    const int near_cover = next_corner();
    for (const OutlineCorner& p : points) add_corner({p.x, p.y, z_near}, kNear, u, v);
    const int far_cover = next_corner();
    for (const OutlineCorner& p : points) add_corner({p.x, p.y, z_far}, kFar, u, v);

    for (int i = 0; i + 1 < count; ++i) {
        const int here = side + 2 * i;
        add_polygon({here, here + 1, here + 3, here + 2});
    }
    for (int i = 1; i + 2 < count; i += 2) add_polygon({near_cover, near_cover + i, near_cover + i + 1, near_cover + i + 2});
    for (int i = 1; i + 2 < count; i += 2) add_polygon({far_cover + i + 2, far_cover + i + 1, far_cover + i, far_cover});
}

// ---- flat surfaces ----

// The original stores the cosine before it uses it, but not the sine. An even number of segments.
void MeshBuilder::add_circle(int segments, Vector centre, float radius, float turn, Vector normal, float u, float v, float texture_radius_u, float texture_radius_v) {
    const int first = next_corner();
    for (int i = 0; i < segments; ++i) {
        const Direction d(float(i) * turn / float(segments));
        const auto x = float(d.cosine);
        add_corner({x * radius + centre.x, centre.y, times(d.sine, radius) + centre.z}, normal,
                   x * texture_radius_u + u, times(d.sine, texture_radius_v) + v);
    }
    for (int i = 1; i + 2 < segments; i += 2) add_polygon({first, first + i, first + i + 1, first + i + 2});
}
// 0x403250
void MeshBuilder::add_circle_up(int segments, Vector centre, float radius, float u, float v, float texture_radius) {
    add_circle(segments, centre, radius, -kWholeTurn, kUp, u, v, -texture_radius, texture_radius);
}
// 0x4033b0
void MeshBuilder::add_circle_down(int segments, Vector centre, float radius, float u, float v, float texture_radius) {
    add_circle(segments, centre, radius, kWholeTurn, kDown, u, v, texture_radius, texture_radius);
}

// 0x403cb0
void MeshBuilder::add_rectangle_up(Vector p, float width, float depth, Texture t) {
    const int first = next_corner();
    add_corner(p, kUp, t.left, t.bottom);
    add_corner({p.x, p.y, p.z + depth}, kUp, t.left, t.top);
    add_corner({p.x + width, p.y, p.z + depth}, kUp, t.right, t.top);
    add_corner({p.x + width, p.y, p.z}, kUp, t.right, t.bottom);
    add_polygon({first, first + 1, first + 2, first + 3});
}

namespace {
struct PlatePoint { float x, z; };
// The eight corners in the order of the original: up the left side, along the far side, down the right side, back.
std::array<PlatePoint, 8> plate_points(const MeshBuilder::Plate& p) {
    const float left = p.x, near = p.z, right = p.x + p.width, far = p.z + p.depth;
    const float left_cut = left + p.bevel, near_cut = near + p.bevel, right_cut = right - p.bevel, far_cut = far - p.bevel;
    return {{{left, near_cut}, {left, far_cut}, {left_cut, far}, {right_cut, far},
             {right, far_cut}, {right, near_cut}, {right_cut, near}, {left_cut, near}}};
}
float across(const MeshBuilder::Plate& p, PlatePoint c, MeshBuilder::Texture t) { return (c.x - p.x) * (t.right - t.left) / p.width; }
float along(const MeshBuilder::Plate& p, PlatePoint c, MeshBuilder::Texture t) { return (c.z - p.z) * (t.top - t.bottom) / p.depth + t.bottom; }
} // namespace

// 0x403e50
void MeshBuilder::add_plate(const Plate& plate, float height, Texture t) {
    const int first = next_corner();
    for (const PlatePoint c : plate_points(plate))
        add_corner({c.x, height, c.z}, kUp, across(plate, c, t) + t.left, along(plate, c, t));
    add_polygon({first + 7, first, first + 1, first + 2});
    add_polygon({first + 7, first + 2, first + 3, first + 6});
    add_polygon({first + 6, first + 3, first + 4, first + 5});
}

// 0x4042d0
void MeshBuilder::add_solid_plate(const Plate& plate, float half_thickness, Texture t) {
    add_plate(plate, half_thickness, t);
    const auto points = plate_points(plate);
    const int under = next_corner();
    for (const PlatePoint c : points) add_corner({c.x, -half_thickness, c.z}, kDown, t.right - across(plate, c, t), along(plate, c, t));
    add_polygon({under + 2, under + 1, under, under + 7});
    add_polygon({under + 6, under + 3, under + 2, under + 7});
    add_polygon({under + 5, under + 4, under + 3, under + 6});

    // The rim has the colour of the texture's far left point. Two corners each look left, away, right and back.
    constexpr std::array kRimNormals{kLeft, kLeft, kFar, kFar, kRight, kRight, kNear, kNear};
    const int upper = next_corner(), lower = upper + 8;
    for (const float height : {half_thickness, -half_thickness})
        for (size_t i = 0; i < points.size(); ++i) add_corner({points[i].x, height, points[i].z}, kRimNormals[i], t.left, t.top);
    for (int i = 0; i < 7; ++i) add_polygon({upper + i + 1, upper + i, lower + i, lower + i + 1});
    add_polygon({upper, upper + 7, lower + 7, lower});
}

// 0x403510
void MeshBuilder::add_menu_button(Vector centre, float half_width, float half_depth, float bevel, Texture t) {
    constexpr float kSlope = 0.7071f;
    const float left = centre.x - half_width, right = centre.x + half_width, far = centre.z + half_depth, near = centre.z - half_depth;
    const float outer_left = left - bevel, outer_right = right + bevel, outer_far = centre.z + bevel + half_depth, outer_near = near - bevel;
    const float top = centre.y, low = centre.y - bevel;
    const Vector left_far{left, top, far}, right_far{right, top, far}, right_near{right, top, near}, left_near{left, top, near};
    const Vector low_left_far{outer_left, low, outer_far}, low_right_far{outer_right, low, outer_far};
    const Vector low_right_near{outer_right, low, outer_near}, low_left_near{outer_left, low, outer_near};

    const int first = next_corner();
    add_corner(left_far, kUp, t.left, t.top);
    add_corner(right_far, kUp, t.right, t.top);
    add_corner(right_near, kUp, t.right, t.bottom);
    add_corner(left_near, kUp, t.left, t.bottom);
    // The edges have the colour of the texture's far left point.
    const auto add_edge = [&](Vector normal, const std::array<Vector, 4>& corners) {
        for (const Vector& c : corners) add_corner(c, normal, t.left, t.top);
    };
    add_edge({0, kSlope, kSlope}, {low_left_far, low_right_far, right_far, left_far});
    add_edge({0, kSlope, -kSlope}, {low_left_near, left_near, right_near, low_right_near});
    add_edge({-kSlope, kSlope, 0}, {low_left_far, left_far, left_near, low_left_near});
    add_edge({kSlope, kSlope, 0}, {right_far, low_right_far, low_right_near, right_near});
    for (int face = 0; face < 5; ++face) add_polygon({first + 4 * face, first + 4 * face + 1, first + 4 * face + 2, first + 4 * face + 3});
}
} // namespace airxonix::engine
