#include "core/config.h"
#include "core/atomic_file.h"
#include "core/log.h"
#include <fstream>

namespace fs = std::filesystem;
namespace axy {
namespace {
std::string_view trim(std::string_view s) {
    const auto a = s.find_first_not_of(" \t\r\n");
    return a == s.npos ? std::string_view{} : s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}
} // namespace

bool IniFile::load(const fs::path& p) {
    std::ifstream in(p);
    if (!in) return false;
    std::string line, section;
    while (std::getline(in, line)) {
        const auto t = trim(line);
        if (t.empty() || t[0] == '#' || t[0] == ';') continue;
        if (t.front() == '[' && t.back() == ']') { section = trim(t.substr(1, t.size() - 2)); continue; }
        const auto eq = t.find('=');
        if (eq == t.npos || eq == 0) { log::warn(log::Cat::App, "config: dropping damaged line '{}'", t); continue; }
        values_[section + "." + std::string(trim(t.substr(0, eq)))] = trim(t.substr(eq + 1));
    }
    return true;
}
bool IniFile::save(const fs::path& p) const {
    std::string out, section = "\x01";
    for (const auto& [key, value] : values_) {
        const auto dot = key.find('.');
        if (key.substr(0, dot) != section) { section = key.substr(0, dot); out += '[' + section + "]\n"; }
        out += key.substr(dot + 1) + " = " + value + '\n';
    }
    return write_file_atomic(p, out);
}
std::string IniFile::get(std::string_view key, std::string_view fallback) const {
    const auto it = values_.find(key);
    return it == values_.end() ? std::string(fallback) : it->second;
}
} // namespace axy
