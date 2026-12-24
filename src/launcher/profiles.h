#pragma once
// Player profiles: directories with the files the original game writes (gameinf.bin, hscore.bin, setup.bin ...).
// No Qt; the game links this too. A profile's practice sessions live beside it in "<name>-practice".
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace airxonix {
struct SaveFile {
    enum class Status {
        Good,
        Short,      // the game would silently replace it with defaults
        OtherGame,  // written by AirXonix, whose files have the same names
        Unchecked,  // no known size; copied as it is
    };
    std::string name;
    uint64_t size = 0;
    Status status = Status::Good;
    bool usable() const { return status == Status::Good || status == Status::Unchecked; }
};
std::vector<SaveFile> read_saves(const std::filesystem::path& dir); // the original game's save files in a directory

struct Profile {
    std::string name;
    std::filesystem::path dir;
    std::vector<SaveFile> files;
    bool has_practice = false;
    std::optional<std::filesystem::file_time_type> last_used;
    bool damaged() const;
};
struct Backup { std::filesystem::path path; std::string profile, time /* "20261223-154210", UTC */, reason; };

struct Score { std::string player; uint32_t points = 0; };
inline constexpr std::array<const char*, 6> kModeNames{"Stroll", "Thicket", "Rainforest", "Park", "Woodlot", "Jungle"};
using HighScores = std::array<std::vector<Score>, kModeNames.size()>; // unused lines are left out
std::optional<HighScores> read_high_scores(const std::filesystem::path& profile_dir);
struct SavedGame { int slot = 0; uint32_t mode = 0, level = 0; int32_t score = 0, lives = 0; };
std::vector<SavedGame> read_saved_games(const std::filesystem::path& profile_dir);

enum class ProfileError { None, BadName, Exists, NotFound, NothingFound, NotABackup, Damaged, Io };
struct ProfileResult {
    ProfileError error = ProfileError::None;
    std::string detail;                  // a path or system message, for people
    std::filesystem::path path;          // the profile or backup that was made
    std::vector<std::string> copied, skipped;
    explicit operator bool() const { return error == ProfileError::None; }
};

class Profiles {
public:
    explicit Profiles(const std::filesystem::path& data) : root_(data / "profiles"), backups_(data / "profile-backups") {}
    const std::filesystem::path& root() const { return root_; }
    const std::filesystem::path& backup_root() const { return backups_; }
    std::filesystem::path directory(std::string_view name) const { return root_ / std::filesystem::path(name); }

    static bool valid_name(std::string_view);
    static std::string practice_name(std::string_view name) { return std::string(name) + "-practice"; }

    std::vector<Profile> list() const;
    ProfileResult create(const std::string& name) const;
    ProfileResult rename(const std::string& from, const std::string& to) const;
    ProfileResult duplicate(const std::string& from, const std::string& to) const;
    ProfileResult remove(const std::string& name) const;            // after a backup, whose path is returned
    // Copies the usable save files of an original installation. An existing profile is backed up first.
    ProfileResult import_original(const std::filesystem::path& source, const std::string& name) const;
    ProfileResult backup(const std::string& name, std::string_view reason = {}) const;
    std::vector<Backup> list_backups() const;                       // newest first
    ProfileResult restore(const std::filesystem::path& backup, const std::string& name) const; // backs up the present state first
    // Puts back the previous version (<file>.bak) of files that are too short to be loaded.
    ProfileResult recover(const std::string& name) const;
private:
    std::filesystem::path root_, backups_;
};

// Directories among and around the given installations that contain original save files, including the copies
// Windows keeps for each user when "Program Files" is not writable.
std::vector<std::filesystem::path> find_original_saves(const std::vector<std::filesystem::path>& game_dirs);
} // namespace airxonix
