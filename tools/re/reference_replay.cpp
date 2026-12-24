// Plays the schedule of a reference run (reference_log.c) on the native runtime and compares the state of the game after
// every picture with the recording of the original. Both see the same clock and the same keys at the same steps, so they should be
// equal bit for bit; every difference is a finding. See docs/reference-baseline.md.
//
//   airxonix-reference-replay <folder with program.exe> <empty folder> <schedule> [steps.bin] [--profile gameinf.bin]
//                             [--pictures <folder>] [--from-round]
//
//   --trace <file>      one line of values per step, for making schedules
//   without steps.bin   only plays the schedule; for making schedules, pictures and dumps
//   --from-round        for recordings with a real clock, whose menus take another number of steps: when the first level start is reached,
//                       takes over the recorded state once; from there on plays with the recorded frame times and compares
// Exit status: 0 = nothing differs, 1 = something does or the run failed, 2 = usage.
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#include "core/log.h"
#include "reference/adapter.h"
#include "reference/field_state.h"
#include "reference/flow_state.h"
#include "gfx/reference.h"
#include "guest/guest.h"
#include "reference_format.h"

using namespace axy;
using namespace airxonix;
namespace {
struct Recorded { ReferenceStep head; std::vector<uint8_t> ranges; };
struct Field { const char* name; uint32_t at, bytes; };
constexpr Field kFields[] = {
    {"random state", kRandomState, 4}, {"step length", kStepLengthMs, 4}, {"time left", kTimeLeftMs, 4}, {"score", kScore, 4}, {"lives", kLives, 4}, {"percent", kPercent, 4},
    {"level", kLevelNumber, 4}, {"filled cells", kInitialFilledCells, 8}, {"field", kFieldGrid, 4224}, {"rising heights", kRisingHeights, 64},
    {"player cells", kPlayerFromCellX, 24}, {"player position", kPlayerX, 16}, {"player limit", kPlayerSpeedLimit, 4}, {"player died", kPlayerDied, 4},
    {"trail active", kTrailActive, 4}, {"trail length", kTrailLength, 4}, {"trail", kTrailCells, 2048}, {"trail fire", kTrailFireTimer, 4},
    {"wall particles", kWallParticles, 96 * 24}, {"ball count", kBallCount, 4}, {"balls", kBalls, 0x500}, {"mine count", kMineCount, 4}, {"mines", kMines, 224}, {"digger", kDiggerX, 40}, {"chaser", kChaserX, 40},
    {"bonuses", kBonuses, 144}, {"bonus signs", kBonusLabels, 96}, {"life bonus progress", kLifeBonusProgress, 4}, {"enemy speed", kEnemySpeedFactor, 4},
    {"input", kInputForward, 32}, {"camera", kCameraX, 12}, {"brightness", kPictureBrightness, 4}, {"camera effects", kCameraPullBack, 24},
};
struct Event { std::string what, name; uint32_t a = 0, b = 0; };
std::multimap<uint32_t, Event> g_schedule;
uint32_t g_clock = 60'000, g_stop = 0;
std::vector<Recorded> g_recorded;

bool read_schedule(const char* path) {
    std::ifstream in(path);
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream s(line);
        Event e;
        uint32_t step = 0;
        if (!(s >> e.what) || e.what[0] == '#') continue;
        s >> step;
        if (e.what == "clock") { g_clock = step; continue; }
        if (e.what == "dt") s >> e.a;
        else if (e.what == "key") s >> std::hex >> e.a >> std::dec >> e.b;
        else if (e.what == "poke") s >> std::hex >> e.a >> e.b;
        else if (e.what == "shot" || e.what == "dump") s >> e.name;
        else if (e.what == "draw") s >> e.a;         // only for the recorder
        else if (e.what == "stop") g_stop = step;
        else return false;
        if (!s) return false;
        g_schedule.insert({step, e});
    }
    return g_stop > 0;
}
bool read_recording(const char* path) {
    std::ifstream in(path, std::ios::binary);
    size_t bytes = 0;
    for (const auto& r : kReferenceRanges) bytes += r.bytes;
    Recorded r;
    while (in.read(reinterpret_cast<char*>(&r.head), sizeof r.head)) {
        r.ranges.resize(bytes);
        if (r.head.magic != REFERENCE_MAGIC || !in.read(reinterpret_cast<char*>(r.ranges.data()), std::streamsize(bytes))) break;
        g_recorded.push_back(r);
    }
    return !g_recorded.empty();
}
const uint8_t* recorded(const Recorded& r, uint32_t at) {
    size_t offset = 0;
    for (const auto& range : kReferenceRanges) {
        if (at >= range.at && at < range.at + range.bytes) return r.ranges.data() + offset + (at - range.at);
        offset += range.bytes;
    }
    std::abort();
}

uint32_t g_return_address = 0;

struct Player final : win32::Host {
    uint32_t step = 0, dt = 8, base_step = 0, compared = 0;
    std::string pictures;
    std::FILE* trace = nullptr;
    bool from_round = false;
    size_t offset = 0;                       // recorded step = own step + offset, once matched
    bool matched = false;
    struct Tally { uint32_t different = 0, first = 0; std::string text; };
    std::array<Tally, std::size(kFields)> tally;
    std::map<uint32_t, Tally> pages;
    Tally loops;
    std::shared_ptr<gfx::Frame> frame;
    std::map<uint32_t, uint32_t> loop_steps;

    void present(std::shared_ptr<gfx::Frame> f) override { frame = std::move(f); }
    int message_box(std::string_view t, std::string_view, uint32_t) override { std::printf("message box: %.*s\n", int(t.size()), t.data()); return 1; }

    static std::string words(const Field& f, const uint8_t* theirs, const uint8_t* ours) {
        for (uint32_t i = 0; i < f.bytes; i += 4) {
            if (!std::memcmp(theirs + i, ours + i, 4)) continue;
            uint32_t a, b; float x, y;
            std::memcpy(&a, theirs + i, 4); std::memcpy(&b, ours + i, 4); std::memcpy(&x, &a, 4); std::memcpy(&y, &b, 4);
            char text[160];
            std::snprintf(text, sizeof text, "at %x original %08x (%g) native %08x (%g)", f.at + i, a, double(x), b, double(y));
            return text;
        }
        return {};
    }
    void compare(const Recorded& r) {
        ++compared;
        if (r.head.return_address != g_return_address && !loops.different++) { char t[80]; std::snprintf(t, sizeof t, "original %x native %x", r.head.return_address, g_return_address); loops.first = step; loops.text = t; }
        for (size_t i = 0; i < std::size(kFields); ++i) {
            const Field& f = kFields[i];
            const uint8_t *theirs = recorded(r, f.at), *ours = guest::ptr<uint8_t>(f.at);
            if (!std::memcmp(theirs, ours, f.bytes)) continue;
            if (!tally[i].different++) { tally[i].first = step; tally[i].text = words(f, theirs, ours); }
        }
        std::array<uint64_t, REFERENCE_PAGES> own;
        reference_hash_pages(guest::ptr<uint8_t>(REFERENCE_DATA_BEGIN), own.data());
        for (uint32_t p = 0; p < REFERENCE_PAGES; ++p) if (own[p] != r.head.pages[p]) { Tally& t = pages[REFERENCE_DATA_BEGIN + p * REFERENCE_PAGE]; if (!t.different++) t.first = step; }
    }
    void save_picture(const std::string& name) const {
        if (pictures.empty()) return;
        const auto image = gfx::rasterize(*frame, frame->width, frame->height);
        std::ofstream out(pictures + "/" + name + ".ppm", std::ios::binary);
        out << "P6\n" << image.width << " " << image.height << "\n255\n";
        for (const uint32_t c : image.rgba) out.write(reinterpret_cast<const char*>(&c), 3);
    }
    // The first picture of the first level start is the common point of two runs with different clocks: until then only menus ran, and the
    // round was set up with another random number. The loop of the level start keeps values of its own on the stack, so its first
    // step has to have the recorded length already: the title before it is played with the frame times recorded at its end.
    void match() {
        constexpr uint32_t kTitle = 0x41bbb0, kLevelStart = 0x41b543;
        const auto first = std::ranges::find(g_recorded, kLevelStart, [](const Recorded& r) { return r.head.return_address; });
        if (first == g_recorded.begin() || first == g_recorded.end()) return;
        if (g_return_address == kTitle) std::memcpy(guest::ptr(REFERENCE_FRAME_TIMES), first[-1].head.frame_times, 16);
        if (g_return_address != kLevelStart) return;
        offset = size_t(first - g_recorded.begin()) + 1 - step;
        matched = true;
        for (const auto& range : kReferenceRanges) std::memcpy(guest::ptr(range.at), recorded(*first, range.at), range.bytes);
    }
    void between_steps() override {
        ++step;
        ++loop_steps[g_return_address];
        if (!from_round) { if (step <= g_recorded.size()) compare(g_recorded[step - 1]); }
        else if (!matched) match();
        else if (step + offset <= g_recorded.size()) compare(g_recorded[step + offset - 1]);
        if (trace) {
            const auto number = [](uint32_t at) { return guest::ref<int32_t>(at); };
            int burning = 0;
            for (int i = 0; i < std::min(number(kTrailLength), int(kTrailCapacity)); ++i) burning += guest::ref<TrailCell>(kTrailCells + uint32_t(i) * 4).burning;
            std::fprintf(trace, "%u,%x,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%g,%d", step, g_return_address, number(kTimeLeftMs), number(kLives), number(kScore), number(kPercent), number(kPlayerToCellX), number(kPlayerToCellZ), number(kTrailActive), number(kTrailLength), number(kPlayerDied), number(kFilledCellCount), double(guest::ref<float>(kPlayerSpeedLimit)), burning);
            for (int b = 0; b < number(kBallCount); ++b) std::fprintf(trace, ",%.2f,%.2f", double(guest::ref<Ball>(kBalls + b * uint32_t(sizeof(Ball))).cell_x), double(guest::ref<Ball>(kBalls + b * uint32_t(sizeof(Ball))).cell_z));
            std::fputc('\n', trace);
        }
        const uint32_t recorded_step = step + (matched ? uint32_t(offset) : 0);
        for (auto [it, end] = g_schedule.equal_range(recorded_step); it != end; ++it) {
            const Event& e = it->second;
            if (e.what == "dt") dt = e.a;
            if (e.what == "key") win32::post_key(e.a, 0, e.a >= 0x25 && e.a <= 0x28, e.b != 0, false);
            if (e.what == "poke") guest::ref<uint32_t>(e.a) = e.b;
            if (e.what == "shot") save_picture(e.name);
            if (e.what == "dump" && !pictures.empty()) std::ofstream(pictures + "/" + e.name + ".data", std::ios::binary).write(guest::ptr<char>(REFERENCE_DATA_BEGIN), REFERENCE_DATA_END - REFERENCE_DATA_BEGIN);
        }
        // The runtime has already moved its clock by the smallest step.
        win32::advance_time(dt - base_step);
        if (matched && recorded_step <= g_recorded.size()) std::memcpy(guest::ptr(REFERENCE_FRAME_TIMES), g_recorded[recorded_step - 1].head.frame_times, 16);
        if (recorded_step >= g_stop) guest::request_exit(0);
    }
};
} // namespace

int main(int argc, char** argv) {
    if (argc < 4 || !read_schedule(argv[3])) { std::puts("usage: airxonix-reference-replay <game> <empty folder> <schedule> [steps.bin] [--profile file] [--pictures folder] [--from-round]"); return 2; }
    static Player player;
    std::string profile;
    int i = 4;
    if (i < argc && argv[i][0] != '-') { if (!read_recording(argv[i])) { std::printf("%s holds no recording\n", argv[i]); return 2; } ++i; }
    for (; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--from-round") player.from_round = true;
        else if (i + 1 < argc && a == "--profile") profile = argv[++i];
        else if (i + 1 < argc && a == "--trace") { if ((player.trace = std::fopen(argv[++i], "w"))) std::fputs("step,loop,time,lives,score,percent,x,z,trail,length,died,filled,limit,burning,balls\n", player.trace); }
        else if (i + 1 < argc && a == "--pictures") player.pictures = argv[++i];
        else { std::printf("unknown: %s\n", argv[i]); return 2; }
    }
    log::set_level("warn");
    StartOptions o;
    o.game_dir = argv[1]; o.save_dir = argv[2]; o.registry_file = o.save_dir / "registry.ini"; o.sound = false; o.sleep_really = false; o.height = 480;
    o.step_ms = player.base_step = 1; o.clock_start = g_clock;
    std::error_code ec;
    std::filesystem::create_directories(o.save_dir, ec);
    if (!std::filesystem::is_empty(o.save_dir)) { std::puts("the save folder must be empty: saved settings change the game"); return 2; }
    if (!profile.empty()) std::filesystem::copy_file(profile, o.save_dir / "gameinf.bin");
    std::string error;
    if (!start_game(o, player, error)) { std::printf("failed: %s\n", error.c_str()); return 1; }
    if (running_build() != &reference_build()) { std::puts("the comparison knows the addresses of the reference build only"); std::fflush(stdout); std::_Exit(2); }
    // Names the running loop. Chained in front of the runtime's own hook before the program can have drawn anything.
    static guest::addr render_end = 0;
    render_end = guest::hook(0x405ce0, "running loop", [](guest::Call& c) { g_return_address = guest::caller_address(); c.r.eax = guest::call(render_end); }, 0, 5);
    while (!guest::has_exited()) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    std::printf("played %u steps, crashed %d, compared %u of %zu recorded\n", player.step, guest::crashed(), player.compared, g_recorded.size());
    for (const auto& [at, n] : player.loop_steps) std::printf("  loop %x: %u steps\n", at, n);
    uint32_t failed = guest::crashed() || (!g_recorded.empty() && !player.compared);
    const auto line = [&](const char* name, const Player::Tally& t) { if (t.different) { ++failed; std::printf("%-20s differs in %u steps, first %u: %s\n", name, t.different, t.first, t.text.c_str()); } };
    line("running loop", player.loops);
    for (size_t f = 0; f < std::size(kFields); ++f) line(kFields[f].name, player.tally[f]);
    if (!g_recorded.empty()) std::printf("%zu groups of fields compared, %u differ; of %u memory pages %zu differ at some time:", std::size(kFields), failed, REFERENCE_PAGES, player.pages.size());
    for (const auto& [at, t] : player.pages) std::printf(" %x(%u from %u)", at, t.different, t.first);
    std::puts("");
    if (player.trace) std::fclose(player.trace);
    std::fflush(stdout);
    std::_Exit(failed != 0);
}
