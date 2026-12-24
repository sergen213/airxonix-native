#pragma once
// Shared by the installer sources and its tests; not for other modules.
#include <memory>
#include <string_view>
#include "installer/archive.h"
#include "installer/child.h"
#include "installer/installer.h"

namespace axy::installer::detail {
namespace fs = std::filesystem;

inline constexpr std::string_view kManifestName = "manifest.json";
inline constexpr uint64_t kHeadroom = 32u << 20;

// ---- names -------------------------------------------------------------------------------------------------
std::string ascii_lower(std::string_view);
bool valid_utf8(std::string_view);
// True for absolute paths and any ".." component, with either slash.
bool has_traversal(std::string_view);
// A plain relative path with '/' separators that is safe to create below a directory of ours.
bool is_safe_relative(std::string_view);
// '*' and '?', ignoring ASCII case.
bool matches(std::string_view pattern, std::string_view name);
// Registration texts, serial numbers and cracks that people bundle with downloads: never opened, copied, hashed or named.
bool is_forbidden(std::string_view relative_path);

// ---- files -------------------------------------------------------------------------------------------------
struct FileHash { std::string digest; uint64_t size = 0; };
using BytesFn = std::function<void(uint64_t)>;
std::string sha256_text(std::string_view);
// nullopt with errno set on I/O errors, with errno == ECANCELED when cancelled. sync also flushes the file to disk.
std::optional<FileHash> hash_file(const fs::path&, const std::atomic<bool>* cancel = nullptr, const BytesFn& on_bytes = {}, bool sync = false);
// Free bytes for unprivileged users at path or its nearest existing parent.
uint64_t free_bytes(const fs::path&);
// Test seam for "disk full"; empty = statvfs.
extern std::function<uint64_t(const fs::path&)> free_bytes_override;
std::string iso_time();

struct Tree { std::vector<FileEntry> files; std::string error; };
// Regular files below root without digests. Links are followed only when `links` is set; otherwise they are an error.
Tree walk(const fs::path& root, bool links, int max_depth = 32, size_t max_files = 100'000);

// ---- the game inside something -----------------------------------------------------------------------------
// A directory of a file list that holds the executable next to one of its companions.
struct Layout {
    bool found = false;
    std::string root;              // "" or "app/"
    std::vector<FileEntry> kept;   // the game's files relative to root, sorted, no two equal ignoring case
    std::vector<FileEntry> saves;  // the player's files, relative to root; never part of `kept`
    size_t skipped = 0;            // files left out by is_forbidden()
    std::string error;             // unsafe name
};
struct Layouts {
    std::vector<Layout> copies;    // all found, shortest root first, none inside another
    std::string unsafe;            // a name anywhere in the list that leads outside
};
Layouts plan_layouts(const GameDescription&, const std::vector<FileEntry>&);
Layout plan_layout(const GameDescription&, const std::vector<FileEntry>&); // the first copy; refuses any unsafe name
bool is_game_dir(const GameDescription&, const fs::path&);
std::string sibling_by_files(const GameDescription&, const std::vector<FileEntry>&);
std::string sibling_by_title(const GameDescription&, std::string_view title);

struct SetupInfo {
    bool is_inno = false;
    std::string title, inno_version;
    std::vector<std::string> languages;
    std::vector<FileEntry> files;
    Error code = Error::None;
    std::string error;
};
bool looks_like_inno(const fs::path&);
SetupInfo read_setup(const GameDescription&, const fs::path& setup, const std::atomic<bool>* cancel);
// innoextract's "[===>   ] 12.3%  170 MiB/s" and ' - "name" [lang]' lines.
struct ExtractLine { std::optional<double> fraction; std::string file; };
ExtractLine parse_extract_line(std::string_view);

struct Failure { Error code = Error::None; std::string message; };
using MaybeFailure = std::optional<Failure>;
Failure cancelled();
Failure from_archive(ArchiveError, std::string);

using LogFn = std::function<void(std::string_view)>;
// `only` limits the extraction to one path from SetupInfo::files.
MaybeFailure extract_setup(const GameDescription&, const fs::path& setup, const fs::path& into, int lock_fd, const LogFn&, const ProgressFn&, const std::atomic<bool>* cancel, std::string_view only = {});

GameVersion version_of(const GameDescription&, const fs::path& executable);
using Holds = GameDescription::Derived::Holds;
std::optional<Holds> read_derived(const GameDescription&, const fs::path& game_dir);
bool is_derived(const GameDescription&, std::string_view file);
// Why this cannot be a complete 32-bit Windows program; empty when it is one.
std::string program_problem(const fs::path&);

// One copy of the game: directly readable files, or a setup program on disk.
struct Located {
    enum class Kind { Files, Setup } kind = Kind::Files;
    fs::path at;                   // Files: directory the layout's paths start from; Setup: the program
    Layout layout;
    SetupInfo setup;
    GameVersion version;
    std::string id;                // Edition::id, unique within the source
    std::vector<std::string> chain, formats;
};
struct Found {
    std::vector<Located> copies;
    MediaKind outer = MediaKind::Unknown;
    std::string other_game;
    std::vector<std::string> warnings;
    uint64_t unpacked = 0;         // bytes written below `work`
    Failure failure;               // why there are no copies
};
struct LocateRequest {
    const fs::path& work;          // nested archives and images are unpacked here
    int lock_fd;
    std::string_view edition;      // stop at this id; empty = look at everything
    const LogFn& log;
    const ProgressFn& progress;
    const std::atomic<bool>* cancel;
};
Found locate(const GameDescription&, const fs::path& source, const LocateRequest&);
const Located* choose_edition(const Found&, std::string_view edition, Failure&);
std::string edition_id(const GameVersion&);

// ---- staging -----------------------------------------------------------------------------------------------
// The directory is flock()ed for as long as the import runs; the kernel drops the lock with the process, which is
// how remove_stale() tells an interrupted import from a running one. Child programs inherit the lock, so a
// leftover one also keeps the directory alive until it has exited.
class Staging {
public:
    static std::unique_ptr<Staging> create(const GameDescription&, const fs::path& root, std::string& error);
    ~Staging();
    Staging(const Staging&) = delete;
    Staging& operator=(const Staging&) = delete;
    fs::path content() const { return dir_ / "content"; }
    fs::path media() const { return dir_ / "media"; }
    int lock_fd() const { return fd_; }
private:
    explicit Staging(fs::path dir) : dir_(std::move(dir)) {}
    fs::path dir_;
    int fd_ = -1;
};
std::string staging_prefix(const GameDescription&);
bool remove_stale(const GameDescription&, const fs::path& root);

// ---- manifest and registry --------------------------------------------------------------------------------
struct Manifest {
    std::string id, imported_at, tool_version;
    GameVersion version;
    std::string source_path, source_sha256, source_format, title;
    uint64_t source_size = 0;
    std::string source_edition;    // Edition::id on that medium
    uint64_t source_editions = 0;  // how many it holds; 0 = not counted
    std::vector<std::string> chain, languages;
    std::vector<FileEntry> files;
};
std::string to_json(const Manifest&, std::string_view app);
std::optional<Manifest> load_manifest(const fs::path& game_dir);

struct Registry { std::vector<std::string> import_roots, directories; }; // absolute paths
Registry load_registry(const Paths&);
bool save_registry(const Paths&, const Registry&);

const KnownRelease* release_by_exe(const GameDescription&, std::string_view sha256);
struct Expected { bool from_manifest = false; std::vector<FileEntry> files; };
// The manifest and the files of the recognised release together, so that a file that never arrived is noticed too.
Expected expected_files(const GameDescription&, const fs::path& game_dir, const GameVersion&);
bool is_required(const GameDescription&, std::string_view file);
} // namespace axy::installer::detail
