// Plays a recording of the original game (reference_log.c) on the native runtime and compares the game's state frame by
// frame. The engine's own frame times are replaced by the recorded ones and the keys arrive in the recorded frames, so
// the two runs should be equal bit for bit; every difference is a finding. See docs/reference-baseline.md.
//
//   reference_replay <game folder> <scratch folder> <frames.bin> [--height 480] [--shot <frame>:<file.ppm>]... [--csv <file>] [--offset <pixels>] [--later <frame>]
//
// The exit status is 0 when every recorded frame was compared without a difference.
// Link with: airxonix_game axy_gfx
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <thread>
#include <vector>
#include "core/log.h"
#include "game/adapter.h"
#include "game/state.h"
#include "gfx/reference.h"
#include "guest/guest.h"

using namespace axy;
using namespace airxonix;
namespace {
struct Range { uint32_t at, bytes; };
constexpr Range kRanges[] = { // as in reference_log.c
    {0x42913c, 4}, {0x42ba80, 0x380}, {0x446200, 0x710}, {0x446cf0, 0x10}, {0x4472a0, 0x250}, {0x448380, 0x120},
    {0x4784a0, 0x800}, {0x479ba0, 0x80}, {0x479da8, 0x170}, {0x4de40c, 4},
};
constexpr uint32_t kFrameTimes = 0x2c084, kMagic = 0x4e525846;  // relative to proton.dll
struct Header { uint32_t magic, index, lost, time, times[4]; int32_t pointer; uint8_t keys[0x120]; };
struct Recorded { Header head; std::vector<uint8_t> data; };

std::vector<Recorded> g_frames;                   // in order of index, lost ones missing
std::map<uint32_t, size_t> g_by_index;
std::map<uint32_t, std::array<uint32_t, 4>> g_times;  // complete, lost ones reconstructed from the following record
uint32_t g_last = 0;

uint32_t offset_of(uint32_t at) { uint32_t o = 0; for (const Range& r : kRanges) { if (at >= r.at && at < r.at + r.bytes) return o + at - r.at; o += r.bytes; } std::abort(); }
template <class T> T recorded(const Recorded& f, uint32_t at) { T v; std::memcpy(&v, f.data.data() + offset_of(at), sizeof v); return v; }

bool load(const char* path) {
    std::ifstream in(path, std::ios::binary);
    size_t bytes = 0;
    for (const Range& r : kRanges) bytes += r.bytes;
    Recorded f;
    while (in.read(reinterpret_cast<char*>(&f.head), sizeof f.head)) {
        f.data.resize(bytes);
        if (f.head.magic != kMagic || !in.read(reinterpret_cast<char*>(f.data.data()), std::streamsize(bytes))) break;
        if (!g_frames.empty()) { // counted again from the engine's clock: the frame times since the last record add up to the time passed
            const Header& before = g_frames.back().head;
            f.head.lost = 0;
            for (uint32_t sum = f.head.times[0]; f.head.lost < 3 && sum != f.head.time - before.time; sum += f.head.times[f.head.lost]) ++f.head.lost;
            f.head.index = before.index + f.head.lost + 1;
        }
        const uint32_t n = f.head.index;
        for (uint32_t back = 1; back <= f.head.lost && back < 4 && back < n; ++back) {
            std::array<uint32_t, 4>& t = g_times[n - back];
            const Header* before = g_frames.empty() ? nullptr : &g_frames.back().head;
            for (uint32_t k = 0; k < 4; ++k) {    // times[0] is the newest
                if (k + back < 4) t[k] = f.head.times[k + back];
                else t[k] = before && n - back - k <= before->index && before->index - (n - back - k) < 4 ? before->times[before->index - (n - back - k)] : 10;
            }
        }
        std::memcpy(g_times[n].data(), f.head.times, 16);
        g_by_index[n] = g_frames.size();
        g_frames.push_back(f);
        g_last = n;
    }
    return !g_frames.empty();
}

struct Field { const char* name; uint32_t at, count; char kind; uint32_t record = 0, pointer = 0; }; // f float, u integer; every `record` words, word `pointer` is an address
constexpr Field kFields[] = {
    {"random state", kRandomState, 1, 'u'}, {"level clock", kLevelClock, 1, 'u'}, {"frame time", kFrameTime, 1, 'f'},
    {"head x", kHeadX, 1, 'f'}, {"head z", kHeadZ, 1, 'f'}, {"heading", kHeading, 1, 'f'}, {"speed", kSpeed, 1, 'f'}, {"turn rate", kTurnRate, 1, 'f'},
    {"length", kCurrentLength, 1, 'f'}, {"target length", kTargetLength, 1, 'f'}, {"distance", kDistanceTravelled, 1, 'f'}, {"path cursor", kRingCursor, 1, 'u'},
    {"lives", kLives, 1, 'u'}, {"score", kScore, 1, 'u'}, {"exit open", kExitOpen, 1, 'u'},
    {"level record", kActiveLevel, 0x380 / 4, 'u'}, {"food", kFood, 40 * 8, 'f', 8, 3}, {"stumps", kStumps, 16 * 3, 'f', 3, 2}, {"crawlers", kCrawlers, 4 * 5, 'f'},
    {"courier", kCourierPosition, 10, 'f'}, {"input", kInputForward, 5, 'u'}, {"monsters", kMonsters, 0x5c / 4 * 8, 'f'}, {"spiders", kSpiders, 0x30 / 4 * 4, 'f'}, {"wasps", kWasps, 0x2c / 4 * 3, 'f'},
    {"beetles", kBeetles, 0x34 / 4 * 4, 'f'}, {"butterflies", kButterflies, 6 * 8, 'f'}, {"camera", kCameraX, 1, 'f'}, {"camera height", kCameraY, 1, 'f'},
};
struct Tally { uint32_t equal = 0, late = 0, between = 0, different = 0; uint32_t first = 0; double worst = 0; };

struct Player final : win32::Host {
    uint32_t now = 0;
    std::array<uint8_t, 0x120> keys{};
    std::array<Tally, std::size(kFields)> tally;
    std::map<uint32_t, std::string> shots;
    uint32_t random_before = 1;
    std::vector<uint32_t> later; // records whose key change belongs to the following step; menus have no flag that tells
    float offset = 0;       // added to every vertex of a picture, to examine the pixel centre convention
    std::FILE* csv = nullptr;
    uint32_t compared = 0;

    static bool same(const Field& d, const uint8_t* theirs) {
        const uint8_t* ours = guest::ptr<uint8_t>(d.at);
        if (!d.record) return !std::memcmp(theirs, ours, d.count * 4);
        for (uint32_t k = 0; k < d.count; ++k) if (k % d.record != d.pointer && std::memcmp(theirs + k * 4, ours + k * 4, 4)) return false;
        return true;
    }
    void compare(const Recorded& f) {
        ++compared;
        for (size_t i = 0; i < std::size(kFields); ++i) {
            const Field& d = kFields[i];
            Tally& t = tally[i];
            const uint8_t* theirs = f.data.data() + offset_of(d.at);
            const uint8_t* ours = guest::ptr<uint8_t>(d.at);
            if (same(d, theirs)) { ++t.equal; continue; }
            old[i] = {ours, ours + d.count * 4};
            pending[i] = {theirs, theirs + d.count * 4};   // may belong to the step that follows: judged one frame later
            double worst = 0;
            for (uint32_t k = 0; k < d.count; ++k) {
                if (d.record && k % d.record == d.pointer) continue;
                if (d.kind == 'f') { float a, b; std::memcpy(&a, theirs + k * 4, 4); std::memcpy(&b, ours + k * 4, 4); if (std::isfinite(a) && std::isfinite(b) && std::abs(a) < 1e6f && std::abs(b) < 1e6f) worst = std::max(worst, double(std::abs(a - b))); }
                else { uint32_t a, b; std::memcpy(&a, theirs + k * 4, 4); std::memcpy(&b, ours + k * 4, 4); worst = std::max(worst, std::abs(double(int32_t(a - b)))); }
            }
            size[i] = worst;
        }
    }
    // Judges the frame before, now that the next state is known. The helper looks at the running game from outside, so a
    // record can show the state while the following step is being computed: some fields are then already the new ones, and
    // fields that change several times within a step have values in between. Only a value that fits neither, in a record
    // without any new field, is a difference; an array may be old in one part and new in the other. The random numbers are checked strictly: the recorded state has to lie on
    // the way of the generator (0x41FCB0) from this step to the next.
    static float recorded_float(const uint8_t* p) { float v; std::memcpy(&v, p, 4); return v; }
    // Every word is the old or the new one. Two values exist only within a step: the key flags are cleared before they are
    // set (0x409B60), and the waiting key item is put at height 0.2 before all items fall a little.
    bool half_done(size_t i) const {
        const Field& d = kFields[i];
        for (uint32_t k = 0; k < d.count; ++k) {
            const uint8_t* theirs = pending[i].data() + k * 4;
            static constexpr uint8_t zero[4] = {};
            if (d.record && k % d.record == d.pointer) continue;
            if (d.at == kFood && k % 8 == 1 && recorded_float(theirs) == 0.2f) continue;
            if (std::memcmp(theirs, old[i].data() + k * 4, 4) && std::memcmp(theirs, guest::ptr<uint8_t>(d.at) + k * 4, 4) && (d.at != kInputForward || std::memcmp(theirs, zero, 4))) return false;
        }
        return true;
    }
    void judge() {
        bool moving = false;
        for (size_t i = 0; i < std::size(kFields); ++i) moving |= !pending[i].empty() && same(kFields[i], pending[i].data());
        uint32_t steps = 0;
        const uint32_t to = guest::ref<uint32_t>(kRandomState);
        bool on_the_way = false;
        if (!pending[0].empty()) {
            uint32_t wanted;
            std::memcpy(&wanted, pending[0].data(), 4);
            for (uint32_t v = random_before; steps < 5000 && v != to; ++steps) { v = v * 0x343fd + 0x269ec3; on_the_way |= v == wanted; }
        }
        random_before = to;
        for (size_t i = 0; i < std::size(kFields); ++i) {
            if (pending[i].empty()) continue;
            Tally& t = tally[i];
            if (same(kFields[i], pending[i].data())) ++t.late;
            else if (i == 0 ? on_the_way : moving || half_done(i)) ++t.between;
            else { ++t.different; if (!t.first) t.first = now - 1; t.worst = std::max(t.worst, size[i]); }
            pending[i].clear();
        }
    }
    std::array<std::vector<uint8_t>, std::size(kFields)> pending, old;
    std::array<double, std::size(kFields)> size{};

    // A record made late in the following step can already show a key that arrived in that step. It does when the step has
    // read its input (the level clock has moved on) without seeing the key.
    bool belongs_to_next(const Recorded& f, uint32_t vk, bool down) const {
        const uint32_t flag = vk == 0x25 ? kInputLeft : vk == 0x27 ? kInputRight : vk == 0x26 ? kInputForward : vk == 0x28 ? kInputBackward : 0;
        const auto t = g_times.find(now);
        if (std::find(later.begin(), later.end(), f.head.index) != later.end()) return true;
        if (!flag || t == g_times.end() || f.head.index != now + 1) return false;
        const uint32_t sum = t->second[0] + t->second[1] + t->second[2] + t->second[3];
        const uint32_t own = guest::ref<uint32_t>(kLevelClock) + std::min(sum / 4, 100u);
        return recorded<uint32_t>(f, kLevelClock) > own && (recorded<uint32_t>(f, flag) != 0) != down;
    }
    void present(std::shared_ptr<gfx::Frame> f) override {
        ++now;
        judge();
        const guest::Module* engine = guest::find_module("proton");
        if (const auto t = g_times.find(now); t != g_times.end()) std::memcpy(guest::ptr(engine->base + kFrameTimes), t->second.data(), 16);
        // Everything the game takes from the wall clock besides frame times: which music follows, once at the start.
        if (now == 1) guest::ref<uint32_t>(kMusicIndex) = recorded<uint32_t>(g_frames.front(), kMusicIndex);
        const auto it = g_by_index.find(now);
        if (it != g_by_index.end()) {
            compare(g_frames[it->second]);
            if (csv) std::fprintf(csv, "%u,%u,%u,%g,%g,%g,%g,%g,%g,%g,%g\n", now, g_times[now][0], recorded<uint32_t>(g_frames[it->second], kLevelClock), recorded<float>(g_frames[it->second], kHeadX), guest::ref<float>(kHeadX),
                                  recorded<float>(g_frames[it->second], kHeadZ), guest::ref<float>(kHeadZ), recorded<float>(g_frames[it->second], kHeading), guest::ref<float>(kHeading), recorded<float>(g_frames[it->second], kSpeed), guest::ref<float>(kSpeed));
        }
        if (const auto s = shots.find(now); s != shots.end()) {
            gfx::Frame moved = *f;
            for (gfx::TlVertex& v : moved.tl_vertices) { v.x += offset; v.y += offset; }
            const auto image = gfx::rasterize(moved, f->width, f->height);
            std::ofstream out(s->second, std::ios::binary);
            out << "P6\n" << image.width << " " << image.height << "\n255\n";
            for (const uint32_t c : image.rgba) out.write(reinterpret_cast<const char*>(&c), 3);
        }
        // The pump runs while a frame is drawn, after the game has read its input: a key recorded with frame n+1 is posted now.
        const auto next = g_by_index.upper_bound(now);
        if (next != g_by_index.end() && next->first - g_frames[next->second].head.lost <= now + 1) {
            const uint8_t* wanted = g_frames[next->second].head.keys;
            for (uint32_t vk = 0; vk < 256; ++vk) if (keys[vk] != wanted[vk] && !belongs_to_next(g_frames[next->second], vk, wanted[vk] != 0)) { win32::post_key(vk, 0, false, wanted[vk] != 0, false); keys[vk] = wanted[vk]; }
        }
        if (next != g_by_index.end() && next->first == now + 1) win32::post_mouse_move(g_frames[next->second].head.pointer, f->height / 2);
        if (now >= g_last) guest::request_exit(0);
    }
    int message_box(std::string_view t, std::string_view, uint32_t) override { std::printf("message box: %.*s\n", int(t.size()), t.data()); return 1; }
};
} // namespace

int main(int argc, char** argv) {
    if (argc < 4 || !load(argv[3])) { std::puts("usage: reference_replay <game> <scratch> <frames.bin> [--height N] [--shot frame:file] [--csv file] [--offset pixels] [--later frame]"); return 2; }
    log::set_level("warn");
    static Player player;
    StartOptions o;
    o.game_dir = argv[1]; o.save_dir = argv[2]; o.registry_file = o.save_dir / "registry.ini"; o.sound = false; o.sleep_really = false; o.height = 480;
    for (int i = 4; i + 1 < argc; i += 2) {
        const std::string a = argv[i];
        if (a == "--height") o.height = std::atoi(argv[i + 1]);
        if (a == "--shot") { char* e; const auto n = uint32_t(std::strtoul(argv[i + 1], &e, 10)); player.shots[n] = e + 1; }
        if (a == "--later") player.later.push_back(uint32_t(std::atoi(argv[i + 1])));
        if (a == "--offset") player.offset = float(std::atof(argv[i + 1]));
        if (a == "--csv") { player.csv = std::fopen(argv[i + 1], "w"); std::fputs("frame,frame_ms,level_clock,x_original,x_native,z_original,z_native,heading_original,heading_native,speed_original,speed_native\n", player.csv); }
    }
    uint32_t lost = 0;
    for (const auto& f : g_frames) lost += f.head.lost;
    std::string error;
    if (std::filesystem::exists(o.save_dir) && !std::filesystem::is_empty(o.save_dir)) { std::puts("the scratch folder must be empty: saved settings change the game"); return 2; }
    if (!start_game(o, player, error)) { std::printf("failed: %s\n", error.c_str()); return 1; }
    while (!guest::has_exited()) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    std::printf("recorded %zu frames of %u, %u lost; replayed %u, compared %u, crashed %d\n", g_frames.size(), g_last, lost, player.now, player.compared, guest::crashed());
    std::printf("%-15s %8s %8s %8s %9s %11s %s\n", "field", "equal", "next", "between", "different", "first", "largest difference");
    for (size_t i = 0; i < std::size(kFields); ++i) {
        const Tally& t = player.tally[i];
        std::printf("%-15s %8u %8u %8u %9u %11u %g\n", kFields[i].name, t.equal, t.late, t.between, t.different, t.first, t.worst);
    }
    if (player.csv) std::fclose(player.csv);
    std::fflush(stdout);
    uint32_t different = player.compared != g_frames.size();
    for (const Tally& t : player.tally) different += t.different;
    _Exit(different != 0);
}
