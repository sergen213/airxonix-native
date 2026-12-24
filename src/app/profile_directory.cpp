#include "app/profile_directory.h"
#include <fstream>
#include <iterator>
#include "core/atomic_file.h"
#include "core/paths.h"

namespace fs = std::filesystem;
namespace airxonix {
std::optional<std::string> read_file(const fs::path& file) {
    std::error_code ec;
    if (!fs::is_regular_file(file, ec)) return std::nullopt;
    std::ifstream in(file, std::ios::binary);
    if (!in) return std::nullopt;
    return std::string(std::istreambuf_iterator<char>(in), {});
}

std::optional<std::string> ProfileDirectory::read(const char* name) {
    const auto file = axy::resolve_nocase(directory_, name);        // a profile taken over from Windows may be spelled differently
    return file ? read_file(*file) : std::nullopt;
}

void ProfileDirectory::write(const char* name, std::string_view contents) {
    const auto existing = axy::resolve_nocase(directory_, name);
    const fs::path file = existing.value_or(directory_ / name);
    if (existing) {
        const auto before = read_file(file);
        if (before == contents) return;
        if (before) axy::write_file_atomic(file.string() + ".bak", *before);
    }
    if (!axy::write_file_atomic(file, contents)) complain_("The file could not be saved: " + file.filename().string() + ". The version before was kept.");
}
} // namespace airxonix
