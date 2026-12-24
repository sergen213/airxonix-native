#pragma once
// What the game needs from the user's copy, in the form the native game reads: pictures, sounds, the level table and the
// texts of the edition. It is extracted once, at import, from program.exe and the files beside it and kept in the user's
// data directory as `airxonix.data`; the game itself never opens program.exe.
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>
#include "data/texts.h"
#include "engine/sound.h"
#include "engine/text.h"
#include "engine/textures.h"
#include "game/profile_records.h"

namespace airxonix::data {
struct Picture { int width = 0, height = 0; std::vector<uint16_t> pixels; };     // 5-6-5

struct GameData {
    std::string edition;                            // Build::id
    std::unordered_map<uint32_t, Picture> pictures; // by picture_tag()
    std::shared_ptr<const engine::SoundBank> sounds;
    LevelTable levels{};
    Texts texts;
    engine::CharacterSet characters;
    bool has_brand_picture = false;

    engine::PictureView picture(uint32_t tag) const; // empty when unknown, which the game skips
};
// Reads a known, unmodified edition; an error text otherwise.
std::shared_ptr<const GameData> extract(const std::filesystem::path& game_dir, std::string& error);
bool save(const GameData&, const std::filesystem::path&, std::string& error);
std::shared_ptr<const GameData> load(const std::filesystem::path&, std::string& error);
} // namespace airxonix::data
