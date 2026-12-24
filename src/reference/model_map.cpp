#include "reference/model_map.h"
#include <algorithm>
#include <cstring>
#include <format>
#include <map>
#include "reference/model_state.h"
#include "guest/guest.h"

namespace airxonix::reference {
using namespace axy;
namespace {
constexpr uint32_t kWorkVertex = 44;                    // polygons name their corners by offsets into the engine's work area
struct ModelObject { uint32_t vertex_count, corners, turned, mesh, polygons, reserved[3]; };
static_assert(sizeof(ModelObject) == 32);
struct Turn { engine::Model::Pose pose; engine::Matrix matrix; };
std::map<uint32_t, Turn>& turns() { static std::map<uint32_t, Turn> t; return t; }  // by object

template <auto Member> engine::Model* single(game::Models& m, size_t) { return &(m.*Member); }
template <auto Member> engine::Model* one_of(game::Models& m, size_t i) { return &(m.*Member)[i]; }
template <auto Member> engine::Mesh* mesh(game::Models& m, size_t) { return &(m.*Member); }

std::vector<ModelPlace> all_places() {
    using M = game::Models;
    std::vector<ModelPlace> v;
    const auto add = [&](const char* name, uint32_t object, uint32_t mesh, auto model) { v.push_back({name, object, mesh, model, nullptr, 0}); };
    const auto add_all = [&](const char* name, uint32_t objects, uint32_t meshes, size_t n, auto model) {
        for (size_t i = 0; i < n; ++i) v.push_back({std::format("{}[{}]", name, i), objects + uint32_t(i) * 4, meshes + uint32_t(i) * 4, model, nullptr, i});
    };
    add("models.player_body", kPlayerBodyObject, kPlayerBodyMesh, single<&M::player_body>);
    add("models.player_rotor", kPlayerRotorObject, kPlayerRotorMesh, single<&M::player_rotor>);
    add("models.player_lamp", kPlayerLampObject, kPlayerLampMesh, single<&M::player_lamp>);
    add("models.mine", kMineObject, kMineMesh, single<&M::mine>);
    add("models.chaser", kChaserObject, kChaserMesh, single<&M::chaser>);
    add("models.chaser_dome", kChaserDomeObject, kChaserDomeMesh, single<&M::chaser_dome>);
    add("models.digger_body", kDiggerBodyObject, kDiggerBodyMesh, single<&M::digger_body>);
    add("models.digger_spikes", kDiggerSpikesObject, kDiggerSpikesMesh, single<&M::digger_spikes>);
    add("models.trail_post", kTrailPostObject, kTrailPostMesh, single<&M::trail_post>);
    add("models.burning_trail_post", kBurningTrailPostObject, kBurningTrailPostMesh, single<&M::burning_trail_post>);
    add("models.slider_rail", kSliderRailObject, kSliderRailMesh, single<&M::slider_rail>);
    add_all("models.balls", kBallObjects, kBallMeshes, 4, one_of<&M::balls>);
    add_all("models.bonuses", kBonusObjects, kBonusMeshes, kBonusCount, one_of<&M::bonuses>);
    add_all("models.labels", kBonusLabelObjects, kBonusLabelMeshes, kBonusLabelCount, one_of<&M::labels>);
    add_all("models.banners", kBannerObjects, kBannerMeshes, size_t(game::Banner::Count), one_of<&M::banners>);
    add_all("models.logo", kLogoObjects, kLogoMeshes, size_t(game::LogoPart::Count), one_of<&M::logo>);
    add_all("models.menu_buttons", kMenuButtonObjects, kMenuButtonMeshes, size_t(game::MenuButton::Count), one_of<&M::menu_buttons>);
    v.push_back({"models.border", 0, kBorderMesh, nullptr, mesh<&M::border>, 0});
    v.push_back({"models.background", 0, kBackgroundMesh, nullptr, mesh<&M::background>, 0});
    v.push_back({"models.ball_shadow", 0, kBallShadowMesh, nullptr, mesh<&M::ball_shadow>, 0});
    return v;
}
// 0 until the model is built: before that the program keeps other things in these variables.
uint32_t object_at(const ModelPlace& p) {
    const uint32_t object = p.object ? original<uint32_t>(p.object) : 0;
    return object && guest::ref<ModelObject>(object).corners == object + sizeof(ModelObject) ? object : 0;
}
uint32_t list_at(const ModelPlace& p) {
    if (p.object) { const uint32_t object = object_at(p); return object ? guest::ref<ModelObject>(object).mesh : 0; }
    return is_built(p.mesh) ? guest_address(p.mesh) : 0;
}

std::vector<engine::Polygon> polygons_at(uint32_t list) {
    std::vector<engine::Polygon> out;
    const uint32_t* p = guest::ptr<uint32_t>(list + 4 + guest::ref<uint32_t>(list) * uint32_t(sizeof(engine::LitVertex)));
    for (uint32_t corners; (corners = *p++) == 3 || corners == 4; p += corners) {
        engine::Polygon polygon;
        polygon.count = uint8_t(corners);
        for (uint32_t i = 0; i < corners; ++i) polygon.corners[i] = uint16_t(p[i] / kWorkVertex);
        out.push_back(polygon);
    }
    return out;
}
template <class T> void copy(std::vector<T>& to, uint32_t from, uint32_t count) {
    to.resize(count);
    if (count) std::memcpy(to.data(), guest::ptr(from), count * sizeof(T));
}
template <class T> void compare_floats(const std::string& name, std::span<const char* const> parts, const std::vector<T>& ours, uint32_t theirs, uint32_t count, Differences& out, size_t limit) {
    if (ours.size() != count) { out.push_back({name + ".size()", std::to_string(ours.size()), std::to_string(count)}); return; }
    if (!count || !std::memcmp(ours.data(), guest::ptr(theirs), count * sizeof(T))) return;
    const float *a = reinterpret_cast<const float*>(ours.data()), *b = guest::ptr<float>(theirs);
    for (size_t i = 0; i < count * parts.size() && out.size() < limit; ++i)
        if (std::memcmp(a + i, b + i, 4)) out.push_back({std::format("{}[{}].{}", name, i / parts.size(), parts[i % parts.size()]), show(Kind::Number, a + i), show(Kind::Number, b + i)});
}
constexpr const char* kLitParts[] = {"position.x", "position.y", "position.z", "u", "v", "shade"};
constexpr const char* kCornerParts[] = {"position.x", "position.y", "position.z", "normal.x", "normal.y", "normal.z", "u", "v"};
} // namespace

std::span<const ModelPlace> model_places() { static const std::vector<ModelPlace> v = all_places(); return v; }
engine::Mesh& mesh_of(const ModelPlace& p, game::Models& m) { return p.plain ? *p.plain(m, p.index) : p.model(m, p.index)->mesh; }

void load_mesh(engine::Mesh& m, uint32_t list) {
    copy(m.vertices, list + 4, guest::ref<uint32_t>(list));
    if (m.polygons.empty()) m.polygons = polygons_at(list);
}
void load_model(engine::Model& m, uint32_t object) {
    const auto& o = guest::ref<ModelObject>(object);
    copy(m.corners, o.corners, o.vertex_count);
    if (o.turned) copy(m.turned, o.turned, o.vertex_count);
    if (o.mesh) load_mesh(m.mesh, o.mesh);
    const auto t = turns().find(object);
    m.pose = t == turns().end() ? engine::Model::Pose::AsBuilt : t->second.pose;
    m.matrix = t == turns().end() ? engine::Matrix{} : t->second.matrix;
}
void load_models(game::Models& m) {
    for (const ModelPlace& p : model_places()) {
        if (p.model) { if (const uint32_t object = object_at(p)) load_model(*p.model(m, p.index), object); }
        else if (const uint32_t list = list_at(p)) load_mesh(*p.plain(m, p.index), list);
    }
}

void compare_mesh(const std::string& name, const engine::Mesh& m, uint32_t list, Differences& out, bool whole, size_t limit) {
    compare_floats(name + ".vertices", kLitParts, m.vertices, list + 4, guest::ref<uint32_t>(list), out, limit);
    if (!whole || out.size() >= limit) return;
    const auto theirs = polygons_at(list);
    if (m.polygons.size() != theirs.size()) { out.push_back({name + ".polygons.size()", std::to_string(m.polygons.size()), std::to_string(theirs.size())}); return; }
    const auto text = [](const engine::Polygon& p) { std::string s; for (int i = 0; i < p.count; ++i) s += std::format("{} ", p.corners[size_t(i)]); return s; };
    for (size_t i = 0; i < theirs.size() && out.size() < limit; ++i)
        if (const std::string a = text(m.polygons[i]), b = text(theirs[i]); a != b) out.push_back({std::format("{}.polygons[{}]", name, i), a, b});
}
void compare_model(const std::string& name, const engine::Model& m, uint32_t object, Differences& out, bool whole, size_t limit) {
    const auto& o = guest::ref<ModelObject>(object);
    if (o.mesh) compare_mesh(name + ".mesh", m.mesh, o.mesh, out, whole, limit);
    if (whole && !m.turned.empty() && out.size() < limit) compare_floats(name + ".turned", kCornerParts, m.turned, o.turned, o.vertex_count, out, limit);
    if (whole && out.size() < limit) compare_floats(name + ".corners", kCornerParts, m.corners, o.corners, o.vertex_count, out, limit);
}
void compare_models(const game::Models& models, Differences& out, bool whole, size_t limit) {
    auto& m = const_cast<game::Models&>(models);        // the table hands out references for loading
    for (const ModelPlace& p : model_places()) {
        if (out.size() >= limit) return;
        if (p.model) { if (const uint32_t object = object_at(p)) compare_model(p.name, *p.model(m, p.index), object, out, whole, limit); }
        else if (const uint32_t list = list_at(p)) compare_mesh(p.name, *p.plain(m, p.index), list, out, whole, limit);
    }
}

std::string mesh_name(const game::Models& models, uint32_t id) {
    auto& m = const_cast<game::Models&>(models);
    for (const ModelPlace& p : model_places()) if (mesh_of(p, m).id == id) return p.name;
    return {};
}
bool is_built(uint32_t reference_address) {
    constexpr uint32_t kMostVertices = 512;             // of the meshes that are variables of the program
    const uint32_t vertices = original<uint32_t>(reference_address);
    return vertices && vertices <= kMostVertices;
}
std::string original_mesh_name(uint32_t list) {
    if (!list) return {};
    for (const ModelPlace& p : model_places()) if (list_at(p) == list) return p.name;
    return {};
}
engine::Model* model_of(game::Models& m, uint32_t object) {
    for (const ModelPlace& p : model_places()) if (p.model && object_at(p) == object) return p.model(m, p.index);
    return nullptr;
}

void watch_transform(uint32_t object, uint32_t matrix) { turns()[object] = {engine::Model::Pose::Transformed, guest::ref<engine::Matrix>(matrix)}; }
void watch_light(uint32_t object) { turns()[object] = {engine::Model::Pose::Turned, {}}; }
} // namespace airxonix::reference
