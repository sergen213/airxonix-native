#include <gtest/gtest.h>
#include "files.h"
#include "installer/archive.h"
#include "launcher/level_groups.h"
#include "launcher/profiles.h"

using namespace airxonix;
using namespace airxonix::test;
using Names = std::vector<std::string>;

namespace {
struct ProfilesTest : testing::Test {
    TempDir temp;
    fs::path original = temp.path / "C/Program Files/AirXonix";
    Profiles profiles{temp.path / "data"};
    void SetUp() override {
        put(original / "GameInf.bin", game_info(7));
        put(original / "hscore.bin", high_scores({{"Ada", 9000}, {"\x8Ele\xE6", 120}}));
        put(original / "setup.bin", std::string(0x398, 's'));
        put(original / "program.exe", "not a save");
    }
    size_t backups() const { return profiles.list_backups().size(); }
};
} // namespace

TEST_F(ProfilesTest, ImportsAndReadsOriginalSaves) {
    const auto r = profiles.import_original(original, "Ada");
    ASSERT_TRUE(r) << r.detail;
    EXPECT_EQ(r.copied, (Names{"gameinf.bin", "hscore.bin", "setup.bin"}));
    EXPECT_FALSE(fs::exists(profiles.directory("Ada") / "program.exe"));
    EXPECT_EQ(slurp(profiles.directory("Ada") / "gameinf.bin"), game_info(7));
    const auto games = read_saved_games(profiles.directory("Ada"));
    ASSERT_EQ(games.size(), 1u);
    EXPECT_EQ(games[0].slot, 2);
    EXPECT_EQ(games[0].group, 3u);
    EXPECT_EQ(games[0].level, 7u);
    EXPECT_EQ(games[0].lives, 5);
    const auto scores = read_high_scores(profiles.directory("Ada"));
    ASSERT_TRUE(scores);
    EXPECT_TRUE((*scores)[0].empty());
    ASSERT_EQ((*scores)[1].size(), 2u);
    EXPECT_EQ((*scores)[1][1].player, "Žleć");
    EXPECT_EQ((*scores)[1][0].points, 9000u);
    EXPECT_EQ(backups(), 0u);
}
TEST_F(ProfilesTest, RefusesDamagedAndForeignFiles) {
    put(original / "GameInf.bin", std::string(0x170, 'a')); // another game of the same maker
    put(original / "setup.bin", std::string(10, 's'));
    auto r = profiles.import_original(original, "Ada");
    ASSERT_TRUE(r);
    EXPECT_EQ(r.copied, Names{"hscore.bin"});
    EXPECT_EQ(r.skipped, (Names{"gameinf.bin", "setup.bin"}));
    fs::remove(original / "hscore.bin");
    EXPECT_EQ(profiles.import_original(original, "Bob").error, ProfileError::Damaged);
    EXPECT_EQ(profiles.import_original(temp.path, "Bob").error, ProfileError::NothingFound);
    EXPECT_FALSE(fs::exists(profiles.directory("Bob")));
}
TEST_F(ProfilesTest, ImportOverAProfileBacksItUpFirst) {
    ASSERT_TRUE(profiles.import_original(original, "Ada"));
    put(profiles.directory("Ada") / "gameinf.bin", game_info(12));
    ASSERT_TRUE(profiles.import_original(original, "Ada"));
    const auto list = profiles.list_backups();
    ASSERT_EQ(list.size(), 1u);
    EXPECT_EQ(list[0].profile, "Ada");
    EXPECT_EQ(list[0].reason, "before-import");
    ASSERT_TRUE(profiles.restore(list[0].path, "Ada"));
    EXPECT_EQ(read_saved_games(profiles.directory("Ada"))[0].level, 12u);
    EXPECT_EQ(backups(), 2u);
}
TEST_F(ProfilesTest, NamesAreChecked) {
    for (const char* bad : {"", ".", "..", "a/b", "../x", "a\\b", " a", "x-practice", "a\nb", "-x"}) EXPECT_EQ(profiles.create(bad).error, ProfileError::BadName) << bad;
    ASSERT_TRUE(profiles.create("Çağla 2"));
    EXPECT_EQ(profiles.create("Çağla 2").error, ProfileError::Exists);
    ASSERT_EQ(profiles.list().size(), 1u);
    EXPECT_EQ(profiles.list()[0].name, "Çağla 2");
}
TEST_F(ProfilesTest, PracticeFollowsItsProfile) {
    ASSERT_TRUE(profiles.import_original(original, "Ada"));
    put(profiles.directory("Ada-practice") / "gameinf.bin", game_info(40));
    ASSERT_EQ(profiles.list().size(), 1u);
    EXPECT_TRUE(profiles.list()[0].has_practice);
    ASSERT_TRUE(profiles.duplicate("Ada", "Copy"));
    EXPECT_FALSE(fs::exists(profiles.directory("Copy-practice")));
    EXPECT_EQ(profiles.rename("Ada", "Copy").error, ProfileError::Exists);
    ASSERT_TRUE(profiles.rename("Ada", "Eve"));
    EXPECT_EQ(slurp(profiles.directory("Eve-practice") / "gameinf.bin"), game_info(40));
    const auto removed = profiles.remove("Eve");
    ASSERT_TRUE(removed) << removed.detail;
    EXPECT_FALSE(fs::exists(profiles.directory("Eve")) || fs::exists(profiles.directory("Eve-practice")));
    ASSERT_TRUE(profiles.restore(removed.path, "Eve"));
    EXPECT_EQ(slurp(profiles.directory("Eve") / "gameinf.bin"), game_info(7));
    EXPECT_EQ(slurp(profiles.directory("Eve-practice") / "gameinf.bin"), game_info(40));
    EXPECT_EQ(profiles.remove("Eve2").error, ProfileError::NotFound);
}
TEST_F(ProfilesTest, RestoreRemovesNewerFilesAndKeepsOthers) {
    ASSERT_TRUE(profiles.create("Ada"));
    EXPECT_EQ(profiles.backup("Ada").error, ProfileError::NothingFound);
    put(profiles.directory("Ada") / "gameinf.bin", game_info(3));
    const auto saved = profiles.backup("Ada");
    ASSERT_TRUE(saved) << saved.detail;
    put(profiles.directory("Ada") / "hscore.bin", high_scores({}));
    put(profiles.directory("Ada") / "notes.txt", "mine");
    ASSERT_TRUE(profiles.restore(saved.path, "Ada"));
    EXPECT_FALSE(fs::exists(profiles.directory("Ada") / "hscore.bin"));
    EXPECT_EQ(slurp(profiles.directory("Ada") / "notes.txt"), "mine");
    for (const auto& e : fs::directory_iterator(profiles.root())) EXPECT_EQ(e.path().filename(), "Ada"); // no staging left
}
TEST_F(ProfilesTest, RestoreRefusesOtherArchives) {
    ASSERT_TRUE(profiles.import_original(original, "Ada"));
    put(temp.path / "text", "x");
    ASSERT_TRUE(axy::installer::write_zip(temp.path / "other.zip", {{"readme.txt", temp.path / "text"}}));
    ASSERT_TRUE(axy::installer::write_zip(temp.path / "evil.zip", {{"../gameinf.bin", temp.path / "text"}, {"gameinf.bin", temp.path / "text"}}));
    for (const char* name : {"other.zip", "evil.zip", "text", "missing.zip"}) EXPECT_EQ(profiles.restore(temp.path / name, "Ada").error, ProfileError::NotABackup) << name;
    EXPECT_EQ(slurp(profiles.directory("Ada") / "gameinf.bin"), game_info(7));
}
TEST_F(ProfilesTest, RecoversThePreviousVersionOfATornFile) {
    ASSERT_TRUE(profiles.import_original(original, "Ada"));
    const fs::path dir = profiles.directory("Ada");
    EXPECT_EQ(profiles.recover("Ada").error, ProfileError::NothingFound);
    put(dir / "gameinf.bin.bak", game_info(6));
    put(dir / "gameinf.bin", "torn");
    ASSERT_TRUE(profiles.list()[0].damaged());
    ASSERT_TRUE(profiles.recover("Ada"));
    EXPECT_EQ(read_saved_games(dir)[0].level, 6u);
    EXPECT_FALSE(profiles.list()[0].damaged());
    put(dir / "hscore.bin", "torn");
    EXPECT_EQ(profiles.recover("Ada").error, ProfileError::Damaged);
}
TEST_F(ProfilesTest, FindsSavesBesideTheGameAndInTheVirtualStore) {
    const fs::path drive = temp.path / "prefix/drive_c", game = drive / "Program Files/AxySoft/AirXonix", store = drive / "users/ada/AppData/Local/VirtualStore/Program Files/AxySoft/AirXonix";
    fs::create_directories(game);
    EXPECT_TRUE(find_original_saves({game}).empty());
    put(store / "hscore.bin", high_scores({}));
    EXPECT_EQ(find_original_saves({game, original}), (std::vector<fs::path>{store, original}));
}

TEST(LevelGroups, ComeFromTheLevelTableOfTheProgram) {
    TempDir temp;
    put(temp.path / "Program.exe", program_with_groups({"FIRST", "KLASI\xC8NO", "THIRD"}));
    const auto groups = read_level_groups(temp.path);
    ASSERT_EQ(groups.size(), 3u);
    EXPECT_EQ(groups[0].name, "FIRST");
    EXPECT_EQ(groups[0].levels, 7u);
    EXPECT_EQ(groups[1].name, "KLASIČNO");
    EXPECT_EQ(groups[2].levels, 15u);
}
TEST(LevelGroups, DamagedProgramsGiveNothing) {
    TempDir temp;
    EXPECT_TRUE(read_level_groups(temp.path).empty());
    const std::string whole = program_with_groups({"FIRST"});
    for (const size_t size : {size_t(0), size_t(2), size_t(0x3E), size_t(0x90), size_t(0x180), size_t(0x410), size_t(0x450), size_t(0x4F0), whole.size() - 1}) {
        put(temp.path / "program.exe", whole.substr(0, size));
        EXPECT_TRUE(read_level_groups(temp.path).empty()) << size;
    }
    std::string odd = whole;
    poke(odd, 0x400 + 0x100, uint32_t(99)); // more groups than the table can hold
    put(temp.path / "program.exe", odd);
    EXPECT_TRUE(read_level_groups(temp.path).empty());
}
TEST(LevelGroups, OfTheInstalledGame) {
    const char* dir = std::getenv("AIRXONIX_GAME_DIR");
    if (!dir) GTEST_SKIP() << "AIRXONIX_GAME_DIR is not set";
    const auto groups = read_level_groups(dir);
    ASSERT_EQ(groups.size(), kLevelGroupCount);
    uint32_t levels = 0;
    for (const auto& g : groups) { EXPECT_FALSE(g.name.empty()); levels += g.levels; }
    EXPECT_EQ(levels, 82u);
}
