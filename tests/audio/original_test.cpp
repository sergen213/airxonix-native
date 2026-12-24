// Compares the scene with what the original's own mixer makes of the same calls, in the user's copies of the game. Nothing is
// played aloud: SDL's dummy driver takes the sound. One forked child per run, as in tests/original.
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <gtest/gtest.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include "../original/builds_under_test.h"
#include "audio/scene.h"
#include "game/adapter.h"
#include "game/sound_map.h"
#include "game/state_hash.h"
#include "guest/guest.h"
#include "guest/snapshot.h"

using namespace axy;
using namespace airxonix;
namespace fs = std::filesystem;
namespace {
constexpr uint32_t kMixPosition = 0x516a5c, kMixRing = 0x46a60c, kRingFrames = 88200;
constexpr int kRest = 0x80, kAhead = 1400;
constexpr size_t kMaxSteps = 2400;

struct Compared {                       // levels of 64; [0] left, [1] right
    char what[24];
    int original[2];                    // the whole level that explains every sample of the original
    double posted[2], ours[2];          // what the scene was told, and what it plays when fitted to the recording
    double like[2];                     // correlation of the two
    double late;                        // seconds between the two, for sounds that last
};
struct Report {
    char error[256];
    bool finished, connected, was_active;
    int count;
    Compared compared[32];
    int timed;
    double posted[16], mixed[16];       // seconds, of the same events
    uint64_t steps, state[kMaxSteps];
    int most_singles;
    bool snapshot_kept, loops_came_back, music_came_back;
    double restored_music_late;
};
enum class Job { Compare, Play, Snapshot };

float f(guest::addr reference) { return guest::ref<float>(guest_address(reference)); }
struct Tap {                            // the engine's ring, beginning with the next frame to be heard
    std::vector<int> all;
    uint32_t position;
};
uint32_t mix_position() { return guest::ref<uint32_t>(guest_address(kMixPosition)); }
Tap tap(uint32_t frames) {
    Tap t{{}, mix_position()};
    const int* ring = guest::ptr<int>(guest_address(kMixRing));
    for (uint32_t i = 0; i < frames; ++i) for (uint32_t c = 0; c < 2; ++c) t.all.push_back(ring[(t.position / 8 + i) % kRingFrames * 2 + c]);
    return t;
}
void after_mixing() {                   // the engine's thread has just done its work and sleeps for 40 ms
    const uint32_t old = mix_position();
    for (int i = 0; i < 400 && mix_position() == old; ++i) std::this_thread::sleep_for(std::chrono::microseconds(250));
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
}
double dot(const std::vector<double>& a, const std::vector<double>& b) { double s = 0; for (size_t i = 0; i < a.size(); ++i) s += a[i] * b[i]; return s; }
std::vector<double> recording(const audio::Sample& s, int64_t from, size_t n, bool loop) {
    std::vector<double> out;
    for (size_t i = 0; i < n; ++i) { int64_t at = from + int64_t(i); if (loop) at = (at % s.length() + s.length()) % s.length(); out.push_back(at < s.length() ? s.frames()[at] : 0); }
    return out;
}
// Fits both to the recording. `difference`: what the original added, 128 = full scale.
Compared compare(const char* what, const std::vector<int>& difference, const audio::SamplePtr& s, const audio::Levels& levels, int64_t from, bool loop) {
    Compared out{};
    std::strncpy(out.what, what, sizeof out.what - 1);
    const size_t n = difference.size() / 2;
    audio::Scene scene;
    scene.set_active(true);
    constexpr size_t kDelay = 64, kFade = 400;        // the limiter's; lasting sounds fade in
    if (loop) { audio::Scene::State st; st[0] = {1, s, from - int64_t(kFade), levels}; scene.set_state(st); } else scene.play(s, levels, 100);
    const size_t skip = kDelay + (loop ? kFade : 0);
    std::vector<float> ours((n + skip) * 2);
    scene.render(ours.data(), int(n + skip), audio::Sample::kRate, false, 100);
    const auto x = recording(*s, from, n, loop);
    for (size_t c = 0; c < 2; ++c) {
        std::vector<double> a, b;
        for (size_t i = 0; i < n; ++i) { a.push_back(difference[i * 2 + c] / 128.); b.push_back(ours[(i + skip) * 2 + c]); }
        out.original[c] = -1;
        for (int level = 0; level < 96 && out.original[c] < 0; ++level) {
            size_t i = 0;
            while (i < n && difference[i * 2 + c] == int(level * std::lround(x[i] * 128) / 64)) ++i;
            if (i == n) out.original[c] = level;
        }
        out.posted[c] = 64 * (c ? levels.right : levels.left);
        out.ours[c] = 64 * dot(b, x) / std::max(dot(x, x), 1e-9);
        out.like[c] = dot(a, b) / std::sqrt(std::max(dot(a, a) * dot(b, b), 1e-12));
    }
    return out;
}
// Where in the recording the engine's ring is.
int64_t locate(const std::vector<int>& ring, const audio::Sample& s, int64_t near, int64_t range) {
    constexpr size_t n = 1000;
    std::vector<double> a;
    for (size_t i = 0; i < n; ++i) a.push_back(ring[i * 2] + ring[i * 2 + 1] - 2 * kRest);
    double best = -2; int64_t at = near;
    for (int64_t d = -range; d <= range; ++d) {
        const auto x = recording(s, near + d, n, true);
        const double like = dot(a, x) / std::sqrt(std::max(dot(a, a) * dot(x, x), 1e-12));
        if (like > best) { best = like; at = near + d; }
    }
    return at;
}

class Listener final : public win32::Host {
public:
    Listener(Job job, audio::Output output, Report& r) : job_(job), output_(output), r_(r) {}
    void present(std::shared_ptr<gfx::Frame>) override {
        ++step_;
        if (step_ == 1) {
            proton::SoundMap map;
            if (!fill_sound_map(map)) { fail("the sound code of this build is not where it is expected"); return; }
            if (!audio::scene_connected()) proton::install_sound(map);
            r_.connected = audio::scene_connected();
            proton::set_sound_output(output_);
        }
        if (job_ == Job::Compare) std::this_thread::sleep_for(std::chrono::milliseconds(8));
        const auto key = [](uint32_t vk, bool down) { win32::post_key(vk, 0, false, down, false); };
        if (job_ != Job::Compare) for (const uint64_t at : {120, 280}) { if (step_ == at) key(0x0d, true); if (step_ == at + 4) key(0x0d, false); }
        if (job_ == Job::Play && step_ > 400) win32::post_key(0x25 + uint32_t(step_ / 50 % 4), 0, true, step_ % 50 < 40, false);
        r_.most_singles = std::max(r_.most_singles, int(audio::scene().save().size()));
        r_.was_active |= audio::scene().active();
        if (job_ == Job::Play && step_ == 1500) { r_.finished = true; guest::request_exit(0); }
    }
    void between_steps() override {
        if (step_ < kMaxSteps && step_ % 10 == 0) r_.state[step_] = simulation();
        r_.steps = step_;
        if (job_ == Job::Compare && step_ == 60) { compare_all(); guest::request_exit(0); }
        if (job_ == Job::Snapshot) snapshot();
    }
    int message_box(std::string_view t, std::string_view, uint32_t) override { fail(t); return 1; }
    void error(std::string_view t) { const size_t n = std::min(t.size(), sizeof r_.error - 1); std::memcpy(r_.error, t.data(), n); }

private:
    void fail(std::string_view t) { error(t); guest::request_exit(1); }
    // state_hash() is for runs without sound: these few variables are the engine thread's, too, and follow the real time.
    static uint64_t simulation() {
        uint64_t hash = 1469598103934665603ull;
        const std::string_view all = writable_data();
        const auto skip = [&](uint32_t at) {
            return (at >= guest_address(0x43cbd0) && at < guest_address(0x43cc48)) || (at >= (guest_address(0x44bf68) & ~7u) && at < guest_address(0x516ab0) + 8) || (at >= (guest_address(0x5b2140) & ~7u) && at < guest_address(0x5b2260) + 8);
        };
        for (uint32_t i = 0; i + 8 <= all.size(); i += 8) if (!skip(kWritableDataBegin + i)) { uint64_t v; std::memcpy(&v, all.data() + i, 8); hash = (hash ^ v) * 1099511628211ull; }
        return hash;
    }
    static uint32_t bits(float x) { return std::bit_cast<uint32_t>(x); }
    void step_engine(uint32_t ms = 0) { guest::call(guest_address(0x40ad80), {ms}); } // what the engine does once per picture
    void single(const char* what, uint32_t function, std::initializer_list<uint32_t> args) {
        after_mixing();
        const Tap before = tap(kRingFrames);
        const double posted = audio::Scene::now();
        guest::call(guest_address(function), args);
        const Tap after = tap(kRingFrames);
        const auto all = audio::scene().save();
        if (after.position != before.position || all.empty()) { fail("the engine mixed at the wrong moment"); return; }
        const auto& s = all.back();
        std::vector<int> d;
        for (size_t i = size_t(kAhead) * 2; i < size_t(kAhead + std::min<int64_t>(s.sample->length(), 60000)) * 2; ++i) d.push_back(after.all[i] - before.all[i]);
        Compared c = compare(what, d, s.sample, s.levels, 0, false);
        r_.compared[r_.count++] = c;
        if (r_.timed < 16) { r_.posted[r_.timed] = posted; r_.mixed[r_.timed++] = stream_seconds(before.position); }
    }
    double stream_seconds(uint32_t position) {   // the ring's position without its wraps
        if (position < last_position_) turns_ += double(kRingFrames) / audio::Sample::kRate;
        last_position_ = position;
        return turns_ + position / 8. / audio::Sample::kRate;
    }
    void lasting(const char* what, int slot, int64_t range) {
        after_mixing();
        const Tap t = tap(kAhead - 200);
        step_engine();                          // posts the state of this moment
        const auto now = audio::scene().state()[size_t(slot)];
        if (!now.sample) { fail(std::string("nothing posted: ") + what); return; }
        const int64_t at = locate(t.all, *now.sample, now.start, std::min(range, now.sample->length() / 2));
        std::vector<int> d;
        for (const int v : t.all) d.push_back(v - kRest);
        Compared c = compare(what, d, now.sample, now.levels, at, true);
        c.late = std::remainder(double(now.start - at), double(now.sample->length())) / audio::Sample::kRate;
        r_.compared[r_.count++] = c;
    }
    void compare_all() {
        const float x = f(0x44c0d4), y = f(0x44c0d8), z = f(0x44c0dc), near = f(0x44c0c8);
        // The menu leaves the ears where they were at the start; a listener who looks along y and leans to one side.
        const float ears[6]{-0.9f, 0.3f, 0.316f, 0.8f, 0.6f, 0};
        std::memcpy(guest::ptr<float>(guest_address(0x44c0b0)), ears, sizeof ears);
        const auto placed = [&](const char* what, uint32_t sound, float dx, float dy, float dz, float volume) {
            single(what, 0x40ab40, {sound, bits(x + dx * near), bits(y + dy * near), bits(z + dz * near), bits(volume)});
        };
        std::vector<uint32_t> sounds;
        for (uint32_t i = 0; i < 64 && sounds.size() < 3; ++i) if (guest::ref<uint32_t>(guest_address(0x44c1ec) + i * 16) && guest::ref<uint32_t>(guest_address(0x44c1ec) + i * 16 + 4) > 3000) sounds.push_back(i);
        if (sounds.size() < 3) { fail("no sounds in the bank"); return; }
        single("plain", 0x40ab00, {sounds[0]});
        placed("near left", sounds[1], -1, 0.3f, 0, 1);
        placed("near right", sounds[1], 1, 0.3f, 0, 1);
        placed("far", sounds[2], 0.5f, 3, 1, 1);
        placed("behind, quiet", sounds[0], 0, -1.5f, 0, 0.5f);
        placed("too near", sounds[2], 0.05f, 0, 0, 1);
        single("plain", 0x40ab00, {sounds[2]});
        // Loops alone, without the music.
        auto& music = guest::ref<uint32_t>(guest_address(0x516a60));
        const uint32_t was = music;
        music = 0;
        const uint32_t voice = guest::call(guest_address(0x40aba0), {sounds[1], bits(x - near), bits(y + near), bits(z), bits(1)});
        if (voice != 1) { fail("the first loop is not number 1"); return; }
        std::this_thread::sleep_for(std::chrono::milliseconds(4500)); // everything else has run out
        lasting("loop left", 0, INT32_MAX);
        guest::call(guest_address(0x40ac20), {voice, bits(x + near * 2), bits(y), bits(z)});
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        lasting("loop moved right", 0, INT32_MAX);
        guest::call(guest_address(0x40ac50), {voice});
        music = was;
        step_engine(60'000);                                         // any fading is over
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        lasting("music", audio::Scene::kLasting - 1, 6000);
        r_.finished = !r_.error[0];
    }
    void snapshot() {
        std::string why;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        if (step_ >= 700 && !snapshot_ && !again_ && audio::scene().state().back().id) {
            guest::call(guest_address(0x40ab00), {long_sound()});
            bool resumed = false;
            auto s = guest::take_snapshot(resumed, why);
            if (resumed) { again_ = true; return; }
            if (!s) { fail("snapshot: " + why); return; }
            before_ = audio::scene().state();
            snapshot_ = std::move(s);
            taken_ = step_;
            return;
        }
        if (!again_ && !snapshot_) return;
        if (!again_ && step_ < taken_ + 60) return;
        if (!again_) { if (!guest::restore_snapshot(snapshot_, why)) fail("restore: " + why); return; }
        if (!again_ || ++after_ < 3) return;
        for (const auto& s : audio::scene().save()) r_.snapshot_kept |= s.sample->length() > 3000;
        const auto now = audio::scene().state();
        r_.loops_came_back = true;
        for (size_t i = 0; i < now.size(); ++i) {
            const bool same = (now[i].id != 0) == (before_[i].id != 0) && now[i].sample == before_[i].sample && (!now[i].id || now[i].id != before_[i].id);
            if (i + 1 < now.size()) r_.loops_came_back &= same;
            else r_.music_came_back = now[i].id && now[i].id != before_[i].id && now[i].sample->length() == before_[i].sample->length();
        }
        const size_t m = now.size() - 1;
        if (r_.music_came_back) r_.restored_music_late = std::remainder(double(now[m].start - before_[m].start), double(now[m].sample->length())) / audio::Sample::kRate;
        r_.finished = true;
        guest::request_exit(0);
    }
    static uint32_t long_sound() {
        uint32_t best = 0, most = 0;
        for (uint32_t i = 0; i < 64; ++i) if (const uint32_t n = guest::ref<uint32_t>(guest_address(0x44c1ec) + i * 16 + 4); guest::ref<uint32_t>(guest_address(0x44c1ec) + i * 16) && n > most) { most = n; best = i; }
        return best;
    }
    const Job job_;
    const audio::Output output_;
    Report& r_;
    uint64_t step_ = 0, taken_ = 0;
    uint32_t last_position_ = 0;
    double turns_ = 0;
    std::shared_ptr<guest::Snapshot> snapshot_;
    audio::Scene::State before_;
    bool again_ = false;
    int after_ = 0;
};

class OriginalSound : public testing::TestWithParam<const char*> {
protected:
    void SetUp() override {
        const fs::path* dir = airxonix::test::game_of(GetParam());
        if (!dir) GTEST_SKIP() << "no copy of the build " << GetParam() << " (AIRXONIX_GAME_DIR, AIRXONIX_GAMES_DIR)";
        game_dir_ = *dir;
        std::string t = (fs::temp_directory_path() / "airxonix-sound-XXXXXX").string();
        ASSERT_NE(::mkdtemp(t.data()), nullptr);
        dir_ = t;
    }
    void TearDown() override { std::error_code ec; if (!dir_.empty()) fs::remove_all(dir_, ec); }
    std::unique_ptr<Report> run(Job job, audio::Output output, const char* save) {
        auto* shared = static_cast<Report*>(::mmap(nullptr, sizeof(Report), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0));
        const pid_t child = ::fork();
        if (child == 0) {
            ::alarm(120);
            static Listener listener(job, output, *shared);
            StartOptions o;
            o.game_dir = game_dir_; o.save_dir = dir_ / save; o.registry_file = o.save_dir / "registry.ini"; o.sleep_really = false;
            std::string error;
            if (!start_game(o, listener, error)) { listener.error(error); ::_exit(3); }
            while (!guest::has_exited()) std::this_thread::sleep_for(std::chrono::milliseconds(2));
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            win32::shutdown();
            ::_exit(guest::crashed() ? 4 : 0);
        }
        int status = 0;
        EXPECT_EQ(::waitpid(child, &status, 0), child);
        auto r = std::make_unique<Report>(*shared);
        ::munmap(shared, sizeof(Report));
        EXPECT_TRUE(WIFEXITED(status) && WEXITSTATUS(status) == 0) << "status " << status << ": " << r->error;
        EXPECT_TRUE(r->finished && r->connected) << r->error;
        return r;
    }
    fs::path game_dir_, dir_;
};
} // namespace

TEST_P(OriginalSound, LevelsAndTimesAreTheEngines) {
    const auto r = run(Job::Compare, audio::Output::Clean, "a");
    for (int i = 0; i < r->count; ++i) {
        const Compared& c = r->compared[i];
        printf("%-18s original %2d %2d  posted %6.2f %6.2f  played %6.2f %6.2f  alike %.4f %.4f  late %+.1f ms\n", c.what, c.original[0], c.original[1], c.posted[0], c.posted[1],
               c.ours[0], c.ours[1], c.like[0], c.like[1], c.late * 1000);
        const bool rounded = std::strncmp(c.what, "plain", 5) && std::strcmp(c.what, "music"); // the others are cut
        for (int e = 0; e < 2; ++e) {
            ASSERT_GE(c.original[e], 0) << c.what;
            EXPECT_NEAR(c.posted[e], c.original[e], rounded ? 0.501 : 1.0) << c.what;
            EXPECT_NEAR(c.ours[e], c.posted[e], 0.05 * c.posted[e] + 0.05) << c.what; // the recordings reach a little beyond the filter
            if (c.original[e] > 10) { EXPECT_GT(c.like[e], 0.97) << c.what; }
        }
        EXPECT_LT(std::abs(c.late), 0.045) << c.what;              // the engine mixes every 40 ms
    }
    EXPECT_EQ(r->count, 10);
    for (int i = 1; i < r->timed; ++i) {
        const double late = (r->posted[i] - r->posted[0]) - (r->mixed[i] - r->mixed[0]);
        printf("event %d: %+.1f ms\n", i, late * 1000);
        EXPECT_LT(std::abs(late), 0.045);
    }
}
TEST_P(OriginalSound, TheGameRunsTheSameWhateverIsHeard) {
    const auto a = run(Job::Play, audio::Output::Original, "a"), b = run(Job::Play, audio::Output::Clean, "b"), c = run(Job::Play, audio::Output::Headphones, "c");
    ASSERT_EQ(a->steps, b->steps); ASSERT_EQ(a->steps, c->steps);
    for (uint64_t i = 1; i < a->steps; ++i) { ASSERT_EQ(a->state[i], b->state[i]) << i; ASSERT_EQ(a->state[i], c->state[i]) << i; }
    EXPECT_FALSE(a->was_active); EXPECT_TRUE(b->was_active); EXPECT_TRUE(c->was_active);
    EXPECT_LE(b->most_singles, audio::Scene::kMaxSingles + 256);  // unlimited speed
    printf("most single sounds at once: %d %d\n", b->most_singles, c->most_singles);
}
TEST_P(OriginalSound, ASnapshotBringsItsSoundsBack) {
    const auto r = run(Job::Snapshot, audio::Output::Clean, "a");
    EXPECT_TRUE(r->snapshot_kept); EXPECT_TRUE(r->loops_came_back); EXPECT_TRUE(r->music_came_back);
    EXPECT_LT(std::abs(r->restored_music_late), 0.25);
    printf("music %+.1f ms\n", r->restored_music_late * 1000);
}
INSTANTIATE_TEST_SUITE_P(Builds, OriginalSound, testing::Values("milka-en", "greenstreet-en", "milka-bs", "milka-hr", "milka-sr", "milka-sl"), [](const auto& i) { std::string s = i.param; std::ranges::replace(s, '-', '_'); return s; });
