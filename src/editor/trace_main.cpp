// airxonix-trace: runs the user's game without a window or sound, plays it through its own keys and records what the
// inspectors show. A separate program because the game needs fixed addresses in its process.
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <thread>
#include "core/log.h"
#include "editor/trace.h"
#include "game/adapter.h"
#include "game/levels.h"
#include "gfx/frame_io.h"
#include "gfx/reference.h"
#include "guest/guest.h"
#include "presentation/autopilot.h"
#include "presentation/snapshot.h"

using namespace axy;
using namespace airxonix;
namespace {
constexpr const char* kUsage =
    "airxonix-trace --game <dir> --save <dir> [options]\n"
    "\n"
    "  --mode N               0 to 5: Stroll, Thicket, Rainforest, Park, Woodlot, Jungle\n"
    "  --level <file>         play this custom level first (*.axylevel, *.axypack)\n"
    "  --steps N              simulated steps after play begins (default 4000)\n"
    "  --every N              record every Nth step (default 4)\n"
    "  --trace <file>         write the recording\n"
    "  --frame N:<file>       write the picture of step N after play begins; .frame or .ppm\n"
    "  --until-next           stop when the next level begins\n"
    "\n"
    "Step 0 is the first step under the player's control. Prints one line of JSON per level event.\n";

struct Options {
    StartOptions start;
    std::filesystem::path level, trace;
    std::multimap<uint64_t, std::string> frames;
    int mode = 0;
    uint64_t steps = 4000, every = 4;
    bool until_next = false;
};

class Recorder final : public win32::Host {
public:
    explicit Recorder(Options o) : o_(std::move(o)), pilot_(o_.mode) {
        if (!o_.trace.empty()) out_.open(o_.trace, std::ios::binary | std::ios::trunc);
    }
    bool ready() const { return o_.trace.empty() || out_.is_open(); }
    bool played() const { return play_; }
    void finish() { out_.close(); }

    void present(std::shared_ptr<gfx::Frame> f) override {
        ++step_;
        const GameState* const s = state_of(f.get());
        if (!s) return;
        for (const AutoKey k : pilot_.update(*s, step_)) win32::post_key(k.vk, 0, false, k.down, false);
        if (pilot_.mode_refused()) return stop("mode-refused");
        if (!play_ && s->screen == Screen::Play) {
            play_ = step_;
            if (out_) {
                Trace t;
                t.mode = s->mode; t.step_ms = int(win32::time_step()); t.required_length = s->required_length;
                t.walls.assign(s->walls.begin(), s->walls.end());
                t.stumps.assign(s->stumps.begin(), s->stumps.begin() + s->stump_count);
                out_ << trace_header(t);
            }
        }
        if (s->screen != screen_ || s->level != level_ || s->exit_open != exit_) event(*s);
        if (!play_) { if (step_ > 20'000) stop("no-level"); return; }
        const uint64_t n = step_ - play_;
        if (out_ && n % o_.every == 0 && s->body) out_ << trace_line(sample(*s, n));
        for (auto [it, end] = o_.frames.equal_range(n); it != end; ++it) save(*f, it->second);
        if (n >= o_.steps) stop("steps");
        else if (o_.until_next && s->level > 1 && s->screen == Screen::Play) stop("next-level");
    }
    int message_box(std::string_view text, std::string_view, uint32_t) override { std::fprintf(stderr, "game: %.*s\n", int(text.size()), text.data()); return 1; }

private:
    void stop(const char* why) {
        if (stopped_) return;
        stopped_ = true;
        std::printf("{\"event\":\"end\",\"reason\":\"%s\",\"steps\":%lu}\n", why, play_ ? step_ - play_ : 0);
        guest::request_exit(0);
    }
    void event(const GameState& s) {
        screen_ = s.screen; level_ = s.level; exit_ = s.exit_open;
        if (!in_level(s.screen)) return;
        const LevelRecord& r = guest_active_level();
        std::printf("{\"event\":\"screen\",\"step\":%ld,\"screen\":%d,\"mode\":%d,\"level\":%d,\"custom\":%s,\"exit_open\":%s,\"score\":%d,\"lives\":%d,\"length\":%.4f,\"required\":%.2f,"
                    "\"time_left\":%.2f,\"head\":[%.4f,%.4f],\"items\":%u,\"stumps\":%u,\"walls\":%d,\"wall_vertices\":%u,\"shadow_vertices\":%u}\n",
            play_ ? long(step_ - play_) : -1L, int(s.screen), s.mode, s.level, custom_level_active() ? "true" : "false", s.exit_open ? "true" : "false", s.score, s.lives, s.length, s.required_length,
            s.time_left, s.head.x, s.head.z, s.item_count, s.stump_count, analyse(r).wall_blocks, guest::ref<uint32_t>(kWallVertexCount), guest::ref<uint32_t>(kWallShadowVertexCount));
    }
    static TraceSample sample(const GameState& s, uint64_t tick) {
        TraceSample t;
        t.tick = tick; t.screen = int(s.screen); t.level = s.level; t.score = s.score; t.lives = s.lives; t.exit_open = s.exit_open;
        t.length = s.length; t.target_length = s.target_length; t.speed = s.speed; t.heading = s.heading; t.direction = s.move_direction;
        t.head_yaw = s.head_yaw; t.mouth = s.mouth; t.time_left = s.time_left;
        for (const PathPoint& p : s.path.all()) t.nodes.push_back({p.position.x, p.position.y, p.position.z, p.heading, p.distance});
        for (uint32_t i = 0; i < s.item_count; ++i)
            if (const auto& item = s.items[i]; item.kind != ItemKind::None && item.position.y < 0.15f) t.items.push_back({int(item.kind), item.position.x, item.position.y, item.position.z});
        return t;
    }
    static void save(const gfx::Frame& f, const std::string& file) {
        if (file.ends_with(".frame")) { if (!gfx::save_frame(f, file)) std::fprintf(stderr, "cannot write %s\n", file.c_str()); return; }
        const auto image = gfx::rasterize(f, f.width, f.height);
        std::string data = std::format("P6\n{} {}\n255\n", image.width, image.height);
        for (const uint32_t c : image.rgba) { data += char(c); data += char(c >> 8); data += char(c >> 16); }
        std::ofstream out(file, std::ios::binary);
        if (!out.write(data.data(), std::streamsize(data.size()))) std::fprintf(stderr, "cannot write %s\n", file.c_str());
    }

    Options o_;
    Autopilot pilot_;
    std::ofstream out_;
    uint64_t step_ = 0, play_ = 0;
    Screen screen_ = Screen::Unknown;
    int level_ = -1;
    bool exit_ = false, stopped_ = false;
};

bool parse(int argc, char** argv, Options& o) {
    for (int i = 1; i < argc; ++i) {
        const std::string_view a = argv[i];
        if (a == "--until-next") { o.until_next = true; continue; }
        if (i + 1 >= argc) return false;
        const char* v = argv[++i];
        char* end = nullptr;
        const auto number = std::strtoull(v, &end, 10);
        const bool whole = end != v && !*end;
        if (a == "--game") o.start.game_dir = v;
        else if (a == "--save") o.start.save_dir = v;
        else if (a == "--level") o.level = v;
        else if (a == "--trace") o.trace = v;
        else if (a == "--mode" && whole && number < 6) o.mode = int(number);
        else if (a == "--steps" && whole) o.steps = number;
        else if (a == "--every" && whole && number) o.every = number;
        else if (a == "--frame" && *end == ':' && end != v && end[1]) o.frames.emplace(number, end + 1);
        else return false;
    }
    return !o.start.game_dir.empty() && !o.start.save_dir.empty();
}
} // namespace

int main(int argc, char** argv) {
    log::set_level("warn");
    Options o;
    if (argc == 2 && !std::strcmp(argv[1], "--help")) { std::fputs(kUsage, stdout); return 0; }
    if (!parse(argc, argv, o)) { std::fputs(kUsage, stderr); return 2; }
    std::string error;
    const auto fail = [&] { std::fprintf(stderr, "airxonix-trace: %s\n", error.c_str()); std::fflush(nullptr); std::_Exit(1); };
    std::optional<CustomLevel> level;
    if (!o.level.empty() && !(level = load_level(o.level, error))) fail();
    o.start.registry_file = o.start.save_dir / "registry.ini";
    o.start.sound = false;
    o.start.sleep_really = false;
    const StartOptions start = o.start;
    static std::optional<Recorder> host; // the guest thread uses it until the process ends
    host.emplace(std::move(o));
    if (!host->ready()) { error = "the recording cannot be written"; fail(); }
    proton::set_frame_hook([](gfx::Frame& f) { finish_frame(f); });
    if (!start_game(start, *host, error)) fail();
    if (level && !install_custom_level(*level, error)) fail();
    while (!guest::has_exited()) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    std::this_thread::sleep_for(std::chrono::milliseconds(50)); // the guest thread leaves present()
    host->finish();
    std::fflush(nullptr);
    std::_Exit(guest::crashed() || !host->played() ? 1 : 0); // the guest's threads cannot be joined
}
