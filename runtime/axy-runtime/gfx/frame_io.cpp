#include "gfx/frame_io.h"
#include <cstring>
#include <fstream>
#include <type_traits>

namespace axy::gfx {
namespace {
constexpr char kMagic[8] = {'A', 'X', 'Y', 'F', 'R', 'M', '0', '2'};
constexpr char kFirstMagic[8] = {'A', 'X', 'Y', 'F', 'R', 'M', '0', '1'}; // without Texture::fine
struct Out {
    std::ofstream f;
    template <class T> void pod(const T& v) { static_assert(std::is_trivially_copyable_v<T>); f.write(reinterpret_cast<const char*>(&v), sizeof v); }
    template <class T> void list(const std::vector<T>& v) { static_assert(std::is_trivially_copyable_v<T>); pod(uint32_t(v.size())); pod(uint32_t(sizeof(T))); f.write(reinterpret_cast<const char*>(v.data()), std::streamsize(v.size() * sizeof(T))); }
};
struct In {
    std::ifstream f;
    bool ok = true;
    template <class T> void pod(T& v) { if (!f.read(reinterpret_cast<char*>(&v), sizeof v)) ok = false; }
    template <class T> void list(std::vector<T>& v) {
        uint32_t n = 0, size = 0;
        pod(n); pod(size);
        if (!ok || size != sizeof(T) || n > (1u << 26)) { ok = false; return; }
        v.resize(n);
        if (n && !f.read(reinterpret_cast<char*>(v.data()), std::streamsize(n * sizeof(T)))) ok = false;
    }
};
// The scalar members, in one place for both directions.
template <class F, class S> void visit(F& f, S&& s) {
    s.pod(f.tick); s.pod(f.step_ms); s.pod(f.width); s.pod(f.height); s.pod(f.light); s.pod(f.discontinuity);
    s.list(f.order); s.list(f.clears); s.list(f.tl_vertices); s.list(f.tl_indices); s.list(f.tl_draws);
    s.list(f.world_vertices); s.list(f.world_indices); s.list(f.world_draws); s.list(f.cameras);
}
bool consistent(const Frame& f) {
    for (const auto& d : f.tl_draws) if (uint64_t(d.first_vertex) + d.vertex_count > f.tl_vertices.size() || uint64_t(d.first_index) + d.index_count > f.tl_indices.size()) return false;
    for (const auto& d : f.world_draws) if (uint64_t(d.first_vertex) + d.vertex_count > f.world_vertices.size() || uint64_t(d.first_index) + d.index_count > f.world_indices.size() || d.camera >= f.cameras.size()) return false;
    for (const auto& o : f.order) if (o.index >= (o.type == OrderItem::Tl ? f.tl_draws.size() : o.type == OrderItem::World ? f.world_draws.size() : f.clears.size())) return false;
    return true;
}
} // namespace

bool save_frame(const Frame& f, const std::filesystem::path& p) {
    Out out{std::ofstream(p, std::ios::binary)};
    out.f.write(kMagic, sizeof kMagic);
    visit(f, out);
    out.pod(uint32_t(f.textures.size()));
    for (const Texture& t : f.textures) { out.pod(t.id); out.pod(t.version); out.pod(t.width); out.pod(t.height); out.pod(t.fine); out.list(*t.rgba); }
    return bool(out.f.flush());
}
std::shared_ptr<Frame> load_frame(const std::filesystem::path& p, std::string& error) {
    In in{std::ifstream(p, std::ios::binary)};
    char magic[8]{};
    in.f.read(magic, sizeof magic);
    const bool first = std::memcmp(magic, kFirstMagic, sizeof magic) == 0;
    if (!in.f || (!first && std::memcmp(magic, kMagic, sizeof magic) != 0)) { error = p.string() + " is not a frame file of this version"; return nullptr; }
    auto f = std::make_shared<Frame>();
    visit(*f, in);
    uint32_t n = 0;
    in.pod(n);
    for (uint32_t i = 0; in.ok && i < n && i < 256; ++i) {
        Texture t;
        in.pod(t.id); in.pod(t.version); in.pod(t.width); in.pod(t.height);
        if (!first) in.pod(t.fine);
        auto pixels = std::make_shared<std::vector<uint32_t>>();
        in.list(*pixels);
        if (t.width <= 0 || t.height <= 0 || pixels->size() != size_t(t.width) * size_t(t.height)) in.ok = false;
        t.rgba = std::move(pixels);
        f->textures.push_back(std::move(t));
    }
    if (!in.ok || !consistent(*f)) { error = p.string() + " is damaged"; return nullptr; }
    return f;
}
} // namespace axy::gfx
