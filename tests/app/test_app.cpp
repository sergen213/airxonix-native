// The parts of the application that work without the game.
#include <chrono>
#include <fstream>
#include <gtest/gtest.h>
#include <thread>
#include "app/headless.h"
#include "app/keys.h"
#include "app/options.h"
#include "app/overlay.h"
#include "app/replay.h"
#include "app/timeline.h"

using namespace airxonix;
using namespace std::chrono_literals;
namespace fs = std::filesystem;
namespace {
struct Dir {
    Dir() { std::string t = (fs::temp_directory_path() / "axy-app-XXXXXX").string(); if (::mkdtemp(t.data())) path = t; }
    ~Dir() { fs::remove_all(path); }
    fs::path path;
};
gfx::FramePtr frame(uint64_t tick) { auto f = std::make_shared<gfx::Frame>(); f->tick = tick; return f; }
InputEvent key(int vk, int down) { return {InputEvent::Key, vk, down, 0, {}}; }
} // namespace

// ---- timeline: the simulation's pace must not depend on how often pictures are taken
TEST(Timeline, StepsFollowRealTimeWhateverTheViewer) {
    for (const auto pause : {0ms, 3ms, 33ms}) {
        Timeline t(10);
        std::atomic<bool> run{true};
        std::thread guest([&] { for (uint64_t i = 1; t.submit(frame(i)) && run; ++i) {} });
        const auto begin = Timeline::Clock::now();
        while (Timeline::Clock::now() - begin < 500ms) { t.view(Timeline::Clock::now(), false); if (pause > 0ms) std::this_thread::sleep_for(pause); }
        const double expected = std::chrono::duration<double, std::milli>(Timeline::Clock::now() - begin).count() / 10;
        const uint64_t steps = t.steps();
        run = false; t.close(); guest.join();
        EXPECT_NEAR(double(steps), expected, 6) << "viewer pause " << pause.count() << " ms";
    }
}
TEST(Timeline, AlphaAdvancesMonotonicallyAndPairsAreAdjacent) {
    Timeline t(10);
    std::thread guest([&] { for (uint64_t i = 1; t.submit(frame(i)); ++i) {} });
    std::this_thread::sleep_for(60ms);
    double last = 0;
    for (int i = 0; i < 300; ++i) {
        const auto v = t.view(Timeline::Clock::now(), false);
        ASSERT_TRUE(v.current);
        if (v.previous) { EXPECT_EQ(v.previous->tick + 1, v.current->tick); }
        EXPECT_GE(v.alpha, 0); EXPECT_LE(v.alpha, 1);
        const double at = double(v.current->tick) - 1 + v.alpha;
        EXPECT_GE(at, last - 1e-3);
        last = at;
        std::this_thread::sleep_for(1ms);
    }
    t.close(); guest.join();
}
TEST(Timeline, PauseStopsAndSingleStepsAdvanceByOne) {
    Timeline t(5);
    std::thread guest([&] { for (uint64_t i = 1; t.submit(frame(i)); ++i) {} });
    std::this_thread::sleep_for(50ms);
    t.set_paused(true);
    std::this_thread::sleep_for(30ms);
    const uint64_t at = t.steps();
    std::this_thread::sleep_for(60ms);
    EXPECT_EQ(t.steps(), at);
    t.step_once();
    std::this_thread::sleep_for(30ms);
    EXPECT_EQ(t.steps(), at + 1);
    t.set_paused(false);
    std::this_thread::sleep_for(50ms);
    const uint64_t resumed = t.steps();
    EXPECT_GT(resumed, at + 3);
    EXPECT_LT(resumed, at + 40) << "the paused time must not be made up for";
    t.close(); guest.join();
}

// ---- input
TEST(Input, ShortTapsLastAtLeastTheChosenTime) {
    InputQueue q; double age = 0;
    q.push(key(0x25, 1), 100); q.push(key(0x25, 0), 101);
    const auto first = q.take(102, 40, age);
    ASSERT_EQ(first.size(), 1u);
    EXPECT_EQ(first[0].b, 1);
    EXPECT_TRUE(q.take(120, 40, age).empty());
    const auto later = q.take(145, 40, age);
    ASSERT_EQ(later.size(), 1u);
    EXPECT_EQ(later[0].b, 0);
}
TEST(Input, OrderIsKeptAndNoTapIsLostWithinOneStep) {
    InputQueue q; double age = 0;
    q.push(key(0x25, 1), 1); q.push(key(0x25, 0), 2); q.push(key(0x27, 1), 3);
    std::vector<InputEvent> all;
    for (int step = 0; step < 4; ++step) for (auto& e : q.take(8 + step * 8, 0, age)) all.push_back(e);
    ASSERT_EQ(all.size(), 3u);
    EXPECT_EQ(all[0], key(0x25, 1)); EXPECT_EQ(all[1], key(0x25, 0)); EXPECT_EQ(all[2], key(0x27, 1));
}
TEST(Input, ReleaseAllLetsGoOfHeldKeysOnly) {
    InputQueue q; double age = 0;
    q.push(key(0x26, 1), 0); q.push(key(0x25, 1), 0); q.push(key(0x25, 0), 1);
    for (int i = 1; i < 4; ++i) q.take(i * 8, 0, age);
    q.release_all();
    std::vector<InputEvent> up;
    for (int i = 4; i < 8; ++i) for (auto& e : q.take(i * 8, 0, age)) up.push_back(e);
    ASSERT_EQ(up.size(), 1u);
    EXPECT_EQ(up[0], key(0x26, 0));
}

// ---- controller and assignments
TEST(Stick, GivesOneDirectionAtATimeAndDoesNotFlickerOnTheDiagonal) {
    EXPECT_EQ(stick_direction(0.1, 0.1, 0.25, 0.2, 0), 0);
    EXPECT_EQ(stick_direction(0.9, 0.2, 0.25, 0.2, 0), kStickRight);
    EXPECT_EQ(stick_direction(-0.9, 0.2, 0.25, 0.2, 0), kStickLeft);
    EXPECT_EQ(stick_direction(0.1, -1, 0.25, 0.2, 0), kStickUp);
    EXPECT_EQ(stick_direction(0.1, 1, 0.25, 0.2, 0), kStickDown);
    for (const int held : {int(kStickRight), int(kStickDown)}) // around 45 degrees the held one stays
        for (const double wobble : {-0.05, 0.05}) EXPECT_EQ(stick_direction(0.7 + wobble, 0.7 - wobble, 0.25, 0.2, held), held);
    EXPECT_EQ(stick_direction(0.3, 0.9, 0.25, 0.2, kStickRight), kStickDown) << "a clear change must come through";
}
TEST(Bindings, AKeyBelongsToOneActionOnly) {
    Bindings b;
    EXPECT_EQ(b.by_key(0x26), Action::Up);
    EXPECT_EQ(b.assign_key(Action::Up, 'W'), std::nullopt);
    EXPECT_EQ(b.by_key(0x26), std::nullopt);
    EXPECT_EQ(b.assign_key(Action::Down, 'W'), Action::Up);
    EXPECT_EQ(b[Action::Up].key, 0);
    EXPECT_EQ(b.assign_button(Action::Screenshot, 0), Action::Accept);
    EXPECT_EQ(b.by_button(0), Action::Screenshot);
    EXPECT_EQ(b.by_key(0), std::nullopt) << "nothing is assigned to the missing key";
}
TEST(Bindings, DefaultsDoNotCollide) {
    for (const ActionInfo& a : all_actions()) {
        if (a.default_key) { EXPECT_EQ(Bindings().by_key(a.default_key), a.action) << a.id; }
        if (a.default_button >= 0) { EXPECT_EQ(Bindings().by_button(a.default_button), a.action) << a.id; }
    }
}

// ---- replay files
TEST(ReplayFile, RoundTrip) {
    Dir d; std::string error;
    Replay r;
    r.edition = "0123"; r.application = "9.9"; r.step_ms = 10; r.aspect = 16.0 / 9; r.clock_start = 4'000'000'000u; r.steps = 1'000'000; r.sound = false; r.mode = 3; r.level = 12; r.score = -75;
    r.profile = "J\u00f6rg \"x\""; r.files["hscore.bin"] = std::string("\0\x01\xff\n\r", 5);
    r.events = {{7, key(0x25, 1)}, {7, key(0x25, 0)}, {900'000, {InputEvent::Text, 0, 0, 0, "\u011f \\n"}}};
    r.marks = {{100, "death", 2}}; r.hashes = {{250, 0xffffffffffffffffull}, {500, 1}};
    ASSERT_TRUE(r.save(d.path / "a.axyreplay", error)) << error;
    Replay b;
    ASSERT_TRUE(Replay::load(d.path / "a.axyreplay", b, error)) << error;
    EXPECT_EQ(b.edition, r.edition); EXPECT_EQ(b.step_ms, 10); EXPECT_EQ(b.aspect, r.aspect); EXPECT_EQ(b.clock_start, r.clock_start); EXPECT_FALSE(b.sound); EXPECT_EQ(b.steps, r.steps);
    EXPECT_EQ(b.score, -75); EXPECT_EQ(b.profile, r.profile); EXPECT_EQ(b.files, r.files); EXPECT_EQ(b.hashes, r.hashes);
    ASSERT_EQ(b.events.size(), r.events.size());
    for (size_t i = 0; i < r.events.size(); ++i) { EXPECT_EQ(b.events[i].step, r.events[i].step); EXPECT_EQ(b.events[i].input, r.events[i].input) << i; }
}
TEST(ReplayFile, DamagedFilesAreRefused) {
    Dir d; std::string error;
    Replay r; r.steps = 5000; r.edition = "e";
    for (int i = 0; i < 200; ++i) r.events.push_back({uint64_t(i * 20), key(0x25, i % 2)});
    ASSERT_TRUE(r.save(d.path / "a", error));
    std::ifstream in(d.path / "a", std::ios::binary);
    const std::string good{std::istreambuf_iterator<char>(in), {}};
    Replay b;
    const auto load = [&](const std::string& text) { std::ofstream(d.path / "b", std::ios::binary) << text; error.clear(); return Replay::load(d.path / "b", b, error); };
    ASSERT_TRUE(load(good));
    for (const std::string& bad : {std::string(), std::string("hello"), good.substr(0, good.size() / 2), "AXYREPLAY 99" + good.substr(11), good.substr(0, 40) + "}" + good.substr(41)}) {
        EXPECT_FALSE(load(bad)) << bad.substr(0, 80);
        EXPECT_FALSE(error.empty());
    }
    EXPECT_FALSE(Replay::load(d.path / "missing", b, error));
}

// ---- settings and command line
TEST(Settings, RoundTripKeepsUnknownKeysAndPresetThenChange) {
    Dir d; const fs::path file = d.path / "config.ini";
    std::ofstream(file) << "[future]\nkey = 1\n";
    Settings s = Settings::load(file);
    s.apply(Preset::EnhancedLow);
    ASSERT_TRUE(s.set("graphics.shadows", "ultra"));
    ASSERT_TRUE(s.set("display.fps_limit", "144"));
    ASSERT_TRUE(s.save(file));
    const Settings b = Settings::load(file);
    EXPECT_EQ(b.graphics.shadows, s.graphics.shadows); EXPECT_EQ(b.fps_limit, 144); EXPECT_EQ(b.graphics.lighting, s.graphics.lighting);
    std::ifstream in(file);
    EXPECT_NE(std::string(std::istreambuf_iterator<char>(in), {}).find("[future]"), std::string::npos);
}
TEST(Settings, AssignmentsAndTheStepSurviveTheFile) {
    Dir d; const fs::path file = d.path / "config.ini";
    Settings s;
    s.bindings.assign_key(Action::Pause, 'K'); s.bindings.assign_button(Action::Pause, -1);
    ASSERT_TRUE(s.set("game.step_ms", "9"));
    ASSERT_TRUE(s.save(file));
    const Settings b = Settings::load(file);
    EXPECT_EQ(b.bindings, s.bindings);
    EXPECT_EQ(b.step_ms, 8) << "an odd step makes balls faster than the rest of the game";
}
TEST(Settings, NonsenseIsRefusedAndDefaultsStay) {
    Settings s; const int before = s.step_ms;
    EXPECT_FALSE(s.set("game.step_ms", "fast"));
    EXPECT_FALSE(s.set("no.such_key", "1"));
    EXPECT_FALSE(s.set("graphics.shadows", "very"));
    EXPECT_EQ(s.step_ms, before);
}
class Cli : public testing::Test {
protected:
    CommandLine parse(std::vector<std::string> a) { a.insert(a.begin(), {"--config-dir", dir.path.string(), "--data-dir", dir.path.string()}); return parse_command_line(a); }
    Dir dir;
};
TEST_F(Cli, SingleSettingsWinOverPresetsInAnyOrder) {
    for (const auto& args : {std::vector<std::string>{"--shadow-quality", "off", "--preset", "enhanced-ultra"}, {"--preset", "enhanced-ultra", "--shadow-quality", "off"}}) {
        const CommandLine c = parse(args);
        EXPECT_TRUE(c.error.empty()) << c.error;
        EXPECT_EQ(c.settings.graphics.shadows, render::Level::Off);
        EXPECT_NE(c.settings.graphics.lighting, render::Level::Off);
    }
}
TEST_F(Cli, MistakesAreReported) {
    for (const auto& args : std::vector<std::vector<std::string>>{{"--no-such"}, {"--resolution", "big"}, {"--steps", "12x"}, {"--renderer", "metal"}, {"--renderer"}, {"--set", "a"}, {"--ray-tracing", "maybe"}, {"--autopilot", "9"}, {"--preset", "none"}})
        EXPECT_FALSE(parse(args).error.empty()) << args[0];
}
TEST_F(Cli, SafeModeAndRayTracingSwitch) {
    const CommandLine c = parse({"--safe-mode"});
    EXPECT_FALSE(c.settings.graphics.enhanced); EXPECT_TRUE(c.no_sound); EXPECT_EQ(c.settings.renderer, render::Backend::OpenGL);
    const CommandLine r = parse({"--ray-tracing", "on"});
    EXPECT_TRUE(r.settings.graphics.rt_shadows); EXPECT_TRUE(r.settings.graphics.rt_reflections);
}

// ---- the rest
TEST(Percentile, LowsAverageTheSlowestFrames) {
    std::vector<float> v(990, 5.f);
    v.insert(v.end(), 10, 20.f);
    const Percentiles p = percentiles(v);
    EXPECT_NEAR(p.p50, 5, 1e-6); EXPECT_NEAR(p.low1, 50, 1e-3); EXPECT_NEAR(p.average, 5.15, 1e-3);
    EXPECT_EQ(percentiles({}).average, 0);
}
TEST(OverlayText, AtlasHoldsGlyphsAndASolidCell) {
    Overlay o;
    EXPECT_EQ(o.layer(), nullptr);
    o.begin(); o.text(10, 20, 16, "A b"); o.box(0, 0, 5, 5, 0x80ffffff);
    ASSERT_NE(o.layer(), nullptr);
    const auto& l = *o.layer();
    ASSERT_EQ(l.sprites.size(), 3u);                                         // spaces need no sprite
    const auto alpha = [&](float u, float v) { return (*l.atlas)[size_t(int(v * float(l.atlas_height)) * l.atlas_width + int(u * float(l.atlas_width)))] >> 24; };
    const auto& a = l.sprites[0];
    int inside = 0;
    for (int y = 0; y < 8; ++y) for (int x = 0; x < 8; ++x) inside += alpha(a.u0 + (float(x) + 0.5f) / float(l.atlas_width), a.v0 + (float(y) + 0.5f) / float(l.atlas_height)) > 128;
    EXPECT_GT(inside, 8); EXPECT_LT(inside, 50);
    EXPECT_EQ(alpha(l.sprites[2].u0, l.sprites[2].v0), 255u);
}
TEST(ReplayFile, HostileRecordsAreRefused) {
    Dir d; std::string error;
    Replay r; r.steps = 5000; r.edition = "e";
    r.events = {{10, key(0x25, 1)}};
    ASSERT_TRUE(r.save(d.path / "a", error));
    std::ifstream in(d.path / "a", std::ios::binary);
    const std::string good{std::istreambuf_iterator<char>(in), {}}, record = "10 K 37 1 0\n";
    ASSERT_NE(good.find(record), std::string::npos);
    Replay b;
    for (const char* bad : {"10 B 1 1\n", "10 K 0 1 0\n", "10 K 256 1 0\n", "10 K 37 9 0\n"}) {
        std::string text = good;
        text.replace(text.find(record), record.size(), bad);
        std::ofstream(d.path / "b", std::ios::binary) << text;
        EXPECT_FALSE(Replay::load(d.path / "b", b, error)) << bad;
    }
    for (const char* name : {"program.exe", "../x", "setup.bin"}) {
        r.files = {{name, "x"}};
        ASSERT_TRUE(r.save(d.path / "c", error));
        EXPECT_FALSE(Replay::load(d.path / "c", b, error)) << name;
    }
}
