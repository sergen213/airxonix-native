// AirXonix's own description, the import commands, and - with AXY_MEDIA_DIR - the user's real media.
#include <algorithm>
#include <csignal>
#include <fcntl.h>
#include <sys/wait.h>
#include <thread>
#include "data/installed.h"
#include "app/import_cli.h"
#include "app/settings.h"
#include "fixture.h"
#include "installer/child.h"
#include "launcher/level_groups.h"
#include "launcher/media.h"
#include "launcher/profiles.h"

using namespace axy::installer;
using airxonix::import_cli_main;
using airxonix::ImportExit;

namespace {
Files app_files() { return {{"app/AirXonix.exe", "MZ starter"}, {"app/program.exe", program("game")}, {"app/readme.htm", "text"}, {"app/music/29.mus", "sounds"}}; }
int code(ImportExit e) { return int(e); }

class Media : public TempHome {
protected:
    Media() : TempHome("airxonix-native") {}
    static std::optional<fs::path> real(std::string_view name) {
        const char* where = std::getenv("AXY_MEDIA_DIR");
        if (!where) return std::nullopt;
        for (std::string_view rest = where; !rest.empty();) {
            const size_t e = std::min(rest.find(':'), rest.size());
            if (const fs::path p = fs::path(rest.substr(0, e)) / name; fs::exists(p)) return p;
            rest.remove_prefix(std::min(e + 1, rest.size()));
        }
        return std::nullopt;
    }
    void use_real_innoextract() { ::setenv("PATH", old_path.c_str(), 1); }
};
} // namespace

TEST_F(Media, CommandLine) {
    const fs::path setup = dir / "downloads/AirXonix setup.exe";
    EXPECT_EQ(import_cli_main({}), std::nullopt);
    EXPECT_EQ(import_cli_main({"--game-dir", "/x", "--fullscreen"}), std::nullopt);
    EXPECT_EQ(import_cli_main({"--import-media"}), code(ImportExit::Usage));
    EXPECT_EQ(import_cli_main({"--import-installer", setup, "--gmae-dir", "x"}), code(ImportExit::Usage));
    EXPECT_EQ(import_cli_main({"--verify-installation", "--list-installations"}), code(ImportExit::Usage));
    EXPECT_EQ(import_cli_main({"--verify-installation"}), code(ImportExit::NotFound));
    EXPECT_EQ(import_cli_main({"--verify-installation", "--edition", "en"}), code(ImportExit::Usage));
    EXPECT_EQ(import_cli_main({"--import-installer", setup}), code(ImportExit::NotFound));
    put(setup, "text\n");
    EXPECT_EQ(import_cli_main({"--import-installer", setup}), code(ImportExit::BadMedia));
    make_setup(setup, {{"app/AxySnake.exe", "x"}}, "AxySnake version 1.19");
    EXPECT_EQ(import_cli_main({"--import-media", setup}), code(ImportExit::WrongGame));
    make_setup(setup, app_files(), "AirXonix version 1.37");
    const std::string data = dir / "başka veri";
    ASSERT_EQ(import_cli_main({"--import-installer=" + setup.string(), "--data-dir", data}), code(ImportExit::Ok));
    const auto game = airxonix::Settings::load(paths.config_file()).game_dir;
    EXPECT_EQ(game.parent_path(), fs::path(data) / "installations");
    EXPECT_EQ(import_cli_main({"--import-media", setup, "--data-dir", data}), code(ImportExit::AlreadyImported));
    EXPECT_EQ(import_cli_main({"--list-installations", "--data-dir", data}), code(ImportExit::Ok));
    EXPECT_EQ(import_cli_main({"--validate-assets"}), code(ImportExit::Ok)); // through the configured directory
    EXPECT_EQ(import_cli_main({"--verify-installation"}), code(ImportExit::Unsupported));
    put(game / "readme.htm", "TEXT");
    EXPECT_EQ(import_cli_main({"--verify-installation", "--game-dir", game}), code(ImportExit::Invalid));
    EXPECT_EQ(import_cli_main({"--repair-installation", "--data-dir", data}), code(ImportExit::Ok)); // source from the manifest
    EXPECT_EQ(import_cli_main({"--verify-installation"}), code(ImportExit::Unsupported));
}
TEST_F(Media, CommandLineChoosesAnEdition) {
    auto other = app_files();
    other["app/program.exe"] = program("another game");
    make_setup(dir / "cd/Setup_A.exe", app_files(), "AirXonix version 1.37");
    make_setup(dir / "cd/Setup_B.exe", other, "AirXonix version 1.37");
    const std::string cd = dir / "cd";
    EXPECT_EQ(import_cli_main({"--import-dir", cd}), code(ImportExit::SeveralEditions));
    EXPECT_EQ(import_cli_main({"--import-dir", cd, "--edition", "xx"}), code(ImportExit::NotFound));
    const auto editions = Installer(airxonix::game_description(), paths).inspect(cd).editions;
    ASSERT_EQ(editions.size(), 2u);
    for (const auto& e : editions) EXPECT_EQ(import_cli_main({"--import-dir", cd, "--edition", e.id}), code(ImportExit::Ok));
    EXPECT_EQ(import_cli_main({"--import-dir", cd, "--edition", editions[0].id}), code(ImportExit::AlreadyImported));
    EXPECT_EQ(count(paths.installs()), 2u);
}
TEST_F(Media, SavedGamesAreCopiedOnlyOnRequest) {
    for (const auto& [name, content] : app_files()) put(dir / "copy" / name.substr(4), content);
    put(dir / "copy/HSCORE.BIN", std::string(0x640, '\1'));
    const airxonix::Profiles profiles(paths.data);
    ASSERT_EQ(import_cli_main({"--import-dir", dir / "copy"}), code(ImportExit::Ok));
    EXPECT_TRUE(airxonix::read_saves(profiles.directory("default")).empty());
    fs::remove_all(paths.installs());
    ASSERT_EQ(import_cli_main({"--import-dir", dir / "copy", "--with-saves"}), code(ImportExit::Ok));
    EXPECT_EQ(get(profiles.directory("default") / "hscore.bin"), std::string(0x640, '\1'));
}
TEST_F(Media, RegistrationTextsAreNeverCopiedOrLogged) {
    for (const auto& [name, content] : app_files()) put(dir / "copy" / name.substr(4), content);
    const std::string secret = "Name: Somebody";
    for (const char* name : {"AirXonix_Registration-code.txt", "serialno.txt"}) put(dir / "copy" / name, secret);
    ASSERT_EQ(import_cli_main({"--import-dir", dir / "copy"}), code(ImportExit::Ok));
    for (const auto& e : fs::recursive_directory_iterator(dir / "home")) {
        const std::string name = e.path().filename().string();
        EXPECT_FALSE(name.contains("Registration") || name.contains("serial")) << name;
        if (!e.is_regular_file()) continue;
        const std::string text = get(e.path());
        EXPECT_FALSE(text.contains(secret) || text.contains("Registration-code") || text.contains("serialno")) << e.path();
    }
}

TEST_F(Media, MissingSoundBankIsNamedWithItsConsequence) {
    make_setup(dir / "setup.exe", app_files(), "AirXonix version 1.37");
    const Installer installer(airxonix::game_description(), paths);
    const std::atomic<bool> cancel{false};
    const auto r = installer.import_media(dir / "setup.exe", {}, {}, cancel);
    ASSERT_TRUE(r) << r.message;
    fs::remove(r.installation->game_dir / "music/29.mus");
    const auto v = installer.validate(r.installation->game_dir, false);
    ASSERT_EQ(v.issues.size(), 1u);
    EXPECT_EQ(v.issues[0].kind, ValidationIssue::Kind::Missing);
    EXPECT_FALSE(v.issues[0].required);
    EXPECT_TRUE(v.issues[0].detail.contains("no sound")) << v.issues[0].detail;
}

// ---- what the game needs ----------------------------------------------------------------------------------------
// The program itself, without a window: it reaches play with the autopilot. The data file is made from program.exe or used alone.
TEST_F(Media, RealGameStartsWithoutTheFilesThatAreNotRequired) {
    const char* original = std::getenv("AIRXONIX_GAME_DIR");
    if (!original) GTEST_SKIP() << "AIRXONIX_GAME_DIR is not set";
    if (!fs::exists(AIRXONIX_NATIVE)) GTEST_SKIP() << "airxonix-native is not built";
    ::setenv("SDL_AUDIO_DRIVER", "dummy", 1);
    const auto g = airxonix::game_description();
    const auto runs = [&](const std::string& name, auto&& wanted) {
        const fs::path game = dir / name / "game", save = dir / name / "save";
        fs::create_directories(save);
        for (const auto& e : fs::recursive_directory_iterator(original)) {
            const auto relative = e.path().lexically_relative(original);
            if (!e.is_regular_file() || !wanted(relative.string())) continue;
            fs::create_directories((game / relative).parent_path());
            fs::create_symlink(fs::canonical(e.path()), game / relative);
        }
        std::string output;
        const auto child = run_child(AIRXONIX_NATIVE, {"--headless", "--autopilot", "0", "--steps", "3000", "--game-dir", game.string(), "--data-dir", save.string(), "--config-dir", save.string()}, [&](std::string_view line, bool) { output += std::string(line) + "\n"; });
        EXPECT_EQ(child.exit_code, 0) << name << "\n" << output;
        EXPECT_TRUE(output.contains("levels_started 1")) << name << "\n" << output;
    };
    runs("complete", [](const std::string&) { return true; });
    runs("no sound bank", [](const std::string& f) { return f != "music/29.mus"; });
    runs("only required files", [&](const std::string& f) { return std::ranges::contains(g.required, f); });
    std::string error;
    const fs::path data = dir / "data alone" / "game";
    fs::create_directories(data);
    const auto taken = airxonix::data::extract(original, error);
    ASSERT_TRUE(taken) << error;
    ASSERT_TRUE(airxonix::data::save(*taken, data / airxonix::data::kFileName, error)) << error;
    runs("data alone", [](const std::string& f) { return f.starts_with("music/"); });
}

// The real edition after the import: without its programs it is still the same edition, complete to play, and repairable.
TEST_F(Media, RealImportStaysPlayableWithoutItsPrograms) {
    const char* original = std::getenv("AIRXONIX_GAME_DIR");
    if (!original) GTEST_SKIP() << "AIRXONIX_GAME_DIR is not set";
    ASSERT_EQ(import_cli_main({"--import-dir", original}), code(ImportExit::Ok));
    const Installer installer(airxonix::game_description(), paths);
    const auto installation = installer.list().at(0);
    const fs::path game = installation.game_dir;
    ASSERT_TRUE(installation.version.supported);
    const auto groups = airxonix::read_level_groups(game);
    for (const char* f : {"program.exe", "AirXonix.exe", "music/29.mus"}) ASSERT_TRUE(fs::remove(game / f)) << f;
    const auto v = installer.validate(game, false);
    EXPECT_TRUE(v.plays_fully() && v.version.supported);
    EXPECT_EQ(v.version.id, installation.version.id);
    EXPECT_EQ(v.issues.size(), 3u);
    EXPECT_TRUE(airxonix::has_music(game));
    EXPECT_EQ(airxonix::read_level_groups(game).size(), groups.size());
    EXPECT_EQ(import_cli_main({"--validate-assets", "--game-dir", game}), code(ImportExit::Ok));
    EXPECT_EQ(import_cli_main({"--verify-installation", "--game-dir", game}), code(ImportExit::Invalid));
    fs::remove(game / "music/03.mus");
    EXPECT_FALSE(installer.validate(game, false).plays_fully());
    const std::atomic<bool> cancel{false};
    const auto fixed = installer.repair(installation, original, {}, cancel);
    ASSERT_TRUE(fixed) << fixed.message;
    EXPECT_TRUE(installer.validate(game, true).ok);
    fs::remove(game / airxonix::data::kFileName);
    std::string error;
    ASSERT_TRUE(airxonix::data::load_installed(game, error)) << error; // as at the first start of an earlier import
    EXPECT_TRUE(fs::exists(game / airxonix::data::kFileName));
    EXPECT_TRUE(installer.validate(game, true).ok);
    const auto removed = installer.remove(installation);
    EXPECT_TRUE(removed && removed.message.empty()) << removed.message;
    EXPECT_FALSE(fs::exists(game));
}

// ---- the user's media ------------------------------------------------------------------------------------------
namespace {
constexpr const char* kIsoZip = "AirXonix_Win_EN_ISO_v137.zip";
constexpr const char* kMilkaZip = "AirXonix_Win_EN-SR-HR-SL-BS_Milka_CD_v137_Full.zip";
const std::vector<std::pair<const char*, const char*>> kRealEditions{{kIsoZip, "airxonix-1.37-greenstreet-en"}, {kMilkaZip, "airxonix-1.37-milka-en"}, {kMilkaZip, "airxonix-1.37-milka-bs"},
                                                                    {kMilkaZip, "airxonix-1.37-milka-hr"}, {kMilkaZip, "airxonix-1.37-milka-sr"}, {kMilkaZip, "airxonix-1.37-milka-sl"}};
#define REAL_OR_SKIP(variable, name) \
    const auto variable = real(name); \
    if (!variable) GTEST_SKIP() << "AXY_MEDIA_DIR is not set or does not contain " << name; \
    use_real_innoextract()
} // namespace
TEST_F(Media, RealMilkaDiscHasFiveEditions) {
    REAL_OR_SKIP(zip, kMilkaZip);
    const Installer installer(airxonix::game_description(), paths);
    const auto info = installer.inspect(*zip);
    ASSERT_EQ(info.error, "");
    EXPECT_TRUE(info.warnings.empty());
    ASSERT_EQ(info.editions.size(), 5u);
    for (const auto& e : info.editions) { EXPECT_TRUE(e.version.supported) << e.version.label; EXPECT_EQ(e.title, "AirXonix version 1.37"); }
    const std::atomic<bool> cancel{false};
    EXPECT_EQ(installer.import_media(*zip, {}, {}, cancel).error, Error::SeveralEditions);
}
TEST_F(Media, RealEditionsAreImportedVerifiedAndRepaired) {
    REAL_OR_SKIP(iso_zip, kIsoZip);
    REAL_OR_SKIP(milka_zip, kMilkaZip);
    const Installer installer(airxonix::game_description(), paths);
    std::atomic<bool> cancel{false};
    for (const auto& [name, edition] : kRealEditions) {
        const fs::path& zip = name == kIsoZip ? *iso_zip : *milka_zip;
        const auto r = installer.import_media(zip, {}, {}, cancel, edition);
        ASSERT_TRUE(r) << edition << ": " << r.message;
        EXPECT_EQ(r.installation->id, edition);
        EXPECT_EQ(r.message.contains("ends too early"), name == kIsoZip) << r.message;
        EXPECT_EQ(installer.import_media(zip, {}, {}, cancel, edition).error, Error::AlreadyImported);
        const fs::path game = r.installation->game_dir;
        fs::remove(game / "music/07.mus");
        put(game / "program.exe", "damaged");
        EXPECT_EQ(installer.validate(game, true).issues.size(), 2u);
        const auto fixed = installer.repair(*r.installation, zip, {}, cancel);
        EXPECT_TRUE(fixed) << fixed.message;
        const auto v = installer.validate(game, true);
        EXPECT_TRUE(v.ok && v.version.supported) << edition;
        EXPECT_EQ(v.checked_files, name == kIsoZip ? 21u : 17u);
    }
    EXPECT_EQ(installer.list().size(), 6u);
}
TEST_F(Media, RealImportCanBeCancelledAndSurvivesKill) {
    REAL_OR_SKIP(zip, kIsoZip);
    const Installer installer(airxonix::game_description(), paths);
    std::atomic<bool> cancel{false};
    for (const Stage stage : {Stage::Extract, Stage::Verify, Stage::Commit}) {
        cancel = false;
        EXPECT_EQ(installer.import_media(*zip, {}, [&](const Progress& p) { if (p.stage == stage) cancel = true; }, cancel).error, Error::Cancelled);
        EXPECT_FALSE(fs::exists(paths.installs()));
        cancel = false;
        const pid_t pid = ::fork();
        if (pid == 0) {
            installer.import_media(*zip, {}, [&](const Progress& p) { if (p.stage == stage) ::kill(::getpid(), SIGKILL); }, cancel);
            ::_exit(0);
        }
        int status = 0;
        ::waitpid(pid, &status, 0);
        ASSERT_TRUE(WIFSIGNALED(status)) << int(stage);
        EXPECT_TRUE(installer.list().empty()) << int(stage);
        bool cleaned = false; // an orphaned helper may hold the lock for a moment
        for (int i = 0; i < 300 && !(cleaned = installer.remove_stale_staging()); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        EXPECT_TRUE(cleaned) << int(stage);
        EXPECT_EQ(count(paths.installs()), 0u) << int(stage);
        fs::remove_all(paths.installs());
    }
    EXPECT_TRUE(installer.import_media(*zip, {}, {}, cancel));
}
TEST_F(Media, RealAxySnakeIsRecognised) {
    REAL_OR_SKIP(zip, "AxySnake_Win_EN_Full-version.zip");
    const auto info = Installer(airxonix::game_description(), paths).inspect(*zip);
    EXPECT_EQ(info.code, Error::WrongGame) << info.error;
    EXPECT_EQ(info.other_game, "AxySnake");
}
