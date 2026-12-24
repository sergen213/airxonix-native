// Inno Setup programs, read and unpacked with innoextract.
#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <format>
#include <unistd.h>
#include "installer/internal.h"

namespace axy::installer {
namespace detail {
namespace {
std::string read_head(const fs::path& p, size_t limit) {
    std::string out;
    const int fd = ::open(p.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return out;
    out.resize(limit);
    size_t got = 0;
    for (ssize_t n; got < limit && (n = ::read(fd, out.data() + got, limit - got)) > 0;) got += size_t(n);
    ::close(fd);
    out.resize(got);
    return out;
}

// Inno Setup 5.1.5+ keeps this table in a resource of the setup stub: 12 bytes of magic, then u32 revision and
// u32 total size of the program.
constexpr std::string_view kLoaderMagic("rDlPtS\xCD\xE6\xD7\x7B\x0B\x2A", 12);
std::optional<uint32_t> loader_total_size(std::string_view head) {
    const size_t at = head.find(kLoaderMagic);
    if (at == head.npos || head.size() - at < 44) return std::nullopt;
    uint32_t revision, total;
    std::memcpy(&revision, head.data() + at + 12, 4);
    std::memcpy(&total, head.data() + at + 16, 4);
    return revision == 1 ? std::optional(total) : std::nullopt;
}

std::string between_quotes(std::string_view line) {
    const size_t a = line.find('"'), b = line.rfind('"');
    return a == line.npos || b <= a ? std::string() : std::string(line.substr(a + 1, b - a - 1));
}
} // namespace

bool looks_like_inno(const fs::path& p) {
    const std::string head = read_head(p, 4u << 20);
    return head.starts_with("MZ") && (head.contains(kLoaderMagic) || head.contains("Inno Setup") || std::string_view(head).substr(0, 0x40).contains("Inno"));
}

SetupInfo read_setup(const GameDescription& game, const fs::path& setup, const std::atomic<bool>* cancel) {
    SetupInfo out;
    const auto fail = [&](Error code, std::string text) -> SetupInfo& { out.code = code; out.error = std::move(text); return out; };
    const std::string name = setup.filename().string(), head = read_head(setup, 4u << 20);
    if (head.empty()) return fail(Error::Io, std::format("\"{}\" cannot be read. Check the file permissions.", name));
    const auto total = loader_total_size(head);
    std::error_code ec;
    if (const uint64_t size = fs::file_size(setup, ec); total && size < *total) {
        out.is_inno = true;
        return fail(Error::InvalidData, std::format("The setup program is incomplete: {} of {} bytes are there. Copy or download it again.", size, *total));
    }

    const auto tool = find_innoextract(game.app);
    if (!tool) return fail(Error::Io, "innoextract was not found. It is part of the AppImage; otherwise install your distribution's \"innoextract\" package.");
    std::string first_error;
    bool in_languages = false;
    const auto header = run_child(*tool, {"--info", "--color=0", "--progress=0", setup.string()}, [&](std::string_view line, bool is_stderr) {
        if (is_stderr) { if (first_error.empty()) first_error = line; return; }
        constexpr std::string_view kVersion = " - setup data version ";
        if (const size_t v = line.rfind(kVersion); line.starts_with("Inspecting ") && v != line.npos) {
            out.is_inno = true;
            out.title = between_quotes(line.substr(0, v));
            out.inno_version = line.substr(v + kVersion.size());
        } else if (line == "Languages:") in_languages = true;
        else if (in_languages && line.starts_with(" - ")) { // "default: English"
            const size_t colon = line.find(": ");
            out.languages.emplace_back(line.substr(colon == line.npos ? 3 : colon + 2));
        } else in_languages = false;
    }, cancel);
    if (header.cancelled) return fail(Error::Cancelled, "Cancelled.");
    if (!header.started) return fail(Error::Io, std::format("innoextract could not be started: {}", header.error));
    if (!out.is_inno || header.exit_code != 0) {
        if (total || first_error.contains("setup data version") || first_error.contains("setup headers")) {
            out.is_inno = true;
            return fail(Error::InvalidData, std::format("\"{}\" is damaged or was made with an Inno Setup version that innoextract does not support.", name));
        }
        return fail(Error::NotMedia, std::format("\"{}\" is not an Inno Setup program.", name));
    }

    const auto listing = run_child(*tool, {"--list", "--list-sizes", "--silent", "--color=0", "--progress=0", setup.string()}, [&](std::string_view line, bool is_stderr) {
        FileEntry e;
        const auto [p, err] = std::from_chars(line.data(), line.data() + line.size(), e.size);
        if (is_stderr || err != std::errc{} || p == line.data() + line.size() || *p != ' ') return;
        e.path = std::string(p + 1, line.data() + line.size());
        out.files.push_back(std::move(e));
    }, cancel);
    if (listing.cancelled) return fail(Error::Cancelled, "Cancelled.");
    if (listing.exit_code != 0) return fail(Error::InvalidData, std::format("The file list of \"{}\" cannot be read; it is probably damaged.", name));
    return out;
}

MaybeFailure extract_setup(const GameDescription& game, const fs::path& setup, const fs::path& into, int lock_fd, const LogFn& log, const ProgressFn& progress, const std::atomic<bool>* cancel, std::string_view only) {
    const auto tool = find_innoextract(game.app);
    if (!tool) return Failure{Error::Io, "innoextract was not found."};
    log(std::format("running {}", tool->string()));
    Progress state{Stage::Extract, 0, {}};
    std::string reason, first_error;
    // --extract with --test stops at the first checksum error instead of only warning about it.
    std::vector<std::string> arguments{"--extract", "--test", "--color=0", "--progress=1", "--output-dir", into.string()};
    if (!only.empty()) arguments.insert(arguments.end(), {"--include", "/" + std::string(only)}); // the slash anchors it at the top
    arguments.push_back(setup.string());
    const auto child = run_child(*tool, arguments, [&](std::string_view text, bool is_stderr) {
        const auto parsed = parse_extract_line(text);
        if (parsed.fraction || !parsed.file.empty()) {
            if (parsed.fraction) state.fraction = std::max(state.fraction, *parsed.fraction);
            if (!parsed.file.empty()) state.current_file = parsed.file;
            if (progress) progress(state);
            return;
        }
        if (text.starts_with("\x1b[K")) text.remove_prefix(3);
        if (text.empty()) return;
        log(std::format("innoextract: {}", text));
        constexpr std::string_view kReason = "error reason: ";
        if (const size_t at = text.find(kReason); at != text.npos && reason.empty()) reason = text.substr(at + kReason.size());
        if (is_stderr && first_error.empty()) first_error = text;
    }, cancel, lock_fd);

    if (child.cancelled || (cancel && *cancel)) return cancelled();
    if (!child.started) return Failure{Error::ExtractFailed, std::format("innoextract could not be started: {}", child.error)};
    if (child.exit_code == 0) return std::nullopt;
    log(std::format("innoextract failed with exit code {} {}", child.exit_code, child.error));
    if (reason.contains("could not open slice")) return Failure{Error::ExtractFailed, std::format("The setup program has more parts. Put {} next to it and try again.", between_quotes(reason).empty() ? "the .bin files" : "\"" + between_quotes(reason) + "\"")};
    if (free_bytes(into) < (1u << 20)) return Failure{Error::NoSpace, "The disk is full."};
    if (reason.empty()) reason = !first_error.empty() ? first_error : !child.error.empty() ? child.error : std::format("exit code {}", child.exit_code);
    return Failure{Error::ExtractFailed, std::format("The setup program could not be unpacked; it is probably damaged. ({})", reason)};
}

ExtractLine parse_extract_line(std::string_view line) {
    ExtractLine out;
    constexpr std::string_view kClear = "\x1b[K";
    while (line.starts_with(kClear)) line.remove_prefix(kClear.size());
    if (line.starts_with(" - \"")) {
        const size_t end = line.rfind('"');
        if (end > 4) out.file = line.substr(4, end - 4);
    } else if (line.starts_with('[')) {
        const size_t pct = line.find('%'), open = line.rfind(']', pct);
        if (pct != line.npos && open != line.npos) {
            // strtod would honour a decimal comma from the locale.
            double value = 0;
            const auto text = line.substr(open + 1, pct - open - 1);
            const size_t start = text.find_first_not_of(' ');
            if (start != text.npos && std::from_chars(text.data() + start, text.data() + text.size(), value).ec == std::errc{})
                out.fraction = std::clamp(value / 100.0, 0.0, 1.0);
        }
    }
    return out;
}
} // namespace detail

std::optional<std::filesystem::path> find_innoextract(const std::string& app) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path here = fs::read_symlink("/proc/self/exe", ec).parent_path();
    std::vector<fs::path> candidates;
    if (!ec) candidates = {here / "innoextract", here / "../libexec" / app / "innoextract"};
    const char* path = std::getenv("PATH");
    for (std::string_view rest = path ? path : ""; !rest.empty();) {
        const size_t e = std::min(rest.find(':'), rest.size());
        if (e > 0) candidates.push_back(fs::path(rest.substr(0, e)) / "innoextract");
        rest.remove_prefix(std::min(e + 1, rest.size()));
    }
    for (const auto& c : candidates)
        if (fs::is_regular_file(c, ec) && ::access(c.c_str(), X_OK) == 0) return c.lexically_normal();
    return std::nullopt;
}
} // namespace axy::installer
