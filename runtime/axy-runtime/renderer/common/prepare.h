#pragma once
// From a Scene to what a backend draws: matches the two simulation steps, interpolates cameras and origins, decides what
// belongs to the scene and what to the interface, and finds the light the engine used. No graphics API in here.
#include "common/mesh.h"
#include "renderer/renderer.h"

namespace axy::render {
struct Pose {                                   // vertex = mix(previous, current, mix) + origin
    const Mesh* current = nullptr;
    const Mesh* previous = nullptr;             // same topology as current; equal to it when nothing deforms
    float mix = 1;
    Vec3 origin;
};
struct PreparedDraw {
    Pose now, last;                             // last = what the previous displayed frame showed
    Vec3 rgb{1, 1, 1};
    gfx::State state;
    Surface surface = Surface::Generic;
    bool lit = true, interface = false;
    bool backdrop = false;                      // surroundings, or drawn without depth test behind everything
    bool round = false;                         // one of Scene::spheres stands for it
    float polish = 0, glow = 0;                 // as in SurfaceTag
    uint32_t camera = 0;
    uint64_t identity = 0;
    uint32_t first_particle = 0, particles = 0;
};
struct Particle { Vec3 position; float size; float u0, v0, u1, v1; Vec3 rgb; uint32_t texture; };
static_assert(sizeof(Particle) == 48);
struct Item { enum Type : uint8_t { World, Tl, Clear } type; uint32_t index; };

struct Prepared {
    std::vector<gfx::Camera> cameras, last_cameras;
    std::vector<FittedLight> lights;            // per camera
    std::vector<PreparedDraw> draws;
    std::vector<Item> order;                    // hidden draws and TL draws with a world counterpart are gone
    std::vector<Particle> particles;
    uint32_t scene_camera = 0;
    bool has_scene = false;                     // at least one world draw that is not interface
    bool cut = true;                            // nothing on the previous picture may be reused
    Vec3 low, high;                             // bounds of the scene's objects, without backdrops
    float object_size = 0;                      // usual diameter of a moving object; 0 = nothing to measure
};
// Whether the draw throws a shadow into the maps.
inline bool casts(const PreparedDraw& d) {
    return d.now.current && !d.interface && !d.state.blend && !d.backdrop && !d.round && d.surface != Surface::Ground && d.surface != Surface::Shadow && d.surface != Surface::Glow;
}
struct Bounds { Vec3 low, high; };
Bounds bounds_of(const Pose&);                  // of the shape as shown

struct PrepareOptions {
    bool enhanced = false, smooth = true;
    Level geometry = Level::Off;
};

// The light that explains the vertex colours of the lit draws of one camera exactly; `fallback` when none does.
FittedLight fit_light(const gfx::Frame&, uint32_t camera, const FittedLight& hint, const FittedLight& fallback);
// Surfaces for frames that come without tags, from shape and state alone.
void classify(const gfx::Frame&, std::vector<SurfaceTag>&);
gfx::Camera interpolate(const gfx::Camera&, const gfx::Camera&, float t);

class Preparer {
public:
    const Prepared& prepare(const Scene&, const PrepareOptions&);
    MeshStore& meshes() { return store_; }
    void forget_history() { last_.clear(); }

private:
    struct Batch { uint32_t draw = 0, count = 0; uint32_t vertices = 0; Mesh* mesh = nullptr; };
    struct FrameData {
        gfx::FramePtr frame;
        int smoothing = -1;
        std::vector<uint32_t> hidden;           // draws that were left out
        std::vector<Batch> batches;             // in order; consecutive draws that continue one another are merged
        std::vector<uint32_t> batch_of;         // per world draw
        std::vector<FittedLight> lights;
    };
    void process(FrameData&, const gfx::FramePtr&, int smoothing, std::span<const uint32_t> hidden);
    const Batch* match(const Batch&, float teleport) const;
    void measure(const Scene&);
    FrameData now_, before_;
    MeshStore store_;
    Prepared out_;
    std::vector<SurfaceTag> tags_;
    std::vector<uint8_t> hidden_;
    std::vector<gfx::WorldVertex> merged_vertices_;
    std::vector<uint32_t> merged_indices_;
    std::vector<std::pair<uint64_t, Pose>> last_, next_last_;
};
} // namespace axy::render
