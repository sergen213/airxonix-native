#pragma once
// Synthetic save files and a temporary directory.
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <unistd.h>

namespace airxonix::test {
namespace fs = std::filesystem;

struct TempDir {
    fs::path path;
    TempDir() { std::string name = (fs::temp_directory_path() / "axy launcher ğ XXXXXX").string(); path = mkdtemp(name.data()); }
    ~TempDir() { std::error_code ec; fs::remove_all(path, ec); }
};
inline void put(const fs::path& p, std::string_view text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}
inline std::string slurp(const fs::path& p) { std::ifstream in(p, std::ios::binary); return {std::istreambuf_iterator<char>(in), {}}; }

template <class T> void poke(std::string& s, size_t at, T v) { std::memcpy(s.data() + at, &v, sizeof v); }

// One table line per score, all in mode 1; names fill 16 bytes with dots when unused, as in the game.
inline std::string high_scores(std::initializer_list<std::pair<std::string_view, uint32_t>> scores) {
    std::string b(0x640, '\0');
    for (size_t table = 0; table < 8; ++table) b.replace(table * 200, 160, std::string(160, '.'));
    size_t line = 0;
    for (const auto& [name, points] : scores) {
        std::string field(name);
        field.resize(16, '\0');
        b.replace(200 + line * 16, 16, field);
        poke(b, 200 + 160 + line * 4, points);
        ++line;
    }
    return b;
}
inline std::string game_info(uint32_t level, char fill = '\0') {
    std::string b(0x170, '\0');
    b[0] = fill;
    const uint32_t slot[] = {1, 3, level, 4200, 5, 0, 0, 0}; // slot 2: mode Park
    std::memcpy(b.data() + 0x20 + 32, slot, sizeof slot);
    return b;
}
} // namespace airxonix::test
