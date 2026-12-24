#include "reference/picture.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <format>
#include <map>
#include "gfx/recorder.h"
#include "reference/draw_site_map.h"
#include "reference/model_map.h"
#include "win32/render_state.h"

namespace airxonix::reference {
using namespace axy::gfx;
namespace {
std::map<uint32_t, uint8_t>& pages() { static std::map<uint32_t, uint8_t> p; return p; }    // texture id -> page
constexpr float kNormalTolerance = 1e-4f;                                                   // normals are ours, the original has none here

struct Side {
    const Frame& frame;
    bool original;
    uint8_t page(uint8_t texture) const {
        if (!original || texture == kNoTexture) return texture;
        const auto p = pages().find(frame.textures[texture].id);
        return p == pages().end() ? 0xfe : p->second;
    }
    State state(State s) const { s.texture = page(s.texture); return s; }
};
// Triangles of finished screen coordinates that follow each other in one state.
struct Stroke {
    enum Type : uint8_t { Exact, World, Clear } type;
    State state;
    int32_t world = -1;                 // number of the world draw since the mark
    uint32_t index = 0;                 // of the world draw or clear in the frame
    std::vector<TlVertex> corners;      // three for each triangle
};
std::vector<Stroke> strokes(const Side& side, const PictureMark& from) {
    const Frame& f = side.frame;
    std::vector<Stroke> out;
    const auto add_exact = [&](const TlDraw& d) {
        const uint32_t first = std::max(d.first_index, uint32_t(from.exact_indices)), last = d.first_index + d.index_count;
        if (first >= last) return;
        const State state = side.state(d.state);
        const int32_t world = d.world < 0 ? -1 : d.world - int32_t(from.world_draws);
        if (out.empty() || out.back().type != Stroke::Exact || !(out.back().state == state) || out.back().world != world) out.push_back({Stroke::Exact, state, world, 0, {}});
        for (uint32_t i = first; i < last; ++i) out.back().corners.push_back(f.tl_vertices[d.first_vertex + f.tl_indices[i]]);
    };
    // The original's first triangles may have joined a draw that began before the mark.
    if (from.exact_draws && from.order && f.order[from.order - 1].type == OrderItem::Tl) add_exact(f.tl_draws[from.exact_draws - 1]);
    for (size_t i = from.order; i < f.order.size(); ++i) {
        const OrderItem& o = f.order[i];
        if (o.type == OrderItem::Tl) add_exact(f.tl_draws[o.index]);
        else out.push_back({o.type == OrderItem::World ? Stroke::World : Stroke::Clear, {}, -1, o.index, {}});
    }
    return out;
}

std::string text(const State& s) {
    return std::format("page {} {}{}{}", s.texture, s.z_func == 8 ? "always" : s.z_func == 4 ? "depth test" : std::format("depth function {}", s.z_func), s.blend ? " additive" : "",
                       s == State{.texture = s.texture, .blend = s.blend, .src_blend = 2, .dst_blend = 2, .z_func = s.z_func} ? "" : std::format(" (blend {}/{} z {}{} cull {} linear {})", s.src_blend, s.dst_blend, s.z_enable, s.z_write, s.cull, s.linear));
}
std::string text(Vec3 v) { return std::format("{} {} {} ({:08x} {:08x} {:08x})", v.x, v.y, v.z, std::bit_cast<uint32_t>(v.x), std::bit_cast<uint32_t>(v.y), std::bit_cast<uint32_t>(v.z)); }
std::string text(float v) { return reference::show(reference::Kind::Number, &v); }
std::string text(uint32_t v) { return std::to_string(v); }
std::string text(const TlVertex& v) { return std::format("{} {} {} rhw {} colour {:08x} uv {} {}", v.x, v.y, v.z, v.rhw, v.color, v.u, v.v); }
bool same(const auto& a, const auto& b) { return !std::memcmp(&a, &b, sizeof a); }
std::string kind_name(const Stroke& s) { return s.type == Stroke::Exact ? std::format("{} triangles", s.corners.size() / 3) : s.type == Stroke::World ? "object" : "clear"; }

class Comparison {
public:
    Comparison(const Frame& ours, const Frame& theirs, const PictureMark& from, const game::Models& models, Differences& out, const PictureChecks& checks, size_t limit)
        : ours_{ours, false}, theirs_{theirs, true}, models_(models), out_(out), checks_(checks), limit_(limit), a_(strokes(ours_, {})), b_(strokes(theirs_, from)) {}

    void run() {
        for (size_t i = 0; i < std::min(a_.size(), b_.size()) && out_.size() < limit_; ++i) {
            const Stroke &a = a_[i], &b = b_[i];
            const std::string name = std::format("draw {}{}", i, site_ == DrawSite::Unknown ? "" : std::format(" ({})", name_of(site_)));
            if (a.type != b.type) { add(name, kind_name(a), kind_name(b)); break; }     // everything after it is shifted
            if (a.type == Stroke::Clear) clear(name, ours_.frame.clears[a.index], theirs_.frame.clears[b.index]);
            else if (a.type == Stroke::World) world(std::format("draw {}", i), ours_.frame.world_draws[a.index], theirs_.frame.world_draws[b.index]);
            else exact(name, a, b);
        }
        if (a_.size() != b_.size()) add("number of draws", std::to_string(a_.size()), std::to_string(b_.size()));
    }
private:
    void add(std::string name, std::string ours, std::string theirs) { if (out_.size() < limit_) out_.push_back({"picture: " + std::move(name), std::move(ours), std::move(theirs)}); }
    void value(const std::string& name, const auto& a, const auto& b) { if (!same(a, b)) add(name, text(a), text(b)); }

    void clear(const std::string& name, const ClearOp& a, const ClearOp& b) {
        if (a.color != b.color || !same(a.z, b.z) || a.target != b.target || a.depth != b.depth)
            add(name + " clear", std::format("{:08x} {} {}{}", a.color, a.z, a.target, a.depth), std::format("{:08x} {} {}{}", b.color, b.z, b.target, b.depth));
    }
    void exact(const std::string& name, const Stroke& a, const Stroke& b) {
        if (!(a.state == b.state)) add(name + " state", text(a.state), text(b.state));
        if (a.world != b.world) add(name + " belongs to object", std::to_string(a.world), std::to_string(b.world));
        if (a.corners.size() != b.corners.size()) add(name + " triangles", std::to_string(a.corners.size() / 3), std::to_string(b.corners.size() / 3));
        for (size_t i = 0; i < std::min(a.corners.size(), b.corners.size()); ++i)
            if (!same(a.corners[i], b.corners[i])) { add(std::format("{} triangle {} corner {}", name, i / 3, i % 3), text(a.corners[i]), text(b.corners[i])); break; }
    }
    void world(const std::string& number, const WorldDraw& a, const WorldDraw& b) {
        const std::string mesh_a = mesh_name(models_, a.source), mesh_b = original_mesh_name(b.source);
        site_ = draw_site_of(b.caller, mesh_b == "models.burning_trail_post");
        const std::string name = std::format("{} ({})", number, name_of(site_));
        if (checks_.sites && DrawSite(a.caller) != site_) add(name + " site", std::string(name_of(DrawSite(a.caller))), std::format("{} {:#x}", name_of(site_), b.caller));
        if (checks_.meshes && a.kind == axy::gfx::Kind::Object && mesh_a != mesh_b) add(name + " mesh", mesh_a, mesh_b);
        if (a.kind != b.kind) add(name + " kind", std::to_string(int(a.kind)), std::to_string(int(b.kind)));
        if (const State x = ours_.state(a.state), y = theirs_.state(b.state); !(x == y)) add(name + " state", text(x), text(y));
        value(name + " origin", a.origin, b.origin);
        value(name + " rgb", a.rgb, b.rgb);
        if (a.lit != b.lit) add(name + " lit", a.lit ? "true" : "false", b.lit ? "true" : "false");
        value(name + " size", a.size, b.size); value(name + " u0", a.u0, b.u0); value(name + " v0", a.v0, b.v0); value(name + " u1", a.u1, b.u1); value(name + " v1", a.v1, b.v1);
        camera(name, ours_.frame.cameras[a.camera], theirs_.frame.cameras[b.camera]);
        vertices(name, a, b);
        value(name + " index count", a.index_count, b.index_count);
        for (uint32_t i = 0; i < std::min(a.index_count, b.index_count); ++i)
            if (const uint32_t x = ours_.frame.world_indices[a.first_index + i], y = theirs_.frame.world_indices[b.first_index + i]; x != y) { add(std::format("{} index {}", name, i), text(x), text(y)); break; }
    }
    void camera(const std::string& name, const Camera& a, const Camera& b) {
        value(name + " camera position", a.position, b.position); value(name + " camera right", a.right, b.right); value(name + " camera down", a.down, b.down);
        value(name + " camera forward", a.forward, b.forward); value(name + " camera tan_x", a.tan_x, b.tan_x); value(name + " camera tan_y", a.tan_y, b.tan_y);
    }
    void vertices(const std::string& name, const WorldDraw& a, const WorldDraw& b) {
        value(name + " vertex count", a.vertex_count, b.vertex_count);
        for (uint32_t i = 0; i < std::min(a.vertex_count, b.vertex_count); ++i) {
            const WorldVertex &x = ours_.frame.world_vertices[a.first_vertex + i], &y = theirs_.frame.world_vertices[b.first_vertex + i];
            const size_t before = out_.size();
            const std::string vertex = std::format("{} vertex {}", name, i);
            value(vertex + " position", x.pos, y.pos); value(vertex + " light", x.light, y.light); value(vertex + " u", x.u, y.u); value(vertex + " v", x.v, y.v);
            const auto far = [](float p, float q) { return !(std::fabs(p - q) <= kNormalTolerance); };
            if (checks_.normals && b.lit && (far(x.normal.x, y.normal.x) || far(x.normal.y, y.normal.y) || far(x.normal.z, y.normal.z))) add(vertex + " normal", text(x.normal), text(y.normal));
            if (out_.size() != before) break;
        }
    }

    Side ours_, theirs_;
    const game::Models& models_;
    Differences& out_;
    PictureChecks checks_;
    size_t limit_;
    std::vector<Stroke> a_, b_;
    DrawSite site_ = DrawSite::Unknown;
};
} // namespace

PictureMark PictureMark::of(const Frame& f) { return {f.order.size(), f.clears.size(), f.tl_draws.size(), f.tl_indices.size(), f.world_draws.size()}; }

void watch_page(uint32_t page) {
    const uint8_t texture = axy::win32::render_state().texture;
    if (texture != kNoTexture) pages()[recorder().frame().textures[texture].id] = uint8_t(page);
}

void compare_pictures(const Frame& ours, const Frame& theirs, const PictureMark& from, const game::Models& models, Differences& out, const PictureChecks& checks, size_t limit) {
    Comparison(ours, theirs, from, models, out, checks, out.size() + limit).run();
}

std::string describe(const Frame& f, const PictureMark& from, size_t lines) {
    std::string s;
    for (const Stroke& stroke : strokes({f, false}, from)) {
        if (!lines--) return s + "  ...\n";
        if (stroke.type == Stroke::World) {
            const WorldDraw& d = f.world_draws[stroke.index];
            s += std::format("  object: source {:#x} from {:#x}, {} vertices at {}\n", d.source, d.caller, d.vertex_count, text(d.origin));
        } else s += std::format("  {} {}\n", kind_name(stroke), stroke.type == Stroke::Exact ? text(stroke.state) : "");
    }
    return s;
}
} // namespace airxonix::reference
