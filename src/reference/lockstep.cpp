#include "reference/lockstep.h"
#include <algorithm>
#include <cstdio>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include "data/game_data.h"
#include "data/music_files.h"
#include "gfx/frame_io.h"
#include "gfx/reference.h"
#include "reference/engine_access.h"
#include "reference/model_map.h"
#include "reference/picture.h"

namespace airxonix::reference {
using namespace axy;
namespace fs = std::filesystem;
namespace {
std::optional<std::string> contents(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return std::nullopt;
    return std::string(std::istreambuf_iterator<char>(in), {});
}
// The native game's files stay in memory.
struct FilesInMemory final : game::ProfileFiles {
    std::map<std::string, std::string> files;
    uint64_t writes = 0;
    std::optional<std::string> read(const char* name) override { const auto f = files.find(name); return f == files.end() ? std::nullopt : std::optional(f->second); }
    void write(const char* name, std::string_view text) override { files[name] = text; ++writes; }
};
struct SoundCatcher final : engine::SoundOutput {
    std::vector<SingleSoundCall> calls;
    void play(const engine::SingleSound& s, const engine::SoundBoard&) override { calls.push_back({same_sound(s.sound), s.volumes.left, s.volumes.right}); }
    void update(const engine::SoundBoard&) override {}
};
void save_picture(const gfx::Frame& f, const fs::path& name) {
    gfx::save_frame(f, name.string() + ".frame");
    const gfx::Image image = gfx::rasterize(f, f.width, f.height);
    std::ofstream out(name.string() + ".ppm", std::ios::binary);
    out << "P6\n" << image.width << " " << image.height << "\n255\n";
    for (const uint32_t c : image.rgba) out.write(reinterpret_cast<const char*>(&c), 3);
}

// The next piece of music begins when the sound thread of the original has noticed that the last one is over. That thread
// lives in real time, while the game runs a hundred times faster here. So the native game, whose sound follows the game's
// clock, tells the original when.
constexpr uint32_t kMusicFadeStep = 0x40ad80, kMixerIdle = 0x43cbdc, kPendingTrack = 0x43cc44, kMusicPlaying = 0x516a60, kMixerTurnMs = 40;
std::function<bool()> g_music_waits;
uint32_t g_music_step = 0;
void on_music_step(guest::Call& c) {
    const bool playing = original<uint32_t>(kMusicPlaying) != 0, waits = g_music_waits();
    for (int attempt = 0; attempt < 3; ++attempt) {     // the thread may write the flag in between
        if (!playing) original<uint32_t>(kMixerIdle) = !waits;
        c.r.eax = guest::call(g_music_step, {c.args[0]});
        if (playing || waits || original<int32_t>(kPendingTrack) == -1) return;
    }
}

// The engine throws away one random number for every 16 ms on the clock and asks for the time after each. Our runtime moves a
// clock that stands still by 1 ms whenever it was asked 4096 times, so the original's has moved on by the end of that loop.
uint32_t clock_after_seeding(uint32_t start) {
    constexpr uint32_t kMsForEachNumber = 16, kQuestionsForEachMs = 4096;
    uint32_t moved = 0;
    while (moved < (start + moved) / kMsForEachNumber / kQuestionsForEachMs) ++moved;
    return start + moved;
}

class Lockstep {
public:
    explicit Lockstep(const LockstepOptions& o) : options_(o), original_(o.play), ignored_(options_.ignored.begin(), options_.ignored.end()) {}

    LockstepResult run() {
        setup_.data = data::extract(options_.play.game_dir, result_.error);
        if (!setup_.data) return result_;
        for (const char* name : {"gameinf.bin", "hscore.bin"})
            if (fs::path p = options_.play.profile; !p.empty())
                if (const auto text = contents(fs::is_directory(p) ? p / name : p.filename() == name || std::string_view(name) == "gameinf.bin" ? p : fs::path())) files_->files[name] = *text;
        setup_.files = files_;
        setup_.music = std::make_shared<data::MusicFiles>(options_.play.game_dir);
        setup_.sound_output = sounds_;
        setup_.screen = {.height = options_.play.height, .aspect = options_.play.aspect, .blending = options_.play.high_quality, .screen_border = options_.play.screen_border};
        setup_.high_quality = options_.play.high_quality;

        original_.before_start = [this] {
            install_watches();
            g_music_waits = [this] { return game_ && game_->sound.music().silent_ms < kMixerTurnMs; };
            g_music_step = hook_original(kMusicFadeStep, "music on one clock", on_music_step);
        };
        original_.on_step = [this](const Step& s) { step(s); };
        original_.on_input = [this](const std::vector<KeyEvent>& keys) { keys_ = keys; begins_at_ = original_clock(); };
        original_.play(result_.error);
        return result_;
    }
private:
    void step(const Step& s) {
        original_clock_new_picture();
        if (!game_) {                           // here, because sounds are named by the running original's table
            setup_.clock_start = clock_after_seeding(original_.clock_start());
            game_ = std::make_unique<game::Game>(setup_);
            begins_at_ = game_->clock.now();
        }
        for (const KeyEvent& k : keys_) {
            if (k.kind == KeyEvent::Press) game_->keys.press(k.code);
            else if (k.kind == KeyEvent::Release) game_->keys.release(k.code);
            else if (k.kind == KeyEvent::Type) game_->keys.type(k.code);
            else if (!write_word(*game_, k.code, k.value)) std::printf("nothing in the native game mirrors %#x\n", k.code);
        }
        const auto picture = game_->step(begins_at_ - game_->clock.now());
        ++result_.steps;
        Differences d;
        if (!picture) d.push_back({"the program", "has ended", "goes on"});
        else compare(s, *picture, d);
        single_sounds().clear();
        sounds_->calls.clear();
        if (d.empty()) return;
        ++result_.differing;
        report(s, picture.get(), d);
        if (result_.differing >= options_.differing_steps || !picture) original_.stop();
    }

    void compare(const Step& s, const gfx::Frame& picture, Differences& d) {
        const auto add = [&](std::string name, auto ours, auto theirs) { if (ours != theirs) d.push_back({std::move(name), std::format("{}", ours), std::format("{}", theirs)}); };
        const auto shown = observe(*game_);     // what the presentation and the autopilot see
        if (s.state && shown) {
            add("screen", screen_name(shown->screen), screen_name(s.state->screen));
            add("line", shown->menu_line, s.state->menu_line);
            add("takes keys", shown->takes_keys, s.state->takes_keys);
            add("entering a name", shown->entering_name, s.state->entering_name);
            add("died", shown->died, s.state->died);
            add("time over", shown->time_over, s.state->time_over);
        }
        add("clock", game_->clock.now(), original_.picture_time());
        // The original keeps rests of its registration in variables that a round has not set yet. What differs in the first
        // picture counts from the moment on that one of the sides writes it.
        Differences state = differences(*game_, ignored_, 1000);
        if (result_.steps == 1) result_.untouched = state;
        std::erase_if(result_.untouched, [&](const Difference& u) { return std::ranges::find(state, u) == state.end(); });
        for (Difference& one : state) if (std::ranges::find(result_.untouched, one) == result_.untouched.end()) d.push_back(std::move(one));
        const auto& theirs = single_sounds();
        for (size_t i = 0; i < std::max(theirs.size(), sounds_->calls.size()); ++i) {
            const auto text = [&](const std::vector<SingleSoundCall>& v) { return i < v.size() ? std::format("sound {} left {} right {}", v[i].sound, v[i].left, v[i].right) : std::string("none"); };
            add(std::format("single sound {}", i), text(sounds_->calls), text(theirs));
        }
        result_.sounds += theirs.size();
        compare_models(game_->models, d, false, d.size() + 10);
        if (options_.compare_pictures) compare_pictures(picture, s.frame, {}, game_->models, d);
        result_.draws += s.frame.order.size();
        compare_files(d);
    }
    void compare_files(Differences& d) {
        for (const char* name : {"gameinf.bin", "hscore.bin"}) {
            const fs::path file = original_.save_dir() / name;
            std::error_code ec;
            const auto changed = fs::last_write_time(file, ec);
            if (ec ? !files_->files.contains(name) : changed == compared_[name] && files_->writes == writes_) continue;
            compared_[name] = changed;
            ++result_.file_changes;
            const auto ours = files_->read(name), theirs = contents(file);
            if (ours == theirs) continue;
            size_t at = 0;
            if (ours && theirs) while (at < std::min(ours->size(), theirs->size()) && (*ours)[at] == (*theirs)[at]) ++at;
            const auto text = [&](const std::optional<std::string>& f) { return !f ? std::string("no file") : std::format("{} bytes, {:#04x} there", f->size(), at < f->size() ? uint8_t((*f)[at]) : 0); };
            d.push_back({std::format("{} from byte {}", name, at), text(ours), text(theirs)});
        }
        writes_ = files_->writes;
    }
    void report(const Step& s, const gfx::Frame* picture, const Differences& d) {
        std::printf("\nstep %lu differs. Screens: native %s, original %s\n    %-52s %-34s %s\n", s.number, std::string(screen_name(observe(*game_)->screen)).c_str(),
                    s.state ? std::string(screen_name(s.state->screen)).c_str() : "?", "", "native", "original");
        for (size_t i = 0; i < d.size() && i < 40; ++i) std::printf("    %-52s %-34s %s\n", d[i].name.c_str(), d[i].native.c_str(), d[i].original.c_str());
        std::fflush(stdout);
        if (options_.dump.empty() || !picture || result_.differing > 1) return;
        std::error_code ec;
        fs::create_directories(options_.dump, ec);
        save_picture(*picture, options_.dump / "native");
        save_picture(s.frame, options_.dump / "original");
        std::printf("both pictures are in %s\n", options_.dump.c_str());
    }

    LockstepOptions options_;
    OriginalPlayer original_;
    std::vector<std::string_view> ignored_;
    game::Setup setup_;
    std::shared_ptr<FilesInMemory> files_ = std::make_shared<FilesInMemory>();
    std::shared_ptr<SoundCatcher> sounds_ = std::make_shared<SoundCatcher>();
    std::unique_ptr<game::Game> game_;
    std::vector<KeyEvent> keys_;
    uint32_t begins_at_ = 0;
    uint64_t writes_ = 0;
    std::map<std::string, fs::file_time_type> compared_;
    LockstepResult result_;
};
} // namespace

LockstepResult run_lockstep(const LockstepOptions& o) {
    static std::unique_ptr<Lockstep> lockstep;          // threads of the original may outlive the run
    lockstep = std::make_unique<Lockstep>(o);
    return lockstep->run();
}
} // namespace airxonix::reference
