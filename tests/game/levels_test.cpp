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
CustomLevel rich() {
    CustomLevel l = CustomLevel::blank();
    l.name = "Grüße \"quoted\"";
    l.author = "me";
    l.distant_camera = true;
    LevelRecord& r = l.record;
    r.walls[3][17] = 1;
    r.walls[10][0] = 1;
    const Point2 stones[] = {{0.45f, 0.5f}, {0.55f, 0.512345f}}, stumps[] = {{0.4f, 0.55f}};
    set_points(r.stones, stones);
    set_points(r.stumps, stumps);
    r.waspCount = 2; r.spiderCount = 1; r.beetleCount = 3; r.thiefCount = 1;
    r.forestTexture = 11; r.floorTexture = 9; r.wallTexture = 8; r.barkTexture = 1; r.butterflyTexture = 3;
    r.thunderstorm = 1; r.bonusKind = 2; r.bonusCrawlSpeed = 5; r.keyCrawlSpeed = 3; r.requiredLength = 4;
    l.start = {0.46f, 0.42f}; l.start_heading = 45; l.start_length = 0.08f; l.time_limit = 75.5f;
    l.fruit_places = {{0.5f, 0.6f}, {0.52f, 0.62f}};
    return l;
}
struct Folder {
    fs::path path;
    Folder() { std::string t = (fs::temp_directory_path() / "axy-levels-XXXXXX").string(); path = mkdtemp(t.data()); }
    ~Folder() { std::error_code ec; fs::remove_all(path, ec); }
};
} // namespace

TEST(Campaign, SixModesEightyLevels) {
    const auto all = campaign_levels();
    ASSERT_EQ(all.size(), kCampaignLevels);
    EXPECT_EQ(all[0].record, 0u);
    EXPECT_EQ(all[5].record, 10u);
    EXPECT_EQ(all[79].record, 109u);
    EXPECT_STREQ(all[79].mode->name, "Jungle");
}
TEST(Campaign, FruitNeededMatchesTheGamesArithmetic) {
    const int expected[] = {9, 14, 18, 23, 29, 34}; // required length 2 to 7, docs/level-compatibility.md
    for (int i = 0; i < 6; ++i) EXPECT_EQ(fruits_needed(i + 2), expected[i]) << i + 2;
    EXPECT_EQ(fruits_needed(0), 0);
}
TEST(LevelText, RoundTripsEveryField) {
    const CustomLevel a = rich();
    std::string error;
    const auto b = parse_level(to_text(a), error);
    ASSERT_TRUE(b) << error;
    EXPECT_TRUE(a == *b);
    EXPECT_EQ(to_text(*b), to_text(a));
}
TEST(LevelText, FirstWallLineIsTheExitSide) {
    CustomLevel l = CustomLevel::blank();
    l.record.walls[19][0] = 1;
    const std::string text = to_text(l);
    EXPECT_LT(text.find("#..................."), text.find("\"....................\""));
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
    rejects("\"apples\": 3", "\"apples\": -3", "fruit.apples");
    rejects("\"apples\": 3", "\"apples\": \"3\"", "fruit.apples");
    rejects("\"kind\": \"time\"", "\"kind\": \"gold\"", "bonus.kind");
    rejects("\"forest\": 12", "\"forest\": 0", "environment.forest");
    rejects(".................#..", "short", "walls");
    rejects("\"time_limit\": 75.5", "\"time_limit\": 1e300", "goal.time_limit");
    for (const char* bad : {"", "{", "[]", "null", "{\"format\":\"airxonix-level\"}"}) EXPECT_FALSE(parse_level(bad, error)) << bad;
    const std::string good = to_text(rich());
    for (size_t n = 0; n + 2 < good.size(); n += 7) EXPECT_FALSE(parse_level(std::string_view(good).substr(0, n), error));
}
TEST(LevelPack, StoresSeveralLevelsAndRejectsDamage) {
    const Folder f;
    const fs::path file = f.path / "two.axypack";
    LevelPack p{"Both", "me", "", {rich(), CustomLevel::blank()}};
    p.levels[1].name = "../../escape";
    std::string error;
    ASSERT_TRUE(save_pack(p, file, error)) << error;
    const auto q = load_pack(file, error);
    ASSERT_TRUE(q) << error;
    EXPECT_EQ(q->name, "Both");
    ASSERT_EQ(q->levels.size(), 2u);
    EXPECT_TRUE(q->levels[0] == p.levels[0] && q->levels[1] == p.levels[1]);
    EXPECT_TRUE(*load_level(file, error) == p.levels[0]);
    std::ifstream in(file, std::ios::binary);
    std::string data{std::istreambuf_iterator<char>(in), {}};
    EXPECT_EQ(data.find(".."), std::string::npos);
    for (const size_t n : {size_t(0), size_t(10), data.size() / 2}) {
        const fs::path cut = f.path / "cut.axypack";
        std::ofstream(cut, std::ios::binary).write(data.data(), std::streamsize(n));
        EXPECT_FALSE(load_pack(cut, error)) << n;
        EXPECT_NE(error, "");
    }
    EXPECT_FALSE(load_pack(f.path / "none.axypack", error));
}
TEST(Validation, BlankAndRichLevelsArePlayable) {
    for (const CustomLevel& l : {CustomLevel::blank(), rich()}) {
        const auto list = validate(l);
        EXPECT_TRUE(playable(list)) << (list.empty() ? "" : list[0].text);
    }
}
TEST(Validation, FindsBrokenLevels) {
    const auto broken = [](auto change) { CustomLevel l = CustomLevel::blank(); change(l); return validate(l); };
    EXPECT_TRUE(has(broken([](CustomLevel& l) { for (auto& c : l.record.walls[12]) c = 1; for (auto& row : l.record.walls) row[0] = row[19] = 0; l.record.walls[12][0] = l.record.walls[12][19] = 1;
        const Point2 plugs[] = {{0.372f, 0.53f}, {0.36f, 0.53f}, {0.348f, 0.53f}, {0.336f, 0.53f}, {0.628f, 0.53f}, {0.64f, 0.53f}, {0.652f, 0.53f}, {0.664f, 0.53f}}; set_points(l.record.stumps, plugs); }), "exit"));
    EXPECT_TRUE(has(broken([](CustomLevel& l) { l.record.stones[0] = {0.5f, 0.9f}; }), "outside"));
    EXPECT_TRUE(has(broken([](CustomLevel& l) { l.record.stones[0] = {0.505f, 0.505f}; l.record.walls[10][10] = 1; }), "in-wall"));
    EXPECT_TRUE(has(broken([](CustomLevel& l) { l.start = {0.5f, 0.45f}; l.record.stumps[0] = {0.5f, 0.48f}; }), "start-path"));
    EXPECT_TRUE(has(broken([](CustomLevel& l) { l.start = {0.5f, 0.45f}; l.record.stumps[0] = {0.5f, 0.45f}; }), "start"));
    EXPECT_TRUE(has(broken([](CustomLevel& l) { l.record.waspCount = 5; }), "count"));
    EXPECT_TRUE(has(broken([](CustomLevel& l) { l.record.appleCount = 40; }), "items"));
    EXPECT_TRUE(has(broken([](CustomLevel& l) { l.record.appleCount = l.record.cherryCount = l.record.mushroomCount = 0; }), "no-fruit"));
    EXPECT_TRUE(has(broken([](CustomLevel& l) { l.record.wallTexture = 9; }), "texture"));
    EXPECT_TRUE(has(broken([](CustomLevel& l) { l.time_limit = 200; }), "time-limit"));
    EXPECT_TRUE(has(broken([](CustomLevel& l) { l.fruit_places = {{0.45f, 0.5f}, {0.451f, 0.5f}}; }), "overlap"));
    EXPECT_TRUE(has(broken([](CustomLevel& l) { l.start = {0.5f, std::nanf("")}; }), "start"));
}
TEST(Validation, RefusesLevelsWhereTheGameWouldSearchForever) {
    CustomLevel l = CustomLevel::blank();
    for (auto& row : l.record.walls) for (auto& c : row) c = 1; // solid ground except the rim
    l.record.appleCount = 32; // 38 with the blank level's other fruit: as many as fit the array
    EXPECT_TRUE(has(validate(l), "no-room"));
    CustomLevel checker = CustomLevel::blank();
    for (int z = 0; z < 20; ++z) for (int x = 0; x < 20; ++x) checker.record.walls[z][x] = (x + z) & 1;
    EXPECT_FALSE(playable(validate(checker)));
}
TEST(Originals, AllEightyPassTheChecks) {
    const char* dir = std::getenv("AXY_GAME_DIR");
    if (!dir) GTEST_SKIP() << "AXY_GAME_DIR is not set";
    std::ifstream in(fs::path(dir) / "AirXonix.exe", std::ios::binary);
    const std::vector<uint8_t> file{std::istreambuf_iterator<char>(in), {}};
    std::string error;
    const auto image = formats::read_pe(file, error);
    ASSERT_TRUE(image) << error;
    const auto records = read_level_records(*image, error);
    ASSERT_EQ(records.size(), kLevelRecordCount) << error;
    const auto names = read_texture_names(*image);
    ASSERT_TRUE(names);
    EXPECT_EQ(names->floor.front(), "pol0");
    EXPECT_EQ(names->butterfly.back(), "bab4");
    for (const auto& c : campaign_levels()) {
        const LevelRecord& r = records[c.record];
        for (const Problem& p : validate(r)) EXPECT_NE(p.severity, Severity::Error) << c.mode->name << c.number << ": " << p.text;
        EXPECT_TRUE(analyse(r).exit_reachable) << c.mode->name << c.number;
        EXPECT_TRUE(copies_original(r, records));
        // The text format loses nothing that the game reads.
        CustomLevel l;
        l.record = r;
        const auto back = parse_level(to_text(l), error);
        ASSERT_TRUE(back) << error;
        LevelRecord expected = r;
        const auto stones = points(r.stones), stumps = points(r.stumps);
        set_points(expected.stones, stones);
        set_points(expected.stumps, stumps);
        for (auto& row : expected.walls) for (auto& cell : row) cell = cell != 0;
        expected.thunderstorm = r.thunderstorm != 0;
        EXPECT_FALSE(std::memcmp(&back->record, &expected, sizeof expected)) << c.mode->name << c.number;
    }
    EXPECT_FALSE(copies_original(CustomLevel::blank().record, records));
    EXPECT_FALSE(copies_original(rich().record, records));
}
