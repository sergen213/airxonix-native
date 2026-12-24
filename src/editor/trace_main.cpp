// airxonix-trace: runs the user's game without a window or sound, plays it through its own keys and records what the
// inspectors show. A program of its own, so that a
// recording can be stopped at any time and the editor stays responsive.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <format>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <optional>
#include <sstream>
#include <thread>
#include <utility>
#include "app/session.h"
#include "core/log.h"
#include "editor/moment.h"
#include "editor/trace.h"
#include "game/levels.h"
#include "gfx/reference.h"
#include "presentation/autopilot.h"
#include "presentation/snapshot.h"

using namespace axy;
using namespace airxonix;
namespace {
constexpr const char* kUsage =
    "airxonix-trace --game <dir> --save <dir> [options]\n"
    "\n"
    "  --mode N               0 to 4: the game's modes from the easiest to the hardest\n"
    "  --level <file>         play this custom level first (*.axxlevel, *.axxpack)\n"
    "  --steps N              simulated steps after play begins (default 4000)\n"
    "  --every N              record every Nth step (default 1)\n"
    "  --trace <file>         write the recording\n"
    "  --frame N:<file>       write the picture of step N after play begins: .ppm, or .frame with two files beside it\n"
    "                         that hold the step before and the states of the last seconds\n"
    "  --stand-still          leave the player alone instead of playing\n"
    "  --until-next           stop when the next level begins\n"
    "  --live                 take commands from the input and write the recording to the output, in real time and\n"
    "                         without a last step; begins paused at step 0. One command per line:\n"
    "                         run <speed>, pause, step <n>, key <virtual key> <1 or 0>, autopilot <1 or 0>,\n"
    "                         frame <file> (when the steps asked for are done; answered with a line of its own), quit\n"
    "  --replay <file>        play this recording (*.axyreplay) instead and write the frames asked for; here N counts\n"
    "                         from the start of the recording\n"
    "\n"
    "Step 0 is the first step under the player's control. Without --live it prints one line of JSON per level event.\n";

struct Options {
    std::filesystem::path game_dir, save_dir, level, trace, replay;
    std::multimap<uint64_t, std::string> frames;
    int mode = 0;
    uint64_t steps = 4000, every = 1;
    bool until_next = false, stand_still = false, live = false;
};

// Commands of the live mode, read on a thread of their own.
class Remote {
public:
    void listen() { std::thread([this] { std::string line; while (std::getline(std::cin, line)) command(line); command("quit"); }).detach(); }
    struct Turn { std::vector<AutoKey> keys; bool autopilot = false, quit = false; std::string frame; };
    // Blocks until the next step may run, or until a frame is wanted before it.
    Turn wait(uint32_t step_ms) {
        std::unique_lock lock(mutex_);
        changed_.wait(lock, [this] { return quit_ || speed_ > 0 || steps_ > 0 || !frame_.empty(); });
        if (steps_ > 0) --steps_;
        else if (!frame_.empty() && !quit_) return {{}, false, false, std::exchange(frame_, {})};
        else if (speed_ > 0) {
            const auto now = Clock::now();
            next_ = std::max(next_ + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double, std::milli>(step_ms / speed_)), now - std::chrono::milliseconds(50));
            changed_.wait_until(lock, next_, [this] { return quit_ || speed_ == 0; });
        }
        return {std::exchange(keys_, {}), autopilot_, quit_, {}};
    }
private:
    using Clock = std::chrono::steady_clock;
    void command(const std::string& line) {
        std::istringstream words(line);
        std::string name;
        words >> name;
        const std::scoped_lock lock(mutex_);
        if (name == "quit") quit_ = true;
        else if (name == "pause") { speed_ = 0; steps_ = 0; }
        else if (name == "run") { double speed = 1; words >> speed; speed_ = std::clamp(speed, 0.01, 100.0); next_ = Clock::now(); }
        else if (name == "step") { uint64_t n = 1; words >> n; speed_ = 0; steps_ += std::min<uint64_t>(n, 100'000); }
        else if (name == "frame") std::getline(words >> std::ws, frame_);
        else if (name == "key") { uint32_t key = 0; int down = 0; if (words >> key >> down && key > 0 && key < 256) keys_.push_back({key, down != 0}); }
        else if (name == "autopilot") { int on = 0; words >> on; autopilot_ = on != 0; }
        changed_.notify_all();
    }
    std::mutex mutex_;
    std::condition_variable changed_;
    std::vector<AutoKey> keys_;
    double speed_ = 0;
    uint64_t steps_ = 0;
    std::string frame_;
    bool autopilot_ = false, quit_ = false;
    Clock::time_point next_;
};

bool save(const Moment& m, const std::string& file) {
    std::string error;
    bool good = true;
    if (file.ends_with(".frame")) good = save_moment(m, file, error);
    else {
        const auto image = gfx::rasterize(*m.current, m.current->width, m.current->height);
        std::string data = std::format("P6\n{} {}\n255\n", image.width, image.height);
        for (const uint32_t c : image.rgba) { data += char(c); data += char(c >> 8); data += char(c >> 16); }
        std::ofstream out(file, std::ios::binary);
        good = bool(out.write(data.data(), std::streamsize(data.size())).flush());
    }
    if (!good) std::fprintf(stderr, "cannot write %s\n", file.c_str());
    return good;
}

constexpr uint32_t kStepMs = 8;

// Watches the session and steers it. Everything but the constructor and finish() runs on the game's thread.
class Recorder {
public:
    explicit Recorder(const Options& o) : o_(o), pilot_(o.mode) {
        if (!o_.trace.empty()) out_.open(o_.trace, std::ios::binary | std::ios::trunc);
        pilot_.set_steering(!o_.stand_still && !o_.live);
    }
    bool ready() const { return o_.trace.empty() || out_.is_open(); }
    bool played() const { return play_; }
    void listen() { if (o_.live) remote_.listen(); }
    void finish() { out_.close(); }

    void observe_step(Session& session, const gfx::FramePtr& f) {
        ++step_;
        const GameState* const s = state_of(f.get());
        if (!s) return;
        if (o_.live || !o_.frames.empty()) keeper_.add(f);
        if (!play_ && s->screen == Screen::Play) {
            play_ = step_;
            write(TraceWriter::header(int(kStepMs), s->custom_level));
        }
        if (!o_.live && (s->screen != screen_ || s->level != level_)) event(*s);
        const uint64_t n = step_ - play_;
        if (play_ && n % o_.every == 0 && in_level(s->screen) && (o_.live || out_.is_open())) write(writer_.line(sample_of(*s, n)));
        if (play_) for (auto [it, end] = o_.frames.equal_range(n); it != end; ++it) save(keeper_.now(), it->second);
        if (play_ && o_.live) {
            Remote::Turn turn;
            while (turn = remote_.wait(kStepMs), !turn.frame.empty())
                write(std::format("{{\"event\":\"frame\",\"step\":{},\"written\":{}}}\n", n, save(keeper_.now(), turn.frame)));
            press(session, turn.keys);
            pilot_.set_steering(turn.autopilot);
            if (turn.quit || !in_level(s->screen)) return stop(session, turn.quit ? "quit" : "game-over");
        }
        press(session, pilot_.update(*s, step_));
        if (pilot_.mode_refused()) return stop(session, "mode-refused");
        if (!play_) { if (step_ > 20'000) stop(session, "no-level"); return; }
        if (o_.live) return;
        if (n >= o_.steps) stop(session, "steps");
        else if (o_.until_next && s->level > 1 && s->screen == Screen::Play) stop(session, "next-level");
    }

private:
    void write(const std::string& line) {
        if (out_.is_open()) out_ << line;
        if (o_.live) { std::fwrite(line.data(), 1, line.size(), stdout); std::fflush(stdout); }
    }
    static void press(Session& session, const std::vector<AutoKey>& keys) {
        for (const AutoKey k : keys) session.input().push({InputEvent::Key, int(k.vk), k.down ? 1 : 0, 0, {}}, 0);
    }
    void stop(Session& session, const char* why) {
        if (stopped_) return;
        stopped_ = true;
        if (!o_.live) std::printf("{\"event\":\"end\",\"reason\":\"%s\",\"steps\":%lu}\n", why, play_ ? step_ - play_ : 0);
        session.end();
    }
    void event(const GameState& s) {
        screen_ = s.screen; level_ = s.level;
        if (!in_level(s.screen)) return;
        std::printf("{\"event\":\"screen\",\"step\":%ld,\"screen\":\"%s\",\"mode\":%d,\"level\":%d,\"custom\":%s,\"score\":%d,\"lives\":%d,\"percent\":%d,\"time_left_ms\":%d,"
                    "\"filled\":%d,\"goal\":%d,\"balls\":%u,\"mines\":%u,\"player\":[%d,%d]}\n",
            play_ ? long(step_ - play_) : -1L, std::string(screen_name(s.screen)).c_str(), s.mode, s.level, s.custom_level ? "true" : "false", s.score, s.lives, s.percent, s.time_left_ms,
            s.filled_cells, s.required_cells, s.ball_count, s.mine_count, s.player.from.x, s.player.from.z);
    }
    Options o_;
    Autopilot pilot_;
    std::ofstream out_;
    TraceWriter writer_;
    MomentKeeper keeper_;
    Remote remote_;
    uint64_t step_ = 0, play_ = 0;
    Screen screen_ = Screen::Unknown;
    int level_ = -1;
    bool stopped_ = false;
};

bool parse(int argc, char** argv, Options& o) {
    for (int i = 1; i < argc; ++i) {
        const std::string_view a = argv[i];
        if (a == "--until-next") { o.until_next = true; continue; }
        if (a == "--stand-still") { o.stand_still = true; continue; }
        if (a == "--live") { o.live = true; continue; }
        if (i + 1 >= argc) return false;
        const char* v = argv[++i];
        char* end = nullptr;
        const auto number = std::strtoull(v, &end, 10);
        const bool whole = end != v && !*end;
        if (a == "--game") o.game_dir = v;
        else if (a == "--save") o.save_dir = v;
        else if (a == "--level") o.level = v;
        else if (a == "--trace") o.trace = v;
        else if (a == "--replay") o.replay = v;
        else if (a == "--mode" && whole && number < kModeCapacity) o.mode = int(number);
        else if (a == "--steps" && whole) o.steps = number;
        else if (a == "--every" && whole && number) o.every = number;
        else if (a == "--frame" && *end == ':' && end != v && end[1]) o.frames.emplace(number, end + 1);
        else return false;
    }
    return !o.game_dir.empty() && !o.save_dir.empty();
}

SessionOptions session_options(const Options& o) {
    SessionOptions s;
    s.settings.game_dir = o.game_dir;
    s.settings.step_ms = int(kStepMs);
    s.settings.input_buffer_ms = 0;
    s.save_dir = o.save_dir;
    s.sound = false;
    s.unlimited = true;
    s.clock_start = 60'000;
    return s;
}
void wait_for_end(const Session& session) { while (!session.ended()) std::this_thread::sleep_for(std::chrono::milliseconds(2)); }

// Plays a recording up to the last frame asked for.
bool play_replay(const Options& o, std::string& error) {
    SessionOptions options = session_options(o);
    options.replay.emplace();
    if (o.frames.empty()) { error = "--replay needs a frame to write"; return false; }
    if (!Replay::load(o.replay, *options.replay, error)) return false;
    const uint64_t last = o.frames.rbegin()->first;
    if (last > options.replay->steps) { error = std::format("the recording has only {} steps", options.replay->steps); return false; }
    options.aspect = options.replay->aspect;
    size_t missing = o.frames.size();
    bool written = true;
    MomentKeeper keeper;
    Session session(std::move(options));
    session.on_step([&](const gfx::FramePtr& f, uint64_t step) {
        if (step > last) return;
        keeper.add(f);
        for (auto [it, end] = o.frames.equal_range(step); it != end; ++it) { written &= save(keeper.now(), it->second); --missing; }
        if (step < last) return;
        std::printf("{\"event\":\"replay\",\"step\":%lu,\"diverged\":%s}\n", step, session.diverged() ? "true" : "false");
        session.end();
    });
    if (!session.start(error)) return false;
    wait_for_end(session);
    session.stop();
    if (missing) error = "the recording ended before the frame";
    return !missing && written;
}

bool record(const Options& o, std::string& error) {
    SessionOptions options = session_options(o);
    options.custom_level = o.level;
    Recorder recorder(o);
    if (!recorder.ready()) { error = "the recording cannot be written"; return false; }
    Session session(std::move(options));
    session.on_step([&](const gfx::FramePtr& f, uint64_t) { recorder.observe_step(session, f); });
    recorder.listen();
    if (!session.start(error)) return false;
    wait_for_end(session);
    session.stop();
    recorder.finish();
    if (!recorder.played()) error = "no level was played";
    return recorder.played();
}
} // namespace

int main(int argc, char** argv) {
    log::set_level("warn");
    Options o;
    if (argc == 2 && !std::strcmp(argv[1], "--help")) { std::fputs(kUsage, stdout); return 0; }
    if (!parse(argc, argv, o)) { std::fputs(kUsage, stderr); return 2; }
    std::string error;
    const bool good = o.replay.empty() ? record(o, error) : play_replay(o, error);
    if (!error.empty()) std::fprintf(stderr, "airxonix-trace: %s\n", error.c_str());
    std::fflush(nullptr);
    std::_Exit(good ? 0 : 1); // the thread that reads the commands may still wait for a line
}
