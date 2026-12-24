// Development probe: runs the game without a window as fast as possible and writes reference pictures.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <thread>
#include "core/log.h"
#include "game/adapter.h"
#include "game/state_hash.h"
#include "gfx/frame_io.h"
#include "gfx/reference.h"
#include "guest/guest.h"
#include "guest/snapshot.h"

using namespace axy;
namespace {
struct Host final : win32::Host {
    std::map<uint64_t, std::string> shots;
    std::multimap<uint64_t, std::pair<uint32_t, bool>> keys;
    uint64_t last = 0;
    std::shared_ptr<gfx::Frame> frame;
    void present(std::shared_ptr<gfx::Frame> f) override {
        const uint64_t t = ++now;
        if (shots.contains(t)) {
            if (shots[t].ends_with(".frame")) { gfx::save_frame(*f, shots[t]); if (t >= last) guest::request_exit(0); return; }
            const auto img = gfx::rasterize(*f, f->width, f->height);
            std::ofstream out(shots[t], std::ios::binary);
            out << "P6\n" << img.width << " " << img.height << "\n255\n";
            for (const uint32_t c : img.rgba) out.write(reinterpret_cast<const char*>(&c), 3);
            std::printf("tick %lu: %zu tl draws, %zu tl vertices, %zu world draws, %zu world vertices, %zu cameras, %zu textures\n", t, f->tl_draws.size(), f->tl_vertices.size(), f->world_draws.size(), f->world_vertices.size(), f->cameras.size(), f->textures.size());
            if (std::getenv("PROBE_VERBOSE")) {
                for (const auto& c : f->cameras) std::printf("  camera at %g %g %g forward %g %g %g tan %g %g\n", c.position.x, c.position.y, c.position.z, c.forward.x, c.forward.y, c.forward.z, c.tan_x, c.tan_y);
                for (const auto& d : f->world_draws) std::printf("  %s src %x#%u from %x tex %u blend %d(%u,%u) zf %u n %u i %u at %.3f %.3f %.3f rgb %.2f %.2f %.2f lit %d\n", d.kind == gfx::Kind::Object ? "obj" : d.kind == gfx::Kind::Squares ? "sqr" : "par", d.source, d.occurrence, d.caller, d.state.texture, d.state.blend, d.state.src_blend, d.state.dst_blend, d.state.z_func, d.vertex_count, d.index_count, d.origin.x, d.origin.y, d.origin.z, d.rgb.x, d.rgb.y, d.rgb.z, d.lit);
                for (const auto& d : f->tl_draws) if (d.world < 0) std::printf("  tl tex %u blend %d(%u,%u) zf %u n %u z %g first %g %g\n", d.state.texture, d.state.blend, d.state.src_blend, d.state.dst_blend, d.state.z_func, d.vertex_count, f->tl_vertices[d.first_vertex].z, f->tl_vertices[d.first_vertex].x, f->tl_vertices[d.first_vertex].y);
            }
        }
        for (auto [it, end] = keys.equal_range(t); it != end; ++it) win32::post_key(it->second.first, 0, false, it->second.second, false);
        if (t >= last && !snap_at) guest::request_exit(0);
    }
    // snap:<tick>:<steps>: snapshot at the tick, run the steps, restore, run them again; the hashes must agree.
    uint64_t snap_at = 0, snap_steps = 0, begun = 0;
    std::shared_ptr<guest::Snapshot> snapshot;
    std::vector<uint64_t> first;
    int round = 0;
    void between_steps() override {
        if (hash_every && now % hash_every == 0) std::printf("hash %lu %016lx\n", now, airxonix::state_hash());
        if (dump_at && now == dump_at) { std::ofstream out(dump_file, std::ios::binary); out << airxonix::writable_data(); }
        if (!snap_at || now < snap_at) return;
        if (now == snap_at) {
            bool resumed = false;
            std::string error;
            auto s = guest::take_snapshot(resumed, error);
            if (!resumed) {
                if (!s) { std::printf("snapshot failed: %s\n", error.c_str()); guest::request_exit(1); return; }
                std::printf("snapshot of %.1f MiB at %lu\n", double(guest::snapshot_bytes(*s)) / 1048576, now);
                snapshot = std::move(s);
            } else std::printf("resumed\n");
            begun = now; ++round;
        }
        const uint64_t step = now - begun;
        const uint64_t h = airxonix::state_hash();
        if (round == 1) first.push_back(h);
        else if (step < first.size() && first[step] != h) { std::printf("DIVERGED at step %lu\n", step); guest::request_exit(1); return; }
        if (step < snap_steps) return;
        if (round == 1) { now = snap_at; std::string error; if (!guest::restore_snapshot(snapshot, error)) std::printf("restore failed: %s\n", error.c_str()); }
        else { std::printf("identical for %lu steps\n", step); snap_at = 0; guest::request_exit(0); }
    }
    uint64_t now = 0, hash_every = 0, dump_at = 0;
    std::string dump_file;
    int message_box(std::string_view t, std::string_view, uint32_t) override { std::printf("message box: %.*s\n", int(t.size()), t.data()); return 1; }
};
} // namespace
// airxonix-probe <game> <save> <last tick> [shot:<tick>:<file.ppm> | key:<tick>:<vk>[:<ticks held>] | snap:<tick>:<steps> | hash:<every> | dump:<tick>:<file with the game's writable data>]...
int main(int argc, char** argv) {
    if (argc < 4) return 2;
    if (const char* l = std::getenv("PROBE_LOG")) log::set_level(l);
    static Host host;
    host.last = std::strtoull(argv[3], nullptr, 10);
    for (int i = 4; i < argc; ++i) {
        char* a = argv[i];
        if (!std::strncmp(a, "shot:", 5)) { char* e; const auto t = std::strtoull(a + 5, &e, 10); host.shots[t] = e + 1; }
        if (!std::strncmp(a, "snap:", 5)) { char* e; host.snap_at = std::strtoull(a + 5, &e, 10); host.snap_steps = std::strtoull(e + 1, nullptr, 10); }
        if (!std::strncmp(a, "dump:", 5)) { char* e; host.dump_at = std::strtoull(a + 5, &e, 10); host.dump_file = e + 1; }
        if (!std::strncmp(a, "hash:", 5)) host.hash_every = std::strtoull(a + 5, nullptr, 10);
        if (!std::strncmp(a, "key:", 4)) { char* e; const auto t = std::strtoull(a + 4, &e, 10); const auto vk = uint32_t(std::strtoul(e + 1, &e, 0)); const auto n = *e ? std::strtoul(e + 1, nullptr, 10) : 4; host.keys.insert({t, {vk, true}}); host.keys.insert({t + n, {vk, false}}); }
    }
    airxonix::StartOptions o;
    o.game_dir = argv[1]; o.save_dir = argv[2]; o.registry_file = o.save_dir / "registry.ini";
    o.sound = std::getenv("PROBE_SOUND"); o.sleep_really = false;
    if (const char* a = std::getenv("PROBE_ASPECT")) o.aspect = std::atof(a);
    if (const char* h = std::getenv("PROBE_HEIGHT")) o.height = std::atoi(h);
    std::string error;
    const auto begin = std::chrono::steady_clock::now();
    if (!airxonix::start_game(o, host, error)) { std::printf("failed: %s\n", error.c_str()); return 1; }
    while (!guest::has_exited()) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    std::printf("exit, crashed %d, %.2f s\n", guest::crashed(), std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count());
    std::fflush(stdout);
    _Exit(guest::crashed());
}
