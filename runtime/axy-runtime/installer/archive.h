#pragma once
// ZIP, 7z, RAR, CAB, tar and disc images (ISO 9660 as an image or on a CD drive, and raw BIN, IMG and MDF copies with or
// without their CUE or MDS sheet) through libarchive. Nothing is mounted.
// Only regular files are ever read or created; links and devices inside an archive are ignored.
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace axy::installer {
enum class ArchiveError { None, Unrecognised, Damaged, Encrypted, Unsafe, Cancelled, Io };
struct ArchiveEntry { std::string path; uint64_t size = 0; }; // UTF-8, '/' separators, checked to be safe below any directory
struct ArchiveList {
    std::string format;
    bool disc_image = false;
    uint64_t declared_size = 0, actual_size = 0; // of a disc's file system; actual < declared: the end is missing
    std::vector<ArchiveEntry> entries;           // with code == Damaged: what could be read before the damage
    ArchiveError code = ArchiveError::None;
    std::string error;
    explicit operator bool() const { return code == ArchiveError::None; }
};
ArchiveList list_archive(const std::filesystem::path&, const std::atomic<bool>* cancel = nullptr);

// Reads the only file whose name (without directories) is wanted into memory, never to disk. Nothing when there are several.
std::optional<std::string> read_archive_text(const std::filesystem::path&, const std::function<bool(std::string_view name)>& wanted, size_t limit);

struct ArchiveResult { ArchiveError code = ArchiveError::None; std::string error; std::string entry = {}; /* that could not be read */ explicit operator bool() const { return code == ArchiveError::None; } };
// `target` returns where an entry goes, or nothing to skip it. Parent directories are created.
// Entries before a damaged one are complete; the damaged one is not left behind.
ArchiveResult extract_archive(const std::filesystem::path&, const std::function<std::optional<std::filesystem::path>(const ArchiveEntry&)>& target,
                              const std::function<void(uint64_t bytes, const std::string& path)>& progress = {}, const std::atomic<bool>* cancel = nullptr);

struct ZipItem { std::string name; std::filesystem::path source; };
// Written beside `target` and renamed when complete.
ArchiveResult write_zip(const std::filesystem::path& target, const std::vector<ZipItem>&);
} // namespace axy::installer
