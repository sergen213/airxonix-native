// Installations that already exist: listing, identification, validation, registration.
#include <algorithm>
#include <cstring>
#include <fcntl.h>
#include <format>
#include <unistd.h>
#include "core/log.h"
#include "installer/internal.h"

namespace axy::installer {
using namespace detail;

namespace detail {
const KnownRelease* release_by_exe(const GameDescription& game, std::string_view sha256) {
    const std::string executable = ascii_lower(game.executable);
    for (const auto& r : game.releases)
        if (std::ranges::any_of(r.files, [&](const FileEntry& f) { return f.sha256 == sha256 && ascii_lower(f.path) == executable; })) return &r;
    return nullptr;
}

Expected expected_files(const GameDescription& game, const fs::path& game_dir, const GameVersion& version) {
    Expected out;
    std::string exe = version.exe_sha256;
    if (auto m = load_manifest(game_dir)) {
        out.from_manifest = true;
        out.files = std::move(m->files);
        std::erase_if(out.files, [&](const FileEntry& f) { return is_derived(game, f.path); });
        exe = m->version.exe_sha256; // the one on disk may be the damaged file
    }
    if (const auto* known = release_by_exe(game, exe)) {
        for (const auto& f : known->files)
            if (std::ranges::none_of(out.files, [&](const FileEntry& have) { return ascii_lower(have.path) == ascii_lower(f.path); })) out.files.push_back(f);
    } else if (out.files.empty())
        for (const auto& f : game.required) out.files.push_back({f, 0, {}});
    return out;
}

GameVersion version_of(const GameDescription& game, const fs::path& executable) {
    const auto hash = hash_file(executable);
    if (!hash) return {"unknown", std::format("{} cannot be read", game.executable), {}, false};
    if (const auto* known = release_by_exe(game, hash->digest)) return {known->id, known->label, hash->digest, true};
    return {"unknown", std::format("{}, unknown edition ({} {}…)", game.title, game.executable, hash->digest.substr(0, 12)), hash->digest, false};
}

std::optional<Holds> read_derived(const GameDescription& game, const fs::path& game_dir) {
    return game.derived && game.derived->read ? game.derived->read(game_dir) : std::nullopt;
}
bool is_derived(const GameDescription& game, std::string_view file) { return game.derived && ascii_lower(file) == ascii_lower(game.derived->path); }

std::string edition_id(const GameVersion& v) { return v.supported ? v.id : "unknown-" + v.exe_sha256.substr(0, 12); }

std::string program_problem(const fs::path& path) {
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return std::strerror(errno);
    std::string head(1u << 16, '\0');
    const ssize_t got = ::read(fd, head.data(), head.size());
    const uint64_t size = uint64_t(std::max<off_t>(0, ::lseek(fd, 0, SEEK_END)));
    ::close(fd);
    head.resize(size_t(std::max<ssize_t>(0, got)));
    const auto number = [&]<class T>(size_t at, T& out) { if (at + sizeof out > head.size()) return false; std::memcpy(&out, head.data() + at, sizeof out); return true; };
    uint32_t pe = 0;
    uint16_t machine = 0, sections = 0, optional = 0;
    if (!head.starts_with("MZ") || !number(0x3C, pe) || pe >= head.size() || head.compare(pe, 4, std::string_view("PE\0\0", 4)) != 0
        || !number(pe + 4, machine) || machine != 0x14C || !number(pe + 6, sections) || !number(pe + 20, optional)) return "not a 32-bit Windows program";
    for (size_t i = 0; i < sections; ++i) {
        const size_t at = pe + 24 + optional + i * 40;
        uint32_t length = 0, offset = 0;
        if (!number(at + 16, length) || !number(at + 20, offset)) return "its header is incomplete";
        if (length && uint64_t(offset) + length > size) return std::format("incomplete, {} of at least {} bytes", size, uint64_t(offset) + length);
    }
    return {};
}
} // namespace detail

GameVersion Installer::identify(const fs::path& game_dir) const {
    try {
        const auto exe = resolve_nocase(game_dir, game_.executable);
        GameVersion found = exe ? version_of(game_, *exe) : GameVersion{"unknown", "No " + game_.executable + " found", {}, false};
        if (found.supported) return found;
        // Without the program, or with a damaged one, the edition is the one that the derived file came from.
        const auto holds = read_derived(game_, game_dir);
        const auto* release = holds ? release_by_exe(game_, holds->exe_sha256) : nullptr;
        return release ? GameVersion{release->id, release->label, holds->exe_sha256, true} : found;
    } catch (const std::exception& e) {
        log::error(log::Cat::Installer, "identify {}: {}", game_dir.string(), e.what());
        return {"unknown", "Unreadable", {}, false};
    }
}

Validation Installer::validate(const fs::path& game_dir, bool full_hash, const ProgressFn& progress, const std::atomic<bool>* cancel) const {
    using Kind = ValidationIssue::Kind;
    Validation out;
    try {
        std::error_code ec;
        if (!fs::is_directory(game_dir, ec)) {
            out.issues.push_back({game_dir.string(), Kind::Missing, "the directory does not exist"});
            return out;
        }
        out.version = identify(game_dir);
        const Expected expected = expected_files(game_, game_dir, out.version);
        if (!expected.from_manifest && fs::exists(game_dir / kManifestName, ec))
            out.issues.push_back({std::string(kManifestName), Kind::Damaged, "the import record is unreadable", false});

        uint64_t total = 0, done = 0;
        for (const auto& f : expected.files) total += f.size;
        for (const auto& f : expected.files) {
            if (cancel && *cancel) break;
            const auto report = [&](double fraction) { if (progress) progress({Stage::Verify, std::min(1.0, fraction), f.path}); };
            const auto issue = [&](Kind kind, std::string detail) { out.issues.push_back({f.path, kind, std::move(detail), is_required(game_, f.path)}); };
            report(total ? double(done) / double(total) : 0);
            ++out.checked_files;
            const uint64_t base = done;
            done += f.size;
            const auto path = resolve_nocase(game_dir, f.path);
            if (!path) {
                const auto effect = std::ranges::find(game_.consequences, ascii_lower(f.path), [](const auto& c) { return ascii_lower(c.first); });
                issue(Kind::Missing, effect == game_.consequences.end() ? "missing" : "missing, so " + effect->second);
                continue;
            }
            if (!fs::is_regular_file(fs::status(*path, ec))) { issue(Kind::Damaged, "not a file"); continue; }
            if (!f.sha256.empty()) {
                const uint64_t size = fs::file_size(*path, ec);
                if (ec || size != f.size) { issue(Kind::WrongSize, std::format("{} bytes instead of {}", size, f.size)); continue; }
            }
            if (!full_hash || f.sha256.empty()) {
                const int fd = ::open(path->c_str(), O_RDONLY | O_CLOEXEC);
                if (fd < 0) { issue(Kind::Unreadable, std::strerror(errno)); continue; }
                ::close(fd);
                // Without this a changed executable looks like another version.
                if (!f.sha256.empty() && ascii_lower(f.path) == ascii_lower(game_.executable) && version_of(game_, *path).exe_sha256 != f.sha256) issue(Kind::Damaged, "the content differs from the original");
                continue;
            }
            uint64_t read = 0;
            const auto hash = hash_file(*path, cancel, [&](uint64_t n) { read += n; report(double(base + read) / double(std::max<uint64_t>(1, total))); });
            if (!hash) {
                if (errno != ECANCELED) issue(Kind::Unreadable, std::strerror(errno));
            } else if (hash->digest != f.sha256) issue(Kind::Damaged, "the content differs from the original");
        }
        if (game_.derived && (full_hash || !out.issues.empty())) {
            const auto& derived = *game_.derived;
            const auto holds = read_derived(game_, game_dir);
            const bool there = fs::exists(game_dir / derived.path, ec), program_gone = std::ranges::any_of(out.issues, &ValidationIssue::required);
            for (auto& i : out.issues) {
                const auto same = [&](const std::string& p) { return ascii_lower(p) == ascii_lower(i.file); };
                const bool played = std::ranges::any_of(derived.played, [&](const std::string& p) { return matches(p, i.file); }), held = holds && std::ranges::any_of(holds->played, same);
                i.harmless = i.file != kManifestName && (held || (!played && (holds || !i.required)));
                if (!i.harmless) continue;
                i.required = false;
                if (i.kind == Kind::Missing) i.detail = "missing";
            }
            if (full_hash && there) {
                ++out.checked_files;
                if (!holds) out.issues.push_back({derived.path, Kind::Damaged, program_gone ? "unusable" : "unusable; the game makes it again at the next start", false, !program_gone});
            }
        }
        out.ok = out.issues.empty() && !(cancel && *cancel);
    } catch (const std::exception& e) {
        out.ok = false;
        out.issues.push_back({game_dir.string(), Kind::Unreadable, e.what()});
    }
    return out;
}

Installation Installer::describe(const fs::path& game_dir) const {
    std::error_code ec;
    Installation out;
    out.game_dir = fs::weakly_canonical(game_dir, ec);
    if (ec || out.game_dir.empty()) out.game_dir = fs::absolute(game_dir, ec);
    if (!out.game_dir.has_filename()) out.game_dir = out.game_dir.parent_path();
    const bool in_installs = out.game_dir.parent_path() == fs::weakly_canonical(paths_.installs(), ec);
    const auto manifest = load_manifest(out.game_dir);
    out.id = in_installs ? out.game_dir.filename().string() : "ext-" + sha256_text(out.game_dir.native()).substr(0, 12);
    out.managed = manifest.has_value() || in_installs;
    out.version = identify(out.game_dir);
    if (manifest) {
        out.imported_at = manifest->imported_at;
        if (out.version.exe_sha256.empty()) out.version = manifest->version;
    }
    return out;
}

fs::path Installer::source_of(const Installation& i) const {
    const auto m = load_manifest(i.game_dir);
    return m ? fs::path(m->source_path) : fs::path();
}

std::vector<Installation> Installer::list() const {
    std::vector<Installation> out;
    try {
        const auto add = [&](const fs::path& dir) {
            auto i = describe(dir);
            if (!std::ranges::contains(out, i.game_dir, &Installation::game_dir)) out.push_back(std::move(i));
        };
        const Registry registry = load_registry(paths_);
        std::vector<fs::path> roots{paths_.installs()};
        roots.insert(roots.end(), registry.import_roots.begin(), registry.import_roots.end());
        for (const auto& root : roots) {
            std::error_code ec;
            std::vector<fs::path> dirs;
            for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
                std::error_code ignored;
                const fs::path& dir = it->path();
                if (!it->is_directory(ignored) || dir.filename().native().starts_with(staging_prefix(game_))) continue;
                // Below our own directory a game without a manifest is still ours (and repairable).
                if (load_manifest(dir) || (root == roots.front() && (fs::exists(dir / kManifestName, ignored) || resolve_nocase(dir, game_.executable)))) dirs.push_back(dir);
            }
            std::ranges::sort(dirs);
            for (const auto& d : dirs) add(d);
        }
        for (const auto& d : registry.directories)
            if (resolve_nocase(d, game_.executable) || read_derived(game_, d)) add(d);
    } catch (const std::exception& e) {
        log::error(log::Cat::Installer, "listing installations: {}", e.what());
    }
    return out;
}

Result Installer::register_directory(const fs::path& chosen) const {
    try {
        std::error_code ec;
        fs::path dir = fs::canonical(chosen, ec);
        if (ec || !fs::is_directory(dir, ec)) return {Error::NotFound, std::format("\"{}\" is not a directory.", chosen.string()), {}};
        if (!is_game_dir(game_, dir) && !read_derived(game_, dir)) {
            // Perhaps the directory above, or the data directory of an earlier import.
            const Tree tree = walk(dir, true, 4, 20'000);
            const Layout layout = plan_layout(game_, tree.files);
            if (!layout.found) {
                if (const auto other = sibling_by_files(game_, tree.files); !other.empty())
                    return {Error::WrongGame, std::format("\"{}\" belongs to {}, another game. {} needs its own files; nothing was changed.", dir.string(), other, game_.title), {}};
                return {Error::NotMedia, std::format("\"{}\" does not contain an installed copy of {}: {} was not found there.", dir.string(), game_.title, game_.executable), {}};
            }
            dir = fs::canonical(dir / layout.root, ec);
        }
        if (!valid_utf8(dir.native())) return {Error::Io, "The directory name is not valid UTF-8.", {}};
        const auto known = list();
        if (const auto it = std::ranges::find(known, dir, &Installation::game_dir); it != known.end()) return {Error::None, {}, *it};
        Registry registry = load_registry(paths_);
        registry.directories.push_back(dir.string());
        if (!save_registry(paths_, registry)) return {Error::Io, std::format("The list of installations in \"{}\" cannot be written.", paths_.data.string()), {}};
        log::info(log::Cat::Installer, "registered {}", dir.string());
        return {Error::None, {}, describe(dir)};
    } catch (const std::exception& e) {
        return {Error::Io, e.what(), {}};
    }
}

Result Installer::remove(const Installation& installation) const {
    try {
        std::error_code ec;
        const Installation current = describe(installation.game_dir);
        const fs::path& dir = current.game_dir;
        const auto forget = [&]() -> std::optional<bool> { // whether it was registered; nothing on failure
            Registry registry = load_registry(paths_);
            const auto gone = std::erase_if(registry.directories, [&](const std::string& d) { std::error_code e; return d == dir.native() || fs::weakly_canonical(d, e) == dir; });
            if (gone && !save_registry(paths_, registry)) return std::nullopt;
            return gone > 0;
        };
        const Result unwritable{Error::Io, std::format("The list of installations in \"{}\" cannot be written.", paths_.data.string()), current};
        if (!current.managed) {
            const auto known = forget();
            if (!known) return unwritable;
            if (!*known) return {Error::NotFound, std::format("\"{}\" is not in the list of installations.", dir.string()), current};
            return {Error::None, "The folder was only taken off the list. Its files were not touched.", current};
        }
        const auto manifest = load_manifest(dir);
        if (!manifest) return {Error::InvalidData, std::format("The import record in \"{}\" is missing or unreadable, so nothing was deleted. Repair the installation first.", dir.string()), current};

        // The record goes last: a removal that stops halfway can be repeated.
        std::vector<std::string> names;
        for (const auto& f : manifest->files) names.push_back(f.path);
        if (game_.derived) names.push_back(game_.derived->path); // the game may have made it after the import
        names.emplace_back(kManifestName);
        std::vector<fs::path> parents;
        for (const auto& name : names) {
            const auto path = resolve_nocase(dir, name);
            if (!path) continue;
            // A folder replaced by a link leads to somebody else's files.
            const fs::path parent = fs::canonical(path->parent_path(), ec);
            if (ec || parent != path->parent_path().lexically_normal()) continue;
            if (!fs::remove(*path, ec) && ec) return {Error::Io, std::format("\"{}\" could not be deleted: {}.", path->string(), ec.message()), current};
            for (fs::path p = parent; p != dir && p.has_relative_path(); p = p.parent_path()) parents.push_back(p);
        }
        std::ranges::sort(parents, std::greater{}); // children before parents
        for (const auto& p : parents) ::rmdir(p.c_str()); // refuses those that are in use
        const bool empty = ::rmdir(dir.c_str()) == 0;
        if (!forget()) return unwritable;
        log::info(log::Cat::Installer, "removed installation {}", dir.string());
        if (empty) return {Error::None, {}, current};
        std::string kept;
        for (const auto& f : walk(dir, true).files) kept += (kept.empty() ? "" : ", ") + f.path;
        return {Error::None, std::format("Files that were not part of the import are still in \"{}\": {}", dir.string(), kept), current};
    } catch (const std::exception& e) {
        return {Error::Io, e.what(), {}};
    }
}
} // namespace axy::installer
