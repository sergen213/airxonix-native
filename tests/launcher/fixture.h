#pragma once
#include <algorithm>
#include <atomic>
#include <mutex>
#include <thread>
#include "files.h"
#include "launcher/services.h"

namespace airxonix::launcher::test {
using namespace airxonix::test;
namespace installer = axy::installer;

inline fs::path script(const fs::path& p, std::string_view body) {
    put(p, "#!/bin/sh\n" + std::string(body));
    fs::permissions(p, fs::perms::owner_all);
    return p;
}

// Stands in for the installer.
struct FakeInstaller {
    std::vector<installer::Installation> known, external;
    std::vector<fs::path> media;
    installer::MediaInfo info;
    installer::Error import_error = installer::Error::None;
    std::string import_message, failing_edition; // empty: every edition fails
    std::atomic<bool> hold = false;         // import waits here until released or cancelled
    std::atomic<bool> saw_cancel = false;
    std::vector<fs::path> damaged, unsupported, silent, bare; // silent: only the music is missing; bare: only the original programs are
    std::vector<fs::path> discs, removed;
    fs::path default_root, import_root, repaired_from;
    int full_checks = 0;

    static installer::GameVersion version(const std::string& id = "airxonix-1.37-milka-en") { return {id, "AirXonix 1.37, " + id.substr(id.rfind('-') + 1), "digest of " + id, true}; }
    static installer::Installation at(const fs::path& dir, bool managed = true, bool music = true) {
        fs::create_directories(dir);
        put(dir / "program.exe", program_with_groups({"ONE", "TWO", "THREE", "FOUR", "FIVE"}));
        if (music) put(dir / "music/29.mus", "x");
        const std::string name = dir.filename();
        return {name, dir, version(name.starts_with("airxonix-1.37-milka-") ? name.substr(0, 22) : "airxonix-1.37-milka-en"), managed, "2026-12-23T15:20:00Z"};
    }
    static installer::Edition edition(const std::string& language, std::vector<std::string> saves = {}) {
        installer::Edition e;
        e.id = "airxonix-1.37-milka-" + language;
        e.version = version(e.id);
        e.title = "AirXonix";
        e.saves = std::move(saves);
        e.required_bytes = 100 << 20;
        e.installed_bytes = 9 << 20;
        return e;
    }
    static installer::MediaInfo good_media() {
        installer::MediaInfo i;
        i.file_size = 4'700'000;
        i.kind = installer::MediaKind::Archive;
        i.chain = {"AirXonix.zip", "setup.exe"};
        i.format = "ZIP 2.0 (deflation), Inno Setup 2.0";
        i.title = "AirXonix";
        i.languages = {"English"};
        i.required_bytes = 100 << 20;
        i.editions = {edition("en")};
        i.version = version();
        return i;
    }
    static installer::MediaInfo five_editions() {
        installer::MediaInfo i;
        i.file_size = 78'000'000;
        i.kind = installer::MediaKind::DiscImage;
        i.format = "ISO 9660";
        i.title = "AirXonix";
        i.required_bytes = 1'000'000;
        for (const char* language : {"bs", "en", "hr", "sr", "sl"}) i.editions.push_back(edition(language));
        return i;
    }

    InstallerApi api() {
        InstallerApi a;
        a.inspect = [this](const fs::path& p, const std::atomic<bool>&) { auto i = info; i.path = p; return i; };
        a.import_media = [this](const fs::path&, const fs::path& root, const installer::ProgressFn& progress, const std::atomic<bool>& cancel, const std::string& wanted) -> installer::Result {
            import_root = root;
            progress({installer::Stage::Extract, 0.42, "app/music/04.mus"});
            while (hold && !cancel) std::this_thread::sleep_for(std::chrono::milliseconds(2));
            saw_cancel = cancel.load();
            if (cancel) return {installer::Error::Cancelled, "Cancelled.", {}};
            if (import_error != installer::Error::None && (failing_edition.empty() || failing_edition == wanted)) return {import_error, import_message, {}};
            const auto made = at((root.empty() ? default_root : root) / wanted);
            known.push_back(made);
            return {installer::Error::None, {}, made};
        };
        a.repair = [this](const installer::Installation& i, const fs::path& source, const installer::ProgressFn&, const std::atomic<bool>&) -> installer::Result {
            repaired_from = source;
            damaged.clear();
            return {installer::Error::None, {}, i};
        };
        a.validate = [this](const fs::path& dir, bool full) {
            using Kind = installer::ValidationIssue::Kind;
            full_checks += full;
            installer::Validation v;
            v.version = version(dir.filename().string().starts_with("airxonix-1.37-milka-") ? dir.filename().string().substr(0, 22) : "airxonix-1.37-milka-en");
            v.checked_files = 16;
            v.version.supported = !std::ranges::contains(unsupported, dir);
            if (std::ranges::contains(damaged, dir)) v.issues = {{"program.exe", Kind::Damaged, {}}, {"AirXonix.exe", Kind::Missing, {}, false}};
            if (std::ranges::contains(silent, dir)) v.issues = {{"music/29.mus", Kind::Missing, {}, false}};
            if (std::ranges::contains(bare, dir)) v.issues = {{"program.exe", Kind::Missing, {}, false, true}, {"AirXonix.exe", Kind::Missing, {}, false, true}};
            v.ok = v.issues.empty();
            return v;
        };
        a.list = [this] { return known; };
        a.detect_external = [this] { return external; };
        a.optical_discs = [this] { return discs; };
        a.remove = [this](const installer::Installation& i) -> installer::Result {
            removed.push_back(i.game_dir);
            std::erase_if(known, [&](const auto& k) { return k.game_dir == i.game_dir; });
            if (i.managed) fs::remove_all(i.game_dir);
            return {installer::Error::None, {}, i};
        };
        a.with_saves = [](const fs::path& source, const std::string&, const std::function<void(const fs::path&)>& use, const std::atomic<bool>&) -> installer::Result {
            const TempDir saves;
            put(saves.path / "gameinf.bin", game_info(7));
            put(saves.path / "hscore.bin", high_scores({{"ADA", 500}}));
            use(saves.path);
            return {installer::Error::None, source, {}};
        };
        a.find_media = [this] { return media; };
        a.register_directory = [this](const fs::path& dir) -> installer::Result {
            if (!fs::is_directory(dir)) return {installer::Error::NotFound, dir, {}};
            for (const auto& k : known) if (k.game_dir == dir) return {installer::Error::None, {}, k};
            return {installer::Error::None, {}, at(dir, false, false)};
        };
        a.source_of = [](const installer::Installation& i) { return i.game_dir.parent_path() / "original.iso"; };
        return a;
    }
};

struct World {
    TempDir temp;
    axy::Paths paths{temp.path / "data", temp.path / "config", temp.path / "cache", temp.path / "state"};
    FakeInstaller installer;
    fs::path binary = temp.path / "bin" / "airxonix-native", editor = temp.path / "bin" / "airxonix-editor";
    std::vector<std::string> directory_arguments;
    World() { installer.default_root = paths.installs(); }
    Services services() { return {paths, installer.api(), binary, editor, directory_arguments}; }
    fs::path install(const std::string& name = "airxonix-1.37-milka-en") {
        installer.known.push_back(FakeInstaller::at(paths.installs() / name));
        return installer.known.back().game_dir;
    }
};
} // namespace airxonix::launcher::test
