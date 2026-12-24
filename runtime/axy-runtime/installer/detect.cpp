// Finding copies that other programs installed, and media in the usual places. Read-only.
#include <algorithm>
#include <climits>
#include <cstdlib>
#include <fcntl.h>
#include <fstream>
#include <linux/cdrom.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include "core/log.h"
#include "installer/internal.h"

namespace axy::installer {
namespace detail {
namespace {
std::vector<fs::path> children(const fs::path& dir, bool directories) {
    std::vector<fs::path> out;
    std::error_code ec, ignored;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
        if (directories ? it->is_directory(ignored) : it->is_regular_file(ignored)) out.push_back(it->path());
    std::ranges::sort(out);
    return out;
}

fs::path environment_path(const char* name) {
    const char* v = std::getenv(name);
    return v && v[0] == '/' ? fs::path(v) : fs::path();
}

std::vector<fs::path> removable_drives() {
    std::vector<fs::path> out;
    for (const char* base : {"/run/media", "/media"})
        for (const auto& user : children(base, true)) {
            out.push_back(user);
            for (auto& d : children(user, true)) out.push_back(std::move(d));
        }
    for (auto& d : children("/mnt", true)) out.push_back(std::move(d));
    return out;
}

struct Search {
    const GameDescription& game;
    std::vector<fs::path> found;
    void try_directory(const fs::path& dir) {
        if (!is_game_dir(game, dir)) return;
        std::error_code ec;
        const fs::path real = fs::canonical(dir, ec);
        if (!ec && !std::ranges::contains(found, real)) found.push_back(real);
    }
    // <drive>/<Game>, <drive>/Program Files/<Game> and <drive>/Program Files/<Publisher>/<Game>.
    void drive(const fs::path& root) {
        for (const auto& d : children(root, true)) try_directory(d);
        for (const char* programs : {"Program Files", "Program Files (x86)", "Games"})
            if (const auto dir = resolve_nocase(root, programs))
                for (const auto& d : children(*dir, true)) {
                    try_directory(d);
                    for (const auto& deeper : children(d, true)) try_directory(deeper);
                }
    }
    void prefix(const fs::path& p) { drive(p / "drive_c"); }

    // One YAML file per game; only two lines matter, so no YAML parser. Relative paths are below "prefix:".
    void lutris(const fs::path& games) {
        for (const auto& file : children(games, false)) {
            if (file.extension() != ".yml") continue;
            std::ifstream in(file);
            std::string line, exe, base;
            const auto value = [&](std::string_view key) -> std::string {
                const size_t a = line.find_first_not_of(' ');
                if (a == line.npos || line.compare(a, key.size(), key) != 0) return {};
                std::string v = line.substr(a + key.size());
                v.erase(0, std::min(v.find_first_not_of(' '), v.size()));
                while (!v.empty() && (v.back() == ' ' || v.back() == '\r')) v.pop_back();
                if (v.size() >= 2 && (v[0] == '"' || v[0] == '\'') && v.back() == v[0]) v = v.substr(1, v.size() - 2);
                return v;
            };
            while (std::getline(in, line)) {
                if (auto v = value("exe:"); !v.empty()) exe = v;
                if (auto v = value("prefix:"); !v.empty()) base = v;
            }
            fs::path path = exe;
            if (path.is_relative()) path = fs::path(base) / path;
            if (ascii_lower(path.filename().native()) == ascii_lower(game.executable)) try_directory(path.parent_path());
        }
    }
};
} // namespace
} // namespace detail

std::vector<Installation> Installer::detect_external() const {
    namespace fs = std::filesystem;
    try {
        const fs::path home = detail::environment_path("HOME");
        if (home.empty()) return {};
        const fs::path config = paths_.config.parent_path();
        const fs::path data = std::getenv("XDG_DATA_HOME") ? detail::environment_path("XDG_DATA_HOME") : home / ".local/share", flatpak = home / ".var/app";
        detail::Search s{game_, {}};
        if (const fs::path p = detail::environment_path("WINEPREFIX"); !p.empty()) s.prefix(p);
        s.prefix(home / ".wine");
        for (const fs::path& prefixes : {data / "wineprefixes", data / "bottles/bottles", flatpak / "com.usebottles.bottles/data/bottles/bottles", home / ".PlayOnLinux/wineprefix", home / "Games", home / "Games/Heroic/Prefixes", home / "Games/Heroic/Prefixes/default"})
            for (const auto& p : detail::children(prefixes, true)) { s.prefix(p); s.prefix(p / "pfx"); s.try_directory(p); }
        for (const fs::path& l : {data / "lutris/games", config / "lutris/games", flatpak / "net.lutris.Lutris/data/lutris/games", flatpak / "net.lutris.Lutris/config/lutris/games"}) s.lutris(l);
        for (const auto& d : detail::removable_drives()) s.drive(d);
        std::vector<Installation> out;
        for (const auto& dir : s.found) out.push_back(describe(dir));
        return out;
    } catch (const std::exception& e) {
        log::error(log::Cat::Installer, "detecting installations: {}", e.what());
        return {};
    }
}

std::vector<std::filesystem::path> Installer::find_media() const {
    namespace fs = std::filesystem;
    std::vector<fs::path> out;
    try {
        const fs::path home = detail::environment_path("HOME");
        std::vector<fs::path> places;
        if (!home.empty()) {
            // user-dirs.dirs names the localised download and desktop directories.
            std::ifstream in(paths_.config.parent_path() / "user-dirs.dirs");
            for (std::string line; std::getline(in, line);) {
                const size_t a = line.find("=\"$HOME/"), b = line.rfind('"');
                if (a != line.npos && b > a + 8 && (line.starts_with("XDG_DOWNLOAD_DIR") || line.starts_with("XDG_DESKTOP_DIR") || line.starts_with("XDG_DOCUMENTS_DIR"))) places.push_back(home / line.substr(a + 8, b - a - 8));
            }
            for (const char* name : {"Downloads", "Desktop", "Documents", ""}) places.push_back(home / name);
        }
        std::error_code ec;
        for (auto& d : detail::removable_drives()) {
            if (detail::ascii_lower(d.filename().native()).contains(detail::ascii_lower(game_.id))) out.push_back(d); // a mounted disc
            places.push_back(std::move(d));
        }
        for (const auto& place : places)
            for (const auto& file : detail::children(place, false)) {
                const std::string name = detail::ascii_lower(file.filename().native());
                const std::string extension = detail::ascii_lower(file.extension().native());
                if (!name.contains(detail::ascii_lower(game_.id)) || detail::is_forbidden(name) || name.ends_with(".appimage")) continue;
                if (!std::ranges::contains(std::initializer_list<std::string_view>{".exe", ".zip", ".7z", ".rar", ".iso", ".cue", ".mdf", ".img"}, extension)) continue;
                if (const auto real = fs::weakly_canonical(file, ec); !std::ranges::contains(out, real)) out.push_back(real);
            }
    } catch (const std::exception& e) {
        log::error(log::Cat::Installer, "looking for media: {}", e.what());
    }
    return out;
}

std::vector<std::filesystem::path> Installer::optical_discs() const {
    std::vector<std::filesystem::path> out;
    std::error_code ec;
    for (std::filesystem::directory_iterator it("/sys/class/block", ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        if (!name.starts_with("sr")) continue;
        const std::filesystem::path device = "/dev/" + name;
        const int fd = ::open(device.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC); // without O_NONBLOCK it would wait for a disc
        if (fd < 0) continue;
        if (::ioctl(fd, CDROM_DRIVE_STATUS, CDSL_CURRENT) == CDS_DISC_OK) out.push_back(device);
        ::close(fd);
    }
    std::ranges::sort(out);
    return out;
}
} // namespace axy::installer
