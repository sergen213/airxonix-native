#include "engine/canvas.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include "engine/numbers.h"

namespace airxonix::engine {
using axy::gfx::Frame;
using axy::gfx::OrderItem;
using axy::gfx::TlVertex;
namespace {
constexpr float kNearestParticle = 0.001f;
constexpr size_t kMostParticles = 4096;                 // recorded for the modern renderer

Vector operator+(Vector a, Vector b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vector operator-(Vector a, Vector b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vector cross(Vector a, Vector b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float dot(Vector a, Vector b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vector normalized(Vector v) { const float length = std::sqrt(dot(v, v)); return length > 1e-20f ? Vector{v.x / length, v.y / length, v.z / length} : Vector{0, 1, 0}; }

Vector turned_into_view(const std::array<float, 9>& view, Vector p) {
    return {p.x * view[0] + p.y * view[1] + p.z * view[2],
            p.x * view[3] + p.y * view[4] + p.z * view[5],
            p.x * view[6] + p.y * view[7] + p.z * view[8]};
}
// A polygon as triangles that share its first corner.
template <class Corner, class Emit> void for_each_triangle(int count, Corner corner, Emit emit) {
    for (int k = 2; k < count; ++k) emit(corner(0), corner(k - 1), corner(k));
}
template <class T> void make_room(std::vector<T>& v, const std::vector<T>& last, size_t more) { v.reserve(last.size() + more); }
} // namespace

// ---- set-up and camera ----------------------------------------------------------------------------------------------
// 0x40bc90, 0x405770, 0x40db90
Canvas::Canvas(const Shape& shape) : shape_(shape), width_(shape.height * 4 / 3) {
    const int wide = int(std::lround(shape.height * shape.aspect)) & ~1;
    const bool wider = wide > width_;
    if (wider) width_ = wide;
    half_width_ = float(width_ / 2);
    half_height_ = float(shape.height / 2);
    if (wider) {                            // keeps the height of the 4:3 view and sees more at the sides
        projection_scale_ = half_height_ / 0.75f;
        const float right = (half_width_ - 1) / projection_scale_, bottom = (half_height_ - 1) / projection_scale_;
        clip_slopes_ = {-right, right, -bottom, bottom};
    } else {                                // 90 degrees from left to right
        projection_scale_ = half_width_;
        const float slope_per_pixel = 1 / projection_scale_;
        const float right = (half_width_ - 1) * slope_per_pixel, bottom = (half_height_ - 1) * slope_per_pixel;
        clip_slopes_ = {-right, right, -bottom, bottom};
    }
    particle_limit_x_ = float(width_ - 3);
    particle_limit_y_ = float(shape.height - 3);
    if (shape.blending) state_.src_blend = state_.dst_blend = 2; // both ONE
}

// 0x40bda0
void Canvas::set_camera(Vector position, int yaw_angle, int pitch_angle, int roll_angle) {
    const auto yaw = sine_cosine(yaw_angle), pitch = sine_cosine(pitch_angle), roll = sine_cosine(roll_angle);
    const float sine_sine = roll.sine * yaw.sine, cosine_cosine = roll.cosine * yaw.cosine;
    const float sine_with_cosine = roll.sine * yaw.cosine, cosine_with_sine = roll.cosine * yaw.sine;
    camera_position_ = position;
    view_ = {
        cosine_cosine + sine_sine * pitch.sine, -roll.sine * pitch.cosine, sine_with_cosine * pitch.sine - cosine_with_sine,
        -(sine_with_cosine - cosine_with_sine * pitch.sine), -(roll.cosine * pitch.cosine), sine_sine + cosine_cosine * pitch.sine,
        pitch.cosine * yaw.sine, pitch.sine, pitch.cosine * yaw.cosine,
    };
}

// 0x40bd10
void Canvas::set_colour(float red, float green, float blue) {
    colour_ = {red * brightness, green * brightness, blue * brightness};
}

// ---- one picture ----------------------------------------------------------------------------------------------------
Frame& Canvas::frame() {
    if (frame_) return *frame_;
    frame_ = std::make_shared<Frame>();
    frame_->width = width_;
    frame_->height = shape_.height;
    frame_->textures = textures_;
    if (last_frame_) {                      // a steady scene needs as much room as before
        const Frame& last = *last_frame_;
        make_room(frame_->order, last.order, 16);
        make_room(frame_->tl_vertices, last.tl_vertices, 256);
        make_room(frame_->tl_indices, last.tl_indices, 512);
        make_room(frame_->tl_draws, last.tl_draws, 16);
        make_room(frame_->world_vertices, last.world_vertices, 256);
        make_room(frame_->world_indices, last.world_indices, 512);
        make_room(frame_->world_draws, last.world_draws, 16);
        frame_->light = last.light;
    }
    return *frame_;
}

// 0x405c50. Textures may have been published since the first clear().
void Canvas::begin_picture() { frame().textures = textures_; }

// 0x405ce0
std::shared_ptr<Frame> Canvas::end_picture() {
    frame();
    drawn_ids_.clear();
    last_frame_ = frame_;
    return std::exchange(frame_, nullptr);
}

// 0x405b70
void Canvas::clear() {
    Frame& f = frame();
    f.order.push_back({OrderItem::Clear, uint32_t(f.clears.size())});
    f.clears.push_back({.color = 0, .z = 0.999f, .target = true, .depth = true});
}

// 0x4058f0, 0x405b00
void Canvas::draw_screen_border() {
    if (!shape_.screen_border) return;
    constexpr float kDepth = 0.021f, kInverseDepth = 47.61905f, kThickness = 2;
    const float right = float(width_), bottom = float(shape_.height);
    const auto corner = [](float x, float y) { return TlVertex{x, y, kDepth, kInverseDepth, 0, 0, 0, 0}; };
    const std::array corners{
        corner(0, 0), corner(kThickness, kThickness),
        corner(right, 0), corner(right - kThickness, kThickness),
        corner(right, bottom), corner(right - kThickness, bottom - kThickness),
        corner(0, bottom), corner(kThickness, bottom - kThickness),
    };
    static constexpr uint16_t kIndices[] = {1, 0, 3, 3, 0, 2, 5, 3, 2, 5, 2, 4, 6, 5, 4, 6, 7, 5, 6, 0, 7, 7, 0, 1};
    draw_screen(corners, kIndices);
}

// ---- the exact picture ----------------------------------------------------------------------------------------------
// Completes a draw whose vertices and indices were appended to the frame. Draws that follow each other with the same state
// become one, and a draw without triangles disappears.
void Canvas::finish_draw(size_t first_vertex, size_t first_index) {
    Frame& f = *frame_;
    const auto vertices = uint32_t(f.tl_vertices.size() - first_vertex), indices = uint32_t(f.tl_indices.size() - first_index);
    if (!vertices || !indices) {
        f.tl_vertices.resize(first_vertex);
        f.tl_indices.resize(first_index);
        return;
    }
    if (!f.order.empty() && f.order.back().type == OrderItem::Tl) {
        axy::gfx::TlDraw& last = f.tl_draws.back();
        if (last.state == state_ && last.world == open_world_ && last.vertex_count + vertices <= 0xffff) {
            for (size_t i = first_index; i < f.tl_indices.size(); ++i) f.tl_indices[i] = uint16_t(f.tl_indices[i] + last.vertex_count);
            last.vertex_count += vertices;
            last.index_count += indices;
            return;
        }
    }
    f.order.push_back({OrderItem::Tl, uint32_t(f.tl_draws.size())});
    f.tl_draws.push_back({uint32_t(first_vertex), vertices, uint32_t(first_index), indices, state_, open_world_});
}

void Canvas::draw_screen(std::span<const TlVertex> vertices, std::span<const uint16_t> indices) {
    Frame& f = frame();
    const size_t first_vertex = f.tl_vertices.size(), first_index = f.tl_indices.size();
    f.tl_vertices.insert(f.tl_vertices.end(), vertices.begin(), vertices.end());
    f.tl_indices.insert(f.tl_indices.end(), indices.begin(), indices.end());
    finish_draw(first_vertex, first_index);
}

std::array<float, Canvas::kEdges> Canvas::edge_distances(Vector p) const {
    return {p.x - p.z * clip_slopes_[Left], p.z * clip_slopes_[Right] - p.x,
            p.y - p.z * clip_slopes_[Top], p.z * clip_slopes_[Bottom] - p.y};
}

// The point where the line between two corners crosses an edge of the picture.
Canvas::ViewCorner Canvas::cut(const ViewCorner& from, const ViewCorner& to, Edge edge) const {
    const float share = from.distance[edge] / (from.distance[edge] - to.distance[edge]);
    const auto between = [share](float a, float b) { return (b - a) * share + a; };
    ViewCorner c;
    c.position = {between(from.position.x, to.position.x), between(from.position.y, to.position.y), between(from.position.z, to.position.z)};
    c.u = between(from.u, to.u);
    c.v = between(from.v, to.v);
    c.shade = between(from.shade, to.shade);
    c.outside = 0;
    // The original measures the new corner again, except here, where it takes the distance from the neighbours.
    if (edge == Top) c.distance[Bottom] = between(from.distance[Bottom], to.distance[Bottom]);
    else c.distance = edge_distances(c.position);
    return c;
}

// Walks around the polygon and cuts off what lies beyond one edge of the picture. New corners are numbered in this order.
void Canvas::clip(Outline& outline, Edge edge) {
    if (!outline.count) return;
    auto& corners = work_.corners;
    Outline kept;
    size_t previous = outline.corners[outline.count - 1u];
    for (int i = 0; i < outline.count; ++i) {
        const size_t current = outline.corners[size_t(i)];
        const bool was_inside = !(corners[previous].distance[edge] < 0), is_inside = !(corners[current].distance[edge] < 0);
        if (was_inside != is_inside) {
            kept.add(corners.size());
            corners.push_back(cut(corners[previous], corners[current], edge));
        }
        if (is_inside) kept.add(current);
        previous = current;
    }
    outline = kept;
}

// Depth is the distance itself, not its inverse.
void Canvas::project(ViewCorner& c, Frame& f, size_t first_vertex) const {
    const auto channel = [&c](float scale) { return uint32_t(round_to_nearest(scale * c.shade)); };
    const float rhw = 1 / c.position.z;
    c.number = uint16_t(f.tl_vertices.size() - first_vertex);
    f.tl_vertices.push_back({
        c.position.x * projection_scale_ * rhw + half_width_, c.position.y * projection_scale_ * rhw + half_height_, c.position.z, rhw,
        (channel(colour_[0]) << 16) + (channel(colour_[1]) << 8) + channel(colour_[2]), 0, c.u, c.v,
    });
}

// The common part of 0x40bea0 (RenderObject) and 0x40cd30 (RenderSquares). There is no near plane: the game never draws
// anything behind the camera.
void Canvas::draw_polygons(std::span<const LitVertex> vertices, std::span<const Polygon> polygons, Vector at) {
    auto& corners = work_.corners;
    corners.clear();
    const Vector offset = at - camera_position_;
    uint8_t outside_any = 0, outside_all = 0xff;
    for (const LitVertex& vertex : vertices) {
        ViewCorner& c = corners.emplace_back();
        c.position = turned_into_view(view_, vertex.position + offset);
        c.u = vertex.u;
        c.v = vertex.v;
        c.shade = vertex.shade;
        c.distance = edge_distances(c.position);
        c.outside = 0;
        for (int edge = 0; edge < kEdges; ++edge) c.outside |= uint8_t((c.distance[size_t(edge)] < 0) << edge);
        outside_any |= c.outside;
        outside_all &= c.outside;
    }
    if (outside_all) return;                // everything lies beyond the same edge

    auto& outlines = work_.outlines;
    outlines.clear();
    if (outside_any) {
        for (const Polygon& polygon : polygons) {
            uint8_t any = 0, all = 0xff;
            Outline outline;
            for (int i = 0; i < polygon.count; ++i) {
                const uint16_t corner = polygon.corners[size_t(i)];
                outline.add(corner);
                any |= corners[corner].outside;
                all &= corners[corner].outside;
            }
            if (all) continue;
            for (const Edge edge : {Left, Right, Top, Bottom})
                if (any & 1 << edge) clip(outline, edge);
            if (outline.count) outlines.push_back(outline);
        }
    }

    Frame& f = frame();
    const size_t first_vertex = f.tl_vertices.size(), first_index = f.tl_indices.size();
    for (ViewCorner& corner : corners)
        if (!corner.outside) project(corner, f, first_vertex);

    // The original writes its indices over the corners it takes them from. That goes well because the first corners are used
    // first, but when the shadow of a ball is cut at the edge of the picture, corner 0 can be the fourth of its polygon. Its
    // number has just been overwritten then, and a triangle is missing.
    const auto number = [&](size_t corner) {
        constexpr size_t kIndicesPerCorner = 22, kPlaceOfNumber = 4;
        const size_t place = first_index + corner * kIndicesPerCorner + kPlaceOfNumber;
        return place < f.tl_indices.size() ? f.tl_indices[place] : corners[corner].number;
    };
    // Only polygons that turn one way on the screen face the viewer. Their first three corners decide.
    const auto draw_outline = [&](const auto& outline) {
        const auto on_screen = [&](size_t i) -> const TlVertex& { return f.tl_vertices[first_vertex + corners[outline.corners[i]].number]; };
        const TlVertex &a = on_screen(0), &b = on_screen(1), &c = on_screen(2);
        if (!std::signbit((c.y - b.y) * (a.x - b.x) - (c.x - b.x) * (a.y - b.y))) return;
        const uint16_t first = number(outline.corners[0]);
        uint16_t previous = number(outline.corners[1]);
        for (size_t i = 2; i < outline.count; ++i) {
            f.tl_indices.insert(f.tl_indices.end(), {first, previous});
            previous = number(outline.corners[i]);
            f.tl_indices.push_back(previous);
        }
    };
    if (outside_any) for (const Outline& outline : outlines) draw_outline(outline);
    else for (const Polygon& polygon : polygons) draw_outline(polygon);
    finish_draw(first_vertex, first_index);
}

// ---- things to draw -------------------------------------------------------------------------------------------------
void Canvas::draw(Site site, const Model& model, Vector at) {
    if (adjust) adjust(site, at);
    draw_object(site, model.mesh, model.pose == Model::Pose::AsBuilt ? nullptr : &model, at);
}
void Canvas::draw(Site site, const Mesh& mesh, Vector at) {
    if (adjust) adjust(site, at);
    draw_object(site, mesh, nullptr, at);
}
void Canvas::draw_object(Site site, const Mesh& mesh, const Model* model, Vector at) {
    if (shape_.record_world) record_object(site, mesh, model, at, true);
    draw_polygons(mesh.vertices, mesh.polygons, at);
    open_world_ = -1;
}

void Canvas::draw_squares(Site site, uint32_t id, std::span<const LitVertex> vertices, Vector at) {
    vertices = vertices.first(vertices.size() & ~size_t(3));
    const size_t count = vertices.size() / 4;
    if (shape_.record_world) {
        axy::gfx::WorldDraw& d = begin_world(axy::gfx::Kind::Squares, id, site);
        Frame& f = *frame_;
        d.origin = at;
        d.vertex_count = uint32_t(vertices.size());
        d.index_count = uint32_t(count * 6);
        for (uint32_t first = 0; first < vertices.size(); first += 4) {
            const auto square = vertices.subspan(first, 4);
            const Vector normal = normalized(cross(square[1].position - square[0].position, square[2].position - square[0].position));
            for (const LitVertex& v : square) f.world_vertices.push_back({v.position, v.shade, normal, v.u, v.v});
            for (const uint32_t corner : {0, 1, 2, 0, 2, 3}) f.world_indices.push_back(first + corner);
        }
    }
    auto& squares = work_.squares;
    while (squares.size() < count) {
        const auto first = uint16_t(squares.size() * 4);
        squares.push_back({{first, uint16_t(first + 1), uint16_t(first + 2), uint16_t(first + 3)}, 4});
    }
    draw_polygons(vertices, std::span(squares).first(count), at);
    open_world_ = -1;
}

// 0x40df20. Fills the picture behind everything with a part of the page.
void Canvas::draw_backdrop(Site, float u, float v, float width, float height, uint32_t colour) {
    constexpr float kDepth = 0.99f, kInverseDepth = 1.010101f;
    const float right = float(width_), bottom = float(shape_.height), u_right = u + width, v_bottom = v + height;
    const std::array corners{
        TlVertex{0, 0, kDepth, kInverseDepth, colour, 0, u, v}, TlVertex{right, 0, kDepth, kInverseDepth, colour, 0, u_right, v},
        TlVertex{right, bottom, kDepth, kInverseDepth, colour, 0, u_right, v_bottom}, TlVertex{0, bottom, kDepth, kInverseDepth, colour, 0, u, v_bottom},
    };
    static constexpr uint16_t kIndices[] = {0, 1, 2, 0, 2, 3};
    draw_screen(corners, kIndices);
}

// 0x40dc20
void Canvas::set_particle_style(const ParticleStyle& style) {
    particle_u_left_ = style.u;
    particle_u_right_ = style.u + style.texture_size;
    particle_v_top_ = style.v;
    particle_v_bottom_ = style.v + style.texture_size;
    particle_size_ = style.screen_size;
    particle_colour_ = style.colour;
}

// 0x40dc70. Squares that face the viewer; a particle marks the upper left corner of its square. One that is too near or not
// completely inside the picture is left out.
void Canvas::draw_particles(Site site, uint32_t id, std::span<const Particle> particles, size_t not_drawn) {
    Frame& f = frame();
    if (shape_.record_world) {
        axy::gfx::WorldDraw& d = begin_world(axy::gfx::Kind::Particles, id, site);
        const auto channel = [this](int shift) { return float(particle_colour_ >> shift & 255) / 255; };
        const auto recorded = particles.first(std::min(particles.size(), kMostParticles));
        d.size = particle_size_ / projection_scale_;
        d.u0 = particle_u_left_; d.u1 = particle_u_right_; d.v0 = particle_v_top_; d.v1 = particle_v_bottom_;
        d.rgb = {channel(16), channel(8), channel(0)};
        d.lit = false;
        d.vertex_count = uint32_t(recorded.size());
        for (const Particle& p : recorded) f.world_vertices.push_back({p.position, 1, {0, 1, 0}, 0, 0});
    }
    const size_t first_vertex = f.tl_vertices.size(), first_index = f.tl_indices.size();
    for (const Particle& particle : particles.subspan(not_drawn)) {
        const Vector p = turned_into_view(view_, particle.position - camera_position_);
        if (p.z < kNearestParticle) continue;
        const float rhw = 1 / p.z;
        const float left = p.x * projection_scale_ * rhw + half_width_, top = p.y * projection_scale_ * rhw + half_height_;
        const float right = left + rhw * particle_size_, bottom = top + rhw * particle_size_;
        if (std::signbit(left) || std::signbit(top) || right > particle_limit_x_ || bottom > particle_limit_y_) continue;
        const auto corner = [&](float x, float y, float u, float v) { return TlVertex{x, y, p.z, rhw, particle_colour_, 0, u, v}; };
        const auto first = uint16_t(f.tl_vertices.size() - first_vertex);
        f.tl_vertices.insert(f.tl_vertices.end(), {
            corner(left, top, particle_u_left_, particle_v_top_), corner(right, top, particle_u_right_, particle_v_top_),
            corner(right, bottom, particle_u_right_, particle_v_bottom_), corner(left, bottom, particle_u_left_, particle_v_bottom_)});
        for (const int i : {3, 0, 1, 1, 2, 3}) f.tl_indices.push_back(uint16_t(first + i));
    }
    finish_draw(first_vertex, first_index);
    open_world_ = -1;
}

// ---- the same objects before projection -----------------------------------------------------------------------------
axy::gfx::Camera Canvas::camera() const {
    axy::gfx::Camera c;
    c.position = camera_position_;
    c.right = {view_[0], view_[1], view_[2]};
    c.down = {view_[3], view_[4], view_[5]};
    c.forward = {view_[6], view_[7], view_[8]};
    c.tan_x = half_width_ / projection_scale_;
    c.tan_y = half_height_ / projection_scale_;
    return c;
}

// Everything exact that is drawn until open_world_ is reset belongs to this object.
axy::gfx::WorldDraw& Canvas::begin_world(axy::gfx::Kind kind, uint32_t id, Site site) {
    Frame& f = frame();
    auto drawn = std::ranges::find(drawn_ids_, id, &std::pair<uint32_t, uint32_t>::first);
    if (drawn == drawn_ids_.end()) drawn = drawn_ids_.insert(drawn, {id, 0});
    if (const auto now = camera(); f.cameras.empty() || f.cameras.back() != now) f.cameras.push_back(now);

    open_world_ = int32_t(f.world_draws.size());
    f.order.push_back({OrderItem::World, uint32_t(open_world_)});
    axy::gfx::WorldDraw& d = f.world_draws.emplace_back();
    d.kind = kind;
    d.state = state_;
    d.source = id;
    d.occurrence = drawn->second++;
    d.caller = site;
    d.camera = uint32_t(f.cameras.size() - 1);
    d.first_vertex = uint32_t(f.world_vertices.size());
    d.first_index = uint32_t(f.world_indices.size());
    d.rgb = {colour_[0] / 255, colour_[1] / 255, colour_[2] / 255};
    // The first camera is the scene; interface objects after it are lit differently.
    if (d.camera == 0) f.light = {normalized(light_.direction), std::sqrt(dot(light_.direction, light_.direction)), light_.ambient};
    return d;
}

// `model` gives the normals; without it the faces that share a position are averaged.
void Canvas::record_object(Site site, const Mesh& mesh, const Model* model, Vector at, bool lit) {
    axy::gfx::WorldDraw& d = begin_world(axy::gfx::Kind::Object, mesh.id, site);
    Frame& f = *frame_;
    d.origin = at;
    d.lit = lit;
    if (!model) average_normals(mesh);
    for (size_t i = 0; i < mesh.vertices.size(); ++i) {
        const LitVertex& v = mesh.vertices[i];
        f.world_vertices.push_back({v.position, v.shade, model ? model->normal(i) : work_.normals[i], v.u, v.v});
    }
    for (const Polygon& polygon : mesh.polygons)
        for_each_triangle(polygon.count, [&](int i) { return uint32_t(polygon.corners[size_t(i)]); },
                          [&](uint32_t i, uint32_t j, uint32_t k) { f.world_indices.insert(f.world_indices.end(), {i, j, k}); });
    d.vertex_count = uint32_t(mesh.vertices.size());
    d.index_count = uint32_t(f.world_indices.size()) - d.first_index;
}

// Leaves the normals in work_.normals. Positions are compared in steps of 0.00001 units, through a table of 2^n slots.
void Canvas::average_normals(const Mesh& mesh) {
    constexpr uint32_t kFree = ~0u;
    const size_t count = mesh.vertices.size();
    auto& [corners, outlines, squares, positions, slots, first_at, normals] = work_;
    positions.resize(count);
    first_at.resize(count);
    normals.assign(count, {0, 0, 0});
    slots.assign(std::bit_ceil(count * 2 + 1), kFree);
    const size_t mask = slots.size() - 1;
    for (uint32_t i = 0; i < count; ++i) {
        const auto grid = [](float x) { return int(std::lround(x * 1e5f)); };
        const Vector p = mesh.vertices[i].position;
        positions[i] = {grid(p.x), grid(p.y), grid(p.z)};
        size_t slot = size_t(positions[i][0]) * 73856093u ^ size_t(positions[i][1]) * 19349663u ^ size_t(positions[i][2]) * 83492791u;
        while (slots[slot & mask] != kFree && positions[slots[slot & mask]] != positions[i]) ++slot;
        if (slots[slot & mask] == kFree) slots[slot & mask] = i;
        first_at[i] = slots[slot & mask];
    }
    for (const Polygon& polygon : mesh.polygons)
        for_each_triangle(polygon.count, [&](int i) { return polygon.corners[size_t(i)]; }, [&](uint16_t i, uint16_t j, uint16_t k) {
            const Vector a = mesh.vertices[i].position;
            const Vector face = cross(mesh.vertices[j].position - a, mesh.vertices[k].position - a); // its length is the area
            for (const uint16_t corner : {i, j, k}) normals[first_at[corner]] = normals[first_at[corner]] + face;
        });
    // Backwards: the first corner at a position holds the sum for those after it.
    for (size_t i = count; i-- > 0;) normals[i] = normalized(normals[first_at[i]]);
}
} // namespace airxonix::engine
