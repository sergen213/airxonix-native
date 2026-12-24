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
    std::string import_message, other_game;
    std::atomic<bool> hold = false;         // import waits here until released or cancelled
    std::atomic<bool> saw_cancel = false;
    std::vector<fs::path> damaged, unsupported, silent; // silent: only the music is missing
    fs::path import_root, repaired_from;
    int full_checks = 0;

    static installer::GameVersion version() { return {"airxonix-1.19-en", "AirXonix 1.19 (English)", std::string(64, 'a'), true}; }
    static installer::Installation at(const fs::path& dir, bool managed = true, bool music = true) {
        fs::create_directories(dir);
        if (music) put(dir / "music/29.mus", "x");
        return {dir.filename(), dir, version(), managed, "2026-12-23T15:20:00Z"};
    }
    static installer::MediaInfo good_media() {
        installer::MediaInfo i;
        i.file_size = 4'700'000;
        i.kind = installer::MediaKind::Archive;
        i.chain = {"AirXonix_Win.zip", "AirXonix.exe"};
        i.format = "ZIP 2.0 (deflation), Inno Setup 5.1.7";
        i.title = "AirXonix version 1.19";
        i.languages = {"English"};
        i.required_bytes = 1'000'000;
        return i;
    }

    InstallerApi api() {
        InstallerApi a;
        a.inspect = [this](const fs::path& p, const std::atomic<bool>&) { auto i = info; i.path = p; return i; };
        a.import_media = [this](const fs::path& source, const fs::path& root, const installer::ProgressFn& progress, const std::atomic<bool>& cancel) -> installer::Result {
            import_root = root;
            progress({installer::Stage::Extract, 0.42, "app/bmppack.bin"});
            while (hold && !cancel) std::this_thread::sleep_for(std::chrono::milliseconds(2));
            saw_cancel = cancel.load();
            if (cancel) return {installer::Error::Cancelled, "Cancelled.", {}};
            if (import_error != installer::Error::None) return {import_error, import_message, {}};
            const auto made = at((root.empty() ? source.parent_path() / "installations" : root) / "airxonix-1.19-en");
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
            v.version = version();
            v.checked_files = 44;
            v.version.supported = !std::ranges::contains(unsupported, dir);
            if (std::ranges::contains(damaged, dir)) v.issues = {{"bmppack.bin", Kind::Damaged, {}}, {"proton.dll", Kind::Missing, {}}};
            if (std::ranges::contains(silent, dir)) v.issues = {{"music/29.mus", Kind::Missing, {}, false}};
            v.ok = v.issues.empty();
            return v;
        };
        a.list = [this] { return known; };
        a.detect_external = [this] { return external; };
        a.find_media = [this] { return media; };
        a.register_directory = [this](const fs::path& dir) -> installer::Result {
            if (!fs::is_directory(dir)) return {installer::Error::NotFound, dir, {}};
            for (const auto& k : known) if (k.game_dir == dir) return {installer::Error::None, {}, k};
            return {installer::Error::None, {}, at(dir, false, false)};
        };
        a.source_of = [](const installer::Installation& i) { return i.game_dir.parent_path() / "original.zip"; };
        return a;
    }
};

struct World {
    TempDir temp;
    axy::Paths paths{temp.path / "data", temp.path / "config", temp.path / "cache", temp.path / "state"};
    FakeInstaller installer;
    fs::path binary = temp.path / "bin" / "airxonix-native", editor = temp.path / "bin" / "airxonix-editor";
    std::vector<std::string> directory_arguments;
    Services services() { return {paths, installer.api(), binary, editor, directory_arguments}; }
    fs::path install(const std::string& name = "airxonix-1.19-en") {
        installer.known.push_back(FakeInstaller::at(paths.installs() / name));
        return installer.known.back().game_dir;
    }
};
} // namespace airxonix::launcher::test
