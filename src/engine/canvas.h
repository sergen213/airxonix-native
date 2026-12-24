#pragma once
// Everything that draws. Objects are transformed, lit, clipped and culled here exactly as the original engine does it, so the
// Classic picture is the original's to the last bit; the same objects are recorded before projection for interpolation and
// for Enhanced. See gfx/frame.h for both descriptions.
#include <array>
#include <functional>
#include <memory>
#include <span>
#include <utility>
#include <vector>
#include "engine/mesh.h"
#include "engine/textures.h"
#include "engine/vector.h"
#include "gfx/frame.h"

namespace airxonix::reference { struct EngineAccess; }
namespace airxonix::engine {
// Tells the modern renderer which part of the game drew something; the game's own enum converts to it.
using Site = uint32_t;

struct Particle { Vector position, velocity; };
static_assert(sizeof(Particle) == 24);
struct ParticleStyle { float u = 0, v = 0, texture_size = 0, screen_size = 0; uint32_t colour = 0xffffff; };

class Canvas {
public:
    struct Shape {
        int height = 960;                       // lines of the original's screen: 480, 600, 768, 864, 960, 1200
        double aspect = 4.0 / 3.0;              // of the visible picture; wider than 4:3 only adds to the sides
        bool record_world = true;
        bool blending = true;                   // blending_available: off with low quality, set_additive() then does nothing
        bool screen_border = false;             // see draw_screen_border()
    };
    Canvas() : Canvas(Shape{}) {}
    explicit Canvas(const Shape&);              // SetProjection, SetDefaultRenderStates
    const Shape& shape() const { return shape_; }
    // The visible picture in pixels, the original's screen_width and screen_height. A wide picture is wide here too: text,
    // digits, backdrops and particles are laid out over its full width, and presentation/hud.h puts them back into shape.
    int width() const { return width_; }
    int height() const { return shape_.height; }

    // ---- one picture ----
    // What is drawn or cleared before begin_picture() belongs to the picture that begins.
    void begin_picture();                       // RenderBegin
    std::shared_ptr<axy::gfx::Frame> end_picture(); // RenderEnd
    void clear();                               // picture and depth
    // The original hides the open pixels at its clipping edges behind a dark frame, two pixels wide, where the game asks for
    // it. Our renderers leave no open pixels, so the frame is only drawn when Shape::screen_border is set.
    void draw_screen_border();

    // ---- state, kept between pictures ----
    float brightness = 1;                       // picture_brightness; multiplied into the colour when it is set
    void set_colour(float red, float green, float blue); // SetRGB: 0 ... 255
    void save_colour() { saved_colour_ = colour_; }      // SaveRGB
    void restore_colour() { colour_ = saved_colour_; }   // RestoreRGB
    void set_camera(Vector position, int yaw, int pitch, int roll);  // 2048 steps
    void set_light(const Light& l) { light_ = l; }
    const Light& light() const { return light_; }
    void set_page(Page page) { state_.texture = uint8_t(page); }     // SetTexture
    void set_depth_test(bool on) { state_.z_func = on ? kNearerOrEqual : kAlways; } // SetZFunc
    void set_additive(bool on) { state_.blend = on && shape_.blending; } // SetBlend
    void set_textures(const TexturePages& p) { textures_ = p.published(); } // after every publish()

    // ---- drawing ----
    void draw(Site, const Model&, Vector at);
    void draw(Site, const Mesh&, Vector at);
    void draw_squares(Site, uint32_t id, std::span<const LitVertex>, Vector at); // RenderSquares; `id` as in Mesh
    void draw_backdrop(Site, float u, float v, float width, float height, uint32_t colour); // ProcessFon
    void set_particle_style(const ParticleStyle&);          // SetParticularType
    // `not_drawn`: so many at the front are part of the world, but missing in the exact picture. The original's trail and explosion
    // lose one: their function forgets two numbers in the x87 unit, whose eight places are then too few for the first particle.
    void draw_particles(Site, uint32_t id, std::span<const Particle>, size_t not_drawn = 0);
    void prepare_glint(float yaw, float pitch, float u, float v); // SetBlkSource
    void set_glint_camera(Vector viewer) { glint_camera_ = viewer; } // SetBlkCamPos
    void draw_glint(Site, Vector at, float size);           // ProcessBlk
    // Finished screen coordinates: text and the counter panel.
    void draw_screen(std::span<const axy::gfx::TlVertex>, std::span<const uint16_t> indices);

    // May move an object before it is drawn: wide pictures push the brand picture to the edge.
    std::function<bool(Site, Vector&)> adjust;

private:
    friend struct airxonix::reference::EngineAccess;
    static constexpr uint8_t kNearerOrEqual = 4, kAlways = 8;   // D3DCMP
    enum Edge { Left, Right, Top, Bottom, kEdges };

    // A corner as the viewer sees it: x to the right, y down, z away. Inside the picture no distance is negative.
    struct ViewCorner {
        Vector position;
        float u, v, shade;
        std::array<float, kEdges> distance;     // to the four planes through the eye and the edges of the picture
        uint8_t outside;                        // one bit for each negative distance
        uint16_t number;                        // of the vertex it became in the draw
    };
    struct Outline {                            // a polygon while and after it is clipped
        std::array<uint16_t, 16> corners;
        uint8_t count = 0;
        void add(size_t corner) { corners[count++] = uint16_t(corner); }
    };
    // Memory that is used again by every draw. It means nothing between two draws, so copies of a Canvas start without it.
    struct Workspace {
        Workspace() = default;
        Workspace(const Workspace&) {}
        Workspace& operator=(const Workspace&) { return *this; }
        std::vector<ViewCorner> corners;
        std::vector<Outline> outlines;
        std::vector<Polygon> squares;           // corners 0 1 2 3, 4 5 6 7 ...
        std::vector<std::array<int, 3>> grid_positions;
        std::vector<uint32_t> grid_slots, first_at_position;
        std::vector<Vector> normals;
    };

    axy::gfx::Frame& frame();
    axy::gfx::Camera camera() const;

    // the exact picture
    std::array<float, kEdges> edge_distances(Vector view_position) const;
    ViewCorner cut(const ViewCorner& from, const ViewCorner& to, Edge) const;
    void clip(Outline&, Edge);
    void project(ViewCorner&, axy::gfx::Frame&, size_t first_vertex) const;
    void draw_polygons(std::span<const LitVertex>, std::span<const Polygon>, Vector at);
    void finish_draw(size_t first_vertex, size_t first_index);

    // the same objects before projection
    axy::gfx::WorldDraw& begin_world(axy::gfx::Kind, uint32_t id, Site);
    void record_object(Site, const Mesh&, const Model*, Vector at, bool lit);
    void average_normals(const Mesh&);
    void draw_object(Site, const Mesh&, const Model*, Vector at);

    Shape shape_;
    int width_ = 1280;

    // projection and camera
    float projection_scale_ = 0, half_width_ = 0, half_height_ = 0;
    std::array<float, kEdges> clip_slopes_{};
    Vector camera_position_;
    std::array<float, 9> view_{};               // rows: right, down, forward

    std::array<float, 3> colour_{255, 255, 255}, saved_colour_{255, 255, 255};
    Light light_;
    axy::gfx::State state_;

    // particles
    float particle_u_left_ = 0, particle_u_right_ = 0, particle_v_top_ = 0, particle_v_bottom_ = 0, particle_size_ = 0;
    uint32_t particle_colour_ = 0xffffff;
    float particle_limit_x_ = 0, particle_limit_y_ = 0;

    // glint: directions around the light, the middle one last, and the mesh, whose first corner is not used
    static constexpr int kGlintDirections = 7;
    std::array<Vector, kGlintDirections> glint_directions_{};
    Vector glint_camera_;
    Mesh glint_;

    std::vector<axy::gfx::Texture> textures_;   // of the pages; the place in the list is the page
    std::shared_ptr<axy::gfx::Frame> frame_;    // the picture that is being drawn, empty between two pictures
    std::shared_ptr<const axy::gfx::Frame> last_frame_; // how much room a picture needs, and its light
    int32_t open_world_ = -1;                   // the world draw that the exact draws belong to
    std::vector<std::pair<uint32_t, uint32_t>> drawn_ids_; // how often each mesh was drawn in this picture
    Workspace work_;
};
} // namespace airxonix::engine
