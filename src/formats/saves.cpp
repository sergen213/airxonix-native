#include "formats/saves.h"
#include <algorithm>
#include <cstring>
#include <format>
#include <iterator>

namespace airxonix::formats {
namespace {
template <class T> bool copy_exact(Bytes file, T& out, std::string& error) {
    if (file.size() != sizeof(T)) { error = std::format("expected {} bytes, found {}", sizeof(T), file.size()); return false; }
    std::memcpy(&out, file.data(), sizeof(T));
    return true;
}
constexpr uint32_t kLevelsOfMode[] = {7, 15, 20, 20, 20}; // the same in all six editions
constexpr size_t kModes = std::size(kLevelsOfMode);
} // namespace

std::optional<GameOptions> read_options(Bytes file, std::string& error) {
    GameOptions options;
    return copy_exact(file, options, error) ? std::optional(options) : std::nullopt;
}
std::vector<std::string> check(const GameOptions& o) {
    std::vector<std::string> out;
    const auto slider = [&](const char* name, float value) { if (!(value >= 0 && value <= 1000)) out.push_back(std::format("{} is {}, outside 0..1000", name, value)); };
    slider("the game speed", o.speed); slider("the sound volume", o.sound_volume); slider("the music volume", o.music_volume);
    if (o.game_select_line > kModes) out.push_back(std::format("line {} of the game choice does not exist", o.game_select_line));
    if (o.high_score_mode >= kModes) out.push_back(std::format("high-score table {} does not exist", o.high_score_mode));
    for (uint32_t i = 0; i < kSaveSlotCount; ++i) {
        const SaveSlot& s = o.slots[i];
        if (!s.used) continue;
        if (s.mode >= kModes || s.level < 1 || s.level > kLevelsOfMode[s.mode]) out.push_back(std::format("saved game {} names level {} of mode {}, which does not exist", i + 1, s.level, uint64_t(s.mode) + 1));
        else if (s.lives < 1 || s.score < 0) out.push_back(std::format("saved game {} has {} lives and a score of {}", i + 1, s.lives, s.score));
    }
    return out;
}

std::optional<HighScoreFile> read_high_scores(Bytes file, std::string& error) {
    HighScoreFile scores;
    return copy_exact(file, scores, error) ? std::optional(scores) : std::nullopt;
}
std::vector<std::string> check(const HighScoreFile& file) {
    std::vector<std::string> out;
    for (size_t mode = 0; mode < kModes; ++mode) {
        const auto& scores = file.tables[mode].scores;
        if (!std::ranges::is_sorted(scores, std::ranges::greater{})) out.push_back(std::format("the scores of mode {} are not in falling order", mode + 1));
    }
    return out;
}
std::string score_name(const HighScoreTable& table, size_t row) {
    std::string name(table.names[row], kHighScoreNameLength);
    while (!name.empty() && (name.back() == '.' || name.back() == ' ' || name.back() == 0)) name.pop_back();
    for (char& c : name) if (c < 0x20 || c > 0x7e) c = '?'; // the edition's code page is not known here
    return name;
}

void hide_registration(std::span<uint8_t> file) {
    if (file.size() > offsetof(SetupFile, registration)) std::ranges::fill(file.subspan(offsetof(SetupFile, registration)), uint8_t(0));
}
std::optional<Setup> read_setup(Bytes file, std::string& error) {
    if (file.size() != sizeof(SetupFile)) { error = std::format("expected {} bytes, found {}", sizeof(SetupFile), file.size()); return std::nullopt; }
    SetupFile raw{};
    std::memcpy(&raw, file.data(), offsetof(SetupFile, registration));
    if (raw.device_count > std::size(raw.devices)) { error = std::format("it names {} display devices, {} fit", raw.device_count, std::size(raw.devices)); return std::nullopt; }
    return Setup{raw.sound != 0, (raw.joystick & 0x10) != 0, raw.device_identifier, {raw.devices, raw.devices + raw.device_count}};
}
} // namespace airxonix::formats
