// Whole sessions of the user's own game, without window and sound. AIRXONIX_GAME_DIR=<folder with program.exe>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <gtest/gtest.h>
#include <thread>
#include "app/session.h"
#include "game/state_hash.h"
#include "guest/guest.h"

using namespace airxonix;
namespace guest = axy::guest;
namespace fs = std::filesystem;
namespace {
class SessionTest : public testing::Test {
protected:
    void SetUp() override {
        const char* game = std::getenv("AIRXONIX_GAME_DIR");
        if (!game) GTEST_SKIP() << "AIRXONIX_GAME_DIR is not set";
        std::string t = (fs::temp_directory_path() / "axy-session-XXXXXX").string();
        ASSERT_NE(::mkdtemp(t.data()), nullptr);
        dir = t;
        options.settings.game_dir = game; options.save_dir = dir / "saves"; options.registry_file = dir / "registry.ini";
        options.unlimited = true; options.autopilot_mode = 0;
    }
    void TearDown() override { std::error_code ec; if (!dir.empty()) fs::remove_all(dir, ec); }
    // The guest's threads keep running until the process ends, so sessions are never destroyed.
    Session& begin() { session = new Session(options); return *session; }
    void finish() {
        for (int i = 0; i < 56'000 && !guest::has_exited(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        EXPECT_TRUE(guest::has_exited());
        EXPECT_FALSE(guest::crashed());
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    fs::path dir;
    fs::file_time_type started = fs::file_time_type::clock::now();
    SessionOptions options;
    Session* session = nullptr;
};
} // namespace

// A checkpoint brings back the exact state: the same input afterwards gives the same game. The autopilot is host code
// with a memory of its own, so the comparison runs without it, with the keys that were held.
TEST_F(SessionTest, CheckpointRestoresTheGameExactly) {
    options.settings.practice = true;
    options.autopilot_mode.reset();
    Session& s = begin();
    std::string error;
    uint64_t saved_at = 0, now = 0;
    int phase = 0;
    std::vector<uint64_t> first, second;
    std::vector<std::string> notices;
    s.on_notice([&](std::string t) { notices.push_back(std::move(t)); });
    s.on_step([&](const gfx::FramePtr& f, uint64_t) {
        ++now;
        const GameState* g = state_of(f.get());
        if (phase == 0) {
            if (g && g->screen == Screen::Play && g->time_left_ms < 58'000) { phase = 1; saved_at = now; s.input().push({InputEvent::Key, 0x26, 1, 0, {}}, s.now_ms()); s.save_checkpoint(); }
            else if (now % 120 == 0) { deliver({InputEvent::Key, 13, 1, 0, {}}); }
            else if (now % 120 == 4) deliver({InputEvent::Key, 13, 0, 0, {}});
            return;
        }
        auto& hashes = phase == 1 ? first : second;
        hashes.push_back(state_hash());
        if (hashes.size() < 1500) return;
        if (phase == 1) { phase = 2; s.load_checkpoint(); }
        else guest::request_exit(0);
    });
    ASSERT_TRUE(s.start(error)) << error;
    finish();
    ASSERT_EQ(second.size(), 1500u) << "saved at " << saved_at << ", notices: " << (notices.empty() ? "none" : notices.back());
    EXPECT_EQ(first, second);
    EXPECT_NE(first.front(), first.back());
}
TEST_F(SessionTest, RecordingAfterACheckpointReplaysAsOneUnbrokenRun) {
    options.settings.practice = true;
    options.record_to = dir / "run.axyreplay";
    Session& s = begin();
    std::string error;
    uint64_t play = 0;
    int loads = 0;
    s.on_step([&](const gfx::FramePtr& f, uint64_t step) {
        const GameState* g = state_of(f.get());
        if (!g || g->screen != Screen::Play) return;
        ++play;
        if (play == 400) s.save_checkpoint();
        if (play == 1200 && loads == 0) { ++loads; s.load_checkpoint(); }
        if (play == 2500) guest::request_exit(0);
        (void)step;
    });
    ASSERT_TRUE(s.start(error)) << error;
    finish();
    EXPECT_EQ(loads, 1);
    ASSERT_TRUE(s.finish_recording(error)) << error;
    Replay r;
    ASSERT_TRUE(Replay::load(options.record_to, r, error)) << error;
    EXPECT_GT(r.steps, 1000u);
    for (size_t i = 1; i < r.events.size(); ++i) ASSERT_GE(r.events[i].step, r.events[i - 1].step);
    for (size_t i = 1; i < r.hashes.size(); ++i) ASSERT_GT(r.hashes[i].first, r.hashes[i - 1].first);
    // The replay itself needs a fresh process.
    if (const char* keep = std::getenv("AXY_KEEP_REPLAY")) fs::copy_file(options.record_to, keep, fs::copy_options::overwrite_existing);
}
TEST_F(SessionTest, CheckpointsAreRefusedOutsidePractice) {
    options.stop_after = 1500;
    Session& s = begin();
    std::vector<std::string> notices;
    s.on_notice([&](std::string t) { notices.push_back(std::move(t)); });
    s.on_step([&](const gfx::FramePtr&, uint64_t step) { if (step == 1000) s.save_checkpoint(); });
    std::string error;
    ASSERT_TRUE(s.start(error)) << error;
    finish();
    ASSERT_FALSE(notices.empty());
    EXPECT_NE(notices[0].find("practice"), std::string::npos);
}
TEST_F(SessionTest, TheProfileIsTheOnlyPlaceThatIsWritten) {
    options.stop_after = 1500;
    const auto stamp = [&] { std::map<std::string, std::pair<uintmax_t, fs::file_time_type>> m; for (const auto& e : fs::recursive_directory_iterator(options.settings.game_dir)) if (e.is_regular_file()) m[e.path().string()] = {e.file_size(), e.last_write_time()}; return m; };
    const auto before = stamp();
    std::string error;
    ASSERT_TRUE(begin().start(error)) << error;
    finish();
    EXPECT_EQ(stamp(), before);
    EXPECT_TRUE(fs::exists(dir / "saves/setup.bin"));
}
TEST_F(SessionTest, MissingGameFilesAreAnErrorNotACrash) {
    options.settings.game_dir = dir;
    std::string error;
    EXPECT_FALSE(begin().start(error));
    EXPECT_NE(error.find("program.exe"), std::string::npos);
}

TEST_F(SessionTest, AProfileIsUsedByOneGameAtATime) {
    options.stop_after = 300;
    std::string error;
    ASSERT_TRUE(begin().start(error)) << error;
    Session second(options);
    EXPECT_FALSE(second.start(error));
    EXPECT_NE(error.find("in use"), std::string::npos);
    finish();
}
TEST_F(SessionTest, ScratchSessionsLeaveNothingBehind) {
    options.scratch = true; options.stop_after = 1500;
    std::string error;
    Session& s = begin();
    ASSERT_TRUE(s.start(error)) << error;
    finish();
    s.stop();
    s.discard_scratch();
    EXPECT_FALSE(fs::exists(dir / "saves/setup.bin"));
    for (const auto& e : fs::directory_iterator(fs::temp_directory_path())) EXPECT_FALSE(e.path().filename().string().starts_with("airxonix-session-") && fs::last_write_time(e) > started) << e.path();
}
TEST_F(SessionTest, GhostTimeNeverGoesBack) {
    options.ghost_dir = dir / "ghosts"; options.stop_after = 30'000;
    std::string error;
    Session& s = begin();
    s.on_step([&](const gfx::FramePtr&, uint64_t step) { if (step % 100 == 0 && fs::exists(dir / "ghosts/0-01.ghost")) guest::request_exit(0); });
    ASSERT_TRUE(s.start(error)) << error;
    finish();
    const fs::path first = dir / "ghosts/0-01.ghost";
    ASSERT_TRUE(fs::exists(first)) << "the autopilot did not clear level 1";
    std::ifstream in(first, std::ios::binary);
    std::string data{std::istreambuf_iterator<char>(in), {}};
    std::vector<Session::GhostPoint> points((data.size() - 12) / sizeof(Session::GhostPoint));
    std::memcpy(points.data(), data.data() + 12, points.size() * sizeof points[0]);
    ASSERT_GT(points.size(), 100u);
    EXPECT_LT(points[0].time_ms, 100u);
    for (size_t i = 1; i < points.size(); ++i) ASSERT_EQ(points[i].time_ms, points[i - 1].time_ms + 32) << i;
}
// The original writes its options when their screen is left. Closing the window there must not lose them.
TEST_F(SessionTest, ClosingInTheOptionsScreenStillSavesThem) {
    options.unlimited = false; options.autopilot_mode.reset();
    Session& s = begin();
    s.timeline().set_speed(4);
    std::atomic<bool> there{false};
    int key = 0, changes = 0;
    s.on_step([&](const gfx::FramePtr& f, uint64_t step) {
        const GameState* g = state_of(f.get());
        if (!g || there) return;
        if (step % 60 == 0) {
            if (g->screen == Screen::Options) { key = 0x25; if (++changes == 6) there = true; }
            else if (g->screen != Screen::MainMenu) return;
            else key = g->menu_line == int(MainMenuLine::Options) ? 13 : 0x28;
            deliver({InputEvent::Key, key, 1, 0, {}});
        } else if (step % 60 == 6 && key) deliver({InputEvent::Key, key, 0, 0, {}});
    });
    std::string error;
    ASSERT_TRUE(s.start(error)) << error;
    for (int i = 0; i < 3000 && !there; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    ASSERT_TRUE(there) << "the options screen was not reached";
    const auto content = [&] { std::ifstream in(dir / "saves/gameinf.bin", std::ios::binary); return std::string(std::istreambuf_iterator<char>(in), {}); };
    const std::string before = content();
    s.let_the_game_save();
    s.stop();
    EXPECT_EQ(guest::live_threads(), 0);
    EXPECT_NE(content(), before);
}
TEST_F(SessionTest, WithoutInputThePlayerStaysWhereItIs) {
    options.autopilot_mode.reset(); options.stop_after = 6000;
    Session& s = begin();
    int steps = 0;
    std::vector<gfx::Vec3> places;
    s.on_step([&](const gfx::FramePtr& f, uint64_t step) {
        const GameState* g = state_of(f.get());
        if (g && g->screen == Screen::Play) { places.push_back(g->player.position); if (++steps == 100) guest::request_exit(0); }
        else if (step % 120 == 0) deliver({InputEvent::Key, 13, 1, 0, {}});
        else if (step % 120 == 4) deliver({InputEvent::Key, 13, 0, 0, {}});
    });
    std::string error;
    ASSERT_TRUE(s.start(error)) << error;
    finish();
    ASSERT_EQ(places.size(), 100u);
    for (const gfx::Vec3& p : places) { EXPECT_EQ(p.x, places[0].x); EXPECT_EQ(p.z, places[0].z); }
}
// The original would believe every value: no game could be started, and a key code outside its table would crash it in play.
TEST_F(SessionTest, DamagedOptionsAreRepairedAndGoodValuesKept) {
    GameOptions o{};
    o.speed = std::nanf(""); o.sound_volume = 500; o.music_volume = -3; o.game_select_line = 77; o.key_forward = 'W'; o.key_left = 0x5a5a5a5a; o.last_slot = 0xffffffff;
    o.slots[0] = {1, 2, 5, 1234, 3, 5}; o.slots[1] = {1, 9, 5, 0, 3, 5};
    fs::create_directories(options.save_dir);
    const std::string before(reinterpret_cast<const char*>(&o), sizeof o);
    std::ofstream(options.save_dir / "gameinf.bin", std::ios::binary) << before;
    options.stop_after = 3000;
    Session& s = begin();
    std::vector<std::string> notices;
    bool played = false;
    s.on_notice([&](std::string t) { notices.push_back(std::move(t)); });
    s.on_step([&](const gfx::FramePtr& f, uint64_t) { const GameState* g = state_of(f.get()); played |= g && g->screen == Screen::Play; });
    std::string error;
    ASSERT_TRUE(s.start(error)) << error;
    finish();
    EXPECT_TRUE(played);
    ASSERT_FALSE(notices.empty());
    EXPECT_NE(notices[0].find("damaged"), std::string::npos);
    const auto content = [&](const char* name) { std::ifstream in(options.save_dir / name, std::ios::binary); return std::string(std::istreambuf_iterator<char>(in), {}); };
    EXPECT_EQ(content("gameinf.bin.damaged"), before);
    GameOptions now{};
    ASSERT_GE(content("gameinf.bin").size(), sizeof now);
    std::memcpy(&now, content("gameinf.bin").data(), sizeof now);
    EXPECT_EQ(now.sound_volume, 500);
    EXPECT_EQ(now.speed, 800);
    EXPECT_EQ(now.key_forward, uint32_t('W'));
    EXPECT_EQ(now.key_left, uint32_t('X'));
    EXPECT_EQ(now.slots[0].level, 5u);
    EXPECT_EQ(now.slots[1].used, 0u);
}
