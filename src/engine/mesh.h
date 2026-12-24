#pragma once
// Models as the engine keeps them: corners with normals, assembled once at the start, and the lit copy that is drawn.
#include <array>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <vector>
#include "engine/vector.h"

namespace airxonix::engine {
struct ModelVertex { Vector position, normal; float u = 0, v = 0; };
struct LitVertex { Vector position; float u = 0, v = 0, shade = 1; };
static_assert(sizeof(ModelVertex) == 32 && sizeof(LitVertex) == 24);
struct Polygon {
    std::array<uint16_t, 4> corners{};
    uint8_t count = 3;
    bool operator==(const Polygon&) const = default;
};

// What Canvas::draw_mesh takes. `id` identifies the mesh over time, for interpolation between two steps; unique per process.
struct Mesh {
    uint32_t id = new_id();
    std::vector<LitVertex> vertices;
    std::vector<Polygon> polygons;
    static uint32_t new_id();
};

struct Light { Vector direction{0, 1, 0}; float ambient = 0; }; // `direction` is where the light goes, as long as it is strong
// The original's CreateLight: angles in radians.
Light make_light(float azimuth, float elevation, float strength, float ambient);

// A model and its lit copy. The turning functions are the engine's; each leaves the mesh as the original leaves it.
class Model {
public:
    std::vector<ModelVertex> corners;
    std::vector<ModelVertex> turned;    // of the last turn_...(); equal to `corners` before the first
    Mesh mesh;                          // empty of positions (all zero) until the model is lit or transformed

    void transform(const Matrix&, const Light&);    // TransformObject: turns, scales and lights in one go
    void turn_x(float angle), turn_y(float angle), turn_z(float angle); // RotateObjectX, Y, Z: radians, into `turned`
    void turn_by(const Matrix&);                    // RotateObjectByMatrix, into `turned`
    void light(const Light&);                       // LightObject: lights `turned` into the mesh

    // For the modern renderer, which lights again: whether the mesh has been lit from normals at all, and the normal its
    // corner has now. Without them (Pose::AsBuilt) the renderer averages the faces that share a position.
    enum class Pose : uint8_t { AsBuilt, Transformed, Turned } pose = Pose::AsBuilt;
    Matrix matrix;                                  // of the last transform()
    Vector normal(size_t corner) const;
};

// Assembles models. The functions append to what was begun with begin(); finish() is the original's ConstructOutput.
// Points in a texture are given as the engine does: u from left to right, v from top (far) to bottom (near).
class MeshBuilder {
public:
    struct Texture { float left, right, top, bottom; };
    struct OutlinePoint { float radius, height; };      // for flat figures: x and y
    // An outline has normals of its own only between its points; at both ends the caller gives their angle, 0 = outwards.
    struct Outline { std::span<const OutlinePoint> points; float first_normal, last_normal; };
    struct Plate { float x, z, width, depth, bevel; };  // near left corner and size; the bevel cuts the four corners

    void begin();                                                                       // NewStaticObject
    // Bodies. `segments` is a multiple of 4 for spheres: every ring towards a pole has four less than the one before.
    void add_sphere(int segments, float radius, Texture);                               // AddSphere
    void add_half_sphere(int segments, float radius, Texture);                          // AddSemiSphere: the upper half
    void add_spin_surface(const Outline&, int segments, Texture, float scale);          // AddSpinSurface: a full turn around y
    void add_part_spin_surface(const Outline&, float from, float to, int segments, Texture, float scale); // AddPartSpinSurface
    // Draws the outline out from near_z to far_z and closes it with two covers. One colour: a single point of the texture.
    void add_flat_figure(const Outline&, float near_z, float far_z, float u, float v, float scale);       // AddFlatFigure
    // Surfaces.
    void add_circle_up(int segments, Vector centre, float radius, float u, float v, float texture_radius);   // AddCircleYP
    void add_circle_down(int segments, Vector centre, float radius, float u, float v, float texture_radius); // AddCircleYM
    void add_rectangle_up(Vector near_left, float width, float depth, Texture);         // AddRectYP
    void add_plate(const Plate&, float height, Texture);                                // AddCRectYP: faces up
    void add_solid_plate(const Plate&, float half_thickness, Texture);                  // AddVolCRect: with underside and rim
    // A plate with four sloping edges, which start half_width and half_depth from the centre and go down by `bevel`.
    void add_menu_button(Vector centre, float half_width, float half_depth, float bevel, Texture);          // AddMenuButton
    // The turned copy of a finished model.
    void add_model(const Model&, Vector offset);                                        // AddObject
    Model finish() const;                                                               // ConstructOutput
    Model finish_lit(const Light&) const;
private:
    struct RingRow { int outer, inner, inner_per_quarter; };
    int next_corner() const { return int(corners_.size()); }
    void add_corner(Vector position, Vector normal, float u, float v) { corners_.push_back({position, normal, u, v}); }
    void add_polygon(std::initializer_list<int> corners);
    void add_equator(int segments, float radius, Texture, float v);
    void add_rings(int segments, float radius, float turn, Texture, float v_per_radian);
    void add_upper_row(RingRow);
    void add_lower_row(RingRow);
    void add_circle(int segments, Vector centre, float radius, float turn, Vector normal, float u, float v, float texture_radius_u, float texture_radius_v);
    std::vector<ModelVertex> corners_;
    std::vector<Polygon> polygons_;
};
} // namespace airxonix::engine
