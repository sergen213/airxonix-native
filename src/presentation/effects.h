#pragma once
// Additions to the original's own effects: light along the trail, a wave over captured cells, sparks, dust and bursts. Derived
// from what changes between two game states, drawn from a start time with random numbers of their own, and invisible to the
// game. See docs/particles.md.
#include <array>
#include <cstdint>
#include <vector>
#include "app/settings.h"
#include "presentation/field_mesh.h"
#include "presentation/snapshot.h"

namespace airxonix {

class Effects {
public:
    enum class Kind : uint8_t { Bounce, Crumble, Pickup, Landing, TrailHit, Explosion, Count };
    struct Event {
        Kind kind;
        gfx::Vec3 position, color, direction;        // direction: where the pieces fly, or 0
        float ground = 0;                            // height they fall back to
        double start = 0;                            // ms of game time
        uint64_t seed = 0;
    };
    // The area taken with one trail, or everything that is filled when the level ends.
    struct Capture {
        double start = 0;
        gfx::Vec3 origin;
        float reach = 1;                             // distance of the farthest cell
        bool level_end = false;
        std::array<uint8_t, size_t(kFieldCells * kFieldCells)> cells{};
        struct Edge { int8_t x, z, side; };          // side 0 … 3: -x, +z, +x, -z; towards open floor
        std::vector<Edge> border;
    };

    // Notices what happened since the state of the last call. Same frame again: nothing. Call it before the two below.
    void observe(const gfx::Frame&, const GameState*, const Settings&);
    // Appends the meshes of everything visible at `alpha` between the last state and this one at scene.meshes[meshes…], and the
    // lights of short events at the end of scene.lights.
    void draw(const gfx::Frame&, const GameState&, float alpha, const Settings&, const FieldMesh&, uint32_t camera, render::Scene&, size_t& meshes);
    void clear();
    double time(const GameState&, float alpha) const; // ms of game time shown; stands still during a pause

    const std::vector<Event>& events() const { return events_; }
    const std::vector<Capture>& captures() const { return captures_; }
    static double duration(Kind);                    // ms
    static constexpr double kCaptureDuration = 1300, kLevelEndDuration = 2600;
    static constexpr size_t kMaxEvents = 48, kMaxCaptures = 3;
    static constexpr float kMostGlow = 0.6f;         // display value that no single layer over the field exceeds

private:
    struct Batch { render::Surface surface; gfx::Vec3 color; uint8_t texture = gfx::kNoTexture; float glow = 0; std::vector<gfx::WorldVertex> vertices; std::vector<uint32_t> indices; };
    Batch& batch(render::Surface, gfx::Vec3 color, uint8_t texture = gfx::kNoTexture, float glow = 0);
    void notice(const GameState& before, const GameState& now);
    void start(Kind, gfx::Vec3 position, gfx::Vec3 color, gfx::Vec3 direction, float ground, uint64_t salt);
    void draw_event(const Event&, double now, render::Scene&, size_t light_limit);
    void draw_capture(const Capture&, double now, const FieldMesh&, uint8_t texture); // texture: of the filled area
    void draw_trail(const GameState&, const GameState* before, float alpha, double now);
    void draw_pieces(const gfx::Frame&, const gfx::Frame* previous, float alpha, render::Scene&);
    void chip(Batch&, gfx::Vec3 centre, float size, gfx::Vec3 stretch = {});
    void glow(Batch&, gfx::Vec3 centre, gfx::Vec3 a, gfx::Vec3 b, float light, float inner = 0, uint32_t sides = 24); // soft disc over two half axes; inner > 0: a ring

    int amount_ = 0;                                 // pieces per event
    render::Level trail_ = render::Level::Off, capture_ = render::Level::Off;
    bool steady_ = false, still_ = false;            // nothing flashes; nothing flies
    std::vector<Event> events_;
    std::vector<Capture> captures_;
    std::vector<Batch> batches_;
    size_t used_ = 0;
    GameState last_;
    bool have_last_ = false;
    uint64_t last_tick_ = 0;
    double clock_ = 0;                               // ms of game time; stands still during a pause
    double trail_started_ = 0;
    gfx::Vec3 right_, down_;
};
} // namespace airxonix
