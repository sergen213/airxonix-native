#pragma once
// What the guest drew during one simulation step. Written by the Direct3D 7 layer and the Proton hooks on the guest
// thread, read by the renderers on the main thread. A published frame is immutable.
//
// Two descriptions of the same picture exist side by side:
//  * `tl_*`: the original's own output, already transformed, lit and clipped by the engine. Exact Classic picture.
//  * `world_*`: the same objects before projection, with normals. Used for interpolation and Enhanced lighting.
// Draws are in submission order in `order`; a world draw and the TL draws it caused are linked, never both drawn.
#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace axy::gfx {
struct Vec3 { float x = 0, y = 0, z = 0; bool operator==(const Vec3&) const = default; };

struct TlVertex { float x, y, z, rhw; uint32_t color, specular; float u, v; }; // D3DFVF_TLVERTEX; colour is 0xAARRGGBB
static_assert(sizeof(TlVertex) == 32);
struct WorldVertex { Vec3 pos; float light; Vec3 normal; float u, v; };        // position is relative to WorldDraw::origin
static_assert(sizeof(WorldVertex) == 36);

constexpr uint8_t kNoTexture = 0xff;
struct State {                          // the few fixed-function states the engine changes
    uint8_t texture = kNoTexture;       // index into Frame::textures
    bool blend = false;                 // additive: ONE/ONE in Proton games, see src_blend/dst_blend
    uint8_t src_blend = 2, dst_blend = 1; // D3DBLEND
    bool z_enable = true, z_write = true;
    uint8_t z_func = 4;                 // D3DCMP
    uint8_t cull = 1;                   // D3DCULL; the engine culls on the CPU
    bool linear = true;
    bool operator==(const State&) const = default;
};

struct TlDraw { uint32_t first_vertex, vertex_count, first_index, index_count; State state; int32_t world = -1; };

enum class Kind : uint8_t { Object, Squares, Particles };
struct WorldDraw {
    Kind kind = Kind::Object;
    State state;
    uint32_t source = 0;                // guest address of the mesh or vertex array: identity for interpolation
    uint32_t occurrence = 0;            // n-th draw of this source in the frame
    uint32_t caller = 0;                // guest return address: tells which part of the game drew it
    uint32_t camera = 0;                // index into Frame::cameras
    uint32_t first_vertex = 0, vertex_count = 0, first_index = 0, index_count = 0;
    Vec3 origin;                        // added to every vertex
    Vec3 rgb{1, 1, 1};                  // SetRGB; multiplied with the vertex light
    bool lit = true;                    // false after FullLitObject and for squares without meaningful normals
    // Particles: vertices are centres; the quad extends to +x/+y on screen as in the original.
    float size = 0, u0 = 0, v0 = 0, u1 = 0, v1 = 0;
};

struct Camera {
    Vec3 position;
    Vec3 right, down, forward;          // world to view: x = dot(right, p - position), y grows downwards
    float tan_x = 1, tan_y = 0.75f;     // half extents at distance 1
    float near_z = 0.001f;
    bool operator==(const Camera&) const = default;
    float yaw = 0, pitch = 0, roll = 0; // as passed to SetCamera
};
struct Light { Vec3 toward{0, 1, 0}; float strength = 0.7f, ambient = 0.3f; }; // `toward` points from the light into the scene

struct Texture {
    uint32_t id = 0;                    // stable per guest surface
    uint64_t version = 0;               // changes with the contents
    int width = 0, height = 0;
    std::shared_ptr<const std::vector<uint32_t>> rgba; // 0xAABBGGRR, top row first
    bool fine = false;                  // drawn finely for this program: not to be enlarged, and it may change often
};

struct OrderItem { enum : uint8_t { Tl, World, Clear } type; uint32_t index; };
struct ClearOp { uint32_t color = 0; float z = 1; bool target = true, depth = true; };

struct Frame {
    uint64_t tick = 0;
    uint32_t step_ms = 0;               // simulated time covered by this frame
    int width = 640, height = 480;      // coordinate space of TlVertex
    std::vector<OrderItem> order;
    std::vector<ClearOp> clears;
    std::vector<TlVertex> tl_vertices;
    std::vector<uint16_t> tl_indices;   // relative to TlDraw::first_vertex
    std::vector<TlDraw> tl_draws;
    std::vector<WorldVertex> world_vertices;
    std::vector<uint32_t> world_indices; // relative to WorldDraw::first_vertex
    std::vector<WorldDraw> world_draws;
    std::vector<Texture> textures;      // a texture's index is its State::texture
    std::vector<Camera> cameras;        // in the order they were set; a menu may use several
    Light light;
    bool discontinuity = false;         // do not interpolate from the previous frame (level change, respawn)
    std::shared_ptr<const void> game;   // game-specific snapshot, see the adapter
};
using FramePtr = std::shared_ptr<const Frame>;
} // namespace axy::gfx
