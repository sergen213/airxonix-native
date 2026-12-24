#include "installer/archive.h"
#include <algorithm>
#include <archive.h>
#include <archive_entry.h>
#include <cerrno>
#include <charconv>
#include <cstring>
#include <fcntl.h>
#include <format>
#include <fstream>
#include <locale.h>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>
#include "core/paths.h"
#include "installer/internal.h"

namespace axy::installer {
namespace {
namespace fs = std::filesystem;
using namespace detail;

// libarchive converts names through the thread's locale; without UTF-8 it fails on 7z and Joliet names.
class Utf8Locale {
public:
    Utf8Locale() : locale_(::newlocale(LC_CTYPE_MASK, "C.UTF-8", nullptr)) { if (locale_) previous_ = ::uselocale(locale_); }
    ~Utf8Locale() { if (locale_) { ::uselocale(previous_); ::freelocale(locale_); } }
    Utf8Locale(const Utf8Locale&) = delete;
    Utf8Locale& operator=(const Utf8Locale&) = delete;
private:
    locale_t locale_, previous_ = nullptr;
};

constexpr uint64_t kUserData = 2048;

// Where the 2048 data bytes of each sector are in a file or on a device.
struct SectorLayout {
    uint64_t first = 0;     // byte offset of the data track
    uint32_t stride = 2048; // 2352 in a raw copy; 2368 or 2448 with subchannels; 2336 without sync and header
    uint32_t data = 0;      // 16 in mode 1, 24 in mode 2 form 1
};

// Presents them as one plain ISO image.
struct SectorReader {
    int fd = -1;
    SectorLayout layout;
    uint64_t sectors = 0, position = 0; // whole sectors; byte in the ISO
    std::vector<uint8_t> raw, out;
    ~SectorReader() { if (fd >= 0) ::close(fd); }

    uint64_t size() const { return sectors * kUserData; }
    ssize_t read(const void** buffer) {
        constexpr uint64_t kBatch = 32;
        const uint64_t sector = position / kUserData, skip = position % kUserData;
        *buffer = nullptr;
        if (sector >= sectors) return 0;
        const uint64_t count = std::min(kBatch, sectors - sector);
        raw.resize(kBatch * layout.stride);
        out.resize(kBatch * kUserData);
        const auto at = off_t(layout.first + sector * layout.stride);
        ssize_t n = ::pread(fd, raw.data(), count * layout.stride, at);
        // The last sectors of a written CD are often unreadable; they must not spoil the ones before them.
        if (n < 0 && count > 1) n = ::pread(fd, raw.data(), layout.stride, at);
        if (n < 0) return -1;
        const uint64_t got = uint64_t(n) / layout.stride;
        for (uint64_t i = 0; i < got; ++i) std::memcpy(out.data() + i * kUserData, raw.data() + i * layout.stride + layout.data, kUserData);
        if (got == 0) return 0;
        position = (sector + got) * kUserData;
        *buffer = out.data() + skip;
        return ssize_t(got * kUserData - skip);
    }
    int64_t seek(int64_t offset, int whence) {
        const auto end = int64_t(size()), base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? int64_t(position) : end;
        position = uint64_t(std::clamp<int64_t>(base + offset, 0, end));
        return int64_t(position);
    }
};

bool has_sync(int fd, uint64_t at, uint8_t (&head)[16]) {
    static constexpr uint8_t kSync[12] = {0, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 0};
    return ::pread(fd, head, sizeof head, off_t(at)) == ssize_t(sizeof head) && std::memcmp(head, kSync, sizeof kSync) == 0;
}

// Size in bytes that the ISO 9660 volume descriptor states; 0 when it is not there.
uint64_t volume_size(int fd, const SectorLayout& layout) {
    uint8_t d[84];
    if (::pread(fd, d, sizeof d, off_t(layout.first + 16ull * layout.stride + layout.data)) != ssize_t(sizeof d) || std::memcmp(d, "\1CD001", 6) != 0) return 0;
    uint32_t sectors;
    std::memcpy(&sectors, d + 80, sizeof sectors);
    return sectors * kUserData;
}

// Raw copies are recognised by the sync pattern at the start of each sector, everything else is read as it is.
SectorLayout detect_sectors(int fd, SectorLayout stated) {
    uint8_t head[16];
    if (!has_sync(fd, stated.first, head)) return stated;
    SectorLayout out{stated.first, 2352, head[15] == 2 ? 24u : 16u};
    uint8_t next[16];
    for (const uint32_t stride : {2352u, 2448u, 2368u}) if (has_sync(fd, out.first + stride, next)) { out.stride = stride; break; }
    // Some programs keep the two seconds of silence before the first track.
    SectorLayout later = out;
    later.first += 150ull * out.stride;
    return !volume_size(fd, out) && volume_size(fd, later) ? later : out;
}

struct CueTrack { fs::path file; SectorLayout sectors; };
// The first data track of a CUE sheet.
std::optional<CueTrack> read_cue(const fs::path& cue) {
    std::ifstream in(cue);
    std::string line;
    fs::path file;
    bool data = false;
    SectorLayout sectors;
    while (std::getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        const std::string lower = ascii_lower(line);
        const size_t word = lower.find_first_not_of(" \t\xEF\xBB\xBF");
        if (word == lower.npos) continue;
        const std::string_view command = std::string_view(lower).substr(word);
        if (command.starts_with("file ")) {
            const size_t a = line.find('"'), b = line.rfind('"');
            const std::string name = a != line.npos && b > a ? line.substr(a + 1, b - a - 1) : line.substr(word + 5, line.rfind(' ') - word - 5);
            const auto found = resolve_nocase(cue.parent_path(), name.substr(name.find_last_of("/\\") + 1));
            if (!found) return std::nullopt;
            file = *found;
        } else if (command.starts_with("track ")) {
            const bool mode2 = command.contains("mode2/");
            data = mode2 || command.contains("mode1/");
            if (command.contains("/2352")) sectors = {0, 2352, mode2 ? 24u : 16u};
            else if (command.contains("/2336")) sectors = {0, 2336, 8};
            else sectors = {};
        } else if (data && command.starts_with("index 01 ")) {
            const std::string_view time = command.substr(9);
            unsigned m = 0, s = 0, f = 0;
            const auto number = [&](size_t at, unsigned& out) { return at + 2 <= time.size() && std::from_chars(time.data() + at, time.data() + at + 2, out).ec == std::errc{}; };
            if (file.empty() || !number(0, m) || !number(3, s) || !number(6, f)) return std::nullopt;
            sectors.first = ((m * 60ull + s) * 75 + f) * sectors.stride;
            return CueTrack{file, sectors};
        }
    }
    return std::nullopt;
}

struct ReadFree { void operator()(archive* a) const { archive_read_free(a); } };
using Reader = std::unique_ptr<archive, ReadFree>;

struct Opened {
    std::unique_ptr<SectorReader> image; // outlives the reader, which calls into it
    Reader reader;
    uint64_t declared_size = 0, actual_size = 0;
    ArchiveError code = ArchiveError::None;
    std::string error;
};

Opened open(const fs::path& path) {
    Opened out;
    const auto fail = [&](ArchiveError code, std::string text) -> Opened&& { out.code = code; out.error = std::move(text); return std::move(out); };
    out.reader.reset(archive_read_new());
    archive* a = out.reader.get();
    if (!a) throw std::bad_alloc();
    archive_read_support_filter_all(a);
    for (const auto support : {archive_read_support_format_zip, archive_read_support_format_7zip, archive_read_support_format_rar, archive_read_support_format_rar5,
                               archive_read_support_format_cab, archive_read_support_format_tar, archive_read_support_format_iso9660}) support(a);

    fs::path file = path;
    SectorLayout stated;
    const std::string extension = ascii_lower(path.extension().native());
    if (extension == ".cue") {
        const auto track = read_cue(path);
        if (!track) return fail(ArchiveError::Damaged, std::format("\"{}\" does not lead to a data track; the .bin file must be beside it.", path.filename().string()));
        file = track->file;
        stated = track->sectors;
    } else if (extension == ".mds") {
        const auto image = resolve_nocase(path.parent_path(), path.stem().string() + ".mdf");
        if (!image) return fail(ArchiveError::Damaged, std::format("\"{}\" only describes a disc; the .mdf file must be beside it.", path.filename().string()));
        file = *image;
    }
    auto image = std::make_unique<SectorReader>();
    image->fd = ::open(file.c_str(), O_RDONLY | O_CLOEXEC);
    if (image->fd < 0) return fail(ArchiveError::Io, std::format("\"{}\" cannot be read: {}.", file.filename().string(), std::strerror(errno)));
    struct stat st{};
    ::fstat(image->fd, &st);
    const auto size = uint64_t(std::max<off_t>(0, ::lseek(image->fd, 0, SEEK_END))); // st_size is 0 for a drive
    image->layout = detect_sectors(image->fd, stated);
    const auto [first, stride, data] = image->layout;
    image->sectors = size > first ? (size - first) / stride : 0;
    if ((out.declared_size = volume_size(image->fd, image->layout))) out.actual_size = image->size();
    if (S_ISBLK(st.st_mode) || first || stride != kUserData) {
        out.image = std::move(image);
        archive_read_set_callback_data(a, out.image.get());
        archive_read_set_read_callback(a, [](archive*, void* self, const void** buffer) -> la_ssize_t { return static_cast<SectorReader*>(self)->read(buffer); });
        archive_read_set_seek_callback(a, [](archive*, void* self, la_int64_t offset, int whence) -> la_int64_t { return static_cast<SectorReader*>(self)->seek(offset, whence); });
        archive_read_set_skip_callback(a, [](archive*, void* self, la_int64_t n) -> la_int64_t {
            auto* i = static_cast<SectorReader*>(self);
            const auto before = int64_t(i->position);
            return i->seek(n, SEEK_CUR) - before;
        });
        if (archive_read_open1(a) == ARCHIVE_OK) return out;
    } else if (archive_read_open_filename(a, file.c_str(), 1u << 16) == ARCHIVE_OK) return out;
    return fail(ArchiveError::Unrecognised, std::format("\"{}\" is not an archive or disc image this program can read.", path.filename().string()));
}

std::string entry_name(archive_entry* entry) {
    const char* raw = archive_entry_pathname_utf8(entry);
    if (!raw) raw = archive_entry_pathname(entry);
    std::string name = raw ? raw : "";
    if (!valid_utf8(name)) { // an old code page; the ASCII part, which is all that matters, survives
        std::string fixed;
        for (const char c : name) {
            const auto b = uint8_t(c);
            if (b < 0x80) fixed += c;
            else { fixed += char(0xC0 | b >> 6); fixed += char(0x80 | (b & 0x3F)); }
        }
        name = std::move(fixed);
    }
    std::ranges::replace(name, '\\', '/');
    while (name.starts_with("./")) name.erase(0, 2);
    return name;
}

ArchiveResult read_error(archive* a) {
    if (archive_read_has_encrypted_entries(a) > 0) return {ArchiveError::Encrypted, "The archive is protected with a password. Unpack it first, then choose the unpacked files."};
    const char* text = archive_error_string(a);
    return {ArchiveError::Damaged, std::format("The archive is damaged or uses an unknown method ({}).", text ? text : "no details")};
}

// Calls f for every regular file; f returns an error to stop.
template <class F> ArchiveResult each_file(archive* a, const std::atomic<bool>* cancel, F&& f) {
    archive_entry* entry = nullptr;
    for (;;) {
        if (cancel && *cancel) return {ArchiveError::Cancelled, "Cancelled."};
        const int rc = archive_read_next_header(a, &entry);
        if (rc == ARCHIVE_EOF) return {};
        if (rc < ARCHIVE_WARN) return read_error(a);
        if (archive_entry_filetype(entry) != AE_IFREG || archive_entry_hardlink(entry) || archive_entry_symlink(entry)) continue;
        ArchiveEntry e{entry_name(entry), uint64_t(std::max<la_int64_t>(0, archive_entry_size(entry)))};
        if (!is_safe_relative(e.path)) return {ArchiveError::Unsafe, std::format("The archive contains an unsafe file name: \"{}\".", e.path)};
        if (auto r = f(e, archive_entry_is_data_encrypted(entry) > 0); !r) return r;
    }
}
} // namespace

ArchiveList list_archive(const fs::path& path, const std::atomic<bool>* cancel) {
    const Utf8Locale locale;
    ArchiveList out;
    auto opened = open(path);
    if (opened.code != ArchiveError::None) { out.code = opened.code; out.error = std::move(opened.error); return out; }
    archive* a = opened.reader.get();
    const auto r = each_file(a, cancel, [&](const ArchiveEntry& e, bool) -> ArchiveResult { out.entries.push_back(e); return {}; });
    if (const char* name = archive_format_name(a)) out.format = name;
    out.disc_image = (archive_format(a) & ARCHIVE_FORMAT_BASE_MASK) == ARCHIVE_FORMAT_ISO9660;
    if (opened.image && opened.image->layout.stride != kUserData) out.format += ", raw CD sectors";
    if (out.disc_image) { out.declared_size = opened.declared_size; out.actual_size = opened.actual_size; }
    out.code = r.code;
    out.error = r.error;
    if (out.code == ArchiveError::Damaged && out.entries.empty() && out.format.empty()) out.code = ArchiveError::Unrecognised;
    return out;
}

std::optional<std::string> read_archive_text(const fs::path& path, const std::function<bool(std::string_view)>& wanted, size_t limit) {
    const Utf8Locale locale;
    auto opened = open(path);
    if (opened.code != ArchiveError::None) return std::nullopt;
    archive* a = opened.reader.get();
    std::optional<std::string> text;
    const auto result = each_file(a, nullptr, [&](const ArchiveEntry& e, bool encrypted) -> ArchiveResult {
        const auto name = std::string_view(e.path).substr(e.path.find_last_of('/') + 1);
        if (!wanted(name)) return {};
        if (text || encrypted || e.size > limit) return {ArchiveError::Unsafe, {}};
        text.emplace();
        char buffer[1024];
        for (;;) {
            const auto n = archive_read_data(a, buffer, sizeof buffer);
            if (n == 0) return {};
            if (n < 0 || size_t(n) > limit - text->size()) return {ArchiveError::Damaged, {}};
            text->append(buffer, size_t(n));
        }
    });
    if (!result) return std::nullopt;
    return text;
}

ArchiveResult extract_archive(const fs::path& path, const std::function<std::optional<fs::path>(const ArchiveEntry&)>& target, const std::function<void(uint64_t, const std::string&)>& progress, const std::atomic<bool>* cancel) {
    const Utf8Locale locale;
    auto opened = open(path);
    if (opened.code != ArchiveError::None) return {opened.code, std::move(opened.error)};
    archive* a = opened.reader.get();
    std::vector<char> buffer(1u << 18);
    return each_file(a, cancel, [&](const ArchiveEntry& e, bool encrypted) -> ArchiveResult {
        const auto to = target(e);
        if (!to) return {};
        if (encrypted) return {ArchiveError::Encrypted, "The archive is protected with a password. Unpack it first, then choose the unpacked files.", e.path};
        std::error_code ec;
        fs::create_directories(to->parent_path(), ec);
        const int fd = ::open(to->c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0644);
        const auto io_error = [&] { return ArchiveResult{ArchiveError::Io, std::format("\"{}\" could not be written: {}.", to->string(), std::strerror(errno))}; };
        if (fd < 0) return io_error();
        ArchiveResult result;
        for (;;) {
            if (cancel && *cancel) { result = {ArchiveError::Cancelled, "Cancelled."}; break; }
            const la_ssize_t n = archive_read_data(a, buffer.data(), buffer.size());
            if (n == 0) break;
            if (n < 0) { result = read_error(a); break; }
            la_ssize_t done = 0;
            for (ssize_t w; done < n; done += w)
                if ((w = ::write(fd, buffer.data() + done, size_t(n - done))) < 0) { if (errno == EINTR) { w = 0; continue; } result = io_error(); break; }
            if (!result) break;
            if (progress) progress(uint64_t(n), e.path);
        }
        if (::close(fd) != 0 && result) result = io_error();
        if (!result) {
            ::unlink(to->c_str());
            result.entry = e.path;
        }
        return result;
    });
}

ArchiveResult write_zip(const fs::path& target, const std::vector<ZipItem>& items) {
    const Utf8Locale locale;
    std::error_code ec;
    fs::create_directories(target.parent_path(), ec);
    std::string temporary = target.string() + ".XXXXXX";
    const int fd = ::mkostemp(temporary.data(), O_CLOEXEC);
    if (fd < 0) return {ArchiveError::Io, std::format("\"{}\" cannot be written: {}.", target.string(), std::strerror(errno))};
    ArchiveResult result;
    {
        struct WriteFree { void operator()(archive* a) const { archive_write_free(a); } };
        const std::unique_ptr<archive, WriteFree> writer(archive_write_new());
        archive* a = writer.get();
        const auto failed = [&] { const char* text = archive_error_string(a); return ArchiveResult{ArchiveError::Io, std::format("\"{}\" cannot be written: {}.", target.string(), text ? text : "unknown error")}; };
        if (archive_write_set_format_zip(a) != ARCHIVE_OK || archive_write_open_fd(a, fd) != ARCHIVE_OK) result = failed();
        for (size_t i = 0; result && i < items.size(); ++i) {
            std::ifstream in(items[i].source, std::ios::binary);
            const std::string data{std::istreambuf_iterator<char>(in), {}};
            if (!in) { result = {ArchiveError::Io, std::format("\"{}\" cannot be read.", items[i].source.string())}; break; }
            struct stat st{};
            ::stat(items[i].source.c_str(), &st);
            struct EntryFree { void operator()(archive_entry* e) const { archive_entry_free(e); } };
            const std::unique_ptr<archive_entry, EntryFree> entry(archive_entry_new());
            archive_entry_set_pathname_utf8(entry.get(), items[i].name.c_str());
            archive_entry_set_size(entry.get(), la_int64_t(data.size()));
            archive_entry_set_filetype(entry.get(), AE_IFREG);
            archive_entry_set_perm(entry.get(), 0644);
            archive_entry_set_mtime(entry.get(), st.st_mtime, 0);
            if (archive_write_header(a, entry.get()) != ARCHIVE_OK || archive_write_data(a, data.data(), data.size()) != la_ssize_t(data.size())) result = failed();
        }
        if (result && archive_write_close(a) != ARCHIVE_OK) result = failed();
    }
    if (result && ::fsync(fd) != 0) result = {ArchiveError::Io, std::strerror(errno)};
    ::close(fd);
    if (result && ::rename(temporary.c_str(), target.c_str()) != 0) result = {ArchiveError::Io, std::format("\"{}\" cannot be written: {}.", target.string(), std::strerror(errno))};
    if (!result) ::unlink(temporary.c_str());
    return result;
}
} // namespace axy::installer
