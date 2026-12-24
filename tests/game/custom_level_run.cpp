// Plays custom levels with the user's own data: a separate process, airxonix-trace, runs the game without a window, this one
// checks what it saw.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <gtest/gtest.h>
#include "editor/trace.h"
#include "game/levels.h"

using namespace airxonix;
namespace fs = std::filesystem;
namespace {
struct Folder {
    fs::path path;
    Folder() { std::string t = (fs::temp_directory_path() / "axx-run-XXXXXX").string(); path = mkdtemp(t.data()); }
    ~Folder() { std::error_code ec; fs::remove_all(path, ec); }
};
CustomLevel garden() {
    CustomLevel l = CustomLevel::blank();
    l.name = "Garden";
    LevelRecord& r = l.record;
    r.ball_speed = 12; r.soft_ball_count = 2; r.hard_ball_count = 1; r.mine_speed = 10; r.mine_count = 2;
    r.obstacle_shape[0] = int8_t(ObstacleShape::Rectangle); r.obstacle_centre_x[0] = r.obstacle_centre_z[0] = 20; r.obstacle_half_size[0] = 4;
    r.obstacle_shape[1] = int8_t(ObstacleShape::Circle); r.obstacle_centre_x[1] = 44; r.obstacle_centre_z[1] = 20; r.obstacle_half_size[1] = 6;
    for (int x = 5; x < 15; ++x) l.filled_cells.set(cell_index(x, 55));
    l.ball_starts = {{{10.5f, 40.5f}, 30, false}, {{32.5f, 52.5f}, 290, true}, {{50.5f, 40.5f}, 200, false}};
    l.player_start = FieldCellIndex{20, 20};
    l.time_limit = 80; l.required_percent = 50;
    l.first_bonus_delays[size_t(BonusKind::Score)] = 3000;
    return l;
}
std::string run(const Folder& f, const std::string& arguments, int& status) {
    const std::string command = std::string(AXY_TRACE_PROGRAM) + " --game '" + std::getenv("AIRXONIX_GAME_DIR") + "' --save '" + (f.path / "save").string() + "' " + arguments + " 2>&1";
    FILE* p = popen(command.c_str(), "r");
    std::string out;
    char buffer[4096];
    while (p && std::fgets(buffer, sizeof buffer, p)) out += buffer;
    status = p ? pclose(p) : -1;
    return out;
}
std::string saved(const Folder& f, const CustomLevel& level) {
    std::string error;
    EXPECT_TRUE(save_level(level, f.path / "level.axxlevel", error)) << error;
    return "--level '" + (f.path / "level.axxlevel").string() + "' ";
}
#define NEEDS_THE_GAME if (!std::getenv("AIRXONIX_GAME_DIR")) GTEST_SKIP() << "AIRXONIX_GAME_DIR is not set"
} // namespace

TEST(CustomLevelRun, TheRunningRoundIsTheLevel) {
    NEEDS_THE_GAME;
    const Folder f;
    const CustomLevel level = garden();
    int status = 0;
    std::string error;
    const std::string out = run(f, saved(f, level) + "--mode 3 --stand-still --steps 500 --trace '" + (f.path / "t.axxtrace").string() + "'", status);
    ASSERT_EQ(status, 0) << out;
    const auto trace = load_trace(f.path / "t.axxtrace", error);
    ASSERT_TRUE(trace) << error << out;
    EXPECT_TRUE(trace->custom);
    const TraceSample& first = trace->samples.front();
    const FieldAnalysis expected = analyse(level);
    for (size_t i = 0; i < size_t(kFieldArea); ++i) ASSERT_EQ((*first.field)[i] == uint8_t(FieldCell::Filled), bool(expected.filled[i])) << i % 64 << ' ' << i / 64;
    EXPECT_EQ(first.filled_at_start, expected.filled_count);
    EXPECT_EQ(first.goal, expected.goal);
    EXPECT_EQ(first.mode, 3);
    EXPECT_EQ(first.level, 1);
    EXPECT_NEAR(first.time_left_ms, level.time_limit * 1024, first.step_ms);
    EXPECT_EQ(first.from, *level.player_start);
    // One step of play has passed: every ball is still within that step of its place. Soft balls come first.
    ASSERT_EQ(first.balls.size(), 3u);
    size_t n = 0;
    for (const bool hard : {false, true})
        for (const BallStart& b : level.ball_starts) {
            if (b.hard != hard) continue;
            const TraceBall& ball = first.balls[n++];
            EXPECT_EQ(ball.hard, hard);
            const float angle = b.heading * 3.14159265f / 180, way = 12 * 0.008f;
            EXPECT_NEAR(ball.at.x, b.at.x + way * std::cos(angle), 0.002);
            EXPECT_NEAR(ball.at.z, b.at.z + way * std::sin(angle), 0.002);
            EXPECT_NEAR(ball.velocity.x, 12 * std::cos(angle), 0.01);
            EXPECT_NEAR(ball.velocity.z, 12 * std::sin(angle), 0.01);
        }
    ASSERT_EQ(first.mines.size(), 2u);
    EXPECT_FALSE(first.digger.present || first.chaser.present);
    const auto appears = std::ranges::find(trace->samples, true, [](const TraceSample& s) { return s.bonuses[size_t(BonusKind::Score)].visible; });
    ASSERT_NE(appears, trace->samples.end());
    EXPECT_NEAR(double(appears->tick) * 8, 3000, 16);
    // The balls bounce where the field says, and only the hard one opens ground.
    int bounces = 0;
    for (size_t i = 1; i < trace->samples.size(); ++i) for (const TraceEvent& e : events_between(trace->samples[i - 1], trace->samples[i])) bounces += e.kind == "bounce";
    EXPECT_GE(bounces, 2);
    EXPECT_LT(trace->samples.back().filled, first.filled);
}
TEST(CustomLevelRun, PlacesTheRestAtRandomAndWithoutBallsTheFirstLineWins) {
    NEEDS_THE_GAME;
    const Folder f;
    CustomLevel l = garden();
    l.ball_starts.resize(1);
    l.player_start.reset();
    int status = 0;
    std::string error;
    std::string out = run(f, saved(f, l) + "--stand-still --steps 1 --trace '" + (f.path / "t.axxtrace").string() + "'", status);
    ASSERT_EQ(status, 0) << out;
    const auto trace = load_trace(f.path / "t.axxtrace", error);
    ASSERT_TRUE(trace) << error;
    const CellSet ground = ground_at_start(l);
    ASSERT_EQ(trace->samples[0].balls.size(), 3u);
    EXPECT_NEAR(trace->samples[0].balls[0].at.x, 10.58, 0.01);
    for (const TraceBall& b : trace->samples[0].balls) EXPECT_FALSE(ground[cell_index(int(b.at.x), int(b.at.z))]);
    EXPECT_EQ(trace->samples[0].from, rules::kOriginalStart);

    l.record.soft_ball_count = l.record.hard_ball_count = l.record.mine_count = 0;
    l.ball_starts.clear();
    l.required_percent = 100;
    const std::string live = "printf 'key 38 1\\nstep 3000\\n' | (cat; sleep 5; echo quit) | " + std::string(AXY_TRACE_PROGRAM) + " --live --game '" + std::getenv("AIRXONIX_GAME_DIR") + "' --save '" + (f.path / "save").string() + "' " + saved(f, l) + "> '" + (f.path / "live.axxtrace").string() + "'";
    ASSERT_EQ(std::system(live.c_str()), 0);
    const auto played = load_trace(f.path / "live.axxtrace", error);
    ASSERT_TRUE(played) << error;
    const auto done = std::ranges::find(played->samples, Screen::LevelClear, &TraceSample::screen);
    ASSERT_NE(done, played->samples.end());
    EXPECT_GE(done->percent, 100);
    // The level after it is the campaign's own, with its own time.
    const auto next = std::ranges::find_if(played->samples, [](const TraceSample& s) { return s.level == 2 && s.screen == Screen::Play; });
    ASSERT_NE(next, played->samples.end());
    EXPECT_NEAR(next->time_left_ms, 61440, next->step_ms);
    EXPECT_GT(next->balls.size(), 0u);
}
TEST(CustomLevelRun, SurvivesTheFullestField) {
    NEEDS_THE_GAME;
    const Folder f;
    CustomLevel l = CustomLevel::blank(); // every other cell filled: the most walls a field can have
    for (int z = 0; z < 64; ++z) for (int x = 0; x < 64; ++x) l.filled_cells.set(cell_index(x, z), (x + z) % 2 == 0 && !(x >= 28 && x <= 36 && z >= 28 && z <= 36));
    LevelRecord& r = l.record;
    r.ball_speed = 60; r.soft_ball_count = 1; r.hard_ball_count = 3; r.mine_count = 8; r.digger_speed = 10; r.chaser_speed = 5;
    for (int i = 0; i < 4; ++i) l.ball_starts.push_back({{29.5f + float(i) * 2, 32.5f}, 40.f + float(i) * 50, i < 3});
    int status = 0;
    const std::string out = run(f, saved(f, l) + "--stand-still --steps 2000", status);
    EXPECT_EQ(status, 0) << out;
    EXPECT_NE(out.find("\"reason\":\"steps\""), std::string::npos) << out;
}
TEST(CustomLevelRun, RefusesALevelThatWouldHangTheGame) {
    NEEDS_THE_GAME;
    const Folder f;
    CustomLevel l = garden();
    l.filled_cells.set();
    int status = 0;
    const std::string out = run(f, saved(f, l), status);
    EXPECT_NE(status, 0);
    EXPECT_NE(out.find("cannot be played"), std::string::npos) << out;
}
