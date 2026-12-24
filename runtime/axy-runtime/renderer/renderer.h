#pragma once
// Presents gfx::Frames in an SDL window. Main thread only. Two pipelines share one interface:
//  * Classic: the original's transformed vertices, exactly as Direct3D 7 would have drawn them (gfx::rasterize is the
//    reference), or - with `smooth` - the same shading applied to interpolated world geometry.
//  * Enhanced: world geometry with modern lighting. The interface (TL draws without a world draw) stays on top at
//    native resolution. Every feature below is independent and may be off.
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "gfx/frame.h"
#include "gfx/reference.h"

struct SDL_Window;

namespace axy::render {
enum class Backend { Auto, Vulkan, OpenGL };
enum class Level : uint8_t { Off, Low, Medium, High, Ultra };
enum class AntiAliasing { Off, Msaa2, Msaa4, Msaa8, Fxaa, Smaa, Taa };
enum class Upscaler { Bilinear, Fsr1 };

// Enhanced only: shows one part of the scene's lighting instead of the picture; the interface stays as it is.
enum class DebugView : uint8_t { None, Albedo, Normals, Wireframe, AmbientOcclusion, SunShadow, Indirect, Reflections, LightInfluence, Depth };

struct Options {
    bool enhanced = false;
    bool smooth = true;                         // interpolate between simulation steps
    Level textures = Level::Off;                // Off = original filtering; Low = mipmaps + anisotropy; High = 2x, Ultra = 4x enhancement cache
    Level geometry = Level::High;               // smoothing of the game's meshes: normals, subdivision
    Level materials = Level::High;
    Level lighting = Level::High;               // dynamic lights
    int max_lights = 16;
    float ambient = 1, emissive = 1;
    Level shadows = Level::High;
    bool contact_shadows = true;
    Level ambient_occlusion = Level::High;
    Level indirect = Level::Medium;
    Level reflections = Level::Medium;
    Level particles = Level::High;
    bool reduced_effects = false, reduced_flashing = false;
    float bloom = 0.35f;                        // 0 = off
    float sharpening = 0;
    float saturation = 1, contrast = 1, exposure = 1;
    AntiAliasing aa = AntiAliasing::Msaa4;
    float render_scale = 1;                     // 0.5 .. 2 of the scene; the interface is always native
    bool dynamic_resolution = false;            // Enhanced: lowers the scene's scale while the GPU needs longer than ...
    float target_frame_ms = 16.6f;              // ... this for a picture, ...
    float lowest_scale = 0.6f;                  // ... to no less than this share of render_scale
    bool low_latency = false;                   // draw() returns once its picture is shown (without vsync: finished), so none waits in a queue
    Upscaler upscaler = Upscaler::Fsr1;
    // Hardware ray tracing (Vulkan ray query). Ignored where Stats::ray_query is false.
    bool rt_shadows = false, rt_reflections = false, rt_ambient_occlusion = false, rt_indirect = false;
    Level rt_quality = Level::High;
    bool denoise = true;
    bool hdr = false;
    float reference_white = 0, peak_white = 0, ui_brightness = 1; // nits, 0 = what the display reports (else 203 and 1000); ui relative to reference white
    DebugView debug_view = DebugView::None;
    bool operator==(const Options&) const = default;
};

// Lights and materials the game adapter knows about; the renderer has no idea which game it draws.
struct PointLight { gfx::Vec3 position; gfx::Vec3 color; float radius = 0.1f; };
enum class Surface : uint8_t {
    Generic,
    Ground,                                     // the open floor: receives shadows, casts none
    Block,                                      // raised territory, its top and its walls
    Frame,                                      // border around the ground
    Ball, Vehicle, Mine, Bonus,
    Glow,                                       // gives light, takes none; as a mesh it adds to what lies behind it
    Backdrop,                                   // surroundings with painted light, far away: casts nothing, never measured
    Water,                                      // surroundings that move and mirror: painted light, slow waves, highlights of the sun
    Label,                                      // lettering and signs inside the scene
    InterfaceMetal, InterfaceStone,             // buttons and symbols
    Shadow,                                     // drawn blob shadow: hidden while real shadows are on
    Count
};
struct SurfaceTag {
    Surface surface = Surface::Generic;
    bool interface = false;                     // 3D interface object (HUD, menu buttons): no scene lights, shadows, AO, fog
    float polish = 0;                           // -1 = fully matt, 0 = the material as it is, 1 = smooth and mirroring
    float glow = 0;                             // own light, as a fraction of the surface colour
};

constexpr size_t kMaxSpheres = 32, kMaxMirrors = 3;
struct Scene {
    gfx::FramePtr previous, current;            // previous may be null
    float alpha = 1;                            // 0 = previous, 1 = current
    double seconds = 0;                         // presentation time, for cosmetic animation only
    double water_seconds = 0;                   // moves the waves of Surface::Water; keep it constant to freeze them
    std::vector<SurfaceTag> surfaces;           // one per current->world_draws, or empty
    float teleport_distance = 0.03f;            // an origin that moves further than this in one step jumps instead of gliding
    std::vector<PointLight> lights;
    // Round objects at their place on the displayed picture, at most kMaxSpheres: their sun shadow and occlusion are computed
    // exactly. Draws with the same bounds are left out of the shadow maps and of the screen-space occlusion.
    struct Sphere { gfx::Vec3 centre; float radius = 0; };
    std::vector<Sphere> spheres;
    // Horizontal planes, at most kMaxMirrors, whose glossy pixels reflect a mirrored view of the scene instead of searching the
    // screen for what they reflect.
    struct Mirror { float height = 0, low_x = 0, low_z = 0, high_x = 0, high_z = 0; float reach = 0; /* height above the plane at which reflections have faded; 0 = 4 object sizes */ };
    std::vector<Mirror> mirrors;
    float object_size = 0;                      // usual diameter of a moving object, the scale of shadows and occlusion; 0 = guessed from the meshes
    gfx::Vec3 sky{0.45f, 0.6f, 0.85f}, sun_color{1, 0.96f, 0.88f}, ground_bounce{0.3f, 0.28f, 0.2f}; // linear
    // Extra world geometry built by the presentation layer. Replaces the draws whose index is listed in `hidden`. Meshes are
    // found again by content: an unchanged one is uploaded once.
    // `camera` is an index into current->cameras.
    struct Mesh {
        uint32_t camera = 0;
        Surface surface = Surface::Generic;
        uint8_t texture = gfx::kNoTexture;
        gfx::Vec3 rgb{1, 1, 1};
        std::vector<gfx::WorldVertex> vertices;
        std::vector<uint32_t> indices;
        float polish = 0, glow = 0;             // as in SurfaceTag
    };
    std::vector<Mesh> meshes;
    std::vector<uint32_t> hidden;
    // Exact places of world draws on the displayed picture, for objects that turned between the two steps; without an entry an
    // origin moves on the straight line between them. Vertices blend as always.
    struct Placed { uint32_t draw; gfx::Vec3 origin; };
    std::vector<Placed> placed;
    // Lines in world space for diagnostics, drawn on top.
    struct Line { gfx::Vec3 a, b; uint32_t rgba; };
    std::vector<Line> lines;
};
// The 2D layer drawn by the application over everything: overlay text, toasts.
struct Sprite { float x, y, w, h; float u0, v0, u1, v1; uint32_t rgba; };
struct UiLayer { int atlas_width = 0, atlas_height = 0; std::shared_ptr<const std::vector<uint32_t>> atlas; uint64_t atlas_version = 0; std::vector<Sprite> sprites; };

struct PassTime { std::string name; float ms; };
struct Stats {
    std::string backend, device, driver;
    bool ray_query = false /* rays can be traced, by ray query or ray tracing pipeline */, hdr = false, discrete = false;
    uint32_t draw_calls = 0, triangles = 0;
    uint64_t video_memory = 0;                  // bytes in use by this renderer
    std::vector<PassTime> passes;               // GPU, from timestamp queries of a recent frame
    float gpu_ms = 0;
    float scale = 1;                            // of the scene in the last picture: render_scale and dynamic resolution
    bool classic_only = false;                  // the device was lost twice; Enhanced stays off until the renderer is opened again
};

class Renderer {
public:
    virtual ~Renderer() = default;
    virtual void set_options(const Options&) = 0;
    virtual void set_vsync(bool) = 0;
    // Fits the frame's aspect ratio into the window with bars; false when the window cannot be drawn to at the moment.
    // A lost device is recreated internally; `error` is set only when that failed for good.
    virtual bool draw(const Scene&, const UiLayer*, std::string& error) = 0;
    // Draws the scene into an image of the given size instead of the window, with the current options.
    virtual bool capture(const Scene&, const UiLayer*, int width, int height, gfx::Image&, std::string& error) = 0;
    virtual const Stats& stats() const = 0;
};
struct WindowRequest { std::string title; int width = 1280, height = 720, display = 0; bool hidden = false, fullscreen = false, exclusive = false, vsync = true, hdr = false; };
struct Opened { SDL_Window* window = nullptr; std::unique_ptr<Renderer> renderer; std::string error; };
Opened open_window(const WindowRequest&, Backend, const Options&); // Auto: Vulkan, then OpenGL
// Renders without any window, for tests and offline captures. Auto: Vulkan, then OpenGL.
std::unique_ptr<Renderer> open_offscreen(const Options&, std::string& error, Backend = Backend::Auto);
void set_window_mode(SDL_Window*, bool fullscreen, bool exclusive, int display);

// Where the picture lands inside a window: the largest centred rectangle with the frame's aspect ratio.
struct Rect { float x, y, w, h; };
Rect fit(int frame_width, int frame_height, int window_width, int window_height);
} // namespace axy::render
