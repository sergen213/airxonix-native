// The native data file with made-up contents, and the extraction from the user's own copies where there are any.
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <unistd.h>
#include "../original/builds_under_test.h"
#include "data/game_data.h"
#include "data/music_files.h"

using namespace airxonix;
namespace fs = std::filesystem;
namespace {
struct DataTest : testing::Test {
    fs::path dir;
    std::string error;
    void SetUp() override {
        std::string name = (fs::temp_directory_path() / "airxonix-data-XXXXXX").string();
        ASSERT_NE(::mkdtemp(name.data()), nullptr);
        dir = name;
    }
    void TearDown() override { fs::remove_all(dir); }
    fs::path file() const { return dir / "airxonix.data"; }
    std::string bytes() const { std::ifstream f(file(), std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
    void write(const std::string& b) const { std::ofstream(file(), std::ios::binary) << b; }
};
data::GameData made_up() {
    data::GameData d;
    d.edition = "made-up";
    d.pictures[engine::picture_tag("abcd")] = {2, 1, {0x1234, 0xffff}};
    d.pictures[7] = {1, 1, {0}};
    auto sounds = std::make_shared<engine::SoundBank>();
    sounds->sounds[0] = sounds->sounds[1] = std::make_shared<const std::vector<uint8_t>>(std::vector<uint8_t>{1, 2, 3});
    sounds->sounds[63] = std::make_shared<const std::vector<uint8_t>>(std::vector<uint8_t>{4});
    d.sounds = sounds;
    d.levels.mode_count = 3;
    d.levels.levels[255].soft_ball_count = 9;
    d.texts.rules = {{"one", 1, 2, 3}, {"", 4, 5, 6}};
    d.texts.rules_prompt = data::TextLine{"key\xe8", 7, 8, 9};
    d.texts.controls.actions[3] = {"right", 1, 1, 1};
    d.texts.controls.marked_width = 25;
    d.texts.key_names = {{0x70, "F1      "}};
    d.characters = {16, 14, true};
    d.has_brand_picture = true;
    return d;
}
void expect_equal(const data::GameData& a, const data::GameData& b) {
    EXPECT_EQ(a.edition, b.edition);
    ASSERT_EQ(a.pictures.size(), b.pictures.size());
    for (const auto& [tag, picture] : a.pictures) {
        const auto other = b.picture(tag);
        EXPECT_EQ(picture.width, other.width); EXPECT_EQ(picture.height, other.height);
        EXPECT_TRUE(std::ranges::equal(picture.pixels, other.pixels));
    }
    for (size_t i = 0; i < a.sounds->sounds.size(); ++i) {
        const auto &x = a.sounds->sounds[i], &y = b.sounds->sounds[i];
        ASSERT_EQ(x == nullptr, y == nullptr) << i;
        if (x) { EXPECT_EQ(*x, *y) << i; }
    }
    EXPECT_EQ(std::memcmp(&a.levels, &b.levels, sizeof a.levels), 0);
    EXPECT_EQ(a.texts, b.texts);
    EXPECT_EQ(a.characters.columns, b.characters.columns); EXPECT_EQ(a.characters.rows, b.characters.rows);
    EXPECT_EQ(a.characters.own_page, b.characters.own_page);
    EXPECT_EQ(a.has_brand_picture, b.has_brand_picture);
}
} // namespace

TEST_F(DataTest, ComesBackAsItWasSaved) {
    const auto d = made_up();
    ASSERT_TRUE(data::save(d, file(), error)) << error;
    const auto back = data::load(file(), error);
    ASSERT_TRUE(back) << error;
    expect_equal(d, *back);
    EXPECT_EQ(back->sounds->sounds[0], back->sounds->sounds[1]); // stored once
    EXPECT_TRUE(back->picture(12345).pixels.empty());
    EXPECT_FALSE(fs::exists(dir / "airxonix.data.new"));
}
TEST_F(DataTest, DamagedFilesAreRefused) {
    ASSERT_TRUE(data::save(made_up(), file(), error)) << error;
    const std::string good = bytes();
    for (const size_t at : {size_t(0), size_t(9), size_t(20), size_t(44), good.size() / 2, good.size() - 1}) {
        std::string bad = good;
        bad[at] = char(bad[at] ^ 0x20);
        write(bad);
        error.clear();
        EXPECT_FALSE(data::load(file(), error)) << at;
        EXPECT_NE(error.find("import the game again"), std::string::npos) << error;
    }
    for (const size_t length : {size_t(0), size_t(10), size_t(44), good.size() - 1}) {
        write(good.substr(0, length));
        EXPECT_FALSE(data::load(file(), error)) << length;
    }
    write(good + "x");
    EXPECT_FALSE(data::load(file(), error));
    fs::remove(file());
    EXPECT_FALSE(data::load(file(), error));
}
TEST_F(DataTest, AnUnfinishedSaveKeepsTheOldFile) {
    ASSERT_TRUE(data::save(made_up(), file(), error));
    const std::string good = bytes();
    fs::create_directory(dir / "airxonix.data.new");    // cannot be opened for writing
    EXPECT_FALSE(data::save(made_up(), file(), error));
    EXPECT_FALSE(error.empty());
    EXPECT_EQ(bytes(), good);
}
TEST_F(DataTest, OnlyKnownEditionsAreAccepted) {
    EXPECT_FALSE(data::extract(dir, error));
    std::ofstream(dir / "PROGRAM.EXE") << "MZ something else";
    error.clear();
    EXPECT_FALSE(data::extract(dir, error));
    EXPECT_NE(error.find("known"), std::string::npos) << error;
}
TEST_F(DataTest, MusicIsFoundByItsNumber) {
    fs::create_directory(dir / "Music");
    std::ofstream(dir / "Music" / "07.MUS") << "abc";
    data::MusicFiles music(dir);
    const auto piece = music.load(7);
    ASSERT_TRUE(piece);
    EXPECT_EQ(piece->size(), 3u);
    EXPECT_FALSE(music.load(8));
    EXPECT_EQ(music.load(7), piece);
}

struct EditionTest : DataTest, testing::WithParamInterface<const char*> {};
TEST_P(EditionTest, ExtractedDataSurviveTheirFile) {
    const fs::path* game = test::game_of(GetParam());
    if (!game) GTEST_SKIP() << "no copy of the build " << GetParam();
    const auto d = data::extract(*game, error);
    ASSERT_TRUE(d) << error;
    EXPECT_EQ(d->edition, GetParam());
    EXPECT_EQ(d->levels.mode_count, 5u);
    for (size_t i = 0; i < 64; ++i) EXPECT_EQ(d->sounds->sounds[i] != nullptr, i < 53) << i;
    EXPECT_EQ(d->sounds->sounds[20]->size(), 51263u);
    EXPECT_EQ(d->sounds->sounds[25]->size(), 51235u);
    for (const auto* lines : {&d->texts.rules, &d->texts.objects, &d->texts.controls.page})
        for (const auto& line : *lines) { EXPECT_LE(line.column + int(line.text.size()), 40); EXPECT_LT(line.row, 15); EXPECT_NE(line.text.find_first_not_of(' '), std::string::npos); }
    ASSERT_TRUE(data::save(*d, file(), error)) << error;
    const auto back = data::load(file(), error);
    ASSERT_TRUE(back) << error;
    expect_equal(*d, *back);
    // The program itself is not in the file.
    EXPECT_EQ(bytes().find("This program cannot be run"), std::string::npos);
}
INSTANTIATE_TEST_SUITE_P(Editions, EditionTest, testing::Values("milka-en", "greenstreet-en", "milka-bs", "milka-hr", "milka-sr", "milka-sl"),
                         [](const auto& i) { std::string s = i.param; std::ranges::replace(s, '-', '_'); return s; });
