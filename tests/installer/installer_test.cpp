// The game-neutral installer, exercised with an invented game.
#include <algorithm>
#include <archive.h>
#include <archive_entry.h>
#include <chrono>
#include <csignal>
#include <cstring>
#include <sys/wait.h>
#include <thread>
#include "fixture.h"
#include "installer/internal.h"

using namespace axy;
using namespace axy::installer;
using Kind = ValidationIssue::Kind;

namespace {
const std::string kTitle = "Worm Quest version 2.0";

Files game_files() {
    return {{"Worm.exe", "MZ synthetic program"}, {"engine.dll", std::string(50'000, 'e')}, {"data.pak", std::string(70'000, 'd')}, {"readme.htm", "read me"}, {"levels/Köln Straße.lev", "map"}, {"levels/İstanbul ığş.lev", "map 2"}, {"music/0.mus", "la la la"}};
}
// Files of another edition: another program, the same data.
Files edition_files(const std::string& language) { auto f = game_files(); f["Worm.exe"] = program("worm " + language); f["readme.htm"] = "read me " + language; return f; }
Files below(const std::string& root, const Files& f) { Files out; for (const auto& [k, v] : f) out[root + k] = v; return out; }
// What the setup program contains: the game below app/, a helper below tmp/.
Files setup_files(const Files& game = game_files()) { auto f = below("app/", game); f["tmp/helper.txt"] = "x"; f["app/unins000.exe"] = "x"; return f; }

GameDescription description() {
    GameDescription g;
    g.id = "worm"; g.title = "Worm Quest"; g.app = "worm-native"; g.executable = "worm.exe";
    g.required = {"worm.exe", "engine.dll", "data.pak"};
    g.companions = {"engine.dll", "data.pak"};
    g.saves = {"score?.bin"};
    g.siblings = {{"Block Quest", {"blocks.exe"}}};
    const auto release = [](const char* id, const char* label, const Files& files) {
        KnownRelease r{id, label, {}};
        for (const auto& [name, content] : files) r.files.push_back({name, content.size(), detail::sha256_text(content)});
        return r;
    };
    g.releases = {release("worm-2.0", "Worm Quest 2.0", game_files()), release("worm-2.0-de", "Worm Quest 2.0 (German)", edition_files("de")), release("worm-2.0-tr", "Worm Quest 2.0 (Turkish)", edition_files("tr"))};
    return g;
}

void make_iso(const fs::path& at, const Files& files) {
    fs::create_directories(at.parent_path());
    ::setlocale(LC_CTYPE, "C.UTF-8");
    archive* a = archive_write_new();
    archive_write_set_format_iso9660(a);
    ASSERT_EQ(archive_write_open_filename(a, at.c_str()), ARCHIVE_OK) << archive_error_string(a);
    for (const auto& [name, content] : files) {
        archive_entry* e = archive_entry_new();
        archive_entry_set_pathname(e, name.c_str());
        archive_entry_set_size(e, la_int64_t(content.size()));
        archive_entry_set_filetype(e, AE_IFREG);
        archive_entry_set_perm(e, 0444);
        ASSERT_EQ(archive_write_header(a, e), ARCHIVE_OK) << archive_error_string(a);
        archive_write_data(a, content.data(), content.size());
        archive_entry_free(e);
    }
    ASSERT_EQ(archive_write_close(a), ARCHIVE_OK) << archive_error_string(a);
    archive_write_free(a);
}
// Wraps each 2048-byte sector the way a raw CD copy has it, with `subchannel` bytes behind each.
std::string raw_sectors(const std::string& iso, uint8_t mode, size_t subchannel = 0) {
    std::string out;
    for (size_t at = 0; at < iso.size(); at += 2048) {
        std::string s("\0\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\0", 12);
        s += std::string(3, '\0') + char(mode) + std::string(mode == 2 ? 8 : 0, '\x7') + iso.substr(at, 2048);
        s.resize(2352, '\x5A');
        s.append(subchannel, '\xFF');
        out += s;
    }
    return out;
}
void make_zip(const fs::path& at, const Files& files, const fs::path& scratch) {
    std::vector<ZipItem> items;
    for (const auto& [name, content] : files) {
        const fs::path p = scratch / std::to_string(items.size());
        put(p, content);
        items.push_back({name, p});
    }
    const auto r = write_zip(at, items);
    ASSERT_TRUE(r) << r.error;
}

class InstallerTest : public TempHome {
protected:
    InstallerTest() : TempHome("worm-native") {}
    void SetUp() override {
        TempHome::SetUp();
        installer.emplace(description(), paths);
        setup = dir / "indirilenler/setup worm (german) ü.exe";
    }
    void TearDown() override { detail::free_bytes_override = {}; TempHome::TearDown(); }
    Result import(const fs::path& source, const fs::path& root = {}, const ProgressFn& progress = {}, std::string_view edition = {}) { return installer->import_media(source, root, progress, cancel, edition); }
    Result import_edition(const fs::path& source, std::string_view edition) { return import(source, {}, {}, edition); }
    void expect_nothing_left() {
        EXPECT_FALSE(fs::exists(paths.installs()));
        EXPECT_EQ(count(paths.cache), 0u);
    }
    std::optional<Installer> installer;
    fs::path setup;
    std::atomic<bool> cancel{false};
};

std::vector<FileEntry> entries(const Files& files) {
    std::vector<FileEntry> out;
    for (const auto& [k, v] : files) out.push_back({k, v.size(), {}});
    return out;
}
} // namespace

// ---- pure functions ------------------------------------------------------------------------------------------
TEST(InstallerNames, SafeRelativePaths) {
    for (const char* ok : {"a", "Resources/main.pak", "ığş/Größe.iso", "..a/b..", "a@2x.jpg"}) EXPECT_TRUE(detail::is_safe_relative(ok)) << ok;
    for (const char* bad : {"", "/a", "../a", "a/../b", "a/..", "a//b", "a/", "./a", "a\\b", "..\\a", "C:/a", "a:b", "a\nb", "a\xFFz", "\xC0\xAF"}) EXPECT_FALSE(detail::is_safe_relative(bad)) << bad;
}
TEST(InstallerNames, ForbiddenFiles) {
    for (const char* bad : {"Game - Registration.txt", "x/SERIAL.TXT", "crack.exe", "a/b/release.NFO"}) EXPECT_TRUE(detail::is_forbidden(bad)) << bad;
    for (const char* ok : {"readme.htm", "license.txt", "info.txt", "serials/readme.txt"}) EXPECT_FALSE(detail::is_forbidden(ok)) << ok;
}
TEST(InstallerNames, Wildcards) {
    EXPECT_TRUE(detail::matches("sel?.bin", "SEL7.BIN"));
    EXPECT_FALSE(detail::matches("sel?.bin", "sel10.bin"));
    EXPECT_TRUE(detail::matches("*a*b", "xxaxxabb"));
    EXPECT_FALSE(detail::matches("*a", "ab"));
}
TEST(InstallerOutput, ParsesProgress) {
    EXPECT_NEAR(*detail::parse_extract_line("\x1b[K[===>    ] 12.3%   170 MiB/s").fraction, 0.123, 1e-9);
    EXPECT_EQ(detail::parse_extract_line("\x1b[K - \"Resources/a \"b\".pak\" [en-US]").file, "Resources/a \"b\".pak");
    EXPECT_FALSE(detail::parse_extract_line("Done.").fraction);
}
TEST(InstallerLayout, FindsTheGameAndLeavesTheRest) {
    auto files = below("Some Folder/WORM/", game_files());
    files["Some Folder/WORM/score1.bin"] = files["Some Folder/WORM/My Registration.txt"] = files["other/worm.exe"] = files["readme.txt"] = "x";
    const auto layout = detail::plan_layout(description(), entries(files));
    ASSERT_TRUE(layout.found);
    EXPECT_EQ(layout.root, "Some Folder/WORM/");
    EXPECT_EQ(layout.kept.size(), game_files().size());
    ASSERT_EQ(layout.saves.size(), 1u);
    EXPECT_EQ(layout.saves[0].path, "score1.bin");
    EXPECT_EQ(layout.skipped, 1u);
    EXPECT_FALSE(detail::plan_layout(description(), {{"worm.exe", 1, {}}, {"other/engine.dll", 1, {}}}).found);
}

// ---- identification --------------------------------------------------------------------------------------------
TEST_F(InstallerTest, InspectsSetupInsideArchive) {
    make_setup(setup, setup_files(), kTitle);
    make_zip(dir / "a.zip", {{"Worm.exe", get(setup)}, {"Worm - Registration.txt", "secret"}}, dir / "z");
    const auto info = installer->inspect(dir / "a.zip");
    EXPECT_EQ(info.error, "");
    EXPECT_EQ(info.kind, MediaKind::Archive);
    EXPECT_EQ(info.chain, (std::vector<std::string>{"a.zip", "Worm.exe"}));
    EXPECT_EQ(info.title, kTitle);
    EXPECT_EQ(info.version.id, "worm-2.0");
    uint64_t size = 0;
    for (const auto& [name, content] : game_files()) size += content.size();
    EXPECT_EQ(info.editions.at(0).installed_bytes, size);
    EXPECT_GT(info.required_bytes, size);
    EXPECT_EQ(info.languages, std::vector<std::string>{"English"});
    EXPECT_TRUE(info.format.starts_with("ZIP") && info.format.ends_with("Inno Setup 5.1.7")) << info.format;
    EXPECT_EQ(count(paths.cache), 0u);
}
TEST_F(InstallerTest, RecognisesTheOtherGame) {
    make_setup(setup, {{"app/blocks.exe", "x"}}, "Block Quest version 1.0");
    make_iso(dir / "cd.iso", {{"DISC/SETUP.EXE", get(setup)}, {"README.TXT", "x"}});
    make_zip(dir / "nested.zip", {{"cd.iso", get(dir / "cd.iso")}}, dir / "z");
    put(dir / "installed/Blocks.EXE", "MZ");
    make_setup(dir / "by files.exe", {{"app/blocks.exe", "x"}}, "BQ");
    for (const auto& source : {setup, dir / "cd.iso", dir / "nested.zip", dir / "installed", dir / "installed/Blocks.EXE", dir / "by files.exe"}) {
        const auto info = installer->inspect(source);
        EXPECT_EQ(info.code, Error::WrongGame) << source;
        EXPECT_EQ(info.other_game, "Block Quest") << source;
        const auto r = import(source);
        EXPECT_EQ(r.error, Error::WrongGame) << source;
        EXPECT_TRUE(r.message.contains("Block Quest") && r.message.contains("Worm Quest")) << r.message;
    }
    EXPECT_EQ(installer->register_directory(dir / "installed").error, Error::WrongGame);
    expect_nothing_left();
}
TEST_F(InstallerTest, RejectsUnusableFiles) {
    EXPECT_EQ(import(setup).error, Error::NotFound);
    put(setup, "just text\n");
    EXPECT_EQ(import(setup).error, Error::NotMedia);
    put(setup, "MZ Inno NEW\n");
    EXPECT_EQ(import(setup).error, Error::InvalidData);
    make_setup(setup, {{"othergame.exe", "x"}}, "Third Game");
    const auto r = import(setup);
    EXPECT_EQ(r.error, Error::NotMedia);
    EXPECT_TRUE(r.message.contains("Third Game")) << r.message;
    put(dir / "a.zip", "PK\3\4 not really");
    EXPECT_NE(import(dir / "a.zip").error, Error::None);
    fs::create_directory(dir / "empty");
    EXPECT_EQ(import(dir / "empty").error, Error::NotMedia);
    make_zip(dir / "only notes.zip", {{"Serial.txt", "secret"}}, dir / "z");
    EXPECT_EQ(import(dir / "only notes.zip").error, Error::NotMedia);
    expect_nothing_left();
}
TEST_F(InstallerTest, RejectsTruncatedDownload) {
    std::string table("rDlPtS\xCD\xE6\xD7\x7B\x0B\x2A", 12);
    for (const uint32_t v : {1u, 5'000'000u, 0u, 0u, 0u, 0u, 1u, 0u}) table.append(reinterpret_cast<const char*>(&v), 4);
    make_setup(setup, setup_files(), kTitle, "", "", table);
    const auto r = import(setup);
    EXPECT_EQ(r.error, Error::InvalidData);
    EXPECT_TRUE(r.message.contains("incomplete")) << r.message;
}
TEST_F(InstallerTest, RefusesTraversalNames) {
    for (const char* name : {"../evil.txt", "app/../../evil.txt", "/tmp/evil.txt", "tmp/..\\evil"}) {
        auto files = setup_files();
        files[name] = "evil";
        fs::remove_all(setup.parent_path());
        make_setup(setup, files, kTitle);
        EXPECT_EQ(import(setup).error, Error::InvalidData) << name;
        fs::remove(dir / "evil.zip");
        make_zip(dir / "evil.zip", files, dir / "z");
        EXPECT_EQ(import(dir / "evil.zip").error, Error::InvalidData) << name;
    }
    EXPECT_FALSE(fs::exists(dir / "evil.txt"));
    expect_nothing_left();
}
TEST_F(InstallerTest, RefusesLinksAndShortFiles) {
    make_setup(setup, setup_files(), kTitle, "", "link app/evil\n");
    EXPECT_EQ(import(setup).error, Error::InvalidData);
    make_setup(setup, setup_files(), kTitle, "", "shorten app/data.pak\n");
    EXPECT_EQ(import(setup).error, Error::InvalidData);
    expect_nothing_left();
}

// ---- import --------------------------------------------------------------------------------------------------
TEST_F(InstallerTest, ImportsSetupProgram) {
    make_setup(setup, setup_files(), kTitle);
    std::vector<Stage> stages;
    double last = 0;
    const auto r = import(setup, {}, [&](const Progress& p) {
        if (stages.empty() || stages.back() != p.stage) { stages.push_back(p.stage); last = 0; }
        EXPECT_GE(p.fraction, last);
        EXPECT_LE(p.fraction, 1.0);
        last = p.fraction;
    });
    ASSERT_TRUE(r) << r.message;
    EXPECT_EQ(r.message, "");
    EXPECT_EQ(stages, (std::vector{Stage::Inspect, Stage::CheckSpace, Stage::Extract, Stage::Verify, Stage::Commit, Stage::Done}));
    const fs::path game = r.installation->game_dir;
    EXPECT_EQ(game, fs::canonical(paths.installs()) / "worm-2.0");
    EXPECT_EQ(count(paths.installs()), 1u);
    expect_files(game, game_files());
    EXPECT_EQ(size_t(std::ranges::count_if(fs::recursive_directory_iterator(game), [](const auto& e) { return e.is_regular_file(); })), game_files().size() + 1);
    const auto m = detail::load_manifest(game);
    ASSERT_TRUE(m);
    EXPECT_EQ(m->source_sha256, detail::sha256_text(get(setup)));
    EXPECT_EQ(installer->source_of(*r.installation), setup);
    EXPECT_TRUE(r.installation->version.supported);
    EXPECT_TRUE(installer->validate(game, true).ok);
    EXPECT_EQ(count(paths.log_file().parent_path()), 1u);
}
TEST_F(InstallerTest, ImportsEveryKindOfContainer) {
    const auto game = below("Worm Quest/", game_files());
    make_zip(dir / "installed copy.zip", game, dir / "z");
    make_iso(dir / "disc.iso", game);
    const std::string iso = get(dir / "disc.iso");
    put(dir / "mode1.bin", raw_sectors(iso, 1));
    put(dir / "mode2/Game.BIN", raw_sectors(iso, 2));
    put(dir / "mode2/game.cue", "FILE \"C:\\images\\game.bin\" BINARY\r\n  TRACK 01 MODE2/2352\r\n    INDEX 01 00:00:00\r\n  TRACK 02 AUDIO\r\n    INDEX 01 10:00:00\r\n");
    make_zip(dir / "nested.zip", {{"files/disc.iso", iso}}, dir / "z2");
    put(dir / "alcohol/Game disc.mdf", raw_sectors(iso, 1, 96));
    put(dir / "alcohol/game disc.mds", "MEDIA DESCRIPTOR");
    put(dir / "silence.img", raw_sectors(std::string(150 * 2048, '\0') + iso, 1));
    std::string headless; // mode 2 without sync and header
    for (size_t at = 0; at < iso.size(); at += 2048) headless += std::string(8, '\7') + iso.substr(at, 2048) + std::string(280, '\5');
    put(dir / "xa/one.bin", std::string(5 * 2336, 'p') + headless);
    put(dir / "xa/one.cue", "FILE one.bin BINARY\n  TRACK 01 MODE2/2336\n    INDEX 00 00:00:00\n    INDEX 01 00:00:05\n");
    for (const char* name : {"installed copy.zip", "disc.iso", "mode1.bin", "mode2/game.cue", "nested.zip", "alcohol/Game disc.mdf", "alcohol/game disc.mds", "silence.img", "xa/one.cue"}) {
        const auto info = installer->inspect(dir / name);
        EXPECT_EQ(info.error, "") << name;
        EXPECT_TRUE(info.version.supported) << name;
        EXPECT_EQ(info.kind, std::string_view(name).ends_with(".zip") ? MediaKind::Archive : MediaKind::DiscImage) << name;
        const auto r = import(dir / name);
        ASSERT_TRUE(r) << name << ": " << r.message;
        expect_files(r.installation->game_dir, game_files());
        EXPECT_TRUE(installer->validate(r.installation->game_dir, true).ok) << name;
        fs::remove_all(paths.installs());
    }
}
TEST_F(InstallerTest, CopiesInstalledDirectoryWithoutSavesAndNotes) {
    const fs::path game = dir / "CD Größe/WORM";
    for (const auto& [name, content] : game_files()) put(game / detail::ascii_lower(name), content);
    put(game / "score1.bin", "mine");
    put(game / "unins000.dat", "x");
    put(game / "Registration.txt", "secret");
    fs::permissions(game / "data.pak", fs::perms::owner_read);
    fs::permissions(game, fs::perms::owner_read | fs::perms::owner_exec);
    for (const auto& source : {game, dir / "CD Größe", game / "worm.exe"}) {
        const auto r = import(source);
        ASSERT_TRUE(r) << source << r.message;
        EXPECT_TRUE(installer->validate(r.installation->game_dir, true).ok);
        for (const char* absent : {"score1.bin", "unins000.dat", "Registration.txt"}) EXPECT_FALSE(fs::exists(r.installation->game_dir / absent)) << absent;
        fs::remove_all(paths.installs());
    }
    EXPECT_EQ(get(game / "score1.bin"), "mine");
}
TEST_F(InstallerTest, ReportsMissingMusicAndRepairsItLater) {
    auto silent = setup_files();
    silent.erase("app/music/0.mus");
    make_setup(setup, silent, kTitle);
    const auto r = import(setup);
    ASSERT_TRUE(r) << r.message;
    EXPECT_TRUE(r.message.contains("Not in this copy: music/0.mus")) << r.message;
    auto v = installer->validate(r.installation->game_dir, false);
    ASSERT_EQ(v.issues.size(), 1u);
    EXPECT_EQ(v.issues[0].file, "music/0.mus");
    EXPECT_FALSE(v.issues[0].required);
    make_setup(dir / "complete.exe", setup_files(), kTitle);
    const auto fixed = installer->repair(*r.installation, dir / "complete.exe", {}, cancel);
    ASSERT_TRUE(fixed) << fixed.message;
    EXPECT_TRUE(installer->validate(r.installation->game_dir, true).ok);
    EXPECT_EQ(detail::load_manifest(r.installation->game_dir)->files.size(), game_files().size());
}
TEST_F(InstallerTest, UnknownVersionIsImportedAndMarked) {
    auto files = setup_files();
    files["app/Worm.exe"] = program("another build");
    make_setup(setup, files, kTitle);
    const auto r = import(setup);
    ASSERT_TRUE(r) << r.message;
    EXPECT_FALSE(r.installation->version.supported);
    EXPECT_TRUE(r.message.contains("does not know")) << r.message;
    EXPECT_EQ(r.installation->id, "unknown-" + detail::sha256_text(program("another build")).substr(0, 12));
    EXPECT_TRUE(installer->validate(r.installation->game_dir, true).ok);
}
TEST_F(InstallerTest, UnknownProgramMustBeComplete) {
    for (const std::string& exe : {program("another build").substr(0, 0x205), std::string("MZ text"), std::string("text")}) {
        auto files = setup_files();
        files["app/Worm.exe"] = exe;
        make_setup(setup, files, kTitle);
        const auto r = import(setup);
        EXPECT_EQ(r.error, Error::InvalidData) << r.message;
        EXPECT_TRUE(r.message.contains("worm.exe")) << r.message;
    }
    expect_nothing_left();
}

// ---- several editions ------------------------------------------------------------------------------------------
class SeveralEditions : public InstallerTest {
protected:
    void SetUp() override {
        InstallerTest::SetUp();
        make_setup(dir / "s/Setup_DE.exe", setup_files(edition_files("de")), kTitle);
        make_setup(dir / "s/Setup_TR.exe", setup_files(edition_files("tr")), kTitle);
        iso = dir / "Worm Größe.iso";
        make_iso(iso, {{"WORM/SETUP_DE.EXE", get(dir / "s/Setup_DE.exe")}, {"WORM/SETUP_TR.EXE", get(dir / "s/Setup_TR.exe")}, {"DIRECTX.EXE", "MZ something else"}});
        make_zip(dir / "download.zip", {{"Größe/worm.iso", get(iso)}}, dir / "z");
    }
    fs::path iso;
};
TEST_F(SeveralEditions, AreListedAndHaveToBeChosen) {
    for (const auto& source : {iso, dir / "download.zip"}) {
        const auto info = installer->inspect(source);
        ASSERT_EQ(info.editions.size(), 2u) << info.error;
        EXPECT_EQ(info.editions[0].id, "worm-2.0-de");
        EXPECT_EQ(info.editions[1].id, "worm-2.0-tr");
        EXPECT_EQ(info.editions[1].chain.back(), "SETUP_TR.EXE");
        EXPECT_GE(info.required_bytes, info.editions[0].required_bytes);
        const auto r = import(source);
        EXPECT_EQ(r.error, Error::SeveralEditions);
        EXPECT_TRUE(r.message.contains("worm-2.0-de") && r.message.contains("Turkish")) << r.message;
        const auto other = import_edition(source, "fr");
        EXPECT_EQ(other.error, Error::EditionNotFound);
        EXPECT_TRUE(other.message.contains("worm-2.0-tr")) << other.message;
    }
    expect_nothing_left();
}
TEST_F(SeveralEditions, AreInstalledSideBySideAndOnlyOnce) {
    const auto german = import_edition(dir / "download.zip", "worm-2.0-de"), turkish = import_edition(dir / "download.zip", "TR");
    ASSERT_TRUE(german && turkish) << german.message << turkish.message;
    EXPECT_EQ(german.message, "");
    EXPECT_EQ(installer->list().size(), 2u);
    expect_files(german.installation->game_dir, edition_files("de"));
    expect_files(turkish.installation->game_dir, edition_files("tr"));
    for (const auto& [source, edition] : {std::pair{dir / "download.zip", "worm-2.0-de"}, {iso, "de"}, {dir / "s/Setup_DE.exe", ""}}) {
        const auto again = import_edition(source, edition);
        EXPECT_EQ(again.error, Error::AlreadyImported) << source;
        ASSERT_TRUE(again.installation);
        EXPECT_EQ(again.installation->id, "worm-2.0-de");
    }
    EXPECT_EQ(count(paths.installs()), 2u);
}
TEST_F(SeveralEditions, RepairTakesTheInstalledOne) {
    const auto r = import_edition(iso, "tr");
    ASSERT_TRUE(r) << r.message;
    const fs::path game = r.installation->game_dir;
    put(game / "Worm.exe", "gone");
    fs::remove(game / "readme.htm");
    const auto wrong = installer->repair(*r.installation, dir / "s/Setup_DE.exe", {}, cancel);
    EXPECT_EQ(wrong.error, Error::InvalidData);
    EXPECT_TRUE(wrong.message.contains("German") && wrong.message.contains("Turkish")) << wrong.message;
    EXPECT_EQ(get(game / "Worm.exe"), "gone");
    put(game / "manifest.json", "{"); // now only the directory name says which edition it was
    EXPECT_EQ(installer->repair(*r.installation, dir / "s/Setup_DE.exe", {}, cancel).error, Error::InvalidData);
    const auto fixed = installer->repair(*r.installation, dir / "download.zip", {}, cancel);
    ASSERT_TRUE(fixed) << fixed.message;
    expect_files(game, edition_files("tr"));
    EXPECT_TRUE(installer->validate(game, true).ok);
}
TEST_F(SeveralEditions, ADamagedOneDoesNotHideTheOthers) {
    make_setup(dir / "s/Setup_DE.exe", setup_files(edition_files("de")), kTitle, "", "corrupt\n");
    make_zip(dir / "both.zip", {{"Setup_DE.exe", get(dir / "s/Setup_DE.exe")}, {"Setup_TR.exe", get(dir / "s/Setup_TR.exe")}}, dir / "z3");
    const auto info = installer->inspect(dir / "both.zip");
    ASSERT_EQ(info.editions.size(), 1u);
    EXPECT_EQ(info.version.id, "worm-2.0-tr");
    ASSERT_EQ(info.warnings.size(), 1u);
    EXPECT_TRUE(info.warnings[0].contains("Setup_DE.exe")) << info.warnings[0];
}
TEST_F(SeveralEditions, InstalledCopiesInOneFolderAndTheSameCopyTwice) {
    for (const auto& [name, content] : edition_files("de")) { put(dir / "all/one" / name, content); put(dir / "all/copy of one" / name, content); }
    for (const auto& [name, content] : edition_files("tr")) put(dir / "all/two" / name, content);
    const auto info = installer->inspect(dir / "all");
    ASSERT_EQ(info.editions.size(), 2u) << info.error;
    ASSERT_TRUE(import_edition(dir / "all", "tr"));
    expect_files(installer->list().at(0).game_dir, edition_files("tr"));
}
TEST_F(InstallerTest, ChangedFilesOfAKnownEditionAreNamed) {
    auto files = game_files();
    files["readme.htm"] = "translated by somebody";
    for (const auto& [name, content] : files) put(dir / "copy" / name, content);
    const auto r = import(dir / "copy");
    ASSERT_TRUE(r) << r.message;
    EXPECT_TRUE(r.message.contains("Different from the original Worm Quest 2.0: readme.htm.")) << r.message;
}

// ---- saved games -----------------------------------------------------------------------------------------------
TEST_F(InstallerTest, OffersSavedGamesBesideACopy) {
    auto files = below("Games/Worm/", game_files());
    files["Games/Worm/SCORE1.BIN"] = "mine";
    make_zip(dir / "backup.zip", files, dir / "z");
    for (const auto& [name, content] : files) put(dir / "disk" / name, content);
    for (const auto& source : {dir / "backup.zip", dir / "disk"}) {
        const auto info = installer->inspect(source);
        ASSERT_EQ(info.editions.size(), 1u) << info.error;
        EXPECT_EQ(info.editions[0].saves, std::vector<std::string>{"SCORE1.BIN"});
        const auto r = import(source);
        ASSERT_TRUE(r) << r.message;
        EXPECT_EQ(r.saves, std::vector<std::string>{"SCORE1.BIN"});
        EXPECT_FALSE(fs::exists(r.installation->game_dir / "SCORE1.BIN"));
        bool used = false;
        EXPECT_TRUE(installer->with_saves(source, {}, [&](const fs::path& at) { used = get(at / "SCORE1.BIN") == "mine" && count(at) == 1; }, cancel));
        EXPECT_TRUE(used);
        EXPECT_EQ(count(paths.cache), 0u);
        fs::remove_all(paths.installs());
    }
}

// ---- images whose end is missing ---------------------------------------------------------------------------------
TEST_F(InstallerTest, TruncatedImageIsAcceptedOnlyWhenTheGameIsWhole) {
    auto files = below("GAME/", game_files());
    files["ZZZ/OTHER.DAT"] = std::string(300'000, 'z');
    make_iso(dir / "whole.iso", files);
    const std::string iso = get(dir / "whole.iso");
    const size_t other = iso.find(std::string(3000, 'z')), engine = iso.find(std::string(3000, 'e'));
    size_t end = 0; // of the last game file
    for (const auto& [name, content] : game_files()) end = std::max(end, iso.find(content) + content.size());
    ASSERT_LT(end, other);
    const auto whole = installer->inspect(dir / "whole.iso");
    EXPECT_TRUE(whole.warnings.empty());

    put(dir / "short.iso", std::string_view(iso).substr(0, other + 4096));
    put(dir / "short.bin", raw_sectors(iso.substr(0, other + 4096), 1));
    for (const char* name : {"short.iso", "short.bin"}) {
        const auto r = import(dir / name);
        ASSERT_TRUE(r) << name << r.message;
        EXPECT_TRUE(r.message.contains("ends too early")) << r.message;
        EXPECT_TRUE(installer->validate(r.installation->game_dir, true).ok);
        fs::remove_all(paths.installs());
    }
    put(dir / "torn.iso", std::string_view(iso).substr(0, engine + 4096));
    const auto r = import(dir / "torn.iso");
    EXPECT_EQ(r.error, Error::InvalidData) << r.message;
    EXPECT_FALSE(r.message.empty());
    expect_nothing_left();
}
TEST_F(InstallerTest, NoSpaceWritesNothing) {
    make_setup(setup, setup_files(), kTitle);
    make_iso(dir / "disc.iso", game_files());
    detail::free_bytes_override = [](const fs::path&) { return uint64_t(1'000'000); };
    const auto r = import(setup, dir / "sd card");
    EXPECT_EQ(r.error, Error::NoSpace);
    EXPECT_TRUE(r.message.contains("1 MB available")) << r.message;
    EXPECT_FALSE(fs::exists(dir / "sd card"));
    EXPECT_EQ(installer->inspect(dir / "disc.iso").code, Error::NoSpace);
}
TEST_F(InstallerTest, DamagedMediaLeavesNothing) {
    make_setup(setup, setup_files(), kTitle, "", "corrupt\n");
    auto r = import(setup);
    EXPECT_EQ(r.error, Error::ExtractFailed);
    EXPECT_TRUE(r.message.contains("zlib")) << r.message;
    make_zip(dir / "a.zip", game_files(), dir / "z");
    std::string bytes = get(dir / "a.zip");
    const std::string intact = bytes;
    const size_t inside = bytes.find("engine.dll") + 30;
    for (size_t i = 0; i < 20; ++i) bytes[inside + i] = char(bytes[inside + i] ^ 0x55);
    put(dir / "a.zip", bytes);
    r = import(dir / "a.zip");
    EXPECT_EQ(r.error, Error::InvalidData) << r.message;
    EXPECT_TRUE(r.message.contains("engine.dll")) << r.message;
    put(dir / "a.zip", std::string_view(intact).substr(0, intact.find("readme.htm"))); // an interrupted download
    r = import(dir / "a.zip");
    EXPECT_EQ(r.error, Error::InvalidData) << r.message;
    expect_nothing_left();
    put(dir / "a.zip", std::string_view(intact).substr(0, intact.size() - 400)); // only the table of contents is torn
    r = import(dir / "a.zip");
    ASSERT_TRUE(r) << r.message;
    EXPECT_TRUE(installer->validate(r.installation->game_dir, true).ok);
}
TEST_F(InstallerTest, CancelLeavesNothingAtAnyStage) {
    make_setup(setup, setup_files(), kTitle, "", "sleep 30\n");
    const auto start = std::chrono::steady_clock::now();
    auto r = import(setup, {}, [&](const Progress& p) { if (p.stage == Stage::Extract && p.current_file.contains("app")) cancel = true; });
    EXPECT_EQ(r.error, Error::Cancelled);
    EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(5));
    EXPECT_FALSE(fs::exists(paths.data));
    make_setup(setup, setup_files(), kTitle);
    for (const Stage stage : {Stage::Inspect, Stage::CheckSpace, Stage::Extract, Stage::Verify, Stage::Commit}) {
        cancel = false;
        EXPECT_EQ(import(setup, {}, [&](const Progress& p) { if (p.stage == stage) cancel = true; }).error, Error::Cancelled) << int(stage);
        expect_nothing_left();
    }
}
TEST_F(InstallerTest, RecoversFromKilledImportButSparesRunningOne) {
    const fs::path root = dir / "sd card";
    make_setup(setup, setup_files(), kTitle, "sleep 1\nfile 7 app/readme.htm\nfile 7 app/readme.htm\nsleep 1\n");
    const pid_t pid = ::fork();
    if (pid == 0) { import(setup, root); ::_exit(0); }
    const auto wait_for = [](auto&& condition) {
        for (int i = 0; i < 500; ++i) {
            if (condition()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return false;
    };
    const auto partial = [&] {
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(root, ec)) if (fs::exists(e.path() / "content/app/readme.htm", ec)) return true;
        return false;
    };
    ASSERT_TRUE(wait_for(partial));
    EXPECT_FALSE(installer->remove_stale_staging()); // still running
    EXPECT_TRUE(partial());
    ::kill(pid, SIGKILL);
    ::waitpid(pid, nullptr, 0);
    EXPECT_EQ(count(root), 1u);
    EXPECT_TRUE(installer->list().empty());
    put(root / "worm.staging-of-someone-else/file", "keep");
    EXPECT_TRUE(wait_for([&] { return installer->remove_stale_staging(); })); // once the orphaned extractor has gone
    EXPECT_EQ(count(root), 1u);
    EXPECT_EQ(get(root / "worm.staging-of-someone-else/file"), "keep");
    make_setup(setup, setup_files(), kTitle);
    EXPECT_TRUE(import(setup, root));
}
TEST_F(InstallerTest, ReimportIsRefused) {
    make_setup(setup, setup_files(), kTitle);
    const auto first = import(setup);
    ASSERT_TRUE(first);
    const fs::path game = first.installation->game_dir;
    auto r = import(setup);
    EXPECT_EQ(r.error, Error::AlreadyImported);
    ASSERT_TRUE(r.installation);
    EXPECT_EQ(r.installation->game_dir, game);
    make_iso(dir / "same.iso", game_files()); // the same game from other media
    EXPECT_EQ(import(dir / "same.iso").error, Error::AlreadyImported);
    fs::remove(game / "data.pak");
    r = import(setup);
    EXPECT_EQ(r.error, Error::AlreadyImported);
    EXPECT_TRUE(r.message.contains("Repair")) << r.message;
    EXPECT_EQ(count(paths.installs()), 1u);
}
TEST_F(InstallerTest, SameProgramWithOtherDataGetsItsOwnDirectory) {
    make_setup(setup, setup_files(), kTitle);
    const auto first = import(setup);
    auto other = setup_files();
    other["app/readme.htm"] = "Größe ist anders";
    make_setup(setup, other, kTitle);
    const auto second = import(setup);
    ASSERT_TRUE(first && second) << second.message;
    EXPECT_NE(first.installation->id, second.installation->id);
    expect_files(first.installation->game_dir, game_files());
    EXPECT_EQ(get(second.installation->game_dir / "readme.htm"), "Größe ist anders");
}
TEST_F(InstallerTest, ReadOnlySourceAndUnwritableDestination) {
    if (::geteuid() == 0) GTEST_SKIP() << "root ignores permissions";
    make_setup(setup, setup_files(), kTitle);
    fs::permissions(setup, fs::perms::owner_read);
    fs::permissions(setup.parent_path(), fs::perms::owner_read | fs::perms::owner_exec);
    EXPECT_TRUE(import(setup));
    fs::create_directory(dir / "locked");
    fs::permissions(dir / "locked", fs::perms::owner_read | fs::perms::owner_exec);
    EXPECT_EQ(import(setup, dir / "locked").error, Error::Io);
    EXPECT_EQ(import(setup, dir / "locked/new").error, Error::Io);
}

// ---- validation and repair ------------------------------------------------------------------------------------
TEST_F(InstallerTest, RepairRestoresOnlyWhatIsBroken) {
    make_setup(setup, setup_files(), kTitle);
    const auto r = import(setup);
    ASSERT_TRUE(r);
    const fs::path game = r.installation->game_dir;
    auto changed = game_files()["data.pak"];
    changed[100] = 'X';
    put(game / "data.pak", changed);
    put(game / "engine.dll", "short");
    fs::remove_all(game / "levels");
    fs::rename(game / "Worm.exe", game / "WORM.EXE"); // still found
    put(game / "mod.pak", "mod");
    const auto untouched = fs::last_write_time(game / "readme.htm");

    EXPECT_EQ(installer->validate(game, false).issues.size(), 3u);
    std::map<std::string, Kind> found;
    for (const auto& i : installer->validate(game, true).issues) found[i.file] = i.kind;
    EXPECT_EQ(found, (std::map<std::string, Kind>{{"data.pak", Kind::Damaged}, {"engine.dll", Kind::WrongSize}, {"levels/Köln Straße.lev", Kind::Missing}, {"levels/İstanbul ığş.lev", Kind::Missing}}));

    const auto fixed = installer->repair(*r.installation, setup, {}, cancel);
    ASSERT_TRUE(fixed) << fixed.message;
    EXPECT_TRUE(installer->validate(game, true).ok);
    EXPECT_EQ(get(game / "mod.pak"), "mod");
    EXPECT_FALSE(fs::exists(game / "Worm.exe"));
    EXPECT_EQ(fs::last_write_time(game / "readme.htm"), untouched);
    EXPECT_EQ(count(paths.installs()), 1u);
}
TEST_F(InstallerTest, QuickValidationNoticesAChangedExecutable) {
    make_setup(setup, setup_files(), kTitle);
    const auto r = import(setup);
    ASSERT_TRUE(r);
    const fs::path game = r.installation->game_dir;
    auto exe = game_files()["Worm.exe"];
    exe.back() ^= 1;
    put(game / "Worm.exe", exe);
    fs::remove(game / "readme.htm");
    std::map<std::string, std::pair<Kind, bool>> found;
    for (const auto& i : installer->validate(game, false).issues) found[i.file] = {i.kind, i.required};
    EXPECT_EQ(found, (std::map<std::string, std::pair<Kind, bool>>{{"Worm.exe", {Kind::Damaged, true}}, {"readme.htm", {Kind::Missing, false}}}));
}
TEST_F(InstallerTest, RepairWithOtherMediaChangesNothing) {
    make_setup(setup, setup_files(), kTitle);
    const auto r = import(setup);
    const fs::path game = r.installation->game_dir;
    put(game / "data.pak", "broken");
    put(game / "readme.htm", "broken");
    auto other = setup_files();
    other["app/readme.htm"] = "other text";
    make_setup(setup, other, kTitle);
    EXPECT_EQ(installer->repair(*r.installation, setup, {}, cancel).error, Error::InvalidData);
    EXPECT_EQ(get(game / "data.pak"), "broken");
    EXPECT_EQ(count(paths.installs()), 1u);
}
TEST_F(InstallerTest, RepairRebuildsDamagedManifest) {
    make_setup(setup, setup_files(), kTitle);
    const auto r = import(setup);
    const fs::path game = r.installation->game_dir;
    put(game / "manifest.json", "{\"format\": \"worm-native-man");
    fs::remove(game / "data.pak");
    const auto listed = installer->list();
    ASSERT_EQ(listed.size(), 1u);
    EXPECT_TRUE(listed[0].managed);
    EXPECT_FALSE(installer->validate(game, false).ok);
    const auto fixed = installer->repair(listed[0], setup, {}, cancel);
    ASSERT_TRUE(fixed) << fixed.message;
    EXPECT_TRUE(installer->validate(game, true).ok);
    EXPECT_TRUE(detail::load_manifest(game));
}
TEST_F(InstallerTest, RepairDoesNotFollowLinksOutOfTheInstallation) {
    make_setup(setup, setup_files(), kTitle);
    const auto r = import(setup);
    const fs::path game = r.installation->game_dir;
    fs::remove_all(game / "levels");
    fs::create_directory(dir / "elsewhere");
    fs::create_directory_symlink(dir / "elsewhere", game / "levels");
    EXPECT_FALSE(installer->repair(*r.installation, setup, {}, cancel));
    EXPECT_EQ(count(dir / "elsewhere"), 0u);
}
TEST_F(InstallerTest, ManifestWithUnsafePathIsRejected) {
    detail::Manifest m;
    m.id = "x";
    m.files = {{"../../.bashrc", 1, std::string(64, 'a')}};
    put(dir / "m/manifest.json", detail::to_json(m, "worm-native"));
    EXPECT_FALSE(detail::load_manifest(dir / "m"));
    m.files[0].path = "a";
    put(dir / "m/manifest.json", detail::to_json(m, "worm-native"));
    EXPECT_TRUE(detail::load_manifest(dir / "m"));
}

// ---- existing installations -------------------------------------------------------------------------------------
TEST_F(InstallerTest, RegistersReadOnlyDirectoryWithoutTouchingIt) {
    const fs::path game = dir / "CD Größe/WORM";
    for (const auto& [name, content] : game_files()) put(game / detail::ascii_lower(name), content);
    const size_t before = count(game);
    for (const auto& d : {game / "levels", game / "music", game}) fs::permissions(d, fs::perms::owner_read | fs::perms::owner_exec);
    EXPECT_EQ(installer->register_directory(dir / "home").error, Error::NotMedia);
    EXPECT_EQ(installer->register_directory(dir / "nowhere").error, Error::NotFound);
    ASSERT_TRUE(installer->register_directory(game));
    const auto again = installer->register_directory(dir / "CD Größe"); // the directory above
    ASSERT_TRUE(again) << again.message;
    const auto listed = installer->list();
    ASSERT_EQ(listed.size(), 1u);
    EXPECT_FALSE(listed[0].managed);
    EXPECT_EQ(listed[0].id, again.installation->id);
    EXPECT_TRUE(installer->validate(game, true).ok);
    make_setup(setup, setup_files(), kTitle);
    EXPECT_EQ(installer->repair(listed[0], setup, {}, cancel).error, Error::InvalidData);
    EXPECT_EQ(count(game), before);
}
TEST_F(InstallerTest, LocatesEarlierImports) {
    make_setup(setup, setup_files(), kTitle);
    const auto r = import(setup);
    ASSERT_TRUE(r);
    fs::rename(paths.data, dir / "old drive");
    EXPECT_TRUE(installer->list().empty());
    const auto found = installer->register_directory(dir / "old drive");
    ASSERT_TRUE(found) << found.message;
    EXPECT_TRUE(found.installation->managed);
    EXPECT_EQ(found.installation->game_dir, dir / "old drive/installations/worm-2.0");
}
TEST_F(InstallerTest, DetectsOtherPrograms) {
    const fs::path home = dir / "home";
    const auto install = [&](const fs::path& at) { for (const auto& [n, c] : game_files()) put(at / n, c); return fs::canonical(at); };
    const std::vector<fs::path> want{
        install(home / ".wine/drive_c/Program Files (x86)/Maker/Worm"),
        install(home / "data/bottles/bottles/Old Games/drive_c/Worm"),
        install(dir / "prefix/drive_c/somewhere/deep/down/Worm"),
    };
    put(home / "data/lutris/games/worm-1.yml", "game:\n  exe: drive_c/somewhere/deep/down/Worm/WORM.exe\n  prefix: '" + (dir / "prefix").string() + "'\n");
    install(dir / "undetected");
    std::vector<fs::path> found;
    for (const auto& i : installer->detect_external()) if (i.game_dir.native().starts_with(dir.native())) found.push_back(i.game_dir);
    EXPECT_EQ(found, want);
}
TEST_F(InstallerTest, FindsMediaInTheUsualPlaces) {
    const fs::path home = dir / "home";
    put(home / "config/user-dirs.dirs", "XDG_DOWNLOAD_DIR=\"$HOME/İndirilenler\"\n");
    for (const char* name : {"İndirilenler/My WORM full.zip", "İndirilenler/worm serial.zip", "İndirilenler/other.zip", "Desktop/worm.exe", "Desktop/worm-1.0.AppImage", "Desktop/worm.txt"}) put(home / name, "x");
    std::vector<fs::path> found;
    for (const auto& p : installer->find_media()) if (p.native().starts_with(dir.native())) found.push_back(p);
    EXPECT_EQ(found, (std::vector<fs::path>{home / "İndirilenler/My WORM full.zip", home / "Desktop/worm.exe"}));
}
TEST_F(InstallerTest, RemovesOnlyWhatWasImported) {
    make_setup(setup, setup_files(), kTitle);
    const auto r = import(setup);
    ASSERT_TRUE(r);
    const fs::path game = r.installation->game_dir;
    put(game / "music/mine.mus", "my own");
    fs::remove_all(game / "levels");
    put(dir / "elsewhere/Köln Straße.lev", "somebody's");
    fs::create_directory_symlink(dir / "elsewhere", game / "levels");
    const std::string record = get(game / "manifest.json");
    put(game / "manifest.json", "{");
    EXPECT_EQ(installer->remove(*r.installation).error, Error::InvalidData);
    EXPECT_TRUE(fs::exists(game / "Worm.exe"));
    put(game / "manifest.json", record);
    const auto kept = installer->remove(*r.installation);
    ASSERT_TRUE(kept) << kept.message;
    EXPECT_TRUE(kept.message.contains("music/mine.mus")) << kept.message;
    EXPECT_EQ(get(game / "music/mine.mus"), "my own");
    EXPECT_EQ(get(dir / "elsewhere/Köln Straße.lev"), "somebody's");
    EXPECT_FALSE(fs::exists(game / "Worm.exe") || fs::exists(game / "manifest.json"));
    EXPECT_TRUE(installer->list().empty());
    fs::remove_all(game);
    const auto again = import(setup);
    ASSERT_TRUE(again && installer->remove(*again.installation)) << again.message;
    EXPECT_EQ(count(paths.installs()), 0u);
}
// ---- a file made from the others, with which the game no longer needs them ---------------------------------------
class DerivedFile : public InstallerTest {
protected:
    // "made <digest of the program> [music]"
    static std::optional<detail::Holds> read(const fs::path& game) {
        std::error_code ec;
        const std::string text = fs::exists(game / "made.bin", ec) ? get(game / "made.bin") : "";
        if (!text.starts_with("made ") || text.size() < 69) return std::nullopt;
        detail::Holds holds{text.substr(5, 64), {}};
        if (text.ends_with(" music")) holds.played = {"music/0.mus"};
        return holds;
    }
    static bool make(const fs::path& game, std::string& error) {
        const auto program = detail::hash_file(game / "Worm.exe");
        if (!program || !detail::release_by_exe(description(), program->digest)) { error = "no known program"; return false; }
        put(game / "made.bin", "made " + program->digest + (fs::exists(game / "music/0.mus") ? " music" : ""));
        return true;
    }
    void SetUp() override {
        InstallerTest::SetUp();
        auto g = description();
        g.consequences = {{"music/0.mus", "there is no music"}};
        plain.emplace(g, paths);
        g.derived = {"made.bin", make, read, {"music/*"}};
        installer.emplace(g, paths);
        make_setup(setup, setup_files(), kTitle);
    }
    fs::path imported() {
        const auto r = import(setup);
        EXPECT_TRUE(r) << r.message;
        installation = r.installation.value();
        return installation.game_dir;
    }
    static constexpr std::array kPrograms{"Worm.exe", "engine.dll", "readme.htm", "music/0.mus"};
    std::optional<Installer> plain; // the same without the derived file, as before it existed
    Installation installation;
};
TEST_F(DerivedFile, TheGameNeedsNothingItWasMadeFrom) {
    const fs::path game = imported();
    EXPECT_TRUE(installer->validate(game, true).ok);
    for (const char* f : kPrograms) fs::remove(game / f);
    for (const bool full : {false, true}) {
        const auto v = installer->validate(game, full);
        EXPECT_FALSE(v.ok);
        EXPECT_TRUE(v.plays_fully());
        EXPECT_EQ(v.version.id, "worm-2.0");
        EXPECT_TRUE(v.version.supported);
        ASSERT_EQ(v.issues.size(), kPrograms.size());
        for (const auto& i : v.issues) { EXPECT_FALSE(i.required) << i.file; EXPECT_EQ(i.detail, "missing") << i.file; }
    }
    const auto listed = installer->list();
    ASSERT_EQ(listed.size(), 1u);
    EXPECT_TRUE(listed[0].version.supported);
    const auto fixed = installer->repair(installation, setup, {}, cancel);
    ASSERT_TRUE(fixed) << fixed.message;
    EXPECT_TRUE(installer->validate(game, true).ok);
    expect_files(game, game_files());
}
TEST_F(DerivedFile, ADamagedProgramIsAnIssueButNotItsEdition) {
    const fs::path game = imported();
    put(game / "Worm.exe", "damaged");
    put(game / "engine.dll", std::string(50'000, 'x'));
    const auto v = installer->validate(game, true);
    EXPECT_EQ(v.issues.size(), 2u);
    EXPECT_TRUE(v.plays_fully() && v.version.supported);
    put(game / "made.bin", "damaged as well");
    const auto broken = installer->validate(game, false);
    EXPECT_FALSE(broken.version.supported || broken.plays_fully());
    EXPECT_TRUE(broken.issues[0].required);
    EXPECT_TRUE(installer->repair(installation, setup, {}, cancel));
    EXPECT_TRUE(installer->validate(game, true).ok);
}
TEST_F(DerivedFile, MissingMusicIsHarmlessOnlyWhenItIsInside) {
    auto silent = game_files();
    silent.erase("music/0.mus");
    make_setup(dir / "silent.exe", setup_files(silent), kTitle);
    const auto r = import(dir / "silent.exe");
    ASSERT_TRUE(r) << r.message;
    const auto v = installer->validate(r.installation->game_dir, false);
    ASSERT_EQ(v.issues.size(), 1u);
    EXPECT_FALSE(v.plays_fully());
    EXPECT_TRUE(v.issues[0].detail.contains("no music")) << v.issues[0].detail;
    ASSERT_TRUE(installer->repair(*r.installation, setup, {}, cancel)); // brings the music and the file that holds it
    fs::remove(r.installation->game_dir / "music/0.mus");
    EXPECT_TRUE(installer->validate(r.installation->game_dir, false).plays_fully());
}
TEST_F(DerivedFile, AnImportFromBeforeItExistedIsIntactAndRemovedCompletely) {
    const auto r = plain->import_media(setup, {}, {}, cancel);
    ASSERT_TRUE(r) << r.message;
    const fs::path game = r.installation->game_dir;
    ASSERT_FALSE(fs::exists(game / "made.bin"));
    EXPECT_TRUE(installer->validate(game, true).ok);
    EXPECT_EQ(import(setup).error, Error::AlreadyImported);
    std::string error;
    ASSERT_TRUE(make(game, error)); // the first start
    EXPECT_TRUE(installer->validate(game, true).ok);
    EXPECT_EQ(import(setup).error, Error::AlreadyImported);
    const auto removed = installer->remove(*r.installation);
    EXPECT_TRUE(removed && removed.message.empty()) << removed.message;
    EXPECT_EQ(count(paths.installs()), 0u);
}
TEST_F(DerivedFile, IsMadeAgainWhenItCannotBeUsed) {
    const fs::path game = imported();
    put(game / "made.bin", "of another version");
    EXPECT_TRUE(installer->validate(game, false).ok); // the next start makes it
    const auto v = installer->validate(game, true);
    ASSERT_EQ(v.issues.size(), 1u);
    EXPECT_EQ(v.issues[0].file, "made.bin");
    EXPECT_TRUE(v.plays_fully());
    EXPECT_TRUE(installer->repair(installation, setup, {}, cancel));
    EXPECT_TRUE(read(game));
    EXPECT_TRUE(installer->validate(game, true).ok);
}
TEST_F(DerivedFile, AFolderWithoutTheProgramCanBeRegistered) {
    const fs::path game = imported();
    fs::create_directories(dir / "moved");
    fs::copy_file(game / "made.bin", dir / "moved/made.bin");
    const auto r = installer->register_directory(dir / "moved");
    ASSERT_TRUE(r) << r.message;
    EXPECT_EQ(r.installation->version.id, "worm-2.0");
    EXPECT_EQ(installer->list().size(), 2u);
}

TEST_F(InstallerTest, RemovingAFolderUsedInPlaceOnlyForgetsIt) {
    for (const auto& [name, content] : game_files()) put(dir / "own" / name, content);
    const auto added = installer->register_directory(dir / "own");
    ASSERT_TRUE(added && installer->remove(*added.installation));
    EXPECT_TRUE(installer->list().empty());
    expect_files(dir / "own", game_files());
    EXPECT_EQ(installer->remove(*added.installation).error, Error::NotFound);
}
