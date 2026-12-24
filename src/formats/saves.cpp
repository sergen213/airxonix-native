#include "formats/saves.h"
#include <cmath>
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
constexpr uint32_t kLevels[] = {5, 15, 20, 5, 15, 20};
} // namespace

std::optional<GuestSettings> read_settings(Bytes file, std::string& error) {
    GuestSettings s;
    return copy_exact(file, s, error) ? std::optional(s) : std::nullopt;
}
std::vector<std::string> check(const GuestSettings& s) {
    std::vector<std::string> out;
    const auto slider = [&](const char* name, float v) { if (!(v >= 0 && v <= 1000)) out.push_back(std::format("{} is {}, outside 0..1000", name, v)); };
    slider("game speed", s.gameSpeed); slider("sound volume", s.soundVolume); slider("music volume", s.musicVolume);
    if (s.skin > 2) out.push_back(std::format("skin {} does not exist", s.skin));
    for (size_t i = 0; i < std::size(s.slots); ++i) {
        const SaveSlot& slot = s.slots[i];
        if (!slot.used) continue;
        if (slot.mode >= std::size(kLevels) || slot.level < 1 || slot.level > kLevels[slot.mode]) out.push_back(std::format("save slot {} names level {} of mode {}", i + 1, slot.level, slot.mode));
        else if (slot.lives < 1 || slot.score < 0 || slot.skin > 2) out.push_back(std::format("save slot {} has {} lives, score {}, skin {}", i + 1, slot.lives, slot.score, slot.skin));
    }
    return out;
}

std::optional<HighScores> read_high_scores(Bytes file, std::string& error) {
    static_assert(sizeof(HighScores) == 0x640);
    HighScores s;
    return copy_exact(file, s, error) ? std::optional(s) : std::nullopt;
}
std::vector<std::string> check(const HighScores& tables) {
    std::vector<std::string> out;
    for (size_t t = 0; t < 6; ++t)
        for (size_t i = 1; i < 10; ++i)
            if (tables[t].scores[i] > tables[t].scores[i - 1]) { out.push_back(std::format("high-score table {} is not in order at row {}", t + 1, i + 1)); break; }
    return out;
}
std::string score_name(const HighScoreTable& t, size_t row) {
    std::string s(t.names[row], strnlen(t.names[row], sizeof t.names[row]));
    for (char& c : s) if (uint8_t(c) < 0x20 || uint8_t(c) > 0x7e) c = '?';
    return s;
}

std::optional<Setup> read_setup(Bytes file, std::string& error) {
    if (file.size() != kSetupSize) { error = std::format("expected {} bytes, found {}", kSetupSize, file.size()); return std::nullopt; }
    Reader r(file);
    Setup s;
    r.skip(4); // non-zero keeps the engine's warning dialog on
    s.sound = r.read<uint32_t>();
    const auto input = r.read<uint32_t>();
    s.dialog_choice = input & 15; s.joystick = input >> 4 & 1;
    s.system_keys = r.read<uint32_t>();
    s.selected_device = r.read<uint32_t>();
    const auto count = r.read<uint32_t>();
    if (count > kSetupMaxDevices) { error = std::format("{} display devices, at most {} fit", count, kSetupMaxDevices); return std::nullopt; }
    for (uint32_t i = 0; i < count; ++i) {
        SetupDevice d{r.read<uint32_t>(), r.read<uint32_t>(), {}};
        for (uint32_t& o : d.options) o = r.read<uint32_t>();
        s.devices.push_back(d);
    }
    return s;
}
} // namespace airxonix::formats
