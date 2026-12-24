#include <clocale>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <gtest/gtest.h>
#include <iterator>
#include "core/atomic_file.h"
#include "core/config.h"
#include "core/paths.h"

namespace fs = std::filesystem;
using namespace axy;

namespace {
class Core : public testing::Test {
protected:
    void SetUp() override {
        std::string t = (fs::temp_directory_path() / "axy-core-ğüß XXXXXX").string();
        ASSERT_NE(::mkdtemp(t.data()), nullptr);
        dir = t;
    }
    void TearDown() override { fs::remove_all(dir); }
    static void put(const fs::path& p, std::string_view s) { fs::create_directories(p.parent_path()); std::ofstream(p, std::ios::binary) << s; }
    static std::string get(const fs::path& p) { std::ifstream in(p, std::ios::binary); return {std::istreambuf_iterator<char>(in), {}}; }
    fs::path dir;
};
} // namespace

TEST_F(Core, ResolveIgnoresAsciiCaseAndSlashStyle) {
    put(dir / "Resources/Main.pak", "x");
    EXPECT_EQ(resolve_nocase(dir, "resources\\MAIN.PAK"), dir / "Resources/Main.pak");
    EXPECT_EQ(resolve_nocase(dir, "./RESOURCES//main.pak"), dir / "Resources/Main.pak");
    EXPECT_EQ(resolve_nocase(dir, "resources\\new.pak"), std::nullopt);
    EXPECT_EQ(resolve_nocase(dir, "resources\\New.pak", true), dir / "Resources/New.pak");
    EXPECT_EQ(resolve_nocase(dir, "nowhere\\new.pak", true), std::nullopt);
}
TEST_F(Core, ResolveRejectsEscapes) {
    put(dir / "in/a", "x");
    put(dir / "b", "x");
    for (const char* p : {"..\\b", "a\\..\\..\\b", "/etc/passwd", "\\b", "C:\\b", "C:b", "a:stream"}) EXPECT_EQ(resolve_nocase(dir / "in", p, true), std::nullopt) << p;
}
// strcasecmp() treats 'I' and 'i' as different letters once an application called setlocale() in Turkey.
TEST_F(Core, ResolveIsIndependentOfTurkishLocale) {
    put(dir / "Isokarten/ISO_FILIALE.STY", "x");
    if (!std::setlocale(LC_ALL, "tr_TR.UTF-8")) GTEST_SKIP() << "tr_TR.UTF-8 is not installed";
    const auto found = resolve_nocase(dir, "isokarten\\iso_filiale.sty");
    std::setlocale(LC_ALL, "C");
    EXPECT_EQ(found, dir / "Isokarten/ISO_FILIALE.STY");
}
TEST_F(Core, PathsIgnoreRelativeXdgVariables) {
    ::setenv("HOME", "/home/someone", 1);
    ::setenv("XDG_DATA_HOME", "relative", 1);
    ::setenv("XDG_CONFIG_HOME", "/etc/xdg-test", 1);
    const Paths p = Paths::from_environment("some-game");
    EXPECT_EQ(p.data, "/home/someone/.local/share/some-game");
    EXPECT_EQ(p.config_file(), "/etc/xdg-test/some-game/config.ini");
}
TEST_F(Core, IniKeepsUnknownKeysAndDropsDamagedLines) {
    std::ofstream(dir / "c.ini") << "[display]\nvsync = off\nthis is no setting\n[later]\nnew_key = 7\n";
    IniFile f;
    ASSERT_TRUE(f.load(dir / "c.ini"));
    f.set("display.vsync", "on");
    ASSERT_TRUE(f.save(dir / "c.ini"));
    IniFile again;
    ASSERT_TRUE(again.load(dir / "c.ini"));
    EXPECT_EQ(again.get("display.vsync"), "on");
    EXPECT_EQ(again.get("later.new_key"), "7");
    EXPECT_EQ(again.get("nothing", "fallback"), "fallback");
}
TEST_F(Core, AtomicWriteFollowsSymlinkAndKeepsOldFileOnFailure) {
    put(dir / "dotfiles/config.ini", "old");
    fs::create_symlink("dotfiles/config.ini", dir / "link.ini");
    ASSERT_TRUE(write_file_atomic(dir / "link.ini", "new"));
    EXPECT_TRUE(fs::is_symlink(dir / "link.ini"));
    EXPECT_EQ(get(dir / "dotfiles/config.ini"), "new");
    fs::create_directories(dir / "occupied/x");
    EXPECT_FALSE(write_file_atomic(dir / "occupied", "data"));
    EXPECT_TRUE(fs::exists(dir / "occupied/x"));
    EXPECT_EQ(std::distance(fs::directory_iterator(dir), {}), 3);
}
