// Import and repair. Everything is written below a locked staging directory next to the destination and becomes
// visible through one rename (import) or one rename per file (repair).
#include <algorithm>
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <format>
#include <ranges>
#include <fstream>
#include <random>
#include <set>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#include "core/atomic_file.h"
#include "core/log.h"
#include "installer/internal.h"
#include "version.h"

namespace axy::installer {
namespace detail {
namespace {
constexpr std::string_view kMarker = ".axy-staging";

void sync_directory(const fs::path& p) {
    if (const int fd = ::open(p.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC); fd >= 0) { ::fsync(fd); ::close(fd); }
}
} // namespace

std::string staging_prefix(const GameDescription& game) { return game.id + ".staging-"; }

std::unique_ptr<Staging> Staging::create(const GameDescription& game, const fs::path& root, std::string& error) {
    for (int attempt = 0; attempt < 5; ++attempt) {
        std::random_device random;
        const fs::path dir = root / std::format("{}{:08x}{:08x}", staging_prefix(game), random(), random());
        if (::mkdir(dir.c_str(), 0700) != 0) {
            if (errno == EEXIST) continue;
            error = std::format("\"{}\" is not writable: {}.", root.string(), std::strerror(errno));
            return nullptr;
        }
        std::unique_ptr<Staging> s(new Staging(dir));
        s->fd_ = ::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        // Some network and FUSE filesystems have no locks; the import itself does not depend on it.
        // A concurrent cleanup may take the still empty directory for a stale one: it then holds the lock or
        // has already deleted the directory, and we try again under another name.
        if (s->fd_ >= 0 && ::flock(s->fd_, LOCK_EX | LOCK_NB) != 0 && errno == EWOULDBLOCK) continue;
        std::error_code ec;
        if (!std::ofstream(dir / kMarker) || !fs::create_directory(s->content(), ec) || !fs::create_directory(s->media(), ec)) continue;
        return s;
    }
    error = std::format("No temporary directory can be created in \"{}\".", root.string());
    return nullptr;
}
Staging::~Staging() {
    std::error_code ec;
    fs::remove_all(dir_, ec);
    if (ec) log::warn(log::Cat::Installer, "cannot remove {}: {}", dir_.string(), ec.message());
    if (fd_ >= 0) ::close(fd_);
}

bool remove_stale(const GameDescription& game, const fs::path& root) {
    bool any = false;
    std::error_code ec;
    std::vector<fs::path> dirs;
    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec))
        if (it->path().filename().native().starts_with(staging_prefix(game))) dirs.push_back(it->path());
    for (const auto& dir : dirs) {
        std::error_code ignored;
        const int fd = ::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (fd < 0) continue;
        // Only what we marked, or an empty directory from a crash before the marker was written.
        const bool ours = fs::exists(dir / kMarker, ignored) || fs::is_empty(dir, ignored);
        if (ours && (::flock(fd, LOCK_EX | LOCK_NB) == 0 || errno != EWOULDBLOCK)) {
            // The marker goes last, so that an interrupted cleanup is still recognised as ours.
            for (const char* part : {"content", "media"}) fs::remove_all(dir / part, ignored);
            fs::remove_all(dir, ignored);
            log::info(log::Cat::Installer, "removed interrupted import {}", dir.string());
            any = true;
        }
        ::close(fd);
    }
    return any;
}

namespace {
// <state>/logs/<what>-<time>.log, mirrored into the application log.
class ImportLog {
public:
    ImportLog(const Installer& installer, std::string_view what) {
        const fs::path dir = installer.paths().log_file().parent_path();
        std::error_code ec;
        fs::create_directories(dir, ec);
        const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
        out_.open(dir / std::format("{}-{:%Y%m%d-%H%M%S}.log", what, now), std::ios::app);
        line(std::format("{} {} {} {}", installer.game().app, AXY_VERSION, what, iso_time()));
    }
    void line(std::string_view s) {
        const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - start_).count();
        out_ << std::format("[{:8.3f}] {}", t, s) << std::endl;
        log::debug(log::Cat::Installer, "{}", s);
    }
private:
    std::chrono::steady_clock::time_point start_ = std::chrono::steady_clock::now();
    std::ofstream out_;
};

struct Job {
    const Installer& installer;
    const GameDescription& game;
    ImportLog& log;
    const ProgressFn& progress;
    const std::atomic<bool>& cancel;
    LogFn log_line() const { return [this](std::string_view s) { log.line(s); }; }
    void report(Stage stage, double fraction = 0, std::string file = {}) const { if (progress) progress({stage, std::clamp(fraction, 0.0, 1.0), std::move(file)}); }
};

Result fail(Failure f) { return {f.code, std::move(f.message), {}}; }

MaybeFailure check_space(const Job& job, const fs::path& at, uint64_t need) {
    job.report(Stage::CheckSpace);
    const uint64_t have = free_bytes(at);
    job.log.line(std::format("space: need {} bytes, have {} at {}", need, have, at.string()));
    if (have >= need) return std::nullopt;
    return Failure{Error::NoSpace, std::format("Not enough free space at \"{}\": {} MB needed, {} MB available.", at.string(), (need + 999'999) / 1'000'000, have / 1'000'000)};
}

struct Source { fs::path path; uint64_t size = 0; std::string sha256; };
MaybeFailure hash_source(const Job& job, Source& source) {
    std::error_code ec;
    if (!fs::exists(source.path, ec)) return Failure{Error::NotFound, std::format("\"{}\" does not exist.", source.path.string())};
    if (!fs::is_regular_file(source.path, ec)) return std::nullopt; // a directory has no digest of its own
    source.size = fs::file_size(source.path, ec);
    uint64_t done = 0;
    const auto hash = hash_file(source.path, &job.cancel, [&](uint64_t n) { done += n; job.report(Stage::Inspect, source.size ? double(done) / double(source.size) : 1, source.path.filename().string()); });
    if (!hash) return errno == ECANCELED ? cancelled() : Failure{Error::Io, std::format("\"{}\" cannot be read: {}.", source.path.string(), std::strerror(errno))};
    source.sha256 = hash->digest;
    job.log.line(std::format("source {} ({} bytes, sha256 {})", source.path.string(), source.size, source.sha256));
    return std::nullopt;
}

// Fills in the SHA-256 and flushes each file. Paths are relative to dir.
MaybeFailure hash_files(const Job& job, const fs::path& dir, std::vector<FileEntry>& files) {
    uint64_t total = 0, done = 0;
    for (const auto& f : files) total += f.size;
    for (auto& f : files) {
        const auto hash = hash_file(dir / f.path, &job.cancel, [&](uint64_t n) { done += n; job.report(Stage::Verify, total ? double(done) / double(total) : 1, f.path); }, true);
        if (!hash) return errno == ECANCELED ? cancelled() : Failure{errno == ENOSPC ? Error::NoSpace : Error::Io, std::format("\"{}\" could not be written: {}.", f.path, std::strerror(errno))};
        f.sha256 = hash->digest;
        f.size = hash->size;
    }
    return std::nullopt;
}

MaybeFailure copy_files(const Job& job, const fs::path& from, const fs::path& to, const std::vector<FileEntry>& files) {
    uint64_t total = 0, done = 0;
    for (const auto& f : files) total += f.size;
    std::vector<char> buffer(1u << 20);
    for (const auto& f : files) {
        std::error_code ec;
        const fs::path target = to / f.path;
        fs::create_directories(target.parent_path(), ec);
        std::ifstream in(from / f.path, std::ios::binary);
        std::ofstream out(target, std::ios::binary | std::ios::trunc);
        while (in && out) {
            if (job.cancel) return cancelled();
            in.read(buffer.data(), std::streamsize(buffer.size()));
            out.write(buffer.data(), in.gcount());
            done += uint64_t(in.gcount());
            job.report(Stage::Extract, total ? double(done) / double(total) : 1, f.path);
        }
        out.close();
        if (!in.eof()) return Failure{Error::Io, std::format("\"{}\" cannot be read.", (from / f.path).string())};
        if (!out) return free_bytes(to) < (1u << 20) ? Failure{Error::NoSpace, "The disk is full."} : Failure{Error::Io, std::format("\"{}\" could not be written.", target.string())};
    }
    return std::nullopt;
}

// Removes everything that is not in keep, then directories left empty.
void prune(const fs::path& root, const std::vector<FileEntry>& keep) {
    std::set<std::string_view> wanted;
    for (const auto& f : keep) wanted.insert(f.path);
    std::vector<fs::path> dirs, files;
    for (const auto& e : fs::recursive_directory_iterator(root)) {
        if (e.is_directory()) dirs.push_back(e.path());
        else if (!wanted.contains(e.path().lexically_relative(root).native())) files.push_back(e.path());
    }
    std::error_code ec;
    for (const auto& f : files) fs::remove(f, ec);
    std::ranges::sort(dirs, std::greater{}); // children before parents
    for (const auto& d : dirs) ::rmdir(d.c_str());
}

// The complete, verified game below a staging directory.
struct Staged {
    fs::path dir;
    std::vector<FileEntry> files;
    Located copy;
    std::vector<std::string> warnings; // about the medium
    size_t editions = 0;               // on it; 0 = not counted
};

uint64_t space_for(const Located& copy) {
    uint64_t bytes = kHeadroom;
    for (const auto& f : copy.kind == Located::Kind::Setup ? copy.setup.files : copy.layout.kept) bytes += f.size;
    return bytes;
}

using ChooseFn = std::function<const Located*(const Found&, Failure&)>;
MaybeFailure stage(const Job& job, const Source& source, const Staging& staging, std::string_view edition, const ChooseFn& choose, Staged& out) {
    Found found = locate(job.game, source.path, {staging.media(), staging.lock_fd(), edition, job.log_line(), job.progress, &job.cancel});
    Failure failure;
    const Located* chosen = choose(found, failure);
    if (!chosen) return failure;
    out.copy = *chosen;
    out.warnings = std::move(found.warnings);
    out.editions = edition.empty() ? found.copies.size() : 0;
    const Located& copy = out.copy;
    job.log.line(std::format("chosen: {} ({})", copy.id, copy.version.label));
    if (auto f = check_space(job, staging.content(), space_for(copy))) return f;

    Layout layout = copy.layout;
    if (copy.kind == Located::Kind::Setup) {
        if (auto f = extract_setup(job.game, copy.at, staging.content(), staging.lock_fd(), job.log_line(), job.progress, &job.cancel)) return f;
        const Tree tree = walk(staging.content(), false);
        if (!tree.error.empty()) return Failure{Error::InvalidData, std::format("Refusing this setup program: {}.", tree.error)};
        layout = plan_layout(job.game, tree.files);
        if (!layout.error.empty()) return Failure{Error::InvalidData, std::format("Refusing this setup program: {}.", layout.error)};
        std::set<std::string> got; // both lists are ordered by their own spelling
        for (const auto& f : layout.kept) got.insert(std::format("{} {}", ascii_lower(f.path), f.size));
        for (const auto& f : copy.layout.kept)
            if (!got.contains(std::format("{} {}", ascii_lower(f.path), f.size))) return Failure{Error::InvalidData, std::format("\"{}\" was not unpacked completely.", f.path)};
    } else {
        if (auto f = copy_files(job, copy.at / layout.root, staging.content() / "game", layout.kept)) return f;
        layout.root = "game/";
    }
    out.dir = staging.content() / layout.root;
    if (!out.dir.has_filename()) out.dir = out.dir.parent_path();
    prune(out.dir, layout.kept);
    out.files = std::move(layout.kept);
    if (auto f = hash_files(job, out.dir, out.files)) return f;
    const std::string executable = ascii_lower(job.game.executable);
    if (std::ranges::none_of(out.files, [&](const FileEntry& f) { return ascii_lower(f.path) == executable && f.sha256 == copy.version.exe_sha256; }))
        return Failure{Error::InvalidData, "The source changed while it was being read."};
    if (const auto& derived = job.game.derived) {
        std::error_code ec;
        fs::remove(out.dir / derived->path, ec);     // one from another computer may have been imported with the folder
        std::erase_if(out.files, [&](const FileEntry& f) { return ascii_lower(f.path) == ascii_lower(derived->path); });
        std::string why;
        if (derived->make(out.dir, why)) {
            std::vector<FileEntry> made{{derived->path, fs::file_size(out.dir / derived->path, ec), {}}};
            if (auto f = hash_files(job, out.dir, made)) return f;
            out.files.push_back(std::move(made.front()));
        } else job.log.line(std::format("{} was not made: {}", derived->path, why));
    }
    job.log.line(std::format("staged and hashed {} files", out.files.size()));
    return std::nullopt;
}

std::string join(const std::vector<std::string>& parts, std::string_view between) {
    std::string out;
    for (const auto& p : parts) out += (out.empty() ? "" : std::string(between)) + p;
    return out;
}

Manifest make_manifest(const Source& source, const Staged& staged, std::string id) {
    Manifest m;
    m.id = std::move(id);
    m.imported_at = iso_time();
    m.tool_version = AXY_VERSION;
    m.version = staged.copy.version;
    m.source_path = valid_utf8(source.path.native()) ? source.path.string() : std::string();
    m.source_sha256 = source.sha256;
    m.source_size = source.size;
    m.source_format = join(staged.copy.formats, ", ");
    m.source_edition = staged.copy.id;
    m.source_editions = staged.editions;
    m.title = staged.copy.setup.title;
    m.chain = staged.copy.chain;
    m.languages = staged.copy.setup.languages;
    m.files = staged.files;
    return m;
}

bool same_files(const GameDescription& game, const std::vector<FileEntry>& a, const std::vector<FileEntry>& b) { // as they came from the medium
    const auto original = std::views::filter([&](const FileEntry& f) { return !is_derived(game, f.path); });
    return std::ranges::equal(a | original, b | original, [](const FileEntry& x, const FileEntry& y) { return x.sha256 == y.sha256 && ascii_lower(x.path) == ascii_lower(y.path); });
}

Result already_imported(const Installer& installer, const fs::path& dir) {
    const bool intact = installer.validate(dir, false).ok;
    return {Error::AlreadyImported, std::format("This game is already imported in \"{}\"{}", dir.string(), intact ? "." : ", but files are missing or damaged. Repair it instead."), installer.describe(dir)};
}

// "a, b and 3 more"
std::string shortened(std::vector<std::string> names) {
    const size_t more = names.size() > 6 ? names.size() - 6 : 0;
    names.resize(names.size() - more);
    return join(names, ", ") + (more ? std::format(" and {} more", more) : "");
}

// What the user should know about a finished import.
std::vector<std::string> notes_on(const Job& job, const Staged& staged) {
    std::vector<std::string> notes = staged.warnings;
    const auto* release = release_by_exe(job.game, staged.copy.version.exe_sha256);
    if (!release) {
        notes.push_back(std::format("This is an edition of {} that this program does not know ({} with SHA-256 {}). It was imported on its own and is not supported: it may not start or may not work correctly.",
                                    job.game.title, job.game.executable, staged.copy.version.exe_sha256));
        return notes;
    }
    std::vector<std::string> missing, changed;
    for (const auto& want : release->files) {
        const auto have = std::ranges::find(staged.files, ascii_lower(want.path), [](const FileEntry& f) { return ascii_lower(f.path); });
        if (have == staged.files.end()) missing.push_back(want.path);
        else if (have->sha256 != want.sha256) changed.push_back(want.path);
    }
    for (const auto& [file, effect] : job.game.consequences)
        if (std::ranges::contains(missing, file)) notes.push_back(std::format("{} is missing, so {}.", file, effect));
    if (!missing.empty()) notes.push_back(std::format("Not in this copy: {}.", shortened(std::move(missing))));
    if (!changed.empty()) notes.push_back(std::format("Different from the original {}: {}.", release->label, shortened(std::move(changed))));
    return notes;
}

Result import_into(const Job& job, const Source& source, const fs::path& root, std::string_view edition) {
    std::string error;
    const auto staging = Staging::create(job.game, root, error);
    if (!staging) return {Error::Io, error, {}};
    Staged staged;
    if (auto f = stage(job, source, *staging, edition, [&](const Found& found, Failure& why) { return choose_edition(found, edition, why); }, staged)) return fail(std::move(*f));

    job.report(Stage::Commit);
    std::string id = edition_id(staged.copy.version);
    const std::string base = id;
    std::error_code ec;
    for (int n = 2; fs::exists(fs::symlink_status(root / id, ec)); ++n) {
        if (const auto existing = load_manifest(root / id); existing && same_files(job.game, existing->files, staged.files)) return already_imported(job.installer, root / id);
        // The same release with other files, or a directory that is not ours: leave it alone and pick another name.
        id = std::format("{}-{}", base, n);
    }
    if (!write_file_atomic(staged.dir / kManifestName, to_json(make_manifest(source, staged, id), job.game.app))) return {Error::Io, "The import record could not be written.", {}};
    for (const auto& e : fs::recursive_directory_iterator(staged.dir))
        if (e.is_directory()) sync_directory(e.path());
    sync_directory(staged.dir);
    if (job.cancel) return fail(cancelled());

    const fs::path target = root / id;
    if (::renameat2(AT_FDCWD, staged.dir.c_str(), AT_FDCWD, target.c_str(), RENAME_NOREPLACE) != 0
        && !((errno == EINVAL || errno == ENOSYS) && !fs::exists(target, ec) && ::rename(staged.dir.c_str(), target.c_str()) == 0))
        return {Error::Io, std::format("\"{}\" could not be created: {}.", target.string(), std::strerror(errno)), {}};
    sync_directory(root);

    const auto notes = notes_on(job, staged);
    job.log.line(std::format("imported {} into {}", staged.copy.version.label, target.string()));
    for (const auto& n : notes) job.log.line(n);
    Result result{Error::None, join(notes, " "), job.installer.describe(target)};
    for (const auto& s : staged.copy.layout.saves) result.saves.push_back(s.path);
    return result;
}

Result import_impl(const Job& job, const fs::path& path, const fs::path& destination, std::string_view edition) {
    const Paths& paths = job.installer.paths();
    std::error_code ec;
    job.report(Stage::Inspect);
    Source source{fs::absolute(path, ec), 0, {}};
    if (!source.path.has_filename()) source.path = source.path.parent_path();
    if (auto f = hash_source(job, source)) return fail(std::move(*f));

    const bool custom = !destination.empty();
    fs::path root = custom ? destination : paths.installs();
    fs::path existing = fs::absolute(root, ec);
    while (!fs::exists(existing, ec) && existing.has_relative_path()) existing = existing.parent_path();
    existing = fs::weakly_canonical(existing, ec);
    if (auto f = check_space(job, existing, kHeadroom)) return fail(std::move(*f));
    fs::create_directories(root, ec);
    if (ec || !fs::is_directory(root, ec)) return {Error::Io, std::format("\"{}\" cannot be created: {}.", root.string(), ec ? ec.message() : "it is not a directory"), {}};
    root = fs::canonical(root);
    job.installer.remove_stale_staging();

    if (!source.sha256.empty())
        for (const auto& i : job.installer.list()) {
            if (i.game_dir.parent_path() != root) continue;
            if (const auto m = load_manifest(i.game_dir); m && m->source_sha256 == source.sha256 && (edition.empty() ? m->source_editions == 1 : m->source_edition == edition)) return already_imported(job.installer, i.game_dir);
        }
    if (custom && root != fs::weakly_canonical(paths.installs(), ec)) {
        // Before staging starts, so that an interrupted import there is found again.
        if (!valid_utf8(root.native())) return {Error::Io, "The destination name is not valid UTF-8.", {}};
        Registry registry = load_registry(paths);
        if (!std::ranges::contains(registry.import_roots, root.string())) {
            registry.import_roots.push_back(root.string());
            if (!save_registry(paths, registry)) return {Error::Io, std::format("\"{}\" is not writable.", paths.data.string()), {}};
        }
    }
    Result result = import_into(job, source, root, edition);
    if (!result) // directories we created ourselves; rmdir() refuses those that are in use
        for (fs::path p = root; p != existing && ::rmdir(p.c_str()) == 0;) p = p.parent_path();
    return result;
}

MaybeFailure replace_file(const fs::path& game_dir, const fs::path& staged, const std::string& rel) {
    std::error_code ec;
    fs::path target = game_dir / rel;
    if (const auto found = resolve_nocase(game_dir, rel, true)) target = *found; // keep the spelling on disk
    fs::create_directories(target.parent_path(), ec);
    const fs::path parent = fs::canonical(target.parent_path(), ec);
    const auto inside = ec ? fs::path("..") : parent.lexically_relative(fs::canonical(game_dir, ec));
    if (inside.empty() || *inside.begin() == "..") return Failure{Error::Io, std::format("\"{}\" leads outside the installation.", rel)};
    if (::rename(staged.c_str(), target.c_str()) != 0) return Failure{Error::Io, std::format("\"{}\" could not be replaced: {}.", rel, std::strerror(errno))};
    sync_directory(parent);
    return std::nullopt;
}

Result repair_impl(const Job& job, const Installation& installation, const fs::path& path) {
    const Installation current = job.installer.describe(installation.game_dir);
    const fs::path& dir = current.game_dir;
    if (!current.managed) return {Error::InvalidData, "This installation was not imported by this program and is never changed. Import your original media to get a copy that can be repaired.", current};
    job.installer.remove_stale_staging();

    // Without a manifest the comparison is with the source itself.
    auto manifest = load_manifest(dir);
    std::vector<FileEntry> bad;
    if (manifest) {
        const Validation found = job.installer.validate(dir, true, job.progress, &job.cancel);
        if (job.cancel) return fail(cancelled());
        const Expected expected = expected_files(job.game, dir, found.version);
        for (const auto& i : found.issues) {
            job.log.line(std::format("bad: {} ({})", i.file, i.detail));
            if (!is_derived(job.game, i.file)) bad.push_back(*std::ranges::find(expected.files, i.file, &FileEntry::path));
        }
        if (bad.empty()) {
            if (!job.game.derived || !job.game.derived->read || read_derived(job.game, dir)) return {Error::None, "All files are intact.", current};
            std::string why;
            if (!job.game.derived->make(dir, why)) return {current.version.supported ? Error::Io : Error::InvalidData, why, current};
            job.log.line(std::format("made {} again", job.game.derived->path));
            return {Error::None, "1 file(s) restored.", job.installer.describe(dir)};
        }
    } else job.log.line("no usable import record: comparing every file with the source");

    std::error_code ec;
    Source source{fs::absolute(path, ec), 0, {}};
    if (auto f = hash_source(job, source)) return fail(std::move(*f));
    std::string error;
    const auto staging = Staging::create(job.game, dir.parent_path(), error);
    if (!staging) return {Error::Io, error, current};
    // The program on disk may be the damaged file, and without a record only the directory still names the edition.
    const std::string program = manifest ? manifest->version.exe_sha256 : current.version.supported ? current.version.exe_sha256 : std::string();
    const std::string name = dir.filename().string();
    Staged staged;
    if (auto f = stage(job, source, *staging, {}, [&](const Found& found, Failure& why) -> const Located* {
            if (found.copies.empty()) { why = found.failure; return nullptr; }
            const Located* best = nullptr;
            for (const auto& c : found.copies) {
                if (program.empty() ? name != c.id && !name.starts_with(c.id + "-") : c.version.exe_sha256 != program) continue;
                const bool complete = std::ranges::all_of(bad, [&](const FileEntry& b) { return std::ranges::any_of(c.layout.kept, [&](const FileEntry& f) { return f.size == b.size && ascii_lower(f.path) == ascii_lower(b.path); }); });
                if (complete) return &c;
                if (!best) best = &c;
            }
            if (!best) {
                std::vector<std::string> labels;
                for (const auto& c : found.copies) labels.push_back(c.version.label);
                why = {Error::InvalidData, std::format("This source contains {}, not the installed edition ({}). Nothing was changed. Use the media the game was imported from.", join(labels, ", "), manifest ? manifest->version.label : name)};
            }
            return best;
        }, staged)) return fail(std::move(*f));
    if (!manifest) bad = staged.files;

    // Everything is checked before the first file is replaced.
    std::vector<fs::path> fresh;
    for (const auto& b : bad) {
        const auto it = std::ranges::find(staged.files, ascii_lower(b.path), [](const FileEntry& f) { return ascii_lower(f.path); });
        if (it == staged.files.end()) return {Error::InvalidData, std::format("This source does not contain \"{}\". Use the one the game was imported from.", b.path), current};
        if (it->sha256 != b.sha256) return {Error::InvalidData, std::format("This source has a different version of \"{}\". Use the one the game was imported from.", b.path), current};
        fresh.push_back(staged.dir / it->path);
    }

    job.report(Stage::Commit);
    size_t replaced = 0;
    for (size_t i = 0; i < bad.size(); ++i) {
        if (job.cancel) return fail(cancelled()); // each file is replaced atomically, so stopping here is safe
        if (!manifest) {
            const auto existing = resolve_nocase(dir, bad[i].path);
            const auto hash = existing ? hash_file(*existing, &job.cancel) : std::nullopt;
            if (hash && hash->digest == bad[i].sha256) continue;
        }
        if (auto f = replace_file(dir, fresh[i], bad[i].path)) return fail(std::move(*f));
        job.log.line(std::format("restored {}", bad[i].path));
        ++replaced;
    }
    // The staged one may know more: the game made its own while a file was missing, or by an older version.
    if (const auto fresh_holds = manifest ? read_derived(job.game, staged.dir) : std::nullopt) {
        const auto holds = read_derived(job.game, dir);
        if (!holds || holds->played.size() < fresh_holds->played.size()) {
            const std::string& name = job.game.derived->path;
            if (auto f = replace_file(dir, staged.dir / name, name)) return fail(std::move(*f));
            job.log.line(std::format("restored {}", name));
            ++replaced;
        }
    }
    bool record = !manifest;
    if (!manifest) manifest = make_manifest(source, staged, name);
    else for (const auto& b : bad)
        if (!std::ranges::contains(manifest->files, b.path, &FileEntry::path)) { manifest->files.push_back(b); record = true; } // never arrived at import
    if (record && !write_file_atomic(dir / kManifestName, to_json(*manifest, job.game.app))) return {Error::Io, "The import record could not be written.", current};
    job.log.line(std::format("repair finished, {} file(s) restored", replaced));
    return {Error::None, std::format("{} file(s) restored.", replaced), job.installer.describe(dir)};
}

template <class F> Result guarded(const Installer& installer, std::string_view what, const ProgressFn& progress, const std::atomic<bool>& cancel, F&& body) {
    Result r;
    try {
        ImportLog log(installer, what);
        try {
            r = body(Job{installer, installer.game(), log, progress, cancel});
        } catch (const std::exception& e) {
            r = {Error::Io, e.what(), {}};
        }
        if (!r) log.line(std::format("{} failed: {}", what, r.message));
    } catch (const std::exception& e) {
        r = {Error::Io, e.what(), {}};
    }
    if (r && progress) progress({Stage::Done, 1, {}});
    return r;
}
} // namespace
} // namespace detail

Result Installer::import_media(const std::filesystem::path& source, const std::filesystem::path& root, const ProgressFn& progress, const std::atomic<bool>& cancel, std::string_view edition) const {
    return detail::guarded(*this, "import", progress, cancel, [&](const auto& job) { return detail::import_impl(job, source, root, edition); });
}

Result Installer::repair(const Installation& installation, const std::filesystem::path& source, const ProgressFn& progress, const std::atomic<bool>& cancel) const {
    return detail::guarded(*this, "repair", progress, cancel, [&](const auto& job) { return detail::repair_impl(job, installation, source); });
}

MediaInfo Installer::inspect(const std::filesystem::path& source, const std::atomic<bool>* cancel) const {
    namespace fs = std::filesystem;
    MediaInfo out;
    std::error_code ec;
    out.path = fs::absolute(source, ec);
    if (!out.path.has_filename()) out.path = out.path.parent_path();
    const auto fail = [&](Error code, std::string text) { out.code = code; out.error = std::move(text); return out; };
    try {
        if (fs::is_regular_file(out.path, ec)) out.file_size = fs::file_size(out.path, ec);
        fs::create_directories(paths_.cache, ec);
        detail::remove_stale(game_, paths_.cache);
        std::string error;
        const auto staging = detail::Staging::create(game_, paths_.cache, error);
        if (!staging) return fail(Error::Io, error);
        const detail::LogFn log = [](std::string_view s) { log::debug(log::Cat::Installer, "inspect: {}", s); };
        const auto found = detail::locate(game_, out.path, {staging->media(), staging->lock_fd(), {}, log, {}, cancel});
        out.kind = found.outer;
        out.other_game = found.other_game;
        out.warnings = found.warnings;
        if (found.copies.empty()) return fail(found.failure.code, found.failure.message);
        for (const auto& c : found.copies) {
            Edition e{c.id, c.version, c.setup.title.empty() ? game_.title : c.setup.title, detail::join(c.formats, ", "), c.chain, c.setup.languages, {}, found.unpacked + detail::space_for(c), 0};
            for (const auto& s : c.layout.saves) e.saves.push_back(s.path);
            for (const auto& f : c.layout.kept) e.installed_bytes += f.size;
            out.required_bytes = std::max(out.required_bytes, e.required_bytes);
            out.editions.push_back(std::move(e));
        }
        const Edition& first = out.editions.front();
        out.title = first.title;
        if (out.editions.size() == 1) {
            out.chain = first.chain;
            out.format = first.format;
            out.version = first.version;
            out.languages = first.languages;
        }
        return out;
    } catch (const std::exception& e) {
        return fail(Error::Io, std::format("\"{}\" cannot be read: {}", out.path.string(), e.what()));
    }
}

Result Installer::with_saves(const std::filesystem::path& source, std::string_view edition, const std::function<void(const std::filesystem::path&)>& use, const std::atomic<bool>& cancel) const {
    namespace fs = std::filesystem;
    try {
        std::error_code ec;
        fs::create_directories(paths_.cache, ec);
        std::string error;
        const auto staging = detail::Staging::create(game_, paths_.cache, error);
        if (!staging) return {Error::Io, error, {}};
        const detail::LogFn log = [](std::string_view s) { log::debug(log::Cat::Installer, "saves: {}", s); };
        const auto found = detail::locate(game_, fs::absolute(source, ec), {staging->media(), staging->lock_fd(), edition, log, {}, &cancel});
        detail::Failure failure;
        const auto* copy = detail::choose_edition(found, edition, failure);
        if (!copy) return {failure.code, failure.message, {}};
        if (copy->layout.saves.empty()) return {Error::NotFound, "There are no saved games beside this copy.", {}};
        for (const auto& s : copy->layout.saves) {
            const fs::path to = staging->content() / s.path;
            fs::create_directories(to.parent_path());
            fs::copy_file(copy->at / (copy->layout.root + s.path), to);
        }
        use(staging->content());
        return {};
    } catch (const std::exception& e) {
        return {Error::Io, e.what(), {}};
    }
}

bool Installer::remove_stale_staging() const {
    try {
        bool any = detail::remove_stale(game_, paths_.installs());
        any = detail::remove_stale(game_, paths_.cache) || any;
        const auto registry = detail::load_registry(paths_);
        for (const auto& root : registry.import_roots) any = detail::remove_stale(game_, root) || any;
        // Repairing an import that was moved and registered again stages next to it.
        for (const std::filesystem::path dir : registry.directories)
            if (detail::load_manifest(dir)) any = detail::remove_stale(game_, dir.parent_path()) || any;
        return any;
    } catch (const std::exception& e) {
        log::error(log::Cat::Installer, "cleaning up interrupted imports: {}", e.what());
        return false;
    }
}
} // namespace axy::installer
