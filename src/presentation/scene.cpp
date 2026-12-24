#include "presentation/scene.h"
#include "presentation/backdrop.h"
#include "presentation/ball_mesh.h"
#include "presentation/counters.h"
#include "presentation/draw_sites.h"
#include "presentation/effects.h"
#include "presentation/field_mesh.h"
#include "presentation/motion.h"
#include "presentation/surfaces.h"
#include "presentation/vectors.h"

namespace airxonix {
namespace {
using render::Level;
using render::Surface;
constexpr float kMovingObject = 0.007f;            // between a ball and the device
constexpr float kWaterShade = 0.8f;                // of the painted plane, which gets reflections and highlights on top

// Everything that is kept from one picture to the next. Main thread only, one game at a time.
class SceneBuilder {
public:
    void build(const gfx::FramePtr& previous, const gfx::FramePtr& current, float alpha, double seconds, const Settings&, render::Scene&);
private:
    render::Scene::Mesh& next_mesh(render::Scene& scene) { if (scene.meshes.size() == meshes_) scene.meshes.emplace_back(); return scene.meshes[meshes_++]; }
    bool add_field(const gfx::Frame&, const gfx::Frame* previous, const GameState& now, const GameState* before, float alpha, const render::Options&, render::Scene&);
    void add_flat_shadows(const gfx::Frame&, render::Scene&);
    void add_balls(const gfx::Frame&, const gfx::Frame* previous, const GameState& now, const GameState* before, float alpha, const render::Options&, render::Scene&);
    void place_moving(const gfx::Frame&, const gfx::Frame* previous, const GameState& now, const GameState* before, float alpha, render::Scene&);

    FieldMesh field_;
    uint64_t shown_field_ = 0;                     // version of it in the scene
    const render::Scene* shown_in_ = nullptr;
    BallMeshes balls_;
    Effects effects_;
    size_t meshes_ = 0;
    uint32_t world_camera_ = 0;
};

const gfx::WorldDraw* find_draw(const gfx::Frame& f, uint32_t caller) {
    const auto d = std::ranges::find(f.world_draws, caller, &gfx::WorldDraw::caller);
    return d == f.world_draws.end() ? nullptr : &*d;
}

// Replaces border, tops, walls, floor and surroundings. The original draws them without depth test, as holes in one another.
bool SceneBuilder::add_field(const gfx::Frame& f, const gfx::Frame* previous, const GameState& now, const GameState* before, float alpha, const render::Options& o, render::Scene& scene) {
    const gfx::WorldDraw* border = find_draw(f, draw_site::kBorder);
    if (!border) return false;
    world_camera_ = border->camera;
    const auto floor = std::ranges::find_if(f.world_draws, draw_site::is_floor);
    field_.update(before, now, alpha, field_shape(o.geometry), f.light);

    const bool changed = shown_in_ != &scene || shown_field_ != field_.version();
    shown_in_ = &scene; shown_field_ = field_.version();
    const auto show = [&](const gfx::WorldDraw& d, Surface surface, const std::vector<gfx::WorldVertex>& vertices, const std::vector<uint32_t>& indices) {
        render::Scene::Mesh& m = next_mesh(scene);
        if (changed || m.vertices.size() != vertices.size() || m.surface != surface) { m.vertices = vertices; m.indices = indices; }
        m.camera = d.camera; m.surface = surface; m.texture = d.state.texture; m.rgb = d.rgb; m.polish = m.glow = 0;
    };
    show(*border, Surface::Block, field_.vertices(), field_.indices());
    if (floor != f.world_draws.end()) show(*floor, Surface::Ground, field_.floor_vertices(), field_.floor_indices());
    for (uint32_t i = 0; i < f.world_draws.size(); ++i) if (draw_site::is_field(f.world_draws[i])) scene.hidden.push_back(i);
    if (const auto drift = backdrop_drift(previous, f, alpha)) {
        const gfx::WorldDraw* plane = find_draw(f, draw_site::kBackdrop);
        render::Scene::Mesh& m = next_mesh(scene);
        build_backdrop(*drift, m);
        m.camera = plane->camera; m.surface = Surface::Water; m.texture = plane->state.texture; m.rgb = plane->rgb * kWaterShade; m.polish = m.glow = 0;
        scene.hidden.push_back(uint32_t(plane - f.world_draws.data()));
    }
    const float edge = kBorderCells * kCellSize, high = kFieldMinimum + kFieldCells * kCellSize;
    scene.mirrors.push_back({0, kFieldMinimum, kFieldMinimum, high, high});
    scene.mirrors.push_back({kFilledHeight, kFieldMinimum - edge, kFieldMinimum - edge, high + edge, high + edge});
    scene.mirrors.push_back({kBackdropHeight, kBackdropLeft, kBackdropNear, kBackdropRight, kBackdropFar, 0.1f});
    return true;
}

// Without real shadows the original's silhouettes stay. They lie on the two levels of the original's field; here they float
// just above, and pieces of the upper level that hang over open floor are left out.
void SceneBuilder::add_flat_shadows(const gfx::Frame& f, render::Scene& scene) {
    constexpr float kLift = 0.0003f, kDarkness = 0.45f;
    for (uint32_t i = 0; i < f.world_draws.size(); ++i) {
        const gfx::WorldDraw& d = f.world_draws[i];
        if (d.caller != draw_site::kObjectShadow && d.caller != draw_site::kBallShadow) continue;
        scene.hidden.push_back(i);
        render::Scene::Mesh& m = next_mesh(scene);
        m.camera = world_camera_; m.texture = d.state.texture; m.rgb = d.rgb * kDarkness; m.polish = -1; m.glow = 0;
        const bool upper = d.origin.y > kFilledHeight / 2;
        m.surface = upper ? Surface::Block : Surface::Ground;
        m.vertices.assign(f.world_vertices.begin() + d.first_vertex, f.world_vertices.begin() + d.first_vertex + d.vertex_count);
        m.indices.clear();
        const float height = (upper ? kFilledHeight : 0) + kLift;
        for (gfx::WorldVertex& v : m.vertices) v = {{v.pos.x + d.origin.x, height, v.pos.z + d.origin.z}, 1, {0, 1, 0}, v.u, v.v};
        for (uint32_t t = 0; t + 2 < d.index_count; t += 3) {
            const uint32_t* k = &f.world_indices[d.first_index + t];
            if (upper) {
                const Vec3 middle = (m.vertices[k[0]].pos + m.vertices[k[1]].pos + m.vertices[k[2]].pos) * (1 / 3.f);
                const int x = int(std::floor((middle.x - kFieldMinimum) / kCellSize)), z = int(std::floor((middle.z - kFieldMinimum) / kCellSize));
                if (x < -kBorderCells || z < -kBorderCells || x >= kFieldCells + kBorderCells || z >= kFieldCells + kBorderCells || field_.height(x, z) < kFilledHeight * 0.99f) continue;
            }
            m.indices.insert(m.indices.end(), k, k + 3);
        }
    }
}

void SceneBuilder::add_balls(const gfx::Frame& f, const gfx::Frame* previous, const GameState& now, const GameState* before, float alpha, const render::Options& o, render::Scene& scene) {
    const auto all = now.all_balls();
    const auto is_ball = [](const gfx::WorldDraw& d) { return draw_site::is(d, draw_site::kBallDraws); };
    const bool same_balls = before && before->ball_count == now.ball_count;
    auto was = previous ? std::ranges::find_if(previous->world_draws, is_ball) : f.world_draws.end();
    const auto was_end = previous ? previous->world_draws.end() : f.world_draws.end();
    size_t ball = 0;                               // the game draws them in the order of its list
    for (uint32_t i = 0; i < f.world_draws.size() && ball < all.size(); ++i) {
        const gfx::WorldDraw& d = f.world_draws[i];
        if (!is_ball(d)) continue;
        const BallState& b = all[ball];
        const Vec3 centre = same_balls ? ball_position(before->balls[ball], b, float(now.step_ms), alpha) : b.position;
        ++ball;
        const gfx::WorldDraw* earlier = same_balls && was != was_end ? &*was : nullptr;
        if (was != was_end) was = std::find_if(std::next(was), was_end, is_ball);
        if (distance_on_ground(d.origin, b.position) > kCellSize / 4) continue; // not the ball it should be: leave it alone
        if (!balls_.build(f, d, earlier ? previous : nullptr, earlier, alpha, centre, ball_subdivisions(o.geometry), next_mesh(scene))) { --meshes_; continue; }
        scene.hidden.push_back(i);
        if (scene.spheres.size() < render::kMaxSpheres) scene.spheres.push_back({centre, BallMeshes::kRadius});
    }
}

// Mines and the device are drawn by the renderer from the game's meshes; only their way between the steps is told to it.
void SceneBuilder::place_moving(const gfx::Frame& f, const gfx::Frame* previous, const GameState& now, const GameState* before, float alpha, render::Scene& scene) {
    if (!previous || !before) return;
    const Vec3 player = player_position(before, now, alpha);
    const auto device_part = [](const gfx::WorldDraw& d) { return draw_site::within(d, draw_site::kDevicePartsBegin, draw_site::kDevicePartsEnd); };
    uint32_t mine = 0;
    for (uint32_t i = 0; i < f.world_draws.size(); ++i) {
        const gfx::WorldDraw& d = f.world_draws[i];
        if (draw_site::is(d, draw_site::kMineDraws)) {
            const uint32_t index = mine++;
            if (index >= now.mine_count || before->mine_count != now.mine_count) continue;
            const MineState& m = now.mines[index];
            if (distance_on_ground(d.origin, m.position) < kCellSize / 4) scene.placed.push_back({i, d.origin + (mine_position(before->mines[index], m, float(now.step_ms), alpha) - m.position)});
        } else if (device_part(d)) {
            const auto was = std::ranges::find_if(previous->world_draws, [&](const gfx::WorldDraw& w) { return w.source == d.source && w.occurrence == d.occurrence && device_part(w); });
            if (was == previous->world_draws.end()) continue;
            scene.placed.push_back({i, player + mix(was->origin - before->player.position, d.origin - now.player.position, alpha)}); // the lamps circle around it
        }
    }
}

void SceneBuilder::build(const gfx::FramePtr& previous, const gfx::FramePtr& current, float alpha, double seconds, const Settings& settings, render::Scene& scene) {
    scene.current = current;
    scene.previous = previous && current && !current->discontinuity ? previous : nullptr;
    scene.alpha = scene.previous ? alpha : 1;
    scene.seconds = seconds;
    scene.hidden.clear(); scene.lights.clear(); scene.spheres.clear(); scene.mirrors.clear(); scene.placed.clear();
    scene.object_size = 0;
    meshes_ = 0;
    if (!current) { scene.surfaces.clear(); scene.meshes.clear(); return; }
    const render::Options& o = settings.graphics;
    const GameState *now = state_of(current.get()), *before = state_of(scene.previous.get());
    tag_surfaces(*current, now, scene.surfaces);
    if (!o.enhanced) { scene.meshes.clear(); return; }
    const Ambience a = ambience(*current, now);
    scene.sky = a.sky; scene.sun_color = a.sun; scene.ground_bounce = a.bounce;
    effects_.observe(*current, now, settings);
    if (now && in_level(now->screen)) {
        scene.object_size = kMovingObject;
        const bool field = add_field(*current, scene.previous.get(), *now, before, scene.alpha, o, scene);
        if (!settings.calm_water && !o.reduced_effects) scene.water_seconds = effects_.time(*now, scene.alpha) * 0.001;
        if (field && o.shadows == Level::Off) add_flat_shadows(*current, scene);
        add_balls(*current, scene.previous.get(), *now, before, scene.alpha, o, scene);
        place_moving(*current, scene.previous.get(), *now, before, scene.alpha, scene);
        if (o.materials != Level::Off)             // real highlights take the place of the painted ones
            for (uint32_t i = 0; i < current->world_draws.size(); ++i) if (draw_site::is(current->world_draws[i], draw_site::kGlints)) scene.hidden.push_back(i);
        if (field) effects_.draw(*current, *now, scene.alpha, settings, field_, world_camera_, scene, meshes_);
        if (o.lighting != Level::Off && o.max_lights > 0)
            collect_lights(*current, before, now, scene.alpha, seconds, o.reduced_effects || o.reduced_flashing, size_t(o.max_lights), scene.lights);
    }
    scene.meshes.resize(meshes_);
}
} // namespace

void build_scene(const gfx::FramePtr& previous, const gfx::FramePtr& current, float alpha, double seconds, const Settings& settings, render::Scene& scene) {
    static SceneBuilder builder;
    set_counter_style(counter_style(settings));
    builder.build(previous, current, alpha, seconds, settings, scene);
}
} // namespace airxonix
