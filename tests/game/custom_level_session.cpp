// Whole sessions of the user's own game with a custom level: checkpoints and recordings. One process per test, because the game cannot
// be started twice.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <gtest/gtest.h>
#include <thread>
#include "app/session.h"
#include "editor/moment.h"
#include "game/levels.h"
#include "game/state_hash.h"
#include "guest/guest.h"

using namespace airxonix;
namespace guest = axy::guest;
namespace fs = std::filesystem;
namespace {
class CustomLevelSession : public testing::Test {
protected:
    void SetUp() override {
        const char* game = std::getenv("AIRXONIX_GAME_DIR");
        if (!game) GTEST_SKIP() << "AIRXONIX_GAME_DIR is not set";
        std::string t = (fs::temp_directory_path() / "axx-session-XXXXXX").string();
        ASSERT_NE(::mkdtemp(t.data()), nullptr);
        folder = t;
        CustomLevel level = CustomLevel::blank();
        level.name = "Checkpoint";
        level.record.soft_ball_count = 2; level.record.mine_count = 1;
        level.ball_starts = {{{20.5f, 40.5f}, 30, false}, {{44.5f, 30.5f}, 200, false}};
        level.time_limit = 77; level.required_percent = 40;
        std::string error;
        ASSERT_TRUE(save_level(level, folder / "level.axxlevel", error)) << error;
        options.settings.game_dir = game; options.settings.practice = true;
        options.save_dir = folder / "saves"; options.registry_file = folder / "registry.ini"; options.custom_level = folder / "level.axxlevel";
        options.unlimited = true; options.sound = false;
    }
    void TearDown() override { std::error_code ec; if (!folder.empty()) fs::remove_all(folder, ec); }
    Session& begin() { session = new Session(options); return *session; } // the guest's threads use it until the process ends
    void play() {
        std::string error;
        ASSERT_TRUE(session->start(error)) << error;
        for (int i = 0; i < 20'000 && !guest::has_exited(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        EXPECT_TRUE(guest::has_exited());
        EXPECT_FALSE(guest::crashed());
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    void compare_frames_of_a_recording();
    fs::path folder;
    SessionOptions options;
    Session* session = nullptr;
};
} // namespace

// Restoring releases keys that are not held at that moment, so Enter has to be up when the checkpoint is saved.
// The same steps after the checkpoint give the same game, with the player moving through the level. Without the autopilot: it
// is part of this program and keeps its own memory.
TEST_F(CustomLevelSession, CheckpointRestoresTheGameExactly) {
    Session& s = begin();
    uint64_t steps = 0;
    enum { Menu, First, Second } phase = Menu;
    std::vector<uint64_t> first, second;
    std::string notice;
    bool custom = true;
    s.on_notice([&](std::string t) { notice = std::move(t); });
    s.on_step([&](const gfx::FramePtr& f, uint64_t) {
        ++steps;
        const GameState* g = state_of(f.get());
        if (phase == Menu) {
            if (g && g->screen == Screen::Play && g->time_left_ms < 75'000 && steps % 120 > 10) { phase = First; s.input().push({InputEvent::Key, 0x26, 1, 0, {}}, s.now_ms()); s.save_checkpoint(); }
            else if (steps % 120 == 0) deliver({InputEvent::Key, 13, 1, 0, {}});
            else if (steps % 120 == 4) deliver({InputEvent::Key, 13, 0, 0, {}});
            if (steps > 20'000) guest::request_exit(0);
            return;
        }
        custom &= custom_level_active();
        auto& hashes = phase == First ? first : second;
        hashes.push_back(state_hash());
        if (hashes.size() < 1500) return;
        if (phase == First) { phase = Second; s.load_checkpoint(); } else guest::request_exit(0);
    });
    play();
    ASSERT_EQ(second.size(), 1500u) << notice;
    EXPECT_EQ(first, second);
    EXPECT_NE(first.front(), first.back());
    EXPECT_TRUE(custom);
}
// A checkpoint of the custom level loaded from the level after it brings the custom level back, not the original's first one.
TEST_F(CustomLevelSession, CheckpointLeadsBackFromTheNextLevel) {
    options.autopilot_mode = 0;
    Session& s = begin();
    uint64_t steps = 0;
    enum { Before, Saved, Loaded, Again } phase = Before;
    std::optional<GameState> kept, back;
    int cleared = 0;
    std::string notice;
    s.on_notice([&](std::string t) { notice = std::move(t); });
    s.on_step([&](const gfx::FramePtr& f, uint64_t) {
        if (++steps > 60'000) return guest::request_exit(0);
        const GameState* g = state_of(f.get());
        if (!g || (phase == Before && g->screen != Screen::Play)) return;
        switch (phase) {
        case Before: if (g->level == 1 && g->time_left_ms < 78'000) { phase = Saved; s.save_checkpoint(); } break;
        case Saved:
            if (!kept) { kept = *g; EXPECT_TRUE(custom_level_active()); }
            if (g->level != 2 || g->screen != Screen::Play) break;
            ++cleared;
            EXPECT_FALSE(custom_level_active());
            phase = Loaded;
            s.load_checkpoint();
            break;
        case Loaded:
            back = *g;
            EXPECT_TRUE(custom_level_active());
            phase = Again;
            break;
        case Again:
            if (g->level != 2 || g->screen != Screen::Play) break;
            ++cleared;
            EXPECT_FALSE(custom_level_active());
            guest::request_exit(0);
        }
    });
    play();
    ASSERT_TRUE(kept && back) << notice;
    EXPECT_EQ(back->level, 1);
    EXPECT_EQ(back->time_left_ms, kept->time_left_ms);
    EXPECT_EQ(back->required_cells, kept->required_cells);
    EXPECT_EQ(back->filled_cells, kept->filled_cells);
    ASSERT_EQ(back->ball_count, kept->ball_count);
    for (size_t i = 0; i < kept->ball_count; ++i) EXPECT_EQ(back->balls[i].position, kept->balls[i].position) << i;
    EXPECT_EQ(cleared, 2) << "the level was not finished within " << steps << " steps";
}
// The graphics page takes pictures out of recordings; they are those of the session.
void CustomLevelSession::compare_frames_of_a_recording() {
    options.settings.practice = false;
    options.autopilot_mode = 0;
    options.record_to = folder / "run.axyreplay";
    options.stop_after = 2000;
    Session& s = begin();
    gfx::FramePtr wanted;
    s.on_step([&](const gfx::FramePtr& f, uint64_t step) { if (step == 1700) wanted = f; });
    play();
    std::string error;
    ASSERT_TRUE(s.finish_recording(error)) << error;
    ASSERT_TRUE(state_of(wanted.get()));
    const std::string command = std::string(AXY_TRACE_PROGRAM) + " --game '" + options.settings.game_dir.string() + "' --save '" + (folder / "other").string() + "' --replay '" + options.record_to.string() + "' --frame '1700:" + (folder / "x.frame").string() + "'";
    FILE* p = ::popen(command.c_str(), "r");
    ASSERT_TRUE(p);
    std::string out;
    for (char buffer[256]; std::fgets(buffer, sizeof buffer, p);) out += buffer;
    ASSERT_EQ(::pclose(p), 0) << out;
    EXPECT_NE(out.find("\"diverged\":false"), std::string::npos) << out;
    const auto m = load_moment(folder / "x.frame", error);
    ASSERT_TRUE(m) << error;
    const GameState *now = state_of(m->current.get()), *then = state_of(wanted.get());
    ASSERT_TRUE(now && m->previous && m->history.size() > 300);
    EXPECT_EQ(m->current->tick, wanted->tick);
    EXPECT_EQ(m->current->world_vertices.size(), wanted->world_vertices.size());
    EXPECT_EQ(m->current->world_draws.size(), wanted->world_draws.size());
    EXPECT_EQ(now->time_left_ms, then->time_left_ms);
    EXPECT_EQ(now->score, then->score);
    ASSERT_EQ(now->ball_count, then->ball_count);
    for (size_t i = 0; i < now->ball_count; ++i) EXPECT_EQ(now->balls[i].position, then->balls[i].position) << i;
}
TEST_F(CustomLevelSession, FramesOfARecordingAreThoseOfTheSession) { options.sound = true; compare_frames_of_a_recording(); }
TEST_F(CustomLevelSession, FramesOfASilentRecordingAreThoseOfTheSession) { compare_frames_of_a_recording(); }
