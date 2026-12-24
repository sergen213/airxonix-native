// Plays a custom level in the user's own game: a separate process runs it headless, this one checks what it saw.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include "editor/trace.h"
#include "game/levels.h"

using namespace airxonix;
namespace fs = std::filesystem;
namespace {
struct Folder {
    fs::path path;
    Folder() { std::string t = (fs::temp_directory_path() / "axy-run-XXXXXX").string(); path = mkdtemp(t.data()); }
    ~Folder() { std::error_code ec; fs::remove_all(path, ec); }
};
CustomLevel garden() {
    CustomLevel l = CustomLevel::blank();
    l.name = "Garden";
    for (const int z : {4, 15}) for (const int x : {4, 5, 14, 15}) l.record.walls[z][x] = 1;
    l.record.walls[9][4] = 1;
    const Point2 stones[] = {{0.46f, 0.5f}, {0.54f, 0.5f}}, stumps[] = {{0.41f, 0.55f}, {0.59f, 0.55f}};
    set_points(l.record.stones, stones);
    set_points(l.record.stumps, stumps);
    l.record.appleCount = 4; l.record.cherryCount = 3; l.record.mushroomCount = 2; l.record.monsterCount = 0;
    l.record.requiredLength = 1;
    l.fruit_places = {{0.5f, 0.44f}, {0.48f, 0.46f}};
    l.start = {0.44f, 0.42f};
    l.start_heading = 0;
    l.start_length = 0.06f;
    l.time_limit = 90;
    return l;
}
std::string run(const Folder& f, const std::string& arguments, int& status) {
    const std::string command = std::string(AXY_TRACE_PROGRAM) + " --game '" + std::getenv("AXY_GAME_DIR") + "' --save '" + (f.path / "save").string() + "' " + arguments + " 2>&1";
    FILE* p = popen(command.c_str(), "r");
    std::string out;
    char buffer[4096];
    while (p && std::fgets(buffer, sizeof buffer, p)) out += buffer;
    status = p ? pclose(p) : -1;
    return out;
}
} // namespace

TEST(CustomLevelRun, LoadsPlaysAndMakesWayForTheNextOriginalLevel) {
    if (!std::getenv("AXY_GAME_DIR")) GTEST_SKIP() << "AXY_GAME_DIR is not set";
    const Folder f;
    const CustomLevel level = garden();
    std::string error;
    ASSERT_TRUE(save_level(level, f.path / "garden.axylevel", error)) << error;
    int status = 0;
    const std::string out = run(f, "--level '" + (f.path / "garden.axylevel").string() + "' --trace '" + (f.path / "t.axytrace").string() + "' --every 8 --steps 14000 --until-next", status);
    ASSERT_EQ(status, 0) << out;
    const auto trace = load_trace(f.path / "t.axytrace", error);
    ASSERT_TRUE(trace) << error << out;

    // The state the game built from the level.
    EXPECT_FLOAT_EQ(trace->required_length, 0.1f);
    for (int z = 0; z < 20; ++z) for (int x = 0; x < 20; ++x) EXPECT_EQ(trace->walls[size_t(z * 20 + x)], level.record.walls[z][x]) << z << ' ' << x;
    ASSERT_EQ(trace->stumps.size(), 2u);
    EXPECT_NEAR(trace->stumps[1].x, 0.59f, 1e-5);
    const TraceSample& first = trace->samples.front();
    EXPECT_NEAR(first.time_left, 90, 0.5);
    EXPECT_NEAR(first.target_length, 0.06f, 0.021f);
    EXPECT_LT(std::hypot(first.nodes.front().x - 0.5f, first.nodes.front().z - 0.42f), 0.03f); // 0.06 ahead of the start

    const LevelMap map = analyse(level.record);
    const std::string mesh = "\"wall_vertices\":" + std::to_string(map.wall_vertices) + ",\"shadow_vertices\":" + std::to_string(map.shadow_vertices);
    EXPECT_NE(out.find("\"custom\":true"), std::string::npos) << out;
    EXPECT_NE(out.find(mesh), std::string::npos) << out;

    // It was finished, and the level after it is the original one.
    EXPECT_NE(out.find("\"exit_open\":true"), std::string::npos) << out;
    EXPECT_NE(out.find("\"reason\":\"next-level\""), std::string::npos) << out;
    const auto last = out.rfind("\"event\":\"screen\"");
    ASSERT_NE(last, std::string::npos);
    EXPECT_NE(out.find("\"level\":2,\"custom\":false", last), std::string::npos) << out;
}
TEST(CustomLevelRun, RefusesALevelThatWouldHangTheGame) {
    if (!std::getenv("AXY_GAME_DIR")) GTEST_SKIP() << "AXY_GAME_DIR is not set";
    const Folder f;
    CustomLevel l = garden();
    for (auto& row : l.record.walls) for (auto& c : row) c = 1;
    std::string error;
    ASSERT_TRUE(save_level(l, f.path / "full.axylevel", error)) << error;
    int status = 0;
    const std::string out = run(f, "--level '" + (f.path / "full.axylevel").string() + "'", status);
    EXPECT_NE(status, 0);
    EXPECT_NE(out.find("cannot be played"), std::string::npos) << out;
}
