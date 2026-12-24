#pragma once
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <iterator>
#include <map>
#include <string>
#include <unistd.h>
#include "core/paths.h"

namespace fs = std::filesystem;
using Files = std::map<std::string, std::string>;

inline void put(const fs::path& p, std::string_view s) { fs::create_directories(p.parent_path()); std::ofstream(p, std::ios::binary) << s; }
inline std::string get(const fs::path& p) { std::ifstream in(p, std::ios::binary); return {std::istreambuf_iterator<char>(in), {}}; }
inline size_t count(const fs::path& p) { std::error_code ec; return size_t(std::distance(fs::directory_iterator(p, ec), {})); }

// The smallest 32-bit program the importer takes for complete; `content` makes it different from others.
inline std::string program(std::string_view content) {
    std::string p(0x200, '\0');
    const auto put16 = [&](size_t at, unsigned v) { p[at] = char(v); p[at + 1] = char(v >> 8); };
    p.replace(0, 2, "MZ");
    put16(0x3C, 0x40);
    p.replace(0x40, 2, "PE");
    put16(0x44, 0x14C);
    put16(0x46, 1);                                              // one section, no optional header
    put16(0x58 + 16, unsigned(content.size()));
    put16(0x58 + 20, 0x200);
    return p + std::string(content);
}

// A "setup program" for fake_innoextract.sh; copies of it work anywhere. `directives` run before the files, `after` behind them.
inline void make_setup(const fs::path& at, const Files& files, const std::string& title, const std::string& directives = "", const std::string& after = "", const std::string& tail = "") {
    std::string text = "MZ Inno FAKE\n" + title + "\npayload " + at.string() + ".payload\n" + directives;
    for (const auto& [name, content] : files) {
        text += "file " + std::to_string(content.size()) + " " + name + "\n";
        if (!name.contains("..")) put(at.string() + ".payload/" + name, content);
    }
    put(at, text + after + "end\n" + tail);
}

// A temporary home with spaces and non-ASCII letters, the fake innoextract first in PATH, and its own XDG tree.
class TempHome : public testing::Test {
protected:
    explicit TempHome(const char* app) : app_(app) {}
    void SetUp() override {
        std::string t = (fs::temp_directory_path() / "axy Türkçe ığşİ Straße XXXXXX").string();
        ASSERT_NE(::mkdtemp(t.data()), nullptr);
        dir = t;
        fs::create_directories(dir / "bin");
        fs::create_directory(dir / "home");
        fs::create_symlink(FAKE_INNOEXTRACT, dir / "bin/innoextract");
        old_path = std::getenv("PATH");
        ::setenv("PATH", ((dir / "bin").string() + ":" + old_path).c_str(), 1);
        ::setenv("HOME", (dir / "home").c_str(), 1);
        for (const auto& [name, sub] : {std::pair{"XDG_DATA_HOME", "home/data"}, {"XDG_CONFIG_HOME", "home/config"}, {"XDG_STATE_HOME", "home/state"}, {"XDG_CACHE_HOME", "home/cache"}}) ::setenv(name, (dir / sub).c_str(), 1);
        ::unsetenv("WINEPREFIX");
        paths = axy::Paths::from_environment(app_);
    }
    void TearDown() override {
        ::setenv("PATH", old_path.c_str(), 1);
        std::error_code ec;
        for (fs::recursive_directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
            if (it->is_directory() && !it->is_symlink()) fs::permissions(it->path(), fs::perms::owner_all, fs::perm_options::add, ec);
        fs::remove_all(dir, ec);
    }
    static void expect_files(const fs::path& at, const Files& files) { for (const auto& [name, content] : files) EXPECT_EQ(get(at / name), content) << name; }

    fs::path dir;
    std::string old_path;
    axy::Paths paths;
private:
    const char* app_;
};
