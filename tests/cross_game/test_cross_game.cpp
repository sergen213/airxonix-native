// The same checks on every game the shared runtime supports, with the user's own copies:
//   AXY_GAME_DIR=<folder with AirXonix.exe>  AXY_AIRXONIX_DIR=<folder with program.exe of AirXonix 1.37>
// The game program has a fixed address and its threads cannot be stopped, so every run is a forked child of its own.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdlib>
#include <fstream>
#include <gtest/gtest.h>
#include <iterator>
#include <map>
#include <memory>
#include <set>
#include <sys/mman.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include "airxonix_adapter.h"
#include "core/paths.h"
#include "game/adapter.h"
#include "gfx/reference.h"
#include "guest/guest.h"
#include "guest/snapshot.h"

using namespace axy;
namespace fs = std::filesystem;
namespace {
struct Range { uint32_t begin, end; };
struct Game {
    const char* name;
    const char* variable;
    const char* program;
    const char* app;                    // for Paths
    std::vector<uint64_t> enter;        // steps at which Enter leads from the main menu into the first level
    Range play;                         // code that draws a running level
    uint64_t settle;                    // steps from there until the player is in control
    Range data;                         // writable data of the program
    std::vector<Range> unstable;        // parts of it that hold processor speed and wall-clock time
    const char* engine;                 // module the following addresses are relative to; nullptr = absolute
    uint32_t sound_mode, mix_position, mix_ring;
    uint32_t setup_bytes;
    uint32_t left_key;                  // offset in gameinf.bin of the additional key for "left"
};
const Game kAirXonix{"AirXonix", "AXY_GAME_DIR", "AirXonix.exe", "airxonix-native", {320, 520, 820}, {0x4071c0, 0x408850}, 600, {0x428000, 0x4df000}, {}, "proton", 0x10bac8, 0x10bacc, 0x5f67c, 896, 0x18};
const Game kAirXonix{"AirXonix", "AXY_AIRXONIX_DIR", "program.exe", "airxonix-native", {300, 700}, {0x417b40, 0x418e30}, 40, {0x43c000, 0x5b3800},
    {{0x516a78, 0x516ab4}, {0x5b2140, 0x5b2260}}, nullptr, 0x516a58, 0x516a5c, 0x46a60c, 920, 0x1c};
constexpr uint32_t kRingSamples = 0xac440 / 4, kRingRest = 0x80;
constexpr uint32_t kEnter = 0x0d, kLeft = 0x25, kDown = 0x28;

struct Key { uint64_t step; uint32_t vk; bool down; };
struct Script {
    uint64_t stop = 600;                // the host asks for the end at this step; 0 = the game must end by itself
    bool enter_level = false;
    uint64_t stop_in_level = 0;         // steps after the level started; replaces `stop`
    uint32_t hold_in_level = 0;         // key pressed once the player is in control, and held
    bool lose_focus_while_holding = false, stick_in_level = false;
    std::vector<Key> keys;
    double aspect = 4.0 / 3.0;
    bool sound = false;
    uint64_t snapshot_in_level = 0;     // steps to repeat after restoring
};
constexpr size_t kMaxSteps = 6000;
struct Result {                         // written by the child, read by the parent
    char error[256];
    bool started, crashed, exited, hung;
    uint64_t steps, level_step;
    uint64_t picture[kMaxSteps], state[kMaxSteps];
    int width, height;
    uint32_t world_draws, textures;     // the most in one frame
    uint32_t projected;                 // vertices compared between the world and the engine's own output
    float projection_error;             // largest distance in pixels
    uint32_t shaded, shaded_right;      // objects compared with the engine's own lighting, and those that agree
    uint32_t lit_pixels;                // of the last picture
    uint32_t sound_mode, sound_moves, sound_samples;
    uint32_t held_after_focus_loss;
    uint64_t snapshot_bytes, repeated;
    int64_t diverged;                   // first repeated step that differs, or -1
    int message_boxes;
};

uint64_t mix(uint64_t h, uint64_t v) { return (h ^ v) * 1099511628211ull; }
uint64_t hash_bytes(uint64_t h, const void* p, size_t n) {
    const auto* b = static_cast<const uint8_t*>(p);
    for (; n >= 8; n -= 8, b += 8) { uint64_t v; std::memcpy(&v, b, 8); h = mix(h, v); }
    for (; n; --n) h = mix(h, *b++);
    return h;
}
template <class T> uint64_t hash_vector(uint64_t h, const std::vector<T>& v) { return hash_bytes(mix(h, v.size()), v.data(), v.size() * sizeof(T)); }

class Player final : public win32::Host {
public:
    Player(const Game& g, const Script& s, Result& r) : game_(g), script_(s), r_(r) {}
    void present(std::shared_ptr<gfx::Frame> f) override {
        const uint64_t step = ++now_;
        r_.steps = std::max(r_.steps, step);
        r_.width = f->width; r_.height = f->height;
        r_.world_draws = std::max(r_.world_draws, uint32_t(f->world_draws.size()));
        r_.textures = std::max(r_.textures, uint32_t(f->textures.size()));
        if (step < kMaxSteps) r_.picture[step] = hash_vector(hash_vector(hash_vector(1469598103934665603ull, f->tl_vertices), f->tl_indices), f->world_vertices);
        if (step % 25 == 0) { compare_projection(*f); compare_shading(*f); }
        if (!r_.level_step && std::ranges::any_of(f->world_draws, [&](const auto& d) { return d.caller >= game_.play.begin && d.caller < game_.play.end; })) r_.level_step = step;
        input(step);
        if (script_.sound) { listen(); std::this_thread::sleep_for(std::chrono::milliseconds(8)); }
        const uint64_t stop = script_.stop_in_level ? r_.level_step ? r_.level_step + script_.stop_in_level : kMaxSteps - 1 : script_.stop;
        if ((stop && step >= stop && !script_.snapshot_in_level) || step >= kMaxSteps - 1) { last_picture(*f); guest::request_exit(0); }
    }
    void between_steps() override {
        if (now_ < kMaxSteps) hashed_ = r_.state[now_] = state_hash();
        if (script_.snapshot_in_level && r_.level_step) repeat();
    }
    int message_box(std::string_view t, std::string_view, uint32_t) override { ++r_.message_boxes; error(t); return 1; }
    void error(std::string_view t) { const size_t n = std::min(t.size(), sizeof r_.error - 1); std::memcpy(r_.error, t.data(), n); r_.error[n] = 0; }

private:
    void input(uint64_t step) {
        const auto key = [](uint32_t vk, bool down) { win32::post_key(vk, 0, vk >= 0x25 && vk <= 0x28, down, false); };
        if (script_.enter_level) for (const uint64_t at : game_.enter) { if (step == at) key(kEnter, true); if (step == at + 4) key(kEnter, false); }
        for (const Key& k : script_.keys) if (k.step == step) key(k.vk, k.down);
        if (!r_.level_step) return;
        const uint64_t in = step - r_.level_step;
        if (script_.stick_in_level) win32::set_joystick(0, {true, 0, in >= game_.settle ? -1.f : 0.f, 0});
        if (!script_.hold_in_level) return;
        if (in == game_.settle) key(script_.hold_in_level, true);
        if (script_.lose_focus_while_holding && in == game_.settle + 20) win32::post_focus(false);
        if (script_.lose_focus_while_holding && in == game_.settle + 22) { r_.held_after_focus_loss = win32::key_down(script_.hold_in_level); win32::post_focus(true); }
    }
    uint64_t state_hash() const {
        uint64_t h = 1469598103934665603ull;
        uint32_t at = game_.data.begin;
        for (const Range& skip : game_.unstable) { h = hash_bytes(h, guest::ptr(at), skip.begin - at); at = skip.end; }
        return hash_bytes(h, guest::ptr(at), game_.data.end - at);
    }
    // The captured scene, projected with the captured camera, must land where the engine drew it. The engine keeps the
    // vertices in order when nothing of an object lies outside the picture, so only such objects are compared.
    void compare_projection(const gfx::Frame& f) {
        for (const gfx::TlDraw& t : f.tl_draws) {
            if (t.world < 0) continue;
            const gfx::WorldDraw& w = f.world_draws[size_t(t.world)];
            if (w.kind == gfx::Kind::Particles || w.vertex_count != t.vertex_count) continue;
            const gfx::Camera& c = f.cameras[w.camera];
            const float half_w = float(f.width / 2), half_h = float(f.height / 2);
            float error = 0;
            bool inside = true;
            for (uint32_t i = 0; i < t.vertex_count && inside; ++i) {
                const gfx::Vec3 p = f.world_vertices[w.first_vertex + i].pos;
                const gfx::Vec3 d{p.x + w.origin.x - c.position.x, p.y + w.origin.y - c.position.y, p.z + w.origin.z - c.position.z};
                const auto along = [&](const gfx::Vec3& a) { return d.x * a.x + d.y * a.y + d.z * a.z; };
                const float depth = along(c.forward);
                const gfx::TlVertex& v = f.tl_vertices[t.first_vertex + i];
                const float x = half_w + along(c.right) / depth / c.tan_x * half_w, y = half_h + along(c.down) / depth / c.tan_y * half_h;
                inside = depth > 0 && x > 2 && y > 2 && x < float(f.width - 2) && y < float(f.height - 2);
                error = std::max(error, std::max(std::abs(x - v.x), std::abs(y - v.y)));
            }
            if (inside) { r_.projection_error = std::max(r_.projection_error, error); r_.projected += t.vertex_count; }
        }
    }
    // Normals from the capture, lit like the engine does it, must give the light the engine stored in the vertices.
    // Meshes without normals of their own only have approximate ones, so not every object can agree.
    void compare_shading(const gfx::Frame& f) {
        for (const gfx::WorldDraw& w : f.world_draws) {
            if (w.kind != gfx::Kind::Object || !w.lit || w.camera != 0 || !w.vertex_count) continue;
            bool right = true;
            for (uint32_t i = 0; i < w.vertex_count && right; ++i) {
                const gfx::WorldVertex& v = f.world_vertices[w.first_vertex + i];
                const float facing = -(v.normal.x * f.light.toward.x + v.normal.y * f.light.toward.y + v.normal.z * f.light.toward.z);
                right = std::abs(std::max(facing, 0.f) * f.light.strength + f.light.ambient - v.light) < 0.02f;
            }
            ++r_.shaded; r_.shaded_right += right;
        }
    }
    void last_picture(const gfx::Frame& f) {
        const gfx::Image image = gfx::rasterize(f, f.width, f.height);
        r_.lit_pixels = uint32_t(std::ranges::count_if(image.rgba, [](uint32_t c) { return (c & 0xffffff) != 0; }));
        if (const char* keep = std::getenv("AXY_KEEP_PICTURES")) {
            std::string test = testing::UnitTest::GetInstance()->current_test_info()->name();
            std::ranges::replace(test, '/', '-');
            std::ofstream out(fs::path(keep) / (test + ".ppm"), std::ios::binary);
            out << "P6\n" << image.width << " " << image.height << "\n255\n";
            for (const uint32_t c : image.rgba) out.write(reinterpret_cast<const char*>(&c), 3);
        }
    }
    void listen() {
        const guest::Module* m = game_.engine ? guest::find_module(game_.engine) : nullptr;
        if (game_.engine && !m) return;
        const uint32_t base = m ? m->base : 0;
        r_.sound_mode = guest::ref<uint32_t>(base + game_.sound_mode);
        const uint32_t position = guest::ref<uint32_t>(base + game_.mix_position);
        r_.sound_moves += position != heard_position_;
        heard_position_ = position;
        const auto* ring = guest::ptr<uint32_t>(base + game_.mix_ring);
        r_.sound_samples = std::max(r_.sound_samples, uint32_t(kRingSamples - std::count(ring, ring + kRingSamples, kRingRest)));
    }
    // Snapshot 60 steps into the level, play on, go back, play the same steps again.
    void repeat() {
        std::string why;
        if (!round_ && now_ == r_.level_step + game_.settle) {
            bool resumed = false;
            auto s = guest::take_snapshot(resumed, why);
            if (!resumed) {
                if (!s) { error("snapshot: " + why); guest::request_exit(1); return; }
                r_.snapshot_bytes = guest::snapshot_bytes(*s);
                snapshot_ = std::move(s);
                taken_ = now_;
            }
            ++round_;
            if (resumed) now_ = taken_;
        }
        if (!round_) return;
        const uint64_t step = now_ - taken_;
        if (round_ == 1) {
            first_.push_back(hashed_);
            if (step < script_.snapshot_in_level) return;
            r_.diverged = -1;
            if (!guest::restore_snapshot(snapshot_, why)) { error("restore: " + why); guest::request_exit(1); }
            return;
        }
        if (step < first_.size() && first_[step] != state_hash() && r_.diverged < 0) r_.diverged = int64_t(step);
        r_.repeated = step;
        if (step >= script_.snapshot_in_level) guest::request_exit(0);
    }
    const Game& game_;
    const Script& script_;
    Result& r_;
    uint64_t now_ = 0, hashed_ = 0, taken_ = 0;
    int round_ = 0;
    uint32_t heard_position_ = 0;
    std::shared_ptr<guest::Snapshot> snapshot_;
    std::vector<uint64_t> first_;
};

bool start(const Game& g, const Script& s, const fs::path& game_dir, const fs::path& save_dir, win32::Host& host, std::string& error) {
    const auto fill = [&](auto& o) {
        o.game_dir = game_dir; o.save_dir = save_dir; o.registry_file = save_dir / "registry.ini";
        o.aspect = s.aspect; o.sound = s.sound; o.joystick = s.stick_in_level; o.sleep_really = false;
    };
    if (s.stick_in_level) win32::set_joystick(0, {true, 0, 0, 0});    // the engine looks for sticks once, at its start
    if (&g == &kAirXonix) { airxonix::StartOptions o; fill(o); return airxonix::start_game(o, host, error); }
    airxonix::StartOptions o; fill(o); return airxonix::start_game(o, host, error);
}

std::map<std::string, std::pair<uintmax_t, fs::file_time_type>> listing(const fs::path& dir) {
    std::map<std::string, std::pair<uintmax_t, fs::file_time_type>> out;
    for (const auto& e : fs::recursive_directory_iterator(dir)) out[fs::relative(e.path(), dir)] = {e.is_regular_file() ? e.file_size() : 0, e.last_write_time()};
    return out;
}

class CrossGame : public testing::TestWithParam<const Game*> {
protected:
    void SetUp() override {
        const char* dir = std::getenv(game().variable);
        if (!dir) GTEST_SKIP() << game().variable << " is not set";
        game_dir_ = dir;
        ASSERT_TRUE(resolve_nocase(game_dir_, game().program)) << game_dir_;
        std::string t = (fs::temp_directory_path() / "axy-cross-XXXXXX").string();
        ASSERT_NE(::mkdtemp(t.data()), nullptr);
        dir_ = t;
    }
    void TearDown() override { std::error_code ec; if (!dir_.empty()) fs::remove_all(dir_, ec); }
    const Game& game() const { return *GetParam(); }

    // Plays the script in a child. Without `clean`, the caller judges how it ended.
    std::unique_ptr<Result> play(const Script& s, const fs::path& save, const fs::path& game_dir, bool clean = true) {
        auto* shared = static_cast<Result*>(::mmap(nullptr, sizeof(Result), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0));
        EXPECT_NE(shared, MAP_FAILED);
        const pid_t child = ::fork();
        if (child == 0) {
            ::alarm(240);
            static Player player(game(), s, *shared);
            std::string error;
            if (!start(game(), s, game_dir, save, player, error)) { player.error(error); ::_exit(3); }
            shared->started = true;
            const auto begin = std::chrono::steady_clock::now();
            while (!guest::has_exited() && std::chrono::steady_clock::now() - begin < std::chrono::seconds(200)) std::this_thread::sleep_for(std::chrono::milliseconds(2));
            shared->exited = guest::has_exited(); shared->hung = !shared->exited; shared->crashed = guest::crashed();
            std::this_thread::sleep_for(std::chrono::milliseconds(50));   // the guest's threads leave their last call
            win32::shutdown();
            ::_exit(shared->crashed || shared->hung ? 4 : 0);
        }
        int status = 0;
        EXPECT_EQ(::waitpid(child, &status, 0), child);
        auto result = std::make_unique<Result>(*shared);
        ::munmap(shared, sizeof(Result));
        if (clean) {
            EXPECT_TRUE(WIFEXITED(status) && WEXITSTATUS(status) == 0) << "status " << status << " after step " << result->steps << ": " << result->error;
            EXPECT_TRUE(result->started && result->exited && !result->crashed) << result->error;
            EXPECT_EQ(result->message_boxes, 0) << result->error;
        }
        return result;
    }
    std::unique_ptr<Result> play(const Script& s, const char* save = "saves") { return play(s, dir_ / save, game_dir_); }
    std::string read(const char* save) { std::ifstream in(dir_ / "saves" / save, std::ios::binary); return std::string(std::istreambuf_iterator<char>(in), {}); }
    fs::path dir_, game_dir_;
};
Script level(uint64_t steps) { Script s; s.enter_level = true; s.stop_in_level = steps; return s; }
uint64_t first_difference(const uint64_t* a, const uint64_t* b, uint64_t n) { for (uint64_t i = 1; i <= n; ++i) if (a[i] != b[i]) return i; return 0; }
} // namespace

TEST_P(CrossGame, StartsAndDrawsTheMenu) {
    const auto r = play({});
    EXPECT_EQ(r->steps, 600u);
    EXPECT_EQ(r->width, 1280); EXPECT_EQ(r->height, 960);
    EXPECT_GT(r->world_draws, 0u);
    EXPECT_GE(r->textures, 2u);
    EXPECT_GT(r->lit_pixels, 1280u * 960 / 4);
    EXPECT_EQ(r->level_step, 0u);
}
TEST_P(CrossGame, EntersTheFirstLevel) {
    const auto r = play(level(300));
    ASSERT_GT(r->level_step, 0u);
    EXPECT_EQ(r->steps, r->level_step + 300);
    EXPECT_GT(r->world_draws, 10u);
    EXPECT_GT(r->lit_pixels, 1280u * 960 / 4);
}
TEST_P(CrossGame, CapturedSceneProjectsToTheOriginalPicture) {
    const auto r = play(level(300));
    EXPECT_GT(r->projected, 10'000u);
    EXPECT_LT(r->projection_error, 0.1f);
}
TEST_P(CrossGame, CapturedNormalsGiveTheOriginalLight) {
    const auto r = play(level(game().settle + 300));
    RecordProperty("objects", int(r->shaded)); RecordProperty("agree", int(r->shaded_right));
    EXPECT_GT(r->shaded, 100u);
    EXPECT_GT(r->shaded_right, r->shaded / 4) << r->shaded_right << " of " << r->shaded;
}
TEST_P(CrossGame, WideViewKeepsHeightAndProjection) {
    Script s = level(300);
    s.aspect = 16.0 / 9.0;
    const auto r = play(s);
    EXPECT_EQ(r->height, 960); EXPECT_NEAR(r->width, 960 * 16 / 9, 2);
    EXPECT_GT(r->projected, 10'000u);
    EXPECT_LT(r->projection_error, 0.1f);
}
TEST_P(CrossGame, TwoRunsAreIdentical) {
    const auto a = play(level(600), "a"), b = play(level(600), "b");
    ASSERT_EQ(a->steps, b->steps);
    EXPECT_EQ(first_difference(a->picture, b->picture, a->steps), 0u);
    EXPECT_EQ(first_difference(a->state, b->state, a->steps - 1), 0u);
    EXPECT_NE(a->state[a->level_step], a->state[a->steps - 1]);
}
TEST_P(CrossGame, AHeldKeyChangesTheGame) {
    Script s = level(game().settle + 160);
    const auto idle = play(s, "idle");
    s.hold_in_level = kLeft;
    const auto held = play(s, "held");
    ASSERT_GT(idle->level_step, 0u);
    ASSERT_EQ(idle->steps, held->steps);
    const uint64_t at = first_difference(idle->picture, held->picture, idle->steps), pressed = idle->level_step + game().settle;
    EXPECT_GT(at, pressed);
    EXPECT_LT(at, pressed + 20);
}
TEST_P(CrossGame, TheJoystickReachesTheGame) {
    // The engine reports a stick as key codes above 0xff, 0x101 for left. The games use it once the player has assigned
    // that code to a direction, so the options file gets it as the additional key for "left".
    play({});
    const uint32_t stick_left = 0x101;
    std::string info = read("gameinf.bin");
    ASSERT_GE(info.size(), game().left_key + 4);
    std::memcpy(info.data() + game().left_key, &stick_left, 4);
    for (const char* n : {"pushed", "idle"}) { fs::create_directories(dir_ / n); std::ofstream(dir_ / n / "gameinf.bin", std::ios::binary) << info; }
    Script s = level(game().settle + 160);
    const auto idle = play(s, "idle");
    s.stick_in_level = true;
    const auto pushed = play(s, "pushed");
    ASSERT_GT(idle->level_step, 0u);
    ASSERT_EQ(idle->level_step, pushed->level_step);
    const uint64_t at = first_difference(idle->picture, pushed->picture, idle->steps), moved = idle->level_step + game().settle;
    EXPECT_GT(at, moved);
    EXPECT_LT(at, moved + 20);
}
TEST_P(CrossGame, LosingFocusReleasesKeysAndTheGameGoesOn) {
    Script s = level(game().settle + 160);
    s.hold_in_level = kLeft; s.lose_focus_while_holding = true;
    const auto r = play(s);
    EXPECT_EQ(r->steps, r->level_step + game().settle + 160);
    EXPECT_EQ(r->held_after_focus_loss, 0u);
}
TEST_P(CrossGame, SnapshotRestoresTheGameExactly) {
    Script s = level(400);
    s.snapshot_in_level = 300;
    const auto r = play(s);
    EXPECT_GT(r->snapshot_bytes, 1u << 20);
    EXPECT_EQ(r->repeated, 300u);
    EXPECT_EQ(r->diverged, -1);
}
TEST_P(CrossGame, PlaysSound) {
    if (!resolve_nocase(game_dir_, "music/29.mus") || !resolve_nocase(game_dir_, "music/00.mus")) GTEST_SKIP() << "this copy has no music folder";
    const char* driver = std::getenv("SDL_AUDIO_DRIVER");
    if (!driver || std::string_view(driver) != "dummy") GTEST_SKIP() << "only with SDL_AUDIO_DRIVER=dummy";
    Script s;
    s.sound = true;
    const auto r = play(s);
    EXPECT_NE(r->sound_mode, 0u);           // the engine accepted DirectSound
    EXPECT_GT(r->sound_moves, 10u);         // its sound thread follows the device
    EXPECT_GT(r->sound_samples, 1000u);     // and mixes more than silence
}
TEST_P(CrossGame, WritesOnlyIntoItsOwnSaveDirectory) {
    const auto before = listing(game_dir_);
    play(level(50));
    EXPECT_EQ(listing(game_dir_), before);
    std::set<std::string> top, saves;
    for (const auto& e : fs::directory_iterator(dir_)) top.insert(e.path().filename());
    for (const auto& [name, info] : listing(dir_ / "saves")) saves.insert(name);
    EXPECT_EQ(top, std::set<std::string>{"saves"});
    for (const char* n : {"setup.bin", "gameinf.bin", "initlog.txt"}) EXPECT_TRUE(saves.contains(n)) << n;
    EXPECT_EQ(fs::file_size(dir_ / "saves/setup.bin"), game().setup_bytes);
}
TEST_P(CrossGame, KeepsItsProfileOverARestart) {
    play({});
    std::string info = read("gameinf.bin");
    ASSERT_GE(info.size(), 12u);
    const float volume = 250;                // the third number is the music volume in both games
    std::memcpy(info.data() + 8, &volume, 4);
    std::ofstream(dir_ / "saves/gameinf.bin", std::ios::binary) << info;
    play({});
    EXPECT_EQ(read("gameinf.bin"), info);
}
TEST_P(CrossGame, LeavingTheMenuEndsTheGame) {
    Script s;
    s.stop = 0;
    // Both menus have five lines; the last one is Exit.
    for (uint64_t at = 320; at < 440; at += 30) s.keys.insert(s.keys.end(), {{at, kDown, true}, {at + 4, kDown, false}});
    // The first Enter chooses it, the later ones leave the closing screen that AirXonix shows until a key is pressed.
    for (uint64_t at = 460; at < 1800; at += 200) s.keys.insert(s.keys.end(), {{at, kEnter, true}, {at + 4, kEnter, false}});
    const auto r = play(s);
    EXPECT_GT(r->steps, 460u);
    EXPECT_LT(r->steps, 2000u);
}
TEST_P(CrossGame, AMissingProgramIsAnErrorNotACrash) {
    fs::create_directories(dir_ / "empty");
    const auto r = play({}, dir_ / "saves", dir_ / "empty", false);
    EXPECT_FALSE(r->started);
    EXPECT_NE(std::string(r->error).find("not found"), std::string::npos) << r->error;
}
// Addresses are valid for one build only: a program with other code at a hooked place must be refused before it runs.
TEST_P(CrossGame, AnotherBuildIsRefused) {
    if (&game() != &kAirXonix) GTEST_SKIP() << "only hooks inside the program depend on its code";
    fs::create_directories(dir_ / "changed");
    fs::copy_file(*resolve_nocase(game_dir_, game().program), dir_ / "changed/program.exe");
    std::fstream f(dir_ / "changed/program.exe", std::ios::in | std::ios::out | std::ios::binary);
    f.seekp(0xbea0);                         // RenderObject; sections lie in the file as in memory
    f.put(0x56);
    f.close();
    const auto r = play({}, dir_ / "saves", dir_ / "changed", false);
    EXPECT_FALSE(r->started);
    EXPECT_NE(std::string(r->error).find("engine code differs"), std::string::npos) << r->error;
}
INSTANTIATE_TEST_SUITE_P(Games, CrossGame, testing::Values(&kAirXonix, &kAirXonix), [](const auto& i) { return std::string(i.param->name); });

TEST(CrossGamePaths, GamesShareNoDirectory) {
    std::set<fs::path> all;
    for (const Game* g : {&kAirXonix, &kAirXonix}) { const Paths p = Paths::from_environment(g->app); all.insert({p.data, p.config, p.cache, p.state}); }
    EXPECT_EQ(all.size(), 8u);
}
