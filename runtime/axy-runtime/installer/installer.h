#pragma once
// Import of the user's own game media and management of the results. No UI, and nothing about a particular game:
// everything specific comes in a GameDescription.
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "core/paths.h"

namespace axy::installer {
struct FileEntry { std::string path; uint64_t size = 0; std::string sha256; };

// A release is recognised by the SHA-256 of the executable listed in `files`.
struct KnownRelease { std::string id, label; std::vector<FileEntry> files; };
// Another game that people may pick by mistake. `files` are names that only it has.
struct SiblingGame { std::string title; std::vector<std::string> files; };

struct GameDescription {
    std::string id;                      // "airxonix": names of temporary directories, and what find_media() looks for
    std::string title, app;              // "AirXonix", "airxonix-native"
    std::string executable;
    std::vector<std::string> required;   // the game cannot start without these; includes the executable
    std::vector<std::string> companions; // at least one of these lies beside the executable, whose name alone may be too common
    std::vector<std::string> saves;      // names the original game writes beside its executable; never part of an import
    std::vector<KnownRelease> releases;
    std::vector<SiblingGame> siblings;
    // A file made from the others while they are still being staged. With it the game no longer needs the files it was made from.
    // When it cannot be made, for example from an unknown release, the import goes on without it. The game may make it again
    // later, so it is judged by what it holds and not by the digest in the import record.
    struct Derived {
        struct Holds { std::string exe_sha256; std::vector<std::string> played; }; // the release it was made from; the files of `played` that are in it
        std::string path;
        std::function<bool(const std::filesystem::path& game_dir, std::string& error)> make;
        std::function<std::optional<Holds>(const std::filesystem::path& game_dir)> read; // nothing when it is missing or unusable
        std::vector<std::string> played; // patterns: the original files that the game may read while it is played
    };
    std::optional<Derived> derived;
    std::vector<std::pair<std::string, std::string>> consequences; // file and what its absence means, as in "missing, so there is no sound"
};

struct GameVersion {
    std::string id;          // release id; "unknown" when the executable is not recognised
    std::string label;       // for people
    std::string exe_sha256;
    bool supported = false;  // the executable is that of a known release
};

enum class Error { None, NotFound, NotMedia, WrongGame, Encrypted, NoSpace, ExtractFailed, Cancelled, InvalidData, AlreadyImported, Io, SeveralEditions, EditionNotFound };
enum class MediaKind { Unknown, Installer, Archive, DiscImage, Directory };

// One copy of the game on a medium.
struct Edition {
    std::string id;                          // what import_media() takes: the release id, or "unknown-<start of the program's SHA-256>"
    GameVersion version;
    std::string title;                       // as the setup program names itself
    std::string format;                      // "ZIP 2.0 (deflation), Inno Setup 5.1.7"
    std::vector<std::string> chain;          // where it is: {"download.zip", "disc.iso", "setup.exe"}
    std::vector<std::string> languages;
    std::vector<std::string> saves;          // saved games beside this copy; see with_saves()
    uint64_t required_bytes = 0;             // free space an import needs, with what is unpacked only for the moment
    uint64_t installed_bytes = 0;            // of the finished installation
};

struct MediaInfo {
    std::filesystem::path path;
    uint64_t file_size = 0;
    MediaKind kind = MediaKind::Unknown;     // of the outermost file
    std::vector<Edition> editions;           // with more than one, the user has to choose
    std::vector<std::string> warnings;       // user-readable; the medium is usable all the same
    // Those of the only edition. With several: the title, and the space the largest needs.
    std::vector<std::string> chain;
    std::string format, title;
    GameVersion version;
    std::vector<std::string> languages;
    std::string other_game;                  // title of the sibling the media belongs to
    uint64_t required_bytes = 0;
    std::string error;                       // user-readable; empty when usable
    Error code = Error::None;
};

// required: the game does not start. harmless: the player notices nothing.
struct ValidationIssue { std::string file; enum class Kind { Missing, WrongSize, Damaged, Unreadable } kind; std::string detail; bool required = true, harmless = false; };
struct Validation {
    bool ok = false;                    // every file is as it was
    GameVersion version;
    std::vector<ValidationIssue> issues;
    uint64_t checked_files = 0;
    bool plays_fully() const { return std::ranges::all_of(issues, &ValidationIssue::harmless); }
};

struct Installation {
    std::string id;                    // directory name below Paths::installs(), or a hash of an external path
    std::filesystem::path game_dir;
    GameVersion version;
    bool managed = false;              // imported by us (has a manifest) rather than used in place
    std::string imported_at;           // ISO 8601
};

enum class Stage { Inspect, CheckSpace, Extract, Verify, Commit, Done };
struct Progress { Stage stage; double fraction = 0; std::string current_file; };
using ProgressFn = std::function<void(const Progress&)>;

struct Result { Error error = Error::None; std::string message; std::optional<Installation> installation; std::vector<std::string> saves = {}; /* found beside the imported copy */ explicit operator bool() const { return error == Error::None; } };

class Installer {
public:
    Installer(GameDescription game, Paths paths) : game_(std::move(game)), paths_(std::move(paths)) {}
    const GameDescription& game() const { return game_; }
    const Paths& paths() const { return paths_; }

    // What is this? Opens nested archives and images in a temporary directory below the cache. Never throws.
    MediaInfo inspect(const std::filesystem::path& source, const std::atomic<bool>* cancel = nullptr) const;
    // Copies the game out of a setup program, archive, disc image or directory into <root>/<version id>: everything
    // is written to a locked staging directory beside it, verified, and renamed into place. Blocking; `cancel` is
    // honoured within 0.1 s until the final rename. The source is only read. An existing import is never overwritten:
    // the result is AlreadyImported with `installation` set. `edition` is an Edition::id or its unambiguous ending
    // ("en"); without it a medium with several editions gives SeveralEditions and nothing is written.
    Result import_media(const std::filesystem::path& source, const std::filesystem::path& root /* empty = Paths::installs() */, const ProgressFn&, const std::atomic<bool>& cancel, std::string_view edition = {}) const;
    // Hands `use` a directory with the saved games found beside a copy; it is deleted afterwards.
    Result with_saves(const std::filesystem::path& source, std::string_view edition, const std::function<void(const std::filesystem::path&)>& use, const std::atomic<bool>& cancel) const;
    // Replaces only what validation reports as bad, one atomic rename per file. Other files stay as they are.
    // Takes the installed edition from a medium with several, and refuses a medium without it.
    // Refuses installations that are used in place (managed == false): those are read-only to us.
    Result repair(const Installation&, const std::filesystem::path& source, const ProgressFn&, const std::atomic<bool>& cancel) const;
    // Never writes. Without full_hash only presence, size and readability are checked, and the content of the executable.
    Validation validate(const std::filesystem::path& game_dir, bool full_hash, const ProgressFn& = {}, const std::atomic<bool>* cancel = nullptr) const;
    GameVersion identify(const std::filesystem::path& game_dir) const;
    Installation describe(const std::filesystem::path& game_dir) const;
    std::filesystem::path source_of(const Installation&) const; // the media it was imported from; may be gone
    // Imports (default and custom destinations) and registered directories that are reachable right now.
    std::vector<Installation> list() const;
    std::vector<Installation> detect_external() const;           // Wine, Lutris, Bottles, mounted Windows drives
    std::vector<std::filesystem::path> find_media() const;       // files named like the game in the usual places
    std::vector<std::filesystem::path> optical_discs() const;    // devices of the CD drives with a disc inside, whatever it is
    // Remembers an installation in place, without writing to it; also accepts a directory a few levels above.
    Result register_directory(const std::filesystem::path&) const;
    // An import: deletes the files its record lists, and the directory when nothing else is in it; files that somebody added
    // stay and are named in the message. Refused without a readable record. Used in place: only forgets the directory.
    Result remove(const Installation&) const;
    // Deletes what interrupted imports left behind; true if there was anything. Safe at every start.
    bool remove_stale_staging() const;
private:
    GameDescription game_;
    Paths paths_;
};

// Beside the program, then ../libexec/<app>, then PATH.
std::optional<std::filesystem::path> find_innoextract(const std::string& app);
} // namespace axy::installer
