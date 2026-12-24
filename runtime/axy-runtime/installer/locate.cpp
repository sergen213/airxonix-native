// Finding the game in whatever the user has chosen.
#include <algorithm>
#include <format>
#include <map>
#include <utility>
#include "installer/internal.h"

namespace axy::installer::detail {
namespace {
constexpr int kMaxNesting = 3;

bool has_extension(std::string_view path, std::initializer_list<std::string_view> list) {
    return std::ranges::any_of(list, [name = ascii_lower(path)](std::string_view e) { return name.ends_with(e); });
}
bool is_program(std::string_view p) { return has_extension(p, {".exe"}); }
// A .bin beside a .cue is reached through the sheet, which knows where the data starts.
bool is_container(std::string_view p) { return has_extension(p, {".zip", ".7z", ".rar", ".cab", ".tar", ".tgz", ".gz", ".xz", ".bz2", ".iso", ".cue", ".bin", ".img", ".mdf"}); }

class Locator {
public:
    Locator(const GameDescription& game, const LocateRequest& request) : game_(game), request_(request) {}

    Found run(const fs::path& source) {
        std::error_code ec;
        const auto status = fs::status(source, ec);
        if (!fs::exists(status)) fail(3, Error::NotFound, std::format("\"{}\" does not exist.", source.string()));
        else if (fs::is_directory(status)) {
            out_.outer = MediaKind::Directory;
            visit_directory(source, 0, false);
        } else if (fs::is_regular_file(status)) {
            if (is_forbidden(source.filename().native())) fail(3, Error::NotMedia, "This file is not game media.");
            else visit_file(source, 0, false);
        } else if (fs::is_block_file(status)) { // a CD drive
            names_.push_back(source.filename().string());
            visit_archive(source, 0);
            names_.pop_back();
        } else fail(3, Error::NotMedia, std::format("\"{}\" is not a file or directory.", source.string()));

        if (is_cancelled()) { out_.copies.clear(); out_.failure = cancelled(); }
        else if (!out_.copies.empty()) {
            out_.failure = {};
            out_.other_game.clear();
        } else {
            out_.warnings.clear();
            if (!out_.other_game.empty()) out_.failure = {Error::WrongGame, std::format("This is {}, another game. {} needs its own files; nothing was changed.", out_.other_game, game_.title)};
            else if (out_.failure.code == Error::None) out_.failure = {Error::NotMedia, std::format("{} was not found in \"{}\".", game_.title, source.filename().string())};
        }
        return std::move(out_);
    }

private:
    bool is_cancelled() const { return request_.cancel && *request_.cancel; }
    bool done() const { return is_cancelled() || (!request_.edition.empty() && std::ranges::contains(out_.copies, request_.edition, &Located::id)); }
    void warn(std::string text) {
        request_.log(text);
        if (!std::ranges::contains(out_.warnings, text)) out_.warnings.push_back(std::move(text));
    }
    // The most specific problem is the one worth reporting when nothing was found. When another copy was found, one
    // that looked like the game but cannot be used is still worth a warning.
    void fail(int weight, Error code, std::string text) {
        if (code == Error::Cancelled) return;
        if (weight >= 2) warn(text);
        if (weight <= weight_) return;
        weight_ = weight;
        out_.failure = {code, std::move(text)};
    }
    void note_sibling(std::string title) { if (out_.other_game.empty()) out_.other_game = std::move(title); }
    std::string place() const {
        std::string text;
        for (const auto& n : names_) text += (text.empty() ? "" : " → ") + n;
        return text;
    }

    // Reads which edition a copy is before anything is installed, and keeps only what differs from the earlier ones.
    void add_copy(Located::Kind kind, const fs::path& at, Layout layout, SetupInfo setup) {
        const std::string executable = ascii_lower(game_.executable);
        const auto program = std::ranges::find_if(layout.kept, [&](const FileEntry& f) { return ascii_lower(f.path) == executable; });
        if (program == layout.kept.end()) return;
        fs::path path = at / (layout.root + program->path);
        fs::path extracted;
        if (kind == Located::Kind::Setup) {
            extracted = request_.work / std::format("program-{}", counter_++);
            std::error_code ec;
            fs::create_directory(extracted, ec);
            if (auto f = extract_setup(game_, at, extracted, request_.lock_fd, request_.log, {}, request_.cancel, layout.root + program->path)) return fail(3, f->code, std::format("{}: {}", place(), f->message));
            path = extracted / (layout.root + program->path);
        }
        Located copy{kind, at, std::move(layout), std::move(setup), version_of(game_, path), {}, names_, formats_};
        if (copy.version.exe_sha256.empty()) return fail(3, Error::InvalidData, std::format("{}: {}.", place(), copy.version.label));
        if (!copy.version.supported)
            if (const auto problem = program_problem(path); !problem.empty())
                return fail(3, Error::InvalidData, std::format("{} in \"{}\" is damaged: {}.", game_.executable, place(), problem));
        if (!extracted.empty()) { std::error_code ec; fs::remove_all(extracted, ec); }
        if (kind == Located::Kind::Files && incomplete_list_ && !has_whole_release(copy))
            return fail(3, Error::InvalidData, std::format("\"{}\" is incomplete, and files of the game are missing from it. Copy or download it again.", place()));

        const auto same_file = [](const FileEntry& a, const FileEntry& b) { return a.size == b.size && ascii_lower(a.path) == ascii_lower(b.path); };
        int number = 1;
        for (const auto& known : out_.copies) {
            if (known.version.exe_sha256 != copy.version.exe_sha256) continue;
            if (std::ranges::is_permutation(known.layout.kept, copy.layout.kept, same_file)) return request_.log(std::format("{}: the same as {}", place(), known.id));
            ++number;
        }
        copy.id = edition_id(copy.version) + (number > 1 ? std::format("-{}", number) : "");
        request_.log(std::format("found {} in {}, {} files, {} skipped", copy.id, kind == Located::Kind::Setup ? "a setup program" : "plain files", copy.layout.kept.size(), copy.layout.skipped));
        out_.copies.push_back(std::move(copy));
    }
    bool has_whole_release(const Located& copy) const {
        const auto* release = release_by_exe(game_, copy.version.exe_sha256);
        return release && std::ranges::all_of(release->files, [&](const FileEntry& want) {
            return std::ranges::any_of(copy.layout.kept, [&](const FileEntry& f) { return f.size == want.size && ascii_lower(f.path) == ascii_lower(want.path); });
        });
    }

    static bool inside(std::string_view path, const Layouts& layouts) {
        return std::ranges::any_of(layouts.copies, [lower = ascii_lower(path)](const Layout& l) { return lower.starts_with(ascii_lower(l.root)); });
    }

    void visit_directory(const fs::path& dir, int depth, bool temporary) {
        const Tree tree = walk(dir, !temporary, temporary ? 32 : 6);
        if (temporary && !tree.error.empty()) return fail(2, Error::InvalidData, tree.error);
        Layouts layouts = plan_layouts(game_, tree.files);
        std::vector<const FileEntry*> candidates;
        for (const auto& f : tree.files) {
            const auto level = std::ranges::count(f.path, '/');
            // In a directory of the user only its upper levels, and archives only at the top: it may be a download folder.
            if (!inside(f.path, layouts) && !is_forbidden(f.path) && (is_program(f.path) ? temporary || level <= 2 : is_container(f.path) && (temporary || level == 0))) candidates.push_back(&f);
        }
        if (layouts.copies.empty()) if (auto s = sibling_by_files(game_, tree.files); !s.empty()) note_sibling(std::move(s));
        // A user's directory may hold names that are no valid UTF-8 or contain ':'; they are only trouble inside the game.
        for (auto& layout : layouts.copies) {
            if (done()) return;
            if (!layout.error.empty()) fail(2, Error::InvalidData, "Refusing this copy: " + layout.error + ".");
            else add_copy(Located::Kind::Files, dir, std::move(layout), {});
        }

        // Those named like the game first, then programs, then containers.
        std::ranges::stable_sort(candidates, {}, [&](const FileEntry* f) { return (ascii_lower(f->path).contains(ascii_lower(game_.id)) ? 0 : 2) + (is_program(f->path) ? 0 : 1); });
        const bool cue = std::ranges::any_of(candidates, [](const FileEntry* f) { return has_extension(f->path, {".cue"}); });
        size_t opened = 0;
        for (const auto* f : candidates) {
            if (done() || opened >= 32) return;
            if (cue && has_extension(f->path, {".bin", ".img"})) continue;
            const fs::path path = dir / f->path;
            if (is_program(f->path) && !looks_like_inno(path)) continue;
            ++opened;
            visit_file(path, depth, temporary);
        }
    }

    void outermost(int depth, MediaKind kind) { if (depth == 0 && out_.outer == MediaKind::Unknown) out_.outer = kind; }

    void visit_file(const fs::path& file, int depth, bool temporary) {
        names_.push_back(file.filename().string());
        bool was_setup = false;
        if (is_program(file.native())) {
            SetupInfo setup = read_setup(game_, file, request_.cancel);
            was_setup = setup.is_inno;
            if (setup.is_inno) {
                outermost(depth, MediaKind::Installer);
                visit_setup(file, std::move(setup));
            } else if (depth == 0 && setup.code == Error::Io) fail(3, setup.code, setup.error);
            else if (depth == 0 && !temporary && is_game_dir(game_, file.parent_path())) { // the installed program itself was picked
                out_.outer = MediaKind::Directory;
                visit_directory(file.parent_path(), depth, false);
                was_setup = true;
            } else {
                if (auto s = sibling_by_files(game_, {{file.filename().string(), 0, {}}}); !s.empty()) note_sibling(std::move(s));
                fail(1, setup.code, setup.error);
            }
        }
        if (!was_setup && !is_cancelled()) visit_archive(file, depth);
        names_.pop_back();
    }

    void visit_setup(const fs::path& file, SetupInfo setup) {
        if (auto s = sibling_by_title(game_, setup.title); !s.empty()) return note_sibling(std::move(s));
        if (setup.code != Error::None) return fail(2, setup.code, setup.error);
        Layout layout = plan_layout(game_, setup.files);
        if (!layout.error.empty()) return fail(3, Error::InvalidData, "Refusing this setup program: " + layout.error + ".");
        if (!layout.found) {
            if (auto s = sibling_by_files(game_, setup.files); !s.empty()) return note_sibling(std::move(s));
            return fail(1, Error::NotMedia, std::format("This setup program contains \"{}\", not {}.", setup.title, game_.title));
        }
        formats_.push_back("Inno Setup " + setup.inno_version);
        add_copy(Located::Kind::Setup, file, std::move(layout), std::move(setup));
        formats_.pop_back();
    }

    void visit_archive(const fs::path& file, int depth) {
        const std::string name = file.filename().string();
        const ArchiveList list = list_archive(file, request_.cancel);
        if (list.code == ArchiveError::Cancelled) return;
        // What comes before the damage may be all that is needed.
        const bool torn = list.code == ArchiveError::Damaged && !list.entries.empty();
        if (!list && !torn) return fail(list.code == ArchiveError::Unrecognised ? depth == 0 ? 1 : 0 : 2, from_archive(list.code, {}).code, list.error);
        outermost(depth, list.disc_image ? MediaKind::DiscImage : MediaKind::Archive);
        std::vector<FileEntry> files;
        for (const auto& e : list.entries) files.push_back({e.path, e.size, {}});
        request_.log(std::format("{}: {}, {} files", name, list.format, files.size()));
        const Layouts layouts = plan_layouts(game_, files);
        if (!layouts.unsafe.empty()) return fail(3, Error::InvalidData, std::format("Refusing this archive: it contains an unsafe file name: \"{}\".", layouts.unsafe));
        if (layouts.copies.empty()) if (auto s = sibling_by_files(game_, files); !s.empty()) note_sibling(std::move(s));

        // Everything needed comes out in one pass: solid archives are expensive to read twice.
        std::map<std::string, uint64_t> wanted;
        for (const auto& layout : layouts.copies) for (const auto* part : {&layout.kept, &layout.saves}) for (const auto& f : *part) wanted.emplace(ascii_lower(layout.root + f.path), f.size);
        if (depth < kMaxNesting)
            for (const auto& f : files) if (!inside(f.path, layouts) && !is_forbidden(f.path) && (is_program(f.path) || is_container(f.path))) wanted.emplace(ascii_lower(f.path), f.size);
        if (wanted.empty()) return torn ? fail(2, Error::InvalidData, list.error) : void();
        uint64_t total = 0, written = 0;
        for (const auto& [path, size] : wanted) total += size;
        if (const uint64_t have = free_bytes(request_.work); have < total + kHeadroom)
            return fail(3, Error::NoSpace, std::format("Not enough free space to unpack \"{}\": {} MB needed, {} MB available.", name, (total + kHeadroom + 999'999) / 1'000'000, have / 1'000'000));
        const fs::path into = request_.work / std::format("{}", counter_++);
        std::string damage; // the first message
        std::vector<std::string> lost;
        // After a damaged file the reader usually has to start again, without that file.
        for (int attempt = 0; !wanted.empty() && attempt < 8; ++attempt) {
            const auto result = extract_archive(file, [&](const ArchiveEntry& e) -> std::optional<fs::path> {
                const auto it = wanted.find(ascii_lower(e.path));
                if (it == wanted.end()) return std::nullopt;
                wanted.erase(it);
                return into / e.path;
            }, [&](uint64_t bytes, const std::string& path) {
                written += bytes;
                if (request_.progress) request_.progress({Stage::Inspect, total ? std::min(1.0, double(written) / double(total)) : 1.0, path});
            }, request_.cancel);
            if (result.code == ArchiveError::Cancelled) return;
            if (!result && result.code != ArchiveError::Damaged) return fail(3, from_archive(result.code, {}).code, result.error);
            if (result) break;
            if (damage.empty()) damage = result.error;
            if (result.entry.empty()) break;
            lost.push_back(result.entry);
        }
        out_.unpacked += written;
        for (const auto& [path, size] : wanted) lost.push_back(path); // behind the damage
        std::error_code ec;
        if (damage.empty() && !lost.empty()) damage = "The archive is damaged.";
        for (const auto& path : lost) {
            const auto layout = std::ranges::find_if(layouts.copies, [&](const Layout& l) { return ascii_lower(path).starts_with(ascii_lower(l.root)); });
            fail(layout != layouts.copies.end() ? 3 : 2, Error::InvalidData, std::format("\"{}\" in \"{}\" cannot be read. {}", path, name, damage));
            if (layout != layouts.copies.end()) fs::remove_all(into / layout->root, ec); // never half a game
        }
        const size_t before = out_.copies.size();
        const bool outer_list = std::exchange(incomplete_list_, torn);
        formats_.push_back(list.format);
        visit_directory(into, depth + 1, true);
        formats_.pop_back();
        incomplete_list_ = outer_list;
        if (out_.copies.size() == before) {
            if (!is_cancelled()) fs::remove_all(into, ec);
            if (torn) fail(2, Error::InvalidData, list.error);
        } else if (list.actual_size < list.declared_size)
            warn(std::format("The disc image \"{}\" ends too early ({} of {} bytes), but everything the game needs is in it.", name, list.actual_size, list.declared_size));
        else if (torn) warn(std::format("\"{}\" is damaged near its end, but everything the game needs is in it.", name));
    }

    const GameDescription& game_;
    const LocateRequest& request_;
    Found out_;
    std::vector<std::string> names_, formats_;
    int weight_ = 0, counter_ = 0;
    bool incomplete_list_ = false; // the directory being visited came from an archive whose end is missing
};
} // namespace

Failure cancelled() { return {Error::Cancelled, "Cancelled."}; }
Failure from_archive(ArchiveError code, std::string text) {
    using enum ArchiveError;
    switch (code) {
    case None: return {Error::None, std::move(text)};
    case Unrecognised: return {Error::NotMedia, std::move(text)};
    case Encrypted: return {Error::Encrypted, std::move(text)};
    case Damaged: case Unsafe: return {Error::InvalidData, std::move(text)};
    case Cancelled: return cancelled();
    case Io: break;
    }
    return {Error::Io, std::move(text)};
}

bool is_required(const GameDescription& game, std::string_view file) {
    return std::ranges::any_of(game.required, [&](const std::string& r) { return ascii_lower(r) == ascii_lower(file); });
}

bool is_game_dir(const GameDescription& game, const fs::path& dir) {
    return resolve_nocase(dir, game.executable) && std::ranges::any_of(game.companions, [&](const std::string& c) { return resolve_nocase(dir, c).has_value(); });
}

Layouts plan_layouts(const GameDescription& game, const std::vector<FileEntry>& entries) {
    Layouts out;
    std::map<std::string, const FileEntry*> by_name; // lower-case; the last of several variants wins, as on disk
    for (const auto& e : entries) {
        if (out.unsafe.empty() && has_traversal(e.path)) out.unsafe = e.path;
        by_name[ascii_lower(e.path)] = &e;
    }
    const std::string executable = ascii_lower(game.executable);
    std::vector<std::string> roots; // lower-case
    for (const auto& [name, e] : by_name) {
        if (name != executable && !name.ends_with("/" + executable)) continue;
        const std::string root = name.substr(0, name.size() - executable.size());
        if (std::ranges::any_of(game.companions, [&](const std::string& c) { return by_name.contains(root + ascii_lower(c)); })) roots.push_back(root);
    }
    std::ranges::stable_sort(roots, {}, &std::string::size);
    for (const auto& root : roots) {
        if (std::ranges::any_of(out.copies, [&](const Layout& l) { return root.starts_with(ascii_lower(l.root)); })) continue;
        Layout copy;
        copy.found = true;
        copy.root = by_name[root + executable]->path.substr(0, root.size());
        for (auto it = by_name.lower_bound(root); it != by_name.end() && it->first.starts_with(root); ++it) {
            const std::string_view relative = std::string_view(it->first).substr(root.size());
            if (is_forbidden(relative)) { ++copy.skipped; continue; }
            const bool uninstaller = relative.starts_with("unins") && !relative.contains('/') && has_extension(relative, {".exe", ".dat", ".msg"});
            if (uninstaller || relative == kManifestName) continue;
            FileEntry file{it->second->path.substr(root.size()), it->second->size, it->second->sha256};
            if (!is_safe_relative(file.path)) { copy.error = std::format("it contains an unsafe file name: \"{}\"", file.path); break; }
            const bool save = std::ranges::any_of(game.saves, [&](const std::string& s) { return matches(s, relative); });
            (save ? copy.saves : copy.kept).push_back(std::move(file));
        }
        std::ranges::sort(copy.kept, {}, &FileEntry::path);
        out.copies.push_back(std::move(copy));
    }
    return out;
}

Layout plan_layout(const GameDescription& game, const std::vector<FileEntry>& entries) {
    Layouts all = plan_layouts(game, entries);
    Layout out;
    if (!all.copies.empty()) out = std::move(all.copies.front());
    if (!all.unsafe.empty()) { out.found = false; out.error = std::format("it contains an unsafe file name: \"{}\"", all.unsafe); }
    return out;
}

std::string sibling_by_files(const GameDescription& game, const std::vector<FileEntry>& files) {
    for (const auto& s : game.siblings)
        for (const auto& f : files) {
            const std::string name = ascii_lower(f.path);
            for (const auto& own : s.files)
                if (const std::string marker = ascii_lower(own); name == marker || name.ends_with("/" + marker)) return s.title;
        }
    return {};
}
std::string sibling_by_title(const GameDescription& game, std::string_view title) {
    for (const auto& s : game.siblings)
        if (ascii_lower(title).starts_with(ascii_lower(s.title))) return s.title;
    return {};
}

Found locate(const GameDescription& game, const fs::path& source, const LocateRequest& request) { return Locator(game, request).run(source); }

const Located* choose_edition(const Found& found, std::string_view edition, Failure& failure) {
    if (found.copies.empty()) { failure = found.failure; return nullptr; }
    if (edition.empty() && found.copies.size() == 1) return &found.copies.front();
    std::string names;
    for (const auto& c : found.copies) names += std::format("{}{} ({})", names.empty() ? "" : ", ", c.id, c.version.label);
    if (edition.empty()) {
        failure = {Error::SeveralEditions, std::format("There are {} editions in it; choose one: {}.", found.copies.size(), names)};
        return nullptr;
    }
    const std::string wanted = ascii_lower(edition);
    if (const auto it = std::ranges::find(found.copies, wanted, [](const Located& c) { return ascii_lower(c.id); }); it != found.copies.end()) return &*it;
    const auto ends = [&](const Located& c) { return ascii_lower(c.id).ends_with("-" + wanted); };
    if (std::ranges::count_if(found.copies, ends) == 1) return &*std::ranges::find_if(found.copies, ends);
    failure = {Error::EditionNotFound, std::format("The edition \"{}\" is not in it. There is: {}.", edition, names)};
    for (const auto& w : found.warnings) failure.message += " " + w;
    return nullptr;
}
} // namespace axy::installer::detail
