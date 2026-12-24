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

// One table line per score, all in the second group; names fill 16 bytes with dots, as in the game.
inline std::string high_scores(std::initializer_list<std::pair<std::string_view, uint32_t>> scores) {
    std::string b(0x640, '\0');
    for (size_t table = 0; table < 8; ++table) b.replace(table * 200, 160, std::string(160, '.'));
    size_t line = 0;
    for (const auto& [name, points] : scores) {
        std::string field(name);
        field.resize(16, '.');
        b.replace(200 + line * 16, 16, field);
        poke(b, 200 + 160 + line * 4, points);
        ++line;
    }
    return b;
}
inline std::string game_info(uint32_t level, char fill = '\0') {
    std::string b(0x11C, '\0');
    b[0] = fill;
    const uint32_t slot[] = {1, 3, level, 4200, 5, 4}; // slot 2: fourth group
    std::memcpy(b.data() + 0x28 + 24, slot, sizeof slot);
    return b;
}
// A program file with nothing but a level table: group names as given, 7 levels in the first group, 15 in the others.
inline std::string program_with_groups(std::initializer_list<std::string_view> names) {
    constexpr uint32_t kResources = 0x2000, kFileOffset = 0x400, kTable = 0x100;
    std::string b(kFileOffset + kTable + 7332, '\0');
    b.replace(0, 2, "MZ");
    poke(b, 0x3C, uint32_t(0x80));
    b.replace(0x80, 2, "PE");
    poke(b, 0x84, uint16_t(0x14C));                 // x86
    poke(b, 0x86, uint16_t(1));                     // sections
    poke(b, 0x94, uint16_t(0xE0));                  // size of the optional header
    poke(b, 0x98, uint16_t(0x10B));                 // 32 bits
    poke(b, 0x98 + 92, uint32_t(16));               // data directories
    poke(b, 0x98 + 96 + 16, kResources);
    poke(b, 0x98 + 96 + 20, uint32_t(b.size() - kFileOffset));
    const uint32_t section = 0x98 + 0xE0;
    poke(b, section + 8, uint32_t(b.size() - kFileOffset));
    poke(b, section + 12, kResources);
    poke(b, section + 16, uint32_t(b.size() - kFileOffset));
    poke(b, section + 20, kFileOffset);
    const auto directory = [&](uint32_t at, uint16_t named, uint32_t name, uint32_t target) {
        poke(b, kFileOffset + at + (named ? 12 : 14), uint16_t(1));
        poke(b, kFileOffset + at + 16, name);
        poke(b, kFileOffset + at + 20, target);
    };
    const auto text = [&](uint32_t at, std::string_view s) {
        poke(b, kFileOffset + at, uint16_t(s.size()));
        for (size_t i = 0; i < s.size(); ++i) poke(b, kFileOffset + at + 2 + i * 2, uint16_t(s[i]));
    };
    directory(0x00, 1, 0x80000080, 0x80000020);
    directory(0x20, 1, 0x80000090, 0x80000040);
    directory(0x40, 0, 1033, 0x60);
    poke(b, kFileOffset + 0x60, kResources + kTable);
    poke(b, kFileOffset + 0x64, uint32_t(7332));
    text(0x80, "BIN");
    text(0x90, "SOUNDINF");
    const uint32_t table = kFileOffset + kTable;
    poke(b, table, uint32_t(names.size()));
    uint32_t i = 0;
    for (const auto name : names) {
        std::string field(name);
        field.resize(11, ' ');
        b.replace(table + 4 + i * 12, 11, field);
        poke(b, table + 0x64 + i * 4, i ? 15u : 7u);
        ++i;
    }
    return b;
}
} // namespace airxonix::test
