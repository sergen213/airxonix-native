#include "launcher/profiles.h"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <format>
#include <fstream>
#include <iterator>
#include "core/atomic_file.h"
#include "core/log.h"
#include "core/paths.h"
#include "installer/archive.h"

namespace fs = std::filesystem;
using namespace axy;
namespace airxonix {
namespace {
// Sizes from docs/resource-formats.md. The game accepts longer files. AirXonix writes files of the same names
// with other sizes, except hscore.bin, which cannot be told apart.
struct Known { std::string_view name; uint64_t size, airxonix; };
constexpr Known kKnown[] = {{"gameinf.bin", 0x170, 0x11C}, {"hscore.bin", 0x640, 0}, {"setup.bin", 0x380, 0x398}, {"rcount.bin", 0, 0},
                            {"sel1.bin", 0, 0}, {"sel2.bin", 0, 0}, {"sel3.bin", 0, 0}, {"sel4.bin", 0, 0}, {"sel5.bin", 0, 0}, {"sel6.bin", 0, 0}, {"sel7.bin", 0, 0}, {"sel8.bin", 0, 0}};
constexpr std::string_view kPractice = "practice/";

const Known* known(std::string_view name) {
    const auto it = std::ranges::find(kKnown, name, &Known::name);
    return it == std::end(kKnown) ? nullptr : it;
}
SaveFile::Status judge(const Known& k, uint64_t size) {
    if (k.size == 0) return SaveFile::Status::Unchecked;
    if (k.airxonix && size == k.airxonix) return SaveFile::Status::OtherGame;
    return size < k.size ? SaveFile::Status::Short : SaveFile::Status::Good;
}

std::optional<std::string> read_file(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return std::nullopt;
    std::string data{std::istreambuf_iterator<char>(in), {}};
    return in.bad() ? std::nullopt : std::optional(std::move(data));
}
bool copy_atomic(const fs::path& from, const fs::path& to) {
    const auto data = read_file(from);
    return data && write_file_atomic(to, *data);
}

template <class T> T load(const std::string& s, size_t at) { T v; std::memcpy(&v, s.data() + at, sizeof v); return v; } // x86 only

std::string from_latin1(std::string_view s) {
    std::string out;
    for (const char c : s) {
        const auto b = uint8_t(c);
        if (b < 0x20) continue;
        if (b < 0x80) out += c;
        else { out += char(0xC0 | b >> 6); out += char(0x80 | (b & 0x3F)); }
    }
    while (out.ends_with(' ')) out.pop_back();
    return out;
}

ProfileResult io_error(const fs::path& p, const std::error_code& ec = {}) { return {ProfileError::Io, p.string() + (ec ? ": " + ec.message() : ""), {}, {}, {}}; }
} // namespace

bool Profile::damaged() const { return !std::ranges::all_of(files, &SaveFile::usable); }

std::vector<SaveFile> read_saves(const fs::path& dir) {
    std::vector<SaveFile> out;
    for (const auto& k : kKnown) {
        const auto path = resolve_nocase(dir, k.name);
        std::error_code ec;
        if (!path || !fs::is_regular_file(*path, ec)) continue;
        const uint64_t size = fs::file_size(*path, ec);
        out.push_back({std::string(k.name), size, judge(k, size)});
    }
    return out;
}

std::optional<HighScores> read_high_scores(const fs::path& dir) {
    const auto path = resolve_nocase(dir, "hscore.bin");
    const auto data = path ? read_file(*path) : std::nullopt;
    if (!data || data->size() < 0x640) return std::nullopt;
    HighScores out;
    for (size_t mode = 0; mode < out.size(); ++mode)
        for (size_t line = 0; line < 10; ++line) {
            const size_t table = mode * 200;
            std::string_view name = std::string_view(*data).substr(table + line * 16, 16);
            name = name.substr(0, name.find('\0'));
            if (name.find_first_not_of(". ") == name.npos) continue;
            out[mode].push_back({from_latin1(name), load<uint32_t>(*data, table + 160 + line * 4)});
        }
    return out;
}

std::vector<SavedGame> read_saved_games(const fs::path& dir) {
    std::vector<SavedGame> out;
    const auto path = resolve_nocase(dir, "gameinf.bin");
    const auto data = path ? read_file(*path) : std::nullopt;
    if (!data || data->size() < 0x170) return out;
    for (int slot = 0; slot < 9; ++slot) {
        const size_t at = 0x20 + size_t(slot) * 32;
        const SavedGame g{slot + 1, load<uint32_t>(*data, at + 4), load<uint32_t>(*data, at + 8), load<int32_t>(*data, at + 12), load<int32_t>(*data, at + 16)};
        if (load<uint32_t>(*data, at) && g.mode < kModeNames.size()) out.push_back(g);
    }
    return out;
}

bool Profiles::valid_name(std::string_view name) {
    if (name.empty() || name.size() > 60 || name.front() == '.' || name.front() == ' ' || name.front() == '-' || name.back() == ' ' || name.ends_with("-practice")) return false;
    return std::ranges::none_of(name, [](char c) { return uint8_t(c) < 0x20 || c == 0x7F || std::string_view("/\\:*?\"<>|").contains(c); });
}

std::vector<Profile> Profiles::list() const {
    std::vector<Profile> out;
    std::error_code ec;
    for (fs::directory_iterator it(root_, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code ignored;
        const std::string name = it->path().filename().string();
        if (!it->is_directory(ignored) || !valid_name(name)) continue;
        Profile p{name, it->path(), read_saves(it->path()), fs::is_directory(directory(practice_name(name)), ignored), {}};
        for (const auto& f : p.files)
            if (const auto t = fs::last_write_time(*resolve_nocase(p.dir, f.name), ignored); !ignored) p.last_used = p.last_used ? std::max(*p.last_used, t) : t;
        out.push_back(std::move(p));
    }
    std::ranges::sort(out, {}, &Profile::name);
    return out;
}

ProfileResult Profiles::create(const std::string& name) const {
    if (!valid_name(name)) return {ProfileError::BadName, name, {}, {}, {}};
    std::error_code ec;
    if (fs::exists(fs::symlink_status(directory(name), ec))) return {ProfileError::Exists, name, {}, {}, {}};
    fs::create_directories(directory(name), ec);
    if (ec) return io_error(directory(name), ec);
    return {ProfileError::None, {}, directory(name), {}, {}};
}

ProfileResult Profiles::rename(const std::string& from, const std::string& to) const {
    std::error_code ec;
    if (!valid_name(to)) return {ProfileError::BadName, to, {}, {}, {}};
    if (!valid_name(from) || !fs::is_directory(directory(from), ec)) return {ProfileError::NotFound, from, {}, {}, {}};
    if (fs::exists(directory(to), ec) || fs::exists(directory(practice_name(to)), ec)) return {ProfileError::Exists, to, {}, {}, {}};
    fs::rename(directory(from), directory(to), ec);
    if (ec) return io_error(directory(from), ec);
    if (fs::is_directory(directory(practice_name(from)), ec)) {
        fs::rename(directory(practice_name(from)), directory(practice_name(to)), ec);
        if (ec) return io_error(directory(practice_name(from)), ec);
    }
    return {ProfileError::None, {}, directory(to), {}, {}};
}

ProfileResult Profiles::duplicate(const std::string& from, const std::string& to) const {
    std::error_code ec;
    if (!valid_name(from) || !fs::is_directory(directory(from), ec)) return {ProfileError::NotFound, from, {}, {}, {}};
    ProfileResult r = create(to);
    if (!r) return r;
    for (const auto& f : read_saves(directory(from))) {
        if (!copy_atomic(*resolve_nocase(directory(from), f.name), r.path / f.name)) return io_error(r.path / f.name);
        r.copied.push_back(f.name);
    }
    return r;
}

ProfileResult Profiles::remove(const std::string& name) const {
    std::error_code ec;
    if (!valid_name(name) || !fs::is_directory(directory(name), ec)) return {ProfileError::NotFound, name, {}, {}, {}};
    ProfileResult saved = backup(name, "before-delete");
    if (!saved && saved.error != ProfileError::NothingFound) return saved;
    for (const auto& dir : {directory(name), directory(practice_name(name))}) {
        fs::remove_all(dir, ec);
        if (ec) return io_error(dir, ec);
    }
    saved.error = ProfileError::None;
    return saved;
}

ProfileResult Profiles::import_original(const fs::path& source, const std::string& name) const {
    if (!valid_name(name)) return {ProfileError::BadName, name, {}, {}, {}};
    const auto files = read_saves(source);
    if (std::ranges::none_of(files, &SaveFile::usable)) {
        ProfileResult r{files.empty() ? ProfileError::NothingFound : ProfileError::Damaged, source.string(), {}, {}, {}};
        for (const auto& f : files) r.skipped.push_back(f.name);
        return r;
    }
    std::error_code ec;
    const fs::path target = directory(name);
    if (fs::equivalent(source, target, ec)) return {ProfileError::Exists, name, {}, {}, {}};
    if (!read_saves(target).empty())
        if (auto saved = backup(name, "before-import"); !saved) return saved;
    ProfileResult r{ProfileError::None, {}, target, {}, {}};
    for (const auto& f : files) {
        if (!f.usable()) { r.skipped.push_back(f.name); continue; }
        if (!copy_atomic(*resolve_nocase(source, f.name), target / f.name)) return io_error(target / f.name);
        r.copied.push_back(f.name);
    }
    log::info(log::Cat::Saves, "imported {} save file(s) into profile {}", r.copied.size(), name);
    return r;
}

ProfileResult Profiles::backup(const std::string& name, std::string_view reason) const {
    std::error_code ec;
    if (!valid_name(name) || !fs::is_directory(directory(name), ec)) return {ProfileError::NotFound, name, {}, {}, {}};
    std::vector<installer::ZipItem> items;
    ProfileResult r;
    for (const auto& [dir, prefix] : {std::pair{directory(name), std::string_view()}, {directory(practice_name(name)), kPractice}})
        for (const auto& f : read_saves(dir)) { items.push_back({std::string(prefix) + f.name, *resolve_nocase(dir, f.name)}); r.copied.push_back(items.back().name); }
    if (items.empty()) return {ProfileError::NothingFound, name, {}, {}, {}};
    const std::string stem = std::format("{}-{:%Y%m%d-%H%M%S}{}{}", name, std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()), reason.empty() ? "" : "-", reason);
    r.path = backups_ / (stem + ".zip");
    for (int n = 2; fs::exists(r.path, ec); ++n) r.path = backups_ / std::format("{}-{}.zip", stem, n);
    if (const auto written = installer::write_zip(r.path, items); !written) return {ProfileError::Io, written.error, {}, {}, {}};
    return r;
}

std::vector<Backup> Profiles::list_backups() const {
    std::vector<Backup> out;
    std::error_code ec;
    for (fs::directory_iterator it(backups_, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string stem = it->path().stem().string();
        if (it->path().extension() != ".zip") continue;
        // <name>-YYYYMMDD-HHMMSS[-reason]; the name may contain dashes and digits, so search from the end.
        const auto is_time = [&](size_t at) {
            if (stem[at] != '-' || at + 16 > stem.size() || stem[at + 9] != '-') return false;
            for (size_t i = 1; i < 16; ++i) if (i != 9 && (stem[at + i] < '0' || stem[at + i] > '9')) return false;
            return at + 16 == stem.size() || stem[at + 16] == '-';
        };
        for (size_t at = stem.size(); at-- > 1;)
            if (is_time(at)) { out.push_back({it->path(), stem.substr(0, at), stem.substr(at + 1, 15), at + 17 < stem.size() ? stem.substr(at + 17) : ""}); break; }
    }
    std::ranges::sort(out, std::greater{}, [](const Backup& b) { return std::pair(b.time, b.path); });
    return out;
}

ProfileResult Profiles::restore(const fs::path& archive, const std::string& name) const {
    if (!valid_name(name)) return {ProfileError::BadName, name, {}, {}, {}};
    const auto list = installer::list_archive(archive);
    if (!list) return {ProfileError::NotABackup, list.error, {}, {}, {}};
    const auto save_name = [](std::string_view path) -> const Known* { if (path.starts_with(kPractice)) path.remove_prefix(kPractice.size()); return known(path); };
    if (std::ranges::none_of(list.entries, [&](const auto& e) { return save_name(e.path) != nullptr; })) return {ProfileError::NotABackup, archive.string(), {}, {}, {}};
    for (const auto& e : list.entries)
        if (const auto* k = save_name(e.path); k && e.size > (1u << 20)) return {ProfileError::NotABackup, e.path, {}, {}, {}};

    // Unpack completely before touching the profile.
    std::error_code ec;
    fs::create_directories(root_, ec);
    std::string pattern = (root_ / ".restore-XXXXXX").string();
    if (!::mkdtemp(pattern.data())) return io_error(root_);
    const fs::path staging = pattern;
    struct Cleanup { fs::path dir; ~Cleanup() { std::error_code ignored; fs::remove_all(dir, ignored); } } cleanup{staging};
    const auto unpacked = installer::extract_archive(archive, [&](const installer::ArchiveEntry& e) { return save_name(e.path) ? std::optional(staging / e.path) : std::nullopt; });
    if (!unpacked) return {unpacked.code == installer::ArchiveError::Io ? ProfileError::Io : ProfileError::NotABackup, unpacked.error, {}, {}, {}};

    if (!read_saves(directory(name)).empty())
        if (auto saved = backup(name, "before-restore"); !saved) return saved;
    ProfileResult r{ProfileError::None, {}, directory(name), {}, {}};
    for (const auto& [from, to, prefix] : {std::tuple{staging, directory(name), std::string_view()}, {staging / "practice", directory(practice_name(name)), kPractice}}) {
        const auto files = read_saves(from);
        if (files.empty() && !fs::is_directory(to, ec)) continue;
        for (const auto& f : files) {
            if (!copy_atomic(from / f.name, to / f.name)) return io_error(to / f.name);
            r.copied.push_back(std::string(prefix) + f.name);
        }
        for (const auto& f : read_saves(to)) // files the backup did not have
            if (!std::ranges::contains(files, f.name, &SaveFile::name)) fs::remove(*resolve_nocase(to, f.name), ec);
    }
    return r;
}

ProfileResult Profiles::recover(const std::string& name) const {
    ProfileResult r{ProfileError::None, {}, directory(name), {}, {}};
    for (const auto& f : read_saves(directory(name))) {
        if (f.usable()) continue;
        const auto previous = resolve_nocase(directory(name), f.name + ".bak");
        std::error_code ec;
        if (!previous || judge(*known(f.name), fs::file_size(*previous, ec)) != SaveFile::Status::Good) { r.skipped.push_back(f.name); continue; }
        if (!copy_atomic(*previous, directory(name) / f.name)) return io_error(directory(name) / f.name);
        r.copied.push_back(f.name);
    }
    if (r.copied.empty()) r.error = r.skipped.empty() ? ProfileError::NothingFound : ProfileError::Damaged;
    return r;
}

std::vector<fs::path> find_original_saves(const std::vector<fs::path>& game_dirs) {
    std::vector<fs::path> out;
    std::error_code ec;
    const auto add = [&](const fs::path& dir) {
        const auto files = read_saves(dir);
        if (std::ranges::any_of(files, &SaveFile::usable) && !std::ranges::contains(out, dir)) out.push_back(dir);
    };
    for (const auto& dir : game_dirs) {
        add(dir);
        fs::path drive;
        for (auto part = dir.begin(); part != dir.end(); ++part) {
            if (part->native().starts_with("Program Files")) {
                fs::path rest;
                for (auto p = part; p != dir.end(); ++p) rest /= *p;
                for (const char* users : {"users", "Users"})
                    for (fs::directory_iterator it(drive / users, ec), end; !ec && it != end; it.increment(ec))
                        if (const auto store = resolve_nocase(it->path(), "AppData/Local/VirtualStore/" + rest.string())) add(*store);
                break;
            }
            drive /= *part;
        }
    }
    return out;
}
} // namespace airxonix
