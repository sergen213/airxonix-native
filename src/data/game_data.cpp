// The native data file: magic, version, SHA-256 of the rest, then the fields in the order of transfer(). Little-endian.
#include "data/game_data.h"
#include <algorithm>
#include <bit>
#include <cstring>
#include <format>
#include <fstream>
#include <iterator>
#include <openssl/evp.h>

namespace airxonix::data {
namespace {
static_assert(std::endian::native == std::endian::little);
constexpr std::array<char, 8> kMagic{'A', 'X', 'D', 'A', 'T', 'A', '\r', '\n'};
constexpr uint32_t kVersion = 1;            // raise it with every change of transfer() or of what extract() finds
using Digest = std::array<uint8_t, 32>;
struct Header { std::array<char, 8> magic = kMagic; uint32_t version = kVersion; Digest digest{}; };
static_assert(sizeof(Header) == 44);

Digest digest_of(std::string_view bytes) {
    Digest digest{};
    EVP_Digest(bytes.data(), bytes.size(), digest.data(), nullptr, EVP_sha256(), nullptr);
    return digest;
}

// Writer and Reader have the same interface, so that one transfer() describes the file in both directions.
struct Writer {
    static constexpr bool reading = false;
    std::string out;
    void raw(const void* bytes, size_t size) { out.append(static_cast<const char*>(bytes), size); }
    bool ok() const { return true; }
};
struct Reader {
    static constexpr bool reading = true;
    std::string_view in;
    bool good = true;
    void raw(void* bytes, size_t size) {
        if (size > in.size()) { good = false; in = {}; return; }
        std::memcpy(bytes, in.data(), size);
        in.remove_prefix(size);
    }
    bool ok() const { return good; }
};

template <class File, class T> requires std::is_arithmetic_v<T> void transfer(File& f, T& value) { f.raw(&value, sizeof value); }

// Strings and lists of plain numbers: length, then all bytes.
template <class File, class List> void transfer_block(File& f, List& list) {
    uint32_t count = uint32_t(list.size());
    transfer(f, count);
    if constexpr (File::reading) {
        if (count > f.in.size() / sizeof list[0]) { f.good = false; return; }
        list.resize(count);
    }
    f.raw(list.data(), count * sizeof list[0]);
}
template <class File, class List, class Item> void transfer_list(File& f, List& list, Item&& item) {
    uint32_t count = uint32_t(list.size());
    transfer(f, count);
    if constexpr (File::reading) {
        if (count > f.in.size()) { f.good = false; return; }
        list.resize(count);
    }
    for (auto& entry : list) item(entry);
}

template <class File> void transfer(File& f, TextLine& line) {
    transfer_block(f, line.text);
    transfer(f, line.column); transfer(f, line.row); transfer(f, line.colour);
}
template <class File> void transfer(File& f, std::vector<TextLine>& lines) {
    transfer_list(f, lines, [&](TextLine& line) { transfer(f, line); });
}
template <class File> void transfer(File& f, Texts& t) {
    transfer(f, t.game_choice.title); transfer(f, t.game_choice.levels); transfer(f, t.game_choice.load_game);
    transfer(f, t.load.title); transfer(f, t.load.prompt);
    transfer(f, t.save.title); transfer(f, t.save.prompt);
    transfer(f, t.empty_slot); transfer(f, t.slot_level); transfer(f, t.leave_slots);
    transfer(f, t.high_scores.title); transfer(f, t.high_scores.enter_name); transfer(f, t.high_scores.all_characters);
    transfer(f, t.rules);
    bool has_prompt = t.rules_prompt.has_value();
    transfer(f, has_prompt);
    if (has_prompt) {
        if (!t.rules_prompt) t.rules_prompt.emplace();
        transfer(f, *t.rules_prompt);
    }
    transfer(f, t.objects); transfer(f, t.objects_prompt);
    auto& c = t.controls;
    transfer(f, c.page); transfer(f, c.choose_prompt); transfer(f, c.confirm_prompt); transfer(f, c.cancel);
    for (TextLine& action : c.actions) transfer(f, action);
    transfer(f, c.key_column); transfer(f, c.marked_width);
    transfer_list(f, t.key_names, [&](KeyName& name) { transfer(f, name.key); transfer_block(f, name.name); });
}

// Every recording once; the numbers of sounds point into that list. 0 = no sound.
template <class File> void transfer(File& f, engine::SoundBank& bank) {
    std::vector<engine::Samples> recordings;
    for (const auto& sound : bank.sounds) if (sound && !std::ranges::contains(recordings, sound)) recordings.push_back(sound);
    transfer_list(f, recordings, [&](engine::Samples& recording) {
        std::vector<uint8_t> samples;
        if (recording) samples = *recording;
        transfer_block(f, samples);
        if constexpr (File::reading) recording = std::make_shared<const std::vector<uint8_t>>(std::move(samples));
    });
    for (auto& sound : bank.sounds) {
        uint8_t number = sound ? uint8_t(std::ranges::find(recordings, sound) - recordings.begin() + 1) : 0;
        transfer(f, number);
        if constexpr (File::reading) {
            if (number > recordings.size()) { f.good = false; return; }
            sound = number ? recordings[number - 1u] : nullptr;
        }
    }
}

template <class File> void transfer(File& f, std::unordered_map<uint32_t, Picture>& pictures) {
    std::vector<uint32_t> tags;
    for (const auto& [tag, picture] : pictures) tags.push_back(tag);
    std::ranges::sort(tags);                // the same data makes the same file
    transfer_list(f, tags, [&](uint32_t& tag) {
        transfer(f, tag);
        Picture& picture = pictures[tag];
        transfer(f, picture.width); transfer(f, picture.height);
        transfer_block(f, picture.pixels);
        if constexpr (File::reading) if (picture.width <= 0 || picture.height <= 0 || uint64_t(picture.width) * uint64_t(picture.height) != picture.pixels.size()) f.good = false;
    });
}

template <class File> void transfer(File& f, GameData& data, engine::SoundBank& sounds) {
    transfer_block(f, data.edition);
    transfer(f, data.pictures);
    transfer(f, sounds);
    f.raw(&data.levels, sizeof data.levels);
    transfer(f, data.texts);
    transfer(f, data.characters.columns); transfer(f, data.characters.rows); transfer(f, data.characters.own_page);
    transfer(f, data.has_brand_picture);
}
} // namespace

engine::PictureView GameData::picture(uint32_t tag) const { // 0x409a40
    const auto found = pictures.find(tag);
    return found == pictures.end() ? engine::PictureView{} : engine::PictureView{found->second.width, found->second.height, found->second.pixels};
}

bool save(const GameData& data, const std::filesystem::path& path, std::string& error) {
    Writer body;
    GameData copy = data;                   // transfer() is written for both directions and wants to change it
    engine::SoundBank sounds = data.sounds ? *data.sounds : engine::SoundBank{};
    transfer(body, copy, sounds);
    const Header header{.digest = digest_of(body.out)};

    std::filesystem::path unfinished = path; // a crash or a full disk leaves the old file alone
    unfinished += ".new";
    std::error_code problem;
    {
        std::ofstream file(unfinished, std::ios::binary | std::ios::trunc);
        file.write(reinterpret_cast<const char*>(&header), sizeof header);
        file.write(body.out.data(), std::streamsize(body.out.size()));
        file.close();
        if (!file) {
            error = path.string() + " cannot be written.";
            std::filesystem::remove(unfinished, problem);
            return false;
        }
    }
    std::filesystem::rename(unfinished, path, problem);
    if (!problem) return true;
    error = path.string() + " cannot be written: " + problem.message();
    std::filesystem::remove(unfinished, problem);
    return false;
}

std::shared_ptr<const GameData> load(const std::filesystem::path& path, std::string& error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) { error = path.string() + " cannot be opened."; return nullptr; }
    const std::string bytes{std::istreambuf_iterator<char>(file), {}};
    Header header;
    if (bytes.size() < sizeof header || std::memcmp(bytes.data(), kMagic.data(), kMagic.size()) != 0) {
        error = path.string() + " is not a data file of AirXonix, or it is damaged. Please import the game again.";
        return nullptr;
    }
    std::memcpy(&header, bytes.data(), sizeof header);
    if (header.version != kVersion) {
        error = std::format("{} was made by another version of this program (format {}, needed {}). Please import the game again.", path.string(), header.version, kVersion);
        return nullptr;
    }
    Reader body{std::string_view(bytes).substr(sizeof header)};
    auto data = std::make_shared<GameData>();
    auto sounds = std::make_shared<engine::SoundBank>();
    const bool intact = digest_of(body.in) == header.digest;
    if (intact) transfer(body, *data, *sounds);
    if (!intact || !body.ok() || !body.in.empty()) {
        error = path.string() + " is damaged. Please import the game again.";
        return nullptr;
    }
    data->sounds = std::move(sounds);
    return data;
}
} // namespace airxonix::data
