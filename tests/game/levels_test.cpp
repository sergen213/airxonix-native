#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include "game/levels.h"

using namespace airxonix;
namespace fs = std::filesystem;
namespace {
bool has(const std::vector<Problem>& list, std::string_view code, Severity severity = Severity::Error) {
    return std::ranges::any_of(list, [&](const Problem& p) { return p.code == code && p.severity == severity; });
}
void obstacle(LevelRecord& r, int i, ObstacleShape shape, int x, int z, int half) {
    r.obstacle_shape[i] = int8_t(shape); r.obstacle_centre_x[i] = int8_t(x); r.obstacle_centre_z[i] = int8_t(z); r.obstacle_half_size[i] = int8_t(half);
}
CustomLevel rich() {
    CustomLevel l = CustomLevel::blank();
    l.name = "Grüße \"quoted\"";
    l.author = "me";
    LevelRecord& r = l.record;
    r.ball_speed = 14; r.soft_ball_count = 3; r.hard_ball_count = 1; r.mine_speed = 11; r.mine_count = 4; r.chaser_speed = 9; r.digger_speed = 7;
    obstacle(r, 0, ObstacleShape::Rectangle, 20, 21, 4);
    obstacle(r, 1, ObstacleShape::Circle, 45, 40, 6);
    for (int x = 28; x < 36; ++x) l.filled_cells.set(cell_index(x, 50));
    l.ball_starts = {{{10.5f, 10.5f}, 33.3f, false}, {{40.25f, 12.5f}, 200, true}};
    l.player_start = FieldCellIndex{32, 50};
    l.time_limit = 75; l.required_percent = 60; l.environment = 7;
    l.first_bonus_delays[size_t(BonusKind::Life)] = 4000;
    return l;
}
struct Folder {
    fs::path path;
    Folder() { std::string t = (fs::temp_directory_path() / "axx-levels-XXXXXX").string(); path = mkdtemp(t.data()); }
    ~Folder() { std::error_code ec; fs::remove_all(path, ec); }
};
} // namespace

TEST(Ground, ObstaclesAsTheGameFillsThem) {
    CustomLevel l;
    EXPECT_EQ(analyse(l).filled_count, 252); // the border
    obstacle(l.record, 0, ObstacleShape::Rectangle, 20, 20, 3);
    CellSet g = ground_at_start(l);
    EXPECT_TRUE(g[cell_index(17, 17)] && g[cell_index(22, 22)]);
    EXPECT_FALSE(g[cell_index(16, 20)] || g[cell_index(23, 20)]);
    EXPECT_EQ(analyse(l).filled_count, 252 + 36);
    obstacle(l.record, 0, ObstacleShape::Circle, 32, 64, 5); // reaches over the edge; rows 1 to 62 only
    g = ground_at_start(l);
    EXPECT_TRUE(g[cell_index(32, 60)]);
    EXPECT_FALSE(g[cell_index(32, 59)]);
    obstacle(l.record, 0, ObstacleShape::Circle, 32, 32, 1);
    EXPECT_EQ(analyse(l).filled_count, 253);
}
TEST(Ground, GoalLeavesRoomForTheEnemies) {
    CustomLevel l;
    l.record.soft_ball_count = 1;
    EXPECT_EQ(analyse(l).goal, 3744); // measured in the original, docs/territory-capture.md
    l.record.hard_ball_count = 2; l.record.digger_speed = 5;
    EXPECT_EQ(analyse(l).goal, 3744 - 240 - 100);
    l.required_percent = 50;
    EXPECT_EQ(analyse(l).goal, 1702);
    EXPECT_EQ(analyse(l).full_goal, 3404);
}
TEST(Ground, FindsRegionsOverSidesNotCorners) {
    CustomLevel l;
    for (int i = 1; i < 63; ++i) l.filled_cells.set(cell_index(i, i));
    const FieldAnalysis a = analyse(l);
    ASSERT_EQ(a.regions.cells.size(), 2u);
    EXPECT_EQ(a.regions.cells[0] + a.regions.cells[1], a.open_count);
    EXPECT_NE(a.regions.number[cell_index(40, 10)], a.regions.number[cell_index(10, 40)]);
}
TEST(LevelText, RoundTripsEveryField) {
    const CustomLevel a = rich();
    std::string error;
    const auto b = parse_level(to_text(a), error);
    ASSERT_TRUE(b) << error;
    EXPECT_TRUE(a == *b);
    EXPECT_EQ(to_text(*b), to_text(a));
    const auto blank = parse_level(to_text(CustomLevel::blank()), error);
    ASSERT_TRUE(blank) << error;
    EXPECT_TRUE(*blank == CustomLevel::blank());
}
TEST(LevelText, FirstLineOfCellsIsTheFarEdge) {
    CustomLevel l;
    l.filled_cells.set(cell_index(2, 62));
    const std::string text = to_text(l);
    const auto first = text.find("\"" + std::string(64, '.') + "\"");
    EXPECT_LT(first, text.find("\"..#"));
    EXPECT_LT(text.find("\"..#"), text.find(std::string(64, '.'), first + 70));
}
TEST(LevelText, ExplainsMistakes) {
    std::string error;
    const auto rejects = [&](std::string from, std::string to, std::string expected) {
        std::string t = to_text(rich());
        const auto at = t.find(from);
        ASSERT_NE(at, std::string::npos) << from;
        t.replace(at, from.size(), to);
        EXPECT_FALSE(parse_level(t, error)) << to;
        EXPECT_NE(error.find(expected), std::string::npos) << error;
    };
    rejects("\"version\": 1", "\"version\": 2", "newer");
    rejects("airxonix-level", "something-else", "not an airxonix-level");
    rejects("\"soft\": 3", "\"soft\": -3", "balls.soft");
    rejects("\"soft\": 3", "\"soft\": 3.5", "balls.soft");
    rejects("\"speed\": 14", "\"speed\": 128", "balls.speed");
    rejects("\"kind\": \"hard\"", "\"kind\": \"gold\"", "balls.starts[1].kind");
    rejects("40.25", "\"x\"", "balls.starts[1].cell");
    rejects("\"rectangle\"", "\"star\"", "obstacles[0].shape");
    rejects("\"size\": 6", "\"size\": 0", "obstacles[1].size");
    rejects("............................########", "short", "filled_cells");
    rejects("\"time_limit\": 75", "\"time_limit\": 100", "goal.time_limit");
    rejects("\"environment\": 7", "\"environment\": 13", "environment");
    rejects("\"life\": 4000", "\"life\": \"soon\"", "first_bonuses_ms.life");
    for (const char* bad : {"", "{", "[]", "null", "{\"format\":\"airxonix-level\"}"}) EXPECT_FALSE(parse_level(bad, error)) << bad;
    const std::string good = to_text(rich());
    for (size_t n = 0; n + 2 < good.size(); n += 97) EXPECT_FALSE(parse_level(std::string_view(good).substr(0, n), error));
}
TEST(LevelPack, StoresSeveralLevelsAndRejectsDamage) {
    const Folder f;
    const fs::path file = f.path / "two.axxpack";
    LevelPack p{"Both", "me", "", {rich(), CustomLevel::blank()}};
    p.levels[1].name = "../../escape";
    std::string error;
    ASSERT_TRUE(save_pack(p, file, {}, error)) << error;
    const auto q = load_pack(file, error);
    ASSERT_TRUE(q) << error;
    EXPECT_EQ(q->name, "Both");
    ASSERT_EQ(q->levels.size(), 2u);
    EXPECT_TRUE(q->levels[0] == p.levels[0] && q->levels[1] == p.levels[1]);
    EXPECT_TRUE(*load_level(file, error) == p.levels[0]);
    std::ifstream in(file, std::ios::binary);
    std::string data{std::istreambuf_iterator<char>(in), {}};
    EXPECT_EQ(data.find("levels/.."), std::string::npos);
    for (const size_t n : {size_t(0), size_t(10), data.size() / 2}) {
        const fs::path cut = f.path / "cut.axxpack";
        std::ofstream(cut, std::ios::binary).write(data.data(), std::streamsize(n));
        EXPECT_FALSE(load_pack(cut, error)) << n;
        EXPECT_NE(error, "");
    }
    EXPECT_FALSE(load_pack(f.path / "none.axxpack", error));
}
TEST(LevelPack, NeverHoldsOriginalOrBrokenLevels) {
    const Folder f;
    std::string error;
    const LevelRecord originals[] = {rich().record}; // stands for a record of the game
    CustomLevel copy = CustomLevel::blank();
    copy.record = originals[0];
    copy.record.ball_speed = 5; // the ground is still the same
    EXPECT_FALSE(save_pack({"P", "", "", {rich(), copy}}, f.path / "p.axxpack", originals, error));
    EXPECT_NE(error.find("copy of an original"), std::string::npos) << error;
    copy.record.mine_count = 9;
    EXPECT_FALSE(save_pack({"P", "", "", {copy}}, f.path / "p.axxpack", {}, error));
    EXPECT_FALSE(fs::exists(f.path / "p.axxpack"));
    EXPECT_FALSE(copies_original(rich(), originals)); // its own cells make another ground
}
TEST(Validation, BlankAndRichLevelsArePlayable) {
    for (const CustomLevel& l : {CustomLevel::blank(), rich()}) {
        const auto list = validate(l);
        EXPECT_TRUE(playable(list)) << (list.empty() ? "" : list[0].text);
    }
}
TEST(Validation, FindsBrokenLevels) {
    const auto broken = [](auto change) { CustomLevel l = CustomLevel::blank(); change(l); return validate(l); };
    EXPECT_TRUE(has(broken([](CustomLevel& l) { l.record.soft_ball_count = 17; }), "count"));
    EXPECT_TRUE(has(broken([](CustomLevel& l) { l.record.mine_count = 9; }), "count"));
    EXPECT_TRUE(has(broken([](CustomLevel& l) { l.record.hard_ball_count = -1; }), "count"));
    EXPECT_TRUE(has(broken([](CustomLevel& l) { l.record.ball_speed = 0; }), "speed"));
    EXPECT_TRUE(has(broken([](CustomLevel& l) { l.record.ball_speed = 40; }), "speed", Severity::Warning));
    EXPECT_TRUE(has(broken([](CustomLevel& l) { l.record.chaser_speed = 50; }), "speed", Severity::Warning));
    EXPECT_TRUE(has(broken([](CustomLevel& l) { obstacle(l.record, 2, ObstacleShape::Rectangle, 60, 30, 5); }), "obstacle"));
    EXPECT_TRUE(has(broken([](CustomLevel& l) { obstacle(l.record, 2, ObstacleShape::Rectangle, 3, 30, 5); }), "obstacle"));
    EXPECT_TRUE(has(broken([](CustomLevel& l) { obstacle(l.record, 0, ObstacleShape(7), 30, 30, 5); }), "obstacle"));
    EXPECT_TRUE(has(broken([](CustomLevel& l) { l.filled_cells.set(); }), "no-open-area"));
    EXPECT_TRUE(has(broken([](CustomLevel& l) { l.player_start = FieldCellIndex{30, 30}; }), "start"));
    EXPECT_TRUE(has(broken([](CustomLevel& l) { l.player_start = FieldCellIndex{70, 3}; }), "start"));
    EXPECT_TRUE(has(broken([](CustomLevel& l) { l.ball_starts = {{{1.5f, 20}, 45, false}}; }), "ball-start"));
    EXPECT_TRUE(has(broken([](CustomLevel& l) { l.ball_starts = {{{std::nanf(""), 20}, 45, false}}; }), "ball-start"));
    EXPECT_TRUE(has(broken([](CustomLevel& l) { l.ball_starts = {{{20, 20}, 45, true}}; }), "ball-starts"));
    EXPECT_TRUE(has(broken([](CustomLevel& l) { l.ball_starts = {{{20, 20}, 45, false}, {{21, 20}, 45, false}}; }), "overlap", Severity::Warning));
    EXPECT_TRUE(has(broken([](CustomLevel& l) { l.ball_starts = {{{20, 20}, 180, false}}; }), "straight-ball", Severity::Warning));
    EXPECT_TRUE(has(broken([](CustomLevel& l) { l.time_limit = 200; }), "time-limit"));
    EXPECT_TRUE(has(broken([](CustomLevel& l) { l.required_percent = 0; }), "percent"));
    EXPECT_TRUE(has(broken([](CustomLevel& l) { l.first_bonus_delays[0] = 5; }), "bonus"));
    EXPECT_TRUE(has(broken([](CustomLevel& l) { l.environment = 13; }), "environment"));
}
TEST(Validation, RefusesLevelsWhereTheGameWouldSearchForever) {
    CustomLevel l = CustomLevel::blank();
    l.record.soft_ball_count = 4;
    for (int z = 0; z < 64; ++z) for (int x = 0; x < 64; ++x) if (x < 20 || x >= 40 || z < 20 || z >= 50) l.filled_cells.set(cell_index(x, z));
    EXPECT_TRUE(playable(validate(l)));
    for (int z = 0; z < 64; ++z) for (int x = 0; x < 64; ++x) if (z >= 42) l.filled_cells.set(cell_index(x, z)); // 440 cells open, 14 x 16 places
    l.record.soft_ball_count = 2;
    EXPECT_TRUE(playable(validate(l)));
    l.record.soft_ball_count = 5;
    EXPECT_TRUE(has(validate(l), "no-room"));
    for (int i = 0; i < 5; ++i) l.ball_starts.push_back({{23.f + float(i) * 4, 30}, 45, false}); // then nothing is searched for
    EXPECT_FALSE(has(validate(l), "no-room"));
}
TEST(Originals, AllPassTheChecks) {
    const char* dir = std::getenv("AIRXONIX_GAME_DIR");
    if (!dir) GTEST_SKIP() << "AIRXONIX_GAME_DIR is not set";
    std::ifstream in(fs::path(dir) / "program.exe", std::ios::binary);
    const std::vector<uint8_t> file{std::istreambuf_iterator<char>(in), {}};
    std::string error;
    const auto image = formats::read_pe(file, error);
    ASSERT_TRUE(image) << error;
    const Campaign campaign = read_campaign(*image, error);
    ASSERT_EQ(campaign.modes.size(), 5u) << error;
    ASSERT_EQ(campaign.records.size(), 82u);
    int lowest = 5000, highest = 0;
    for (const auto& c : campaign_levels(campaign)) {
        CustomLevel l;
        l.record = campaign.records[c.record];
        EXPECT_TRUE(playable(validate(l))) << c.mode << ' ' << c.number;
        EXPECT_TRUE(copies_original(l, campaign.records));
        lowest = std::min(lowest, analyse(l).goal);
        highest = std::max(highest, analyse(l).goal);
        const auto back = parse_level(to_text(l), error); // the text format loses nothing that the game reads
        ASSERT_TRUE(back) << error;
        EXPECT_EQ(ground_at_start(*back), ground_at_start(l));
        EXPECT_FALSE(std::memcmp(&back->record, &l.record, offsetof(LevelRecord, unused))) << c.mode << ' ' << c.number;
    }
    EXPECT_EQ(lowest, 2558);  // as docs/level-format.md has it from the running game
    EXPECT_EQ(highest, 3644);
    EXPECT_FALSE(copies_original(CustomLevel::blank(), campaign.records));
    EXPECT_FALSE(copies_original(rich(), campaign.records));
}
