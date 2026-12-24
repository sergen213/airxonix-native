// Reads the user's program.exe and music/29.mus as files. Nothing of the program is executed, and the registration data in it
// is neither read nor kept.
#include <array>
#include <format>
#include <fstream>
#include <iterator>
#include <span>
#include <string_view>
#include "core/paths.h"
#include "data/game_data.h"
#include "data/text_places.h"
#include "formats/pe.h"
#include "formats/builds.h"

namespace airxonix::data {
namespace {
using formats::Bytes;
constexpr size_t kKeyNames = 60, kKeyNameLength = 8;
// The original cuts this much off the end of two recordings.
constexpr size_t kCutSamples = 2000;

// The game's sound numbers: register_sounds (0x420fb0).
constexpr std::string_view kSoundNames[] = {
    "min0", "min0", "bol1", "bol2", "fire", "fir1", "up01", "vint", "sfly", "efly", "bon0", "bon1", "bon2", "bon3", "fir1", "bfly",
    "bpop", "fir2", "tick", "bvzr", "levl", "clc1", "clc2", "comp", "haha", "game", "welk", "cow2", "cow4", "cow1", "cow3", "gove",
    "life", "bonu", "beep", "bour", "time", "slow", "acce", "out!", "byeb", "strt", "lets", "aaaa", "ohoh", "yes1", "cool", "that",
    "sur1", "whip", "whip", "cmex", "oyoy"};

std::optional<std::vector<uint8_t>> read_file(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return std::nullopt;
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
    if (file.bad()) return std::nullopt;
    return bytes;
}
uint32_t tag_of(std::string_view name) {
    uint32_t tag = 0;
    for (const char c : name) tag = tag << 8 | uint8_t(c);
    return tag;
}

bool read_pictures(const formats::PeImage& program, GameData& data, std::string& error) { // 0x4099c0
    const auto* resource = program.find("BIN", "BMPPACK");
    if (!resource) { error = "program.exe has no pictures."; return false; }
    const auto pack = formats::read_picture_pack(resource->data);
    if (!pack.complete || !pack.error.empty()) { error = "The pictures in program.exe cannot be read: " + pack.error; return false; }
    for (const auto& entry : pack.entries) {
        const auto [place, is_new] = data.pictures.try_emplace(tag_of(entry.name));
        if (!is_new) continue;              // the game uses the first one of a name
        Picture& picture = place->second;
        picture.width = int(entry.width);
        picture.height = int(entry.height);
        picture.pixels.resize(size_t(entry.width) * entry.height);
        std::memcpy(picture.pixels.data(), entry.pixels.data(), entry.pixels.size());
    }
    data.has_brand_picture = data.pictures.contains(engine::picture_tag("milk"));
    return true;
}

// Without music/29.mus the game is silent; the original would crash at the first sound.
bool read_sounds(const formats::PeImage& program, const std::filesystem::path& game_dir, GameData& data, std::string& error) { // 0x4098a0, 0x40aab0
    auto sounds = std::make_shared<engine::SoundBank>();
    data.sounds = sounds;
    const auto path = axy::resolve_nocase(game_dir, "music/29.mus");
    if (!path) return true;
    const auto samples = read_file(*path);
    const auto* index = program.find("BIN", "WAVEPACK");
    if (!samples || !index) { error = samples ? "program.exe has no list of sounds." : "music/29.mus cannot be read."; return false; }
    const auto bank = formats::read_sound_bank(index->data, *samples);
    for (size_t number = 0; number < std::size(kSoundNames); ++number) {
        const std::string_view name = kSoundNames[number];
        const auto* entry = bank.find(name);
        if (!entry || !entry->present) { error = std::format("The sound \"{}\" is missing: music/29.mus is damaged.", name); return false; }
        const size_t cut = name == "levl" || name == "game" ? kCutSamples : 0;
        const auto earlier = std::ranges::find(kSoundNames, name) - std::begin(kSoundNames);
        if (size_t(earlier) < number) sounds->sounds[number] = sounds->sounds[size_t(earlier)];
        else sounds->sounds[number] = std::make_shared<const std::vector<uint8_t>>(entry->samples.begin(), entry->samples.end() - std::ptrdiff_t(cut));
    }
    return true;
}

bool read_levels(const formats::PeImage& program, GameData& data, std::string& error) { // 0x420f60
    const auto* resource = program.find("BIN", "SOUNDINF");
    if (!resource || resource->data.size() < sizeof data.levels) { error = "program.exe has no level table."; return false; }
    std::memcpy(&data.levels, resource->data.data(), sizeof data.levels);
    return true;
}

class TextReader {
public:
    explicit TextReader(const formats::PeImage& program) : program_(program) {}
    TextLine line(const TextPlace& place) { return {text(place.address, place.length), place.column, place.row, place.colour}; }
    std::vector<TextLine> lines(std::span<const TextPlace> places) {
        std::vector<TextLine> all;
        for (const TextPlace& place : places) if (place.address) all.push_back(line(place));
        return all;
    }
    std::vector<KeyName> key_names(uint32_t address) {
        std::vector<KeyName> all(kKeyNames);
        for (KeyName& name : all) {
            const Bytes key = bytes(address, sizeof name.key);
            if (complete_) std::memcpy(&name.key, key.data(), sizeof name.key);
            name.name = text(address + uint32_t(sizeof name.key), kKeyNameLength);
            address += uint32_t(sizeof name.key + kKeyNameLength);
        }
        return all;
    }
    bool complete() const { return complete_; }
private:
    Bytes bytes(uint32_t address, size_t size) {
        const Bytes found = program_.at_address(address, size);
        complete_ = complete_ && found.size() == size;
        return found;
    }
    std::string text(uint32_t address, size_t size) {
        const Bytes found = bytes(address, size);
        return {found.begin(), found.end()};
    }
    const formats::PeImage& program_;
    bool complete_ = true;
};

bool read_texts(const formats::PeImage& program, const Build& build, GameData& data, std::string& error) {
    const TextPlaces* places = text_places(build);
    if (!places) { error = std::format("The texts of the edition {} are not known.", build.id); return false; }
    const TextPlaces& at = *places;
    TextReader read(program);
    Texts& texts = data.texts;
    texts.game_choice = {read.line(at.game_title), read.line(at.levels), read.line(at.load_game)};
    texts.load = {read.line(at.load_title), read.line(at.load_prompt)};
    texts.save = {read.line(at.save_title), read.line(at.save_prompt)};
    texts.empty_slot = read.line(at.empty_slot);
    texts.slot_level = read.line(at.slot_level);
    texts.leave_slots = read.line(at.leave_slots);
    texts.high_scores = {read.line(at.scores_title), read.line(at.enter_name), at.own_characters};
    texts.rules = read.lines(at.rules);
    if (at.rules_prompt.address) texts.rules_prompt = read.line(at.rules_prompt);
    texts.objects = read.lines(at.objects);
    texts.objects_prompt = read.line(at.objects_prompt);
    auto& controls = texts.controls;
    controls.page = read.lines(at.controls);
    controls.choose_prompt = read.lines(at.choose_prompt);
    controls.confirm_prompt = read.lines(at.confirm_prompt);
    controls.cancel = read.line(at.cancel);
    for (size_t i = 0; i < controls.actions.size(); ++i) controls.actions[i] = read.line(at.actions[i]);
    controls.key_column = at.key_column;
    controls.marked_width = at.marked_width;
    texts.key_names = read.key_names(at.key_names);
    data.characters = at.own_characters ? engine::CharacterSet{16, 14, true} : engine::CharacterSet{};
    if (!read.complete()) error = "A text is missing in program.exe.";
    return read.complete();
}
} // namespace

std::shared_ptr<const GameData> extract(const std::filesystem::path& game_dir, std::string& error) {
    const auto path = axy::resolve_nocase(game_dir, "program.exe");
    if (!path) { error = "program.exe was not found in " + game_dir.string() + "."; return nullptr; }
    const Build* build = identify_build(*path);
    if (!build) { error = "This program.exe is not one of the six known, unmodified editions of AirXonix 1.37."; return nullptr; }
    const auto file = read_file(*path);
    if (!file) { error = "program.exe cannot be read."; return nullptr; }
    const auto program = formats::read_pe(*file, error);
    if (!program) return nullptr;
    auto data = std::make_shared<GameData>();
    data->edition = build->id;
    if (!read_pictures(*program, *data, error) || !read_sounds(*program, game_dir, *data, error) || !read_levels(*program, *data, error) ||
        !read_texts(*program, *build, *data, error)) return nullptr;
    return data;
}
} // namespace airxonix::data
