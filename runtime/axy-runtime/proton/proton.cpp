#include "proton/proton.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <unordered_map>
#include "core/log.h"
#include "gfx/recorder.h"
#include "win32/host.h"
#include "win32/render_state.h"

namespace axy::proton {
namespace {
using namespace guest;
using gfx::Vec3;
using gfx::WorldVertex;

EngineMap g_map;
Options g_options;
std::function<void(gfx::Frame&)> g_frame_hook;
struct Originals { addr start, render_end, render_object, render_squares, process_blk, process_particles, transform_object, full_lit, light_object, projection_setup; } g_original{};

struct Matrix { float r[9]; float scale; };                     // the guest's MATRIX: row vectors, uniform scale
static_assert(sizeof(Matrix) == 40);
struct SourceVertex { Vec3 pos, normal; float u, v; };          // PR_OBJECT source, 32 bytes
struct LitVertex { Vec3 pos; float u, v, light; };              // PR_OBJECT output and RenderSquares input, 24 bytes
struct Object { uint32_t vertices; addr source, output, pad; }; // followed by the arrays; polygons follow the output
struct ObjectState { Matrix matrix{{1, 0, 0, 0, 1, 0, 0, 0, 1}, 1}; bool transformed = false, full_lit = false; addr source = 0; };
std::unordered_map<addr, ObjectState> g_objects;                // by what RenderObject gets
bool g_inside = false;          // the engine draws on its own behalf: with Linkage::Internal those calls arrive here too
struct Inside { Inside() { g_inside = true; } ~Inside() { g_inside = false; } };
uint32_t caller_of(const Call& c) { return g_options.name_caller ? g_options.name_caller(c.r.eip) : c.r.eip; }
addr drawn_id(addr object) { return g_map.layout == ObjectLayout::List ? ref<addr>(object + 12) : object; }
struct StaticNormals { uint32_t vertices = 0; std::vector<Vec3> normals; Vec3 probe; };
std::unordered_map<addr, StaticNormals> g_static;

Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 normalized(Vec3 v) { const float l = std::sqrt(dot(v, v)); return l > 1e-20f ? Vec3{v.x / l, v.y / l, v.z / l} : Vec3{0, 1, 0}; }
Vec3 rotate(const Matrix& m, Vec3 v) {
    return {v.x * m.r[0] + v.y * m.r[3] + v.z * m.r[6], v.x * m.r[1] + v.y * m.r[4] + v.z * m.r[7], v.x * m.r[2] + v.y * m.r[5] + v.z * m.r[8]};
}

// The engine keeps its view as three rows of world-to-camera factors. Screen x/y are view x/y divided by depth.
gfx::Camera read_camera() {
    const float* v = ptr<float>(g_map.view);
    gfx::Camera c;
    c.right = {v[0], v[1], v[2]}; c.down = {v[3], v[4], v[5]}; c.forward = {v[6], v[7], v[8]};
    c.position = {v[9], v[10], v[11]};
    const float scale = ref<float>(g_map.scale);
    if (scale > 0) { c.tan_x = ref<float>(g_map.half_w) * g_map.projection_unit / scale; c.tan_y = ref<float>(g_map.half_h) * g_map.projection_unit / scale; }
    return c;
}
uint32_t camera_index(gfx::Frame& f) {
    const gfx::Camera c = read_camera();
    if (f.cameras.empty() || !(f.cameras.back() == c)) f.cameras.push_back(c);
    return uint32_t(f.cameras.size() - 1);
}
void common(gfx::WorldDraw& d, gfx::Frame& f, const Call& c) {
    d.camera = camera_index(f);
    d.caller = caller_of(c);
    const float* rgb = ptr<float>(g_map.rgb);
    d.rgb = {rgb[0] / 255, rgb[1] / 255, rgb[2] / 255};
    const float* l = ptr<float>(g_map.light_vector);
    const Vec3 toward{l[0], l[1], l[2]};
    // The first camera is the scene; interface objects after it are lit differently.
    if (d.camera == 0) f.light = {normalized(toward), std::sqrt(dot(toward, toward)), ref<float>(g_map.diffuse)};
}

// Smooth normals for meshes that carry none: average of the faces that share a position.
const std::vector<Vec3>& static_normals(addr object, std::span<const LitVertex> v, std::span<const uint32_t> triangles) {
    StaticNormals& s = g_static[object];
    if (s.vertices == v.size() && s.probe == v.front().pos) return s.normals;
    s.vertices = uint32_t(v.size()); s.probe = v.front().pos;
    s.normals.assign(v.size(), {});
    struct Key { int x, y, z; bool operator==(const Key&) const = default; };
    struct Hash { size_t operator()(const Key& k) const { return size_t(k.x) * 73856093u ^ size_t(k.y) * 19349663u ^ size_t(k.z) * 83492791u; } };
    std::unordered_map<Key, Vec3, Hash> sum;
    const auto key = [&](uint32_t i) { return Key{int(std::lround(v[i].pos.x * 1e5f)), int(std::lround(v[i].pos.y * 1e5f)), int(std::lround(v[i].pos.z * 1e5f))}; };
    for (size_t t = 0; t + 2 < triangles.size(); t += 3) {
        const Vec3 a = v[triangles[t]].pos, b = v[triangles[t + 1]].pos, c = v[triangles[t + 2]].pos;
        const Vec3 n = cross(b - a, c - a);                     // area weighted
        for (int k = 0; k < 3; ++k) { Vec3& x = sum[key(triangles[t + size_t(k)])]; x = x + n; }
    }
    for (uint32_t i = 0; i < v.size(); ++i) s.normals[i] = normalized(sum[key(i)]);
    return s.normals;
}

// Polygon list: vertex count, then byte offsets into the engine's 44-byte work vertices, ended by a zero count.
void append_polygons(gfx::Frame& f, const uint32_t* p, uint32_t vertices) {
    for (uint32_t n; (n = *p++) != 0; p += n) {
        if (n < 3 || n > 64) return;                            // not a polygon list
        for (uint32_t k = 2; k < n; ++k)
            for (const uint32_t i : {p[0] / 44, p[k - 1] / 44, p[k] / 44}) f.world_indices.push_back(i < vertices ? i : 0);
    }
}
void capture_object(gfx::WorldDraw& d, gfx::Frame& f, addr object) {
    const auto state = g_objects.find(object);
    const Object o = g_map.layout == ObjectLayout::Header ? ref<Object>(object)
                   : Object{ref<uint32_t>(object), state != g_objects.end() ? state->second.source : 0, object + 4, 0};
    if (!o.vertices || o.vertices > 20000) return;
    const auto* out = ptr<LitVertex>(o.output);
    append_polygons(f, ptr<uint32_t>(o.output + o.vertices * sizeof(LitVertex)), o.vertices);
    const std::span<const uint32_t> triangles(f.world_indices.begin() + d.first_index, f.world_indices.end());
    const bool rotated = o.source && state != g_objects.end() && state->second.transformed;
    d.lit = !(state != g_objects.end() && state->second.full_lit);
    const std::vector<Vec3>* fixed = rotated ? nullptr : &static_normals(object, {out, o.vertices}, triangles);
    f.world_vertices.reserve(f.world_vertices.size() + o.vertices);
    for (uint32_t i = 0; i < o.vertices; ++i) {
        const Vec3 n = rotated ? rotate(state->second.matrix, ptr<SourceVertex>(o.source)[i].normal) : (*fixed)[i];
        f.world_vertices.push_back({out[i].pos, out[i].light, n, out[i].u, out[i].v});
    }
    d.vertex_count = o.vertices;
    d.index_count = uint32_t(f.world_indices.size()) - d.first_index;
}

Vec3 vec3_args(const uint32_t* a) { return {std::bit_cast<float>(a[0]), std::bit_cast<float>(a[1]), std::bit_cast<float>(a[2])}; }

void on_render_object(Call& c) {
    if (g_inside) { c.r.eax = call(g_original.render_object, {c.args[0], c.args[1], c.args[2], c.args[3]}); return; }
    auto& rec = gfx::recorder();
    gfx::Frame& f = rec.frame();
    float at[3];
    std::memcpy(at, c.args + 1, 12);
    uint32_t moved[3]{c.args[1], c.args[2], c.args[3]};
    if (g_options.adjust && g_options.adjust(caller_of(c), c.args[0], at)) std::memcpy(moved, at, 12);
    if (g_options.capture_world) {
        gfx::WorldDraw& d = rec.begin_world(gfx::Kind::Object, c.args[0], win32::render_state());
        common(d, f, c);
        d.origin = vec3_args(moved);
        capture_object(d, f, c.args[0]);
    }
    c.r.eax = call(g_original.render_object, {c.args[0], moved[0], moved[1], moved[2]});
    rec.end_world();
}
void on_process_blk(Call& c) { // billboard glow whose mesh the engine builds inside
    auto& rec = gfx::recorder();
    gfx::Frame& f = rec.frame();
    const size_t at = f.world_draws.size();
    rec.begin_world(gfx::Kind::Object, g_map.blk_object, win32::render_state());
    { const Inside inside; c.r.eax = call(g_original.process_blk, {c.args[0], c.args[1], c.args[2], c.args[3]}); }
    gfx::WorldDraw& d = f.world_draws[at];
    common(d, f, c);
    d.origin = vec3_args(c.args);
    capture_object(d, f, g_map.blk_object);
    d.lit = false;
    rec.end_world();
}
void on_render_squares(Call& c) { // (vertices, x, y, z, count): independent quads
    auto& rec = gfx::recorder();
    gfx::Frame& f = rec.frame();
    const uint32_t n = c.args[4] & ~3u;
    gfx::WorldDraw& d = rec.begin_world(gfx::Kind::Squares, c.args[0], win32::render_state());
    common(d, f, c);
    d.origin = vec3_args(c.args + 1);
    const auto* v = ptr<LitVertex>(c.args[0]);
    for (uint32_t i = 0; i < n; i += 4) {
        const Vec3 normal = normalized(cross(v[i + 1].pos - v[i].pos, v[i + 2].pos - v[i].pos));
        for (uint32_t k = 0; k < 4; ++k) f.world_vertices.push_back({v[i + k].pos, v[i + k].light, normal, v[i + k].u, v[i + k].v});
        for (const uint32_t k : {0, 1, 2, 0, 2, 3}) f.world_indices.push_back(i + k);
    }
    d.vertex_count = n; d.index_count = n / 4 * 6;
    c.r.eax = call(g_original.render_squares, {c.args[0], c.args[1], c.args[2], c.args[3], c.args[4]});
    rec.end_world();
}
struct ParticleType { float size, pad, u0, u1, v0, v1; uint32_t unused[2], color; }; // at EngineMap::particle
void on_particles(Call& c) { // (points of 24 bytes, count)
    auto& rec = gfx::recorder();
    gfx::Frame& f = rec.frame();
    gfx::WorldDraw& d = rec.begin_world(gfx::Kind::Particles, c.args[0], win32::render_state());
    common(d, f, c);
    const auto& t = ref<ParticleType>(g_map.particle);
    d.size = t.size / std::max(ref<float>(g_map.scale), 1e-6f); d.u0 = t.u0; d.u1 = t.u1; d.v0 = t.v0; d.v1 = t.v1; d.lit = false;
    d.rgb = {float(t.color >> 16 & 255) / 255, float(t.color >> 8 & 255) / 255, float(t.color & 255) / 255};
    const uint32_t n = std::min(c.args[1], 4096u);
    for (uint32_t i = 0; i < n; ++i) f.world_vertices.push_back({ref<Vec3>(c.args[0] + i * 24), 1, {0, 1, 0}, 0, 0});
    d.vertex_count = n;
    c.r.eax = call(g_original.process_particles, {c.args[0], c.args[1]});
    rec.end_world();
}
void on_transform(Call& c) {
    ObjectState& s = g_objects[drawn_id(c.args[0])];
    s.matrix = ref<Matrix>(c.args[1]); s.transformed = true; s.full_lit = false; s.source = ref<addr>(c.args[0] + 4);
    c.r.eax = call(g_original.transform_object, {c.args[0], c.args[1]});
}
void on_light_object(Call& c) {
    ObjectState& s = g_objects[drawn_id(c.args[0])];
    s.matrix = ObjectState{}.matrix; s.transformed = true; s.full_lit = false; s.source = ref<addr>(c.args[0] + 8);
    c.r.eax = call(g_original.light_object, {c.args[0]});
}
void on_full_lit(Call& c) { g_objects[c.args[0]].full_lit = true; c.r.eax = call(g_original.full_lit, {c.args[0]}); }

// The engine projects with a fixed 90 degree horizontal view. Wider pictures keep the 4:3 height and see more at the sides.
void widen_view() {
    const int h = int(ref<uint32_t>(g_map.y_res));
    const int w = int(std::lround(h * g_options.aspect)) & ~1;
    if (w <= int(ref<uint32_t>(g_map.x_res))) return;
    ref<uint32_t>(g_map.x_res) = uint32_t(w);
    const float half_w = float(w / 2), half_h = float(h / 2), focal = half_h / 0.75f;
    ref<float>(g_map.scale) = focal * g_map.projection_unit;
    ref<float>(g_map.half_w) = half_w; ref<float>(g_map.half_h) = half_h;
    float* clip = ptr<float>(g_map.projection);
    clip[0] = -(half_w - 1) / focal; clip[1] = (half_w - 1) / focal; clip[2] = -(half_h - 1) / focal; clip[3] = (half_h - 1) / focal;
    if (g_map.particle_limits) ref<float>(g_map.particle_limits) = float(w - 3);
    win32::set_screen_size(w, h);
    log::info(log::Cat::Renderer, "wide view: {}x{}", w, h);
}
void on_start(Call& c) {
    c.r.eax = call(g_original.start, {c.args[0]});
    if (c.r.eax) widen_view();
}
void on_projection_setup(Call& c) {
    c.r.eax = call(g_original.projection_setup, {c.args[0], c.args[1]});
    widen_view();
}
void on_render_end(Call& c) {
    if (g_frame_hook) g_frame_hook(gfx::recorder().frame());
    c.r.eax = call(g_original.render_end, {});
}
// The engine covers the picture's outermost two pixels with black lines to hide its clipping; nothing is clipped there now.
void no_border(Call&) {}
StartSettings g_start;
} // namespace

EngineMap map_v206_dll(addr b) {
    EngineMap m;
    m.start = {b + 0x67e0}; m.render_end = {b + 0x5d50}; m.render_object = {b + 0xbba0}; m.render_squares = {b + 0xca30}; m.process_blk = {b + 0x5230};
    m.process_particles = {b + 0xd980}; m.transform_object = {b + 0xba30}; m.full_lit = {b + 0xbb70}; m.set_camera = b + 0xb790; m.border = b + 0x5aa0;
    m.x_res = b + 0x3f574; m.y_res = b + 0x3f670;
    m.view = b + 0x12af20; m.projection = b + 0x12af10; m.scale = b + 0x12af58; m.half_w = b + 0x12af84; m.half_h = b + 0x12af88;
    m.rgb = b + 0x12af64; m.light_vector = b + 0x12d030; m.diffuse = b + 0x12d040; m.particle = b + 0x2d0dc; m.particle_limits = b + 0x2d104; m.blk_object = b + 0x31de8;
    return m;
}

void install(const EngineMap& map, const Options& options, Linkage linkage) {
    g_map = map; g_options = options;
    struct Entry { Function EngineMap::* function; const char* symbol; Handler handler; addr Originals::* original; };
    std::vector<Entry> entries{
        {&EngineMap::start, "?ProtonStart@@YAHPAUGAME_PARAMETRS@@@Z", on_start, &Originals::start},
        {&EngineMap::projection_setup, "projection_setup", on_projection_setup, &Originals::projection_setup},
        {&EngineMap::render_end, "?RenderEnd@@YAHXZ", on_render_end, &Originals::render_end},
        {&EngineMap::render_object, "?RenderObject@@YAXPAUPR_OBJECT@@MMM@Z", on_render_object, &Originals::render_object},
    };
    if (options.capture_world) entries.insert(entries.end(), {
        {&EngineMap::render_squares, "?RenderSquares@@YAXPAUPR_TLVERTEX@@MMMK@Z", on_render_squares, &Originals::render_squares},
        {&EngineMap::process_blk, "?ProcessBlk@@YAXMMMM@Z", on_process_blk, &Originals::process_blk},
        {&EngineMap::process_particles, "?ProcessParticular@@YAXPAXK@Z", on_particles, &Originals::process_particles},
        {&EngineMap::transform_object, "?TransformObject@@YAXPAUPR_OBJECT@@PAUMATRIX@@@Z", on_transform, &Originals::transform_object},
        {&EngineMap::light_object, "light_object", on_light_object, &Originals::light_object},
        {&EngineMap::full_lit, "?FullLitObject@@YAXPAUPR_OBJECT@@@Z", on_full_lit, &Originals::full_lit},
    });
    for (const Entry& e : entries) {
        const Function function = map.*e.function;
        if (!function) continue;
        if (linkage == Linkage::Imported) {
            g_original.*e.original = function;
            export_symbol("proton", e.symbol, make_thunk(e.symbol, e.handler, 0));
        } else if (function.prologue < 5) log::error(log::Cat::Compat, "{} is not hooked: its prologue length is unknown", e.symbol);
        else g_original.*e.original = hook(function, e.symbol, e.handler, 0, function.prologue);
    }
    if (map.border) {
        const uint8_t expected[] = {ref<uint8_t>(map.border)}, ret[] = {0xc3};
        make_thunk("border", no_border, 0);
        patch(map.border, expected, ret);
    }
}
void set_frame_hook(std::function<void(gfx::Frame&)> f) { g_frame_hook = std::move(f); }

void set_start_settings(const StartSettings& s) { g_start = s; }

namespace { struct { bool wanted = false; std::string name, code; RegistrationResult result = RegistrationResult::NotAsked; } g_registration; }
void request_registration(std::string name, std::string code) { g_registration = {true, std::move(name), std::move(code), RegistrationResult::NotAsked}; }
RegistrationResult registration_result() { return g_registration.result; }

void answer_dialog(win32::Dialog& d) {
    if (d.name.starts_with("DLG") && g_registration.wanted) {
        d.command(0x3ea, 0);                                      // opens REG_DIALOG, handled below
        d.command(2, 0);
        return;
    }
    if (d.name == "REG_DIALOG" && g_registration.wanted) {
        d.controls[0x3f1].text = g_registration.name; d.controls[0x430].text = g_registration.code;
        d.command(1, 0);
        return;
    }
    if (d.name == "REG_OK") { g_registration.result = RegistrationResult::Accepted; d.command(1, 0); return; }
    if (d.name == "REG_FAULT") { if (g_registration.result != RegistrationResult::Accepted) g_registration.result = RegistrationResult::Refused; d.command(2, 0); return; }
    if (d.name.starts_with("DLG")) {                              // start dialog: 1 play, 2 leave, 0x3e8 settings, 0x3ea registration
        d.command(0x3e8, 0);
        d.command(1, 0);
        return;
    }
    if (d.name != "ENG_DIALOG") return;                           // everything else is declined
    enum : uint32_t { Modes = 0x3eb, HighQuality = 0x427, HighTextures = 0x428, Mipmaps = 0x429, Wait = 0x42a, Sound = 0x42b, Joystick = 0x42c };
    const std::string want = std::to_string(g_start.width) + "x" + std::to_string(g_start.height);
    if (auto& modes = d.controls[Modes]; !modes.items.empty()) {
        const auto it = std::ranges::find(modes.items, want);
        if (it != modes.items.end()) modes.selected = int(it - modes.items.begin());
        else log::warn(log::Cat::Compat, "the engine does not offer {}", want);
    }
    d.controls[HighQuality].checked = g_start.high_quality; d.controls[HighTextures].checked = true; d.controls[Mipmaps].checked = g_start.mipmaps;
    d.controls[Wait].checked = false; d.controls[Sound].checked = g_start.sound; d.controls[Joystick].checked = g_start.joystick;
    d.command(Modes, 1);                                          // CBN_SELCHANGE
    d.command(1, 0);
}
} // namespace axy::proton
