#pragma once
#include <filesystem>
#include <map>
#include <string>
#include <string_view>

namespace axy {
// Flat "section.key" -> value store in INI form. Unknown keys survive a load/save round trip, a damaged
// line is dropped with a warning, and save() replaces the file atomically.
class IniFile {
public:
    bool load(const std::filesystem::path&);
    bool save(const std::filesystem::path&) const;
    std::string get(std::string_view key, std::string_view fallback = {}) const;
    void set(std::string_view key, std::string value) { values_[std::string(key)] = std::move(value); }
private:
    std::map<std::string, std::string, std::less<>> values_;
};
} // namespace axy
