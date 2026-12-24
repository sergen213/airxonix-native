#include "reference/canvas_stream.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <format>
#include <map>
#include <optional>
#include <unordered_map>
#include "engine/panel.h"
#include "engine/text.h"
#include "reference/adapter.h"
#include "guest/guest.h"
#include "reference/watch.h"

namespace airxonix::reference {
namespace {
namespace guest = axy::guest;
using axy::gfx::Frame;
using engine::LitVertex;
using engine::Mesh;
using engine::Model;
using engine::ModelVertex;
using engine::Page;
using engine::Vector;
using guest::addr;

// The original's variables and tables.
constexpr uint32_t kBrightness = 0x535c20, kGlintMesh = 0x4404c8, kNumberMesh = 0x53d268, kFindPicture = 0x409a40;
constexpr uint32_t kWorkVertexSize = 44;
constexpr float kNormalTolerance = 1e-6f;                // the recorder multiplies in another order

struct PictureEntry { uint32_t tag; addr pixels; int32_t width, height; };
struct PicturePlacement { uint32_t tag, page, x, y; };
struct OriginalModel { uint32_t corners; addr model_vertices, turned_vertices, mesh; };
struct NumberRequest { uint32_t value; int digits; float width, height, shade; };

struct Shadow {
    engine::Canvas canvas;
    engine::TextScreen text;
    engine::Panel panel;
    engine::TexturePages textures;
    std::unordered_map<addr, Model> models;             // by the address of the drawn list
    std::unordered_map<addr, uint32_t> ids;             // of what is drawn without being a mesh of ours
    std::map<std::pair<uint32_t, uint64_t>, uint64_t> same_textures; // version of ours that has the same pixels
    std::optional<NumberRequest> number;
    CanvasReport report;
};
Shadow* g_shadow = nullptr;

uint64_t g_differences = 0;

void differ(std::string text) {
    ++g_differences;
    auto& list = g_shadow->report.differences;
    if (list.size() < 100) list.push_back(std::format("picture {}: {}", g_shadow->report.pictures, text));
}

// ---- the arguments of a call ----
struct Arguments {
    const uint32_t* next;
    template <class T> T take() { return std::bit_cast<T>(*next++); }
    operator float() { return take<float>(); }
    operator int() { return take<int>(); }
    operator uint32_t() { return take<uint32_t>(); }
    Vector vector() { const float x = *this, y = *this, z = *this; return {x, y, z}; }
};
uint32_t id_of(addr source) { return g_shadow->ids.try_emplace(source, Mesh::new_id()).first->second; }

void read_mesh(Mesh& mesh, addr list) {
    const auto count = guest::ref<uint32_t>(list);
    const auto* vertices = guest::ptr<LitVertex>(list + 4);
    mesh.vertices.assign(vertices, vertices + count);
    mesh.polygons.clear();
    for (const auto* p = guest::ptr<uint32_t>(list + 4 + count * uint32_t(sizeof(LitVertex))); *p; p += *p + 1) {
        engine::Polygon& polygon = mesh.polygons.emplace_back();
        polygon.count = uint8_t(*p);
        for (uint32_t i = 0; i < *p && i < 4; ++i) polygon.corners[i] = uint16_t(p[i + 1] / kWorkVertexSize);
        if (*p > 4) differ(std::format("a polygon with {} corners", *p));
    }
    g_shadow->ids[list] = mesh.id;
}
void compare_number_mesh(const Mesh& theirs) {
    const NumberRequest n = *std::exchange(g_shadow->number, std::nullopt);
    const Mesh ours = g_shadow->panel.number_mesh(n.value, n.digits, n.width, n.height, n.shade);
    const size_t used = size_t(n.digits) * 4;           // the corners behind them keep what an earlier number left
    ++g_shadow->report.number_meshes;
    if (ours.vertices.size() != theirs.vertices.size() || std::memcmp(ours.vertices.data(), theirs.vertices.data(), used * sizeof(LitVertex))) differ("corners of the level number");
    bool same = ours.polygons.size() == theirs.polygons.size();
    for (size_t i = 0; same && i < ours.polygons.size(); ++i) same = ours.polygons[i].count == theirs.polygons[i].count && ours.polygons[i].corners == theirs.polygons[i].corners;
    if (!same) differ("polygons of the level number");
}

// ---- what is repeated -----------------------------------------------------------------------------------------------
void set_colour(Arguments a, uint32_t) {
    g_shadow->canvas.brightness = guest::ref<float>(guest_address(kBrightness));
    const Vector rgb = a.vector();
    g_shadow->canvas.set_colour(rgb.x, rgb.y, rgb.z);
}
void save_colour(Arguments, uint32_t) { g_shadow->canvas.save_colour(); }
void restore_colour(Arguments, uint32_t) { g_shadow->canvas.restore_colour(); }
void set_camera(Arguments a, uint32_t) { const Vector at = a.vector(); const int yaw = a, pitch = a, roll = a; g_shadow->canvas.set_camera(at, yaw, pitch, roll); }
void create_light(Arguments a, uint32_t) { const float yaw = a, pitch = a, strength = a, ambient = a; g_shadow->canvas.set_light(engine::make_light(yaw, pitch, strength, ambient)); }
void set_page(Arguments a, uint32_t) { g_shadow->canvas.set_page(Page(uint32_t(a))); }
void set_depth_test(Arguments a, uint32_t) { g_shadow->canvas.set_depth_test(uint32_t(a) != 0); }
void set_additive(Arguments a, uint32_t) { g_shadow->canvas.set_additive(uint32_t(a) != 0); }
void clear(Arguments, uint32_t) { g_shadow->canvas.clear(); }

void transform_object(Arguments a, uint32_t) {
    const auto& object = guest::ref<OriginalModel>(uint32_t(a));
    Model& model = g_shadow->models[object.mesh];
    const auto* corners = guest::ptr<ModelVertex>(object.model_vertices);
    if (model.corners.size() != object.corners) model.corners.assign(corners, corners + object.corners);
    model.matrix = guest::ref<engine::Matrix>(uint32_t(a));
    model.pose = Model::Pose::Transformed;
}
void light_object(Arguments a, uint32_t) {
    const auto& object = guest::ref<OriginalModel>(uint32_t(a));
    Model& model = g_shadow->models[object.mesh];
    const auto* turned = guest::ptr<ModelVertex>(object.turned_vertices);
    model.turned.assign(turned, turned + object.corners);
    model.pose = Model::Pose::Turned;
}
void render_object(Arguments a, uint32_t caller) {
    const addr list = a;
    if (list == guest_address(kGlintMesh)) return;      // from ProcessBlk
    Model& model = g_shadow->models[list];
    read_mesh(model.mesh, list);
    if (g_shadow->number && list == guest_address(kNumberMesh)) compare_number_mesh(model.mesh);
    ++g_shadow->report.objects;
    g_shadow->canvas.draw(caller, model, a.vector());
}
void render_squares(Arguments a, uint32_t caller) {
    const addr vertices = a;
    const Vector at = a.vector();
    const uint32_t count = a;
    ++g_shadow->report.squares;
    g_shadow->canvas.draw_squares(caller, id_of(vertices), {guest::ptr<LitVertex>(vertices), count}, at);
}
void set_particle_style(Arguments a, uint32_t) { const float u = a, v = a, size = a, screen_size = a; g_shadow->canvas.set_particle_style({u, v, size, screen_size, a}); }
void draw_particles(Arguments a, uint32_t caller) {
    const addr particles = a;
    const uint32_t count = a;
    ++g_shadow->report.particles;
    g_shadow->canvas.draw_particles(caller, id_of(particles), {guest::ptr<engine::Particle>(particles), count}, lost_particles(caller));
}
void prepare_glint(Arguments a, uint32_t) { const float yaw = a, pitch = a, u = a, v = a; g_shadow->canvas.prepare_glint(yaw, pitch, u, v); }
void set_glint_camera(Arguments a, uint32_t) { g_shadow->canvas.set_glint_camera(a.vector()); }
void draw_glint(Arguments a, uint32_t caller) { const Vector at = a.vector(); ++g_shadow->report.glints; g_shadow->canvas.draw_glint(caller, at, a); }
void draw_backdrop(Arguments a, uint32_t caller) {
    const float u = a, v = a, width = a, height = a;
    ++g_shadow->report.backdrops;
    g_shadow->canvas.draw_backdrop(caller, u, v, width, height, a);
}

void set_up_text(Arguments a, uint32_t) {               // InitTextCoordinates; the grid follows with the size of the screen
    a.next += 6;
    const int columns = a, rows = a;
    g_shadow->text.set_up({columns, rows, rows == 14}, g_shadow->canvas.width(), g_shadow->canvas.height());
}
void clear_text(Arguments a, uint32_t) { g_shadow->text.clear(a); }
void print_text(Arguments a, uint32_t) {
    const auto* text = guest::ptr<char>(uint32_t(a));
    const uint32_t length = a, colour = a;
    const int column = a, row = a;
    g_shadow->text.print({text, length}, colour, column, row);
}
void set_text_colour(Arguments a, uint32_t) { const uint32_t colour = a; const int column = a, row = a; g_shadow->text.set_colour(colour, column, row); }
void set_row_colour(Arguments a, uint32_t) { const uint32_t colour = a; g_shadow->text.set_row_colour(colour, a); }
void draw_text(Arguments a, uint32_t) {
    const auto* theirs = guest::ptr<uint32_t>(uint32_t(a));
    auto& cells = g_shadow->text.cells;
    ++g_shadow->report.texts;
    for (size_t i = 0; i < cells.size(); ++i)
        if (cells[i] != theirs[i]) { differ(std::format("text cell {}: {:08x} instead of {:08x}", i, cells[i], theirs[i])); cells[i] = theirs[i]; }
    g_shadow->text.draw(g_shadow->canvas, a);
}

void set_up_panel(Arguments a, uint32_t) { const float left = a, right = a, top = a, bottom = a, advance = a, height = a; g_shadow->panel.set_up({left, right, top, bottom, advance, height}); }
void add_panel_picture(Arguments a, uint32_t) {
    const float x = a, y = a, width = a, height = a, u = a, v = a, texture_width = a, texture_height = a;
    g_shadow->panel.add_picture({x, y, width, height, u, v, texture_width, texture_height});
}
void clear_counters(Arguments, uint32_t) { g_shadow->panel.clear_counters(); }
void add_counter(Arguments a, uint32_t) { const uint32_t value = a; const int digits = a; const float x = a, y = a; g_shadow->panel.add_counter(value, digits, x, y, a); }
void draw_panel(Arguments, uint32_t) { ++g_shadow->report.panels; g_shadow->panel.draw(g_shadow->canvas); }
void build_number(Arguments a, uint32_t) { const uint32_t value = a; const int digits = a; const float width = a, height = a, shade = a; g_shadow->number = {value, digits, width, height, shade}; }

void load_pictures(Arguments a, uint32_t) {
    for (const auto* p = guest::ptr<PicturePlacement>(uint32_t(a)); p->tag; ++p) {
        const addr entry = guest::call(guest_address(kFindPicture), {p->tag});
        if (!entry) continue;
        const auto& picture = guest::ref<PictureEntry>(entry);
        const auto* pixels = guest::ptr<uint16_t>(picture.pixels);
        if (p->page == uint32_t(Page::Characters) && g_shadow->textures.published().size() <= p->page) g_shadow->textures.set_size(Page::Characters, 256, 256);
        g_shadow->textures.paste(Page(p->page), int(p->x), int(p->y), {picture.width, picture.height, {pixels, size_t(picture.width) * size_t(picture.height)}});
    }
    // UploadTextures cannot be watched itself, but the game calls it after every list of pictures.
    ++g_shadow->report.uploads;
    g_shadow->textures.publish();
    g_shadow->canvas.set_textures(g_shadow->textures);
}

// ---- hooks ----------------------------------------------------------------------------------------------------------
// The handler goes on into the original as if it had never been there, so that the hooks behind it see the real caller.
template <uint32_t Function, void (*Repeat)(Arguments, uint32_t caller)> struct Watch {
    static inline addr original = 0;
    static void handler(guest::Call& c) {
        Repeat({c.args}, reference_address(c.r.eip));
        c.r.esp -= 4;
        guest::ref<uint32_t>(c.r.esp) = c.r.eip;
        c.r.eip = original;
    }
    static void install(const char* name) {
        original = hook_original(Function, name, handler);
        if (!original) differ(std::format("{} cannot be watched", name));
    }
};

// ---- comparison -----------------------------------------------------------------------------------------------------
template <class T> bool same_bytes(const T& a, const T& b) { return !std::memcmp(&a, &b, sizeof(T)); }
template <class T> bool compare_lists(const char* what, const std::vector<T>& ours, const std::vector<T>& theirs, auto&& same, auto&& show) {
    if (ours.size() != theirs.size()) { differ(std::format("{} {} instead of {}", ours.size(), what, theirs.size())); return false; }
    for (size_t i = 0; i < ours.size(); ++i)
        if (!same(ours[i], theirs[i])) { differ(std::format("{} {}: {} instead of {}", what, i, show(ours[i]), show(theirs[i]))); return false; }
    return true;
}
bool same_texture(const Frame& ours, uint8_t our_slot, const Frame& theirs, uint8_t their_slot) {
    if (our_slot >= ours.textures.size() || their_slot >= theirs.textures.size()) return our_slot >= ours.textures.size() && their_slot >= theirs.textures.size();
    const auto &a = ours.textures[our_slot], &b = theirs.textures[their_slot];
    uint64_t& known = g_shadow->same_textures[{b.id, b.version}];
    if (known == a.version) return true;
    if (a.width != b.width || a.height != b.height) { differ(std::format("page of {} x {} instead of {} x {}", a.width, a.height, b.width, b.height)); return false; }
    if (const auto [mine, other] = std::ranges::mismatch(*a.rgba, *b.rgba); mine != a.rgba->end()) {
        const auto pixel = mine - a.rgba->begin();
        differ(std::format("pixel {}, {} of page {}: {:08x} instead of {:08x}", pixel % a.width, pixel / a.width, a.id - 1, *mine, *other));
        return false;
    }
    known = a.version;
    return true;
}
bool same_vector(Vector a, Vector b) { return a == b; }
std::string show(Vector v) { return std::format("({}, {}, {})", v.x, v.y, v.z); }
std::string show(const axy::gfx::State& s) { return std::format("[page {} blend {} depth {}]", s.texture, s.blend, s.z_func); }
} // namespace

void watch_canvas(const engine::Canvas::Shape& shape) {
    g_shadow = new Shadow{.canvas = engine::Canvas(shape), .text = {}, .panel = {}, .textures = {}, .models = {}, .ids = {}, .same_textures = {}, .number = {}, .report = {}};
    Watch<0x40bd10, set_colour>::install("SetRGB");
    Watch<0x40bd40, save_colour>::install("SaveRGB");
    Watch<0x40bd70, restore_colour>::install("RestoreRGB");
    Watch<0x40bda0, set_camera>::install("SetCamera");
    Watch<0x40ded0, create_light>::install("CreateLight");
    Watch<0x4056b0, set_page>::install("SetTexture");
    Watch<0x4056e0, set_depth_test>::install("SetZFunc");
    Watch<0x405720, set_additive>::install("SetBlend");
    Watch<0x405b70, clear>::install("Clear");
    Watch<0x401610, transform_object>::install("TransformObject");
    Watch<0x401570, light_object>::install("LightObject");
    Watch<0x40bea0, render_object>::install("RenderObject");
    Watch<0x40cd30, render_squares>::install("RenderSquares");
    Watch<0x40dc20, set_particle_style>::install("SetParticularType");
    Watch<0x40dc70, draw_particles>::install("ProcessParticular");
    Watch<0x405060, prepare_glint>::install("SetBlkSource");
    Watch<0x405270, set_glint_camera>::install("SetBlkCamPos");
    Watch<0x405290, draw_glint>::install("ProcessBlk");
    Watch<0x40df20, draw_backdrop>::install("ProcessFon");
    Watch<0x40b6f0, set_up_text>::install("InitTextCoordinates");
    Watch<0x40b9d0, clear_text>::install("TextCls");
    Watch<0x40bb30, print_text>::install("TextPrint");
    Watch<0x40bbc0, set_text_colour>::install("TextSetColor");
    Watch<0x40bb80, set_row_colour>::install("TextSetStrColor");
    Watch<0x40b8e0, draw_text>::install("DrawTextLayer");
    Watch<0x40e110, set_up_panel>::install("InitInfPanel");
    Watch<0x40e290, add_panel_picture>::install("AddInfPicture");
    Watch<0x40e280, clear_counters>::install("InitInfCounters");
    Watch<0x40e3e0, add_counter>::install("AddInfCounter");
    Watch<0x40e4b0, draw_panel>::install("ShowInfPanel");
    Watch<0x40e590, build_number>::install("BuildNumberObject");
    Watch<0x4055b0, load_pictures>::install("LoadTextureImages");
}

void compare_canvas_picture(const Frame& theirs) {
    if (!g_shadow) return;
    CanvasReport& report = g_shadow->report;
    g_shadow->canvas.begin_picture();
    const auto picture = g_shadow->canvas.end_picture();
    const Frame& ours = *picture;
    ++report.pictures;
    const uint64_t differences_before = g_differences;

    if (ours.width != theirs.width || ours.height != theirs.height) differ(std::format("size {} x {} instead of {} x {}", ours.width, ours.height, theirs.width, theirs.height));
    compare_lists("order items", ours.order, theirs.order, [](auto& a, auto& b) { return a.type == b.type && a.index == b.index; }, [](auto& i) { return std::format("{}:{}", int(i.type), i.index); });
    compare_lists("clears", ours.clears, theirs.clears, [](auto& a, auto& b) { return a.color == b.color && a.z == b.z && a.target == b.target && a.depth == b.depth; }, [](auto& c) { return std::format("{:x} {}", c.color, c.z); });
    compare_lists("exact draws", ours.tl_draws, theirs.tl_draws, [&](auto a, auto b) {
        if (!same_texture(ours, a.state.texture, theirs, b.state.texture)) return false;
        a.state.texture = b.state.texture;
        return a.first_vertex == b.first_vertex && a.vertex_count == b.vertex_count && a.first_index == b.first_index && a.index_count == b.index_count && a.state == b.state && a.world == b.world;
    }, [](auto& d) { return std::format("{} + {} vertices, {} + {} indices, world {}, {}", d.first_vertex, d.vertex_count, d.first_index, d.index_count, d.world, show(d.state)); });
    compare_lists("exact vertices", ours.tl_vertices, theirs.tl_vertices, [](auto& a, auto& b) { return same_bytes(a, b); },
                  [](auto& v) { return std::format("({}, {}, {}, {}) {:08x} ({}, {})", v.x, v.y, v.z, v.rhw, v.color, v.u, v.v); });
    compare_lists("exact indices", ours.tl_indices, theirs.tl_indices, std::equal_to{}, [](auto& i) { return std::to_string(i); });

    compare_lists("cameras", ours.cameras, theirs.cameras, std::equal_to{}, [](auto& c) { return std::format("{} forward {} tan {} {}", show(c.position), show(c.forward), c.tan_x, c.tan_y); });
    if (!ours.cameras.empty() && (!same_vector(ours.light.toward, theirs.light.toward) || ours.light.strength != theirs.light.strength || ours.light.ambient != theirs.light.ambient)) differ("light");
    compare_lists("world draws", ours.world_draws, theirs.world_draws, [&](auto& a, auto& b) {
        const auto id = g_shadow->ids.find(b.source);
        return a.kind == b.kind && same_texture(ours, a.state.texture, theirs, b.state.texture) && (id == g_shadow->ids.end() ? b.source == guest_address(kGlintMesh) : id->second == a.source) &&
               a.occurrence == b.occurrence && a.caller == b.caller && a.camera == b.camera && a.first_vertex == b.first_vertex && a.vertex_count == b.vertex_count && a.first_index == b.first_index &&
               a.index_count == b.index_count && a.origin == b.origin && a.rgb == b.rgb && a.lit == b.lit && a.size == b.size && a.u0 == b.u0 && a.v0 == b.v0 && a.u1 == b.u1 && a.v1 == b.v1;
    }, [](auto& d) { return std::format("{:x}#{} from {:x} camera {} vertices {} + {} at {} rgb {} lit {} size {}", d.source, d.occurrence, d.caller, d.camera, d.first_vertex, d.vertex_count, show(d.origin), show(d.rgb), d.lit, d.size); });
    if (compare_lists("world vertices", ours.world_vertices, theirs.world_vertices, [](auto& a, auto& b) { return a.pos == b.pos && a.light == b.light && a.u == b.u && a.v == b.v; },
                      [](auto& v) { return std::format("{} light {} ({}, {})", show(v.pos), v.light, v.u, v.v); }) && ours.world_draws.size() == theirs.world_draws.size())
        for (const auto& d : theirs.world_draws) {
            const auto id = g_shadow->models.find(d.source);
            const bool own_normals = d.kind != axy::gfx::Kind::Object || (id != g_shadow->models.end() && id->second.pose != Model::Pose::AsBuilt);
            for (uint32_t i = d.first_vertex; i < d.first_vertex + d.vertex_count; ++i) {
                const Vector a = ours.world_vertices[i].normal, b = theirs.world_vertices[i].normal;
                if (std::abs(a.x - b.x) < kNormalTolerance && std::abs(a.y - b.y) < kNormalTolerance && std::abs(a.z - b.z) < kNormalTolerance) continue;
                if (own_normals) { differ(std::format("normal {} of {:x}: {} instead of {}", i - d.first_vertex, d.source, show(a), show(b))); break; }
                ++report.other_normals;
            }
        }
    compare_lists("world indices", ours.world_indices, theirs.world_indices, std::equal_to{}, [](auto& i) { return std::to_string(i); });

    report.exact_vertices += theirs.tl_vertices.size();
    report.exact_indices += theirs.tl_indices.size();
    report.world_vertices += theirs.world_vertices.size();
    report.equal_pictures += g_differences == differences_before;
}
const CanvasReport& canvas_report() { static const CanvasReport none; return g_shadow ? g_shadow->report : none; }
} // namespace airxonix::reference
