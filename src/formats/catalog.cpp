#include "formats/catalog.h"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <format>
#include <fstream>
#include <iterator>
#include <set>
#include "core/paths.h"

namespace fs = std::filesystem;
namespace airxonix::formats {
namespace {
struct TypeInfo { const char *name, *title, *note; };
constexpr TypeInfo kTypes[kItemTypes] = {
    {"file", "Files", "files of the installation"},
    {"texture", "Textures", "RGB565 pictures in bmppack.bin"},
    {"sound", "Sounds", "8-bit mono samples at 22050 Hz: names and lengths in wavepack.fmt, data in music/29.mus"},
    {"music", "Music", "8-bit mono samples at 22050 Hz without a header, music/00.mus to 14.mus"},
    {"bitmap", "Bitmaps", "device-independent bitmaps in the executables' resources"},
    {"icon", "Icons", "icons and cursors in the executables' resources"},
    {"wave", "Waves", "RIFF waves in the executables' resources"},
    {"dialog", "Dialogs", "dialog templates of the engine and the start program"},
    {"resource", "Other resources", "resource groups and raw resources, among them the level records (GRAF)"},
    {"level", "Levels", "0x380-byte records in the GRAF resource of AirXonix.exe"},
    {"scene", "Scenes", "sets of textures or sounds the game loads together"},
    {"save", "Saves", "gameinf.bin, hscore.bin and setup.bin, written by the game"},
};

// Texture sets named in the code of version 1.19, by the function that loads them.
struct SceneInfo { const char *id, *name; uint32_t function; std::initializer_list<const char*> textures; };
const SceneInfo kScenes[] = {
    {"main-menu", "Main menu", 0x40f4d0, {"m101", "m102", "m103", "m104", "m106", "pol9", "les5", "titl", "misc", "skey", "logo", "bab1", "nreg"}},
    {"options", "Options menu", 0x40f6a0, {"m201", "m202", "m203", "m204", "m205", "m206", "pol2", "les4", "titl", "misc", "skey", "ukaz", "on++", "off+"}},
    {"pause-menu", "In-game menu", 0x40f400, {"m301", "m302", "m303", "m304", "m305", "les3", "skey"}},
    {"lists", "Mode list and high scores", 0x40f890, {"fnt3", "pol9", "lab3", "lab9", "high", "scor", "lin1", "choo", "game"}},
    {"pause", "Pause sign", 0x40f9a0, {"paus"}},
    {"level", "Every level", 0x40f9e0, {"misc", "comp", "cnt2", "levl", "perc", "exit", "gove", "pen1", "skey", "xoni", "tout"}},
    {"closing", "Closing scene", 0x40dfb0, {"pol6", "misc", "bab3", "le15", "xoni", "gcom", "cnt2"}},
    {"information", "Information screen", 0x41db00, {"pol6", "les4", "app1", "gri1", "misc", "bab3", "vis1", "skey", "rek1", "rek2", "rek3", "rek4"}},
    {"skins", "Skin selection", 0x41ead0, {"bpol", "misc", "sels"}},
};
// The game's sound numbers 1 to 92 (0x40F040).
constexpr const char* kSounds[] = {
    "dr01", "dr02", "bum1", "bum2", "bum3", "bum4", "eat1", "eat2", "eat3", "eat4", "levl", "vzr1", "vzr2", "vzr3", "beep", "comp", "rrr1", "rrr3", "rrr4",
    "rrr5", "aaa1", "rrr2", "bon2", "clc1", "clc2", "clc3", "vint", "barf", "bar2", "barf", "bar3", "osa1", "pop1", "bir1", "bir2", "bir3", "bir4", "bir5",
    "bir6", "bir7", "bir8", "bir9", "bi10", "bi11", "bi12", "rrr6", "rrr7", "dr03", "dr04", "bi13", "eak1", "eak2", "bud1", "bud2", "bus1", "bus2", "haha",
    "hah2", "hah3", "hah4", "aa01", "aa03", "aa04", "aa05", "mux1", "hhh1", "hhh2", "hhh3", "hhh4", "tik1", "tik2", "tik3", "oh01", "oh02", "oh03", "oh04",
    "pop1", "pop2", "bul1", "bul2", "gr01", "gr02", "gr03", "gr04", "bonk", "bonl", "bons", "bont", "otr1", "otr2", "otr3", "otr4"};
static_assert(std::size(kSounds) == 92);
constexpr uint32_t kGameTimestamp = 1180031160, kEngineTimestamp = 1180031178; // AirXonix 1.19
constexpr uint32_t kMusicPairs = 0x428110;                                       // int[11][2]
constexpr size_t kMaxFile = 256u << 20;

std::string lower(std::string s) { for (char& c : s) c = char(std::tolower(uint8_t(c))); return s; }
std::optional<std::vector<uint8_t>> read_all(const fs::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    const auto size = in ? std::streamoff(in.tellg()) : -1;
    if (size < 0 || size_t(size) > kMaxFile) return std::nullopt;
    std::vector<uint8_t> data(static_cast<size_t>(size));
    in.seekg(0);
    if (size && !in.read(reinterpret_cast<char*>(data.data()), size)) return std::nullopt;
    return data;
}
std::string seconds(size_t samples, uint32_t rate = kSampleRate) { return std::format("{:.2f} s", double(samples) / rate); }
bool all_zero(Bytes b) { return std::ranges::all_of(b, [](uint8_t v) { return v == 0; }); }
} // namespace

std::string_view type_name(ItemType t) { return kTypes[size_t(t)].name; }
std::string_view type_title(ItemType t) { return kTypes[size_t(t)].title; }
std::string_view type_note(ItemType t) { return kTypes[size_t(t)].note; }

const Item* Catalog::find(std::string_view id) const {
    const auto it = index_.find(id);
    return it == index_.end() ? nullptr : &items_[it->second];
}
bool Catalog::has_errors() const {
    return std::ranges::any_of(diagnostics_, [](const Diagnostic& d) { return d.severity == Severity::Error; });
}
void Catalog::report(Severity s, std::string code, std::string text, std::string item) { diagnostics_.push_back({s, std::move(code), std::move(text), std::move(item)}); }

Item& Catalog::add(ItemType type, std::string id, std::string name, std::string file, size_t offset, size_t size) {
    if (index_.contains(id)) { // the original would use the first of two equal names
        int n = 2;
        while (index_.contains(std::format("{}#{}", id, n))) ++n;
        id += std::format("#{}", n);
    }
    index_[id] = items_.size();
    return items_.emplace_back(Item{type, std::move(id), std::move(name), std::move(file), offset, size, true, {}, {}, {}});
}
void Catalog::refer(const std::string& from, const std::string& to, ItemType missing_type, Severity severity, const std::string& note) {
    if (!index_.contains(to)) {
        add(missing_type, to, to.substr(to.find('/') + 1), {}, 0, 0).present = false;
        report(severity, "missing-reference", std::format("{} refers to {}, which is not in the installation{}", from, to, note.empty() ? "" : " (" + note + ")"), to);
    }
    Item& a = items_[index_.at(from)];
    Item& b = items_[index_.at(to)];
    if (std::ranges::find(a.uses, to) == a.uses.end()) a.uses.push_back(to);
    if (std::ranges::find(b.used_by, from) == b.used_by.end()) b.used_by.push_back(from);
}
void Catalog::cover(const std::string& file, size_t size, size_t used, Bytes rest) {
    const bool padding = all_zero(rest);
    coverage_.push_back({file, size, padding ? size : used, padding ? rest.size() : 0});
    if (!padding) report(Severity::Info, "extra-data", std::format("{} bytes at the end of {} belong to no entry of its index, so the game never uses them", rest.size(), file), "file/" + file);
}

const std::vector<uint8_t>* Catalog::load(const fs::path& root, std::string_view relative, bool required) {
    const std::string expected(relative);
    const auto path = root.empty() ? std::nullopt : axy::resolve_nocase(root, expected);
    std::error_code ec;
    if (!path || !fs::is_regular_file(*path, ec)) {
        if (required) {
            add(ItemType::File, "file/" + expected, expected, expected, 0, 0).present = false;
            std::string hint;
            const auto leaf = fs::path(expected).filename().string();
            if (leaf != expected && axy::resolve_nocase(root, leaf)) hint = std::format("; {} lies in the main directory instead", leaf);
            report(Severity::Error, "missing-file", expected + " is missing" + hint, "file/" + expected);
        }
        return nullptr;
    }
    const std::string real = path->lexically_relative(root).generic_string();
    auto data = read_all(*path);
    if (!data) { report(Severity::Error, "unreadable", real + " cannot be read", "file/" + real); return nullptr; }
    if (real != expected) report(Severity::Info, "spelling", std::format("{} is spelled {}; it is found all the same", expected, real), "file/" + real);
    found_[expected] = real;
    Item& item = add(ItemType::File, "file/" + real, real, real, 0, data->size());
    item.details.emplace_back("Size", std::format("{} bytes", data->size()));
    return &files_.insert_or_assign(real, std::move(*data)).first->second;
}

void Catalog::textures(const std::vector<uint8_t>& data, const std::string& file) {
    pictures_ = read_picture_pack(data);
    if (!pictures_.error.empty()) report(Severity::Error, "truncated", file + ": " + pictures_.error, "file/" + file);
    if (pictures_.entries.size() == kMaxPackEntries) report(Severity::Warning, "full", std::format("{} has {} entries; the engine reads no more", file, kMaxPackEntries), "file/" + file);
    for (const auto& e : pictures_.entries) {
        Item& i = add(ItemType::Texture, "texture/" + e.name, e.name, file, e.offset, e.pixels.size());
        i.details = {{"Picture", std::format("{} x {}", e.width, e.height)}, {"Pixel format", "RGB565, no alpha"}, {"Record", std::format("{} bytes at {:#x}", e.stored, e.offset - 16)}};
        if (i.id != "texture/" + e.name) report(Severity::Warning, "duplicate", std::format("{} holds two pictures named {}", file, e.name), i.id);
        for (const uint32_t v : {e.width, e.height})
            if (v > 256) { report(Severity::Warning, "size", std::format("texture {} is larger than a texture page", e.name), i.id); break; }
        refer(std::string(i.id), "file/" + file, ItemType::File, Severity::Error);
    }
    if (pictures_.complete) cover(file, data.size(), pictures_.used, Bytes(data).subspan(std::min(pictures_.used, data.size())));
    else coverage_.push_back({file, data.size(), pictures_.used, 0});
}

void Catalog::sounds(const std::vector<uint8_t>& index, const std::vector<uint8_t>* samples, const std::string& file, const std::string& sample_file) {
    const SoundBank bank = read_sound_bank(index, samples ? Bytes(*samples) : Bytes{});
    if (!bank.error.empty() && (samples || !bank.complete)) report(Severity::Error, "truncated", file + ": " + bank.error, "file/" + file);
    for (const auto& s : bank.entries) {
        Item& i = add(ItemType::Sound, "sound/" + s.name, s.name, sample_file, s.offset, s.size);
        i.present = s.present;
        i.details = {{"Length", seconds(s.size)}, {"Format", "8 bit unsigned, mono, 22050 Hz"}, {"Samples", std::format("{} at {:#x}", s.size, s.offset)}};
        if (i.id != "sound/" + s.name) report(Severity::Warning, "duplicate", std::format("{} holds two sounds named {}", file, s.name), i.id);
        const std::string id = i.id;
        refer(id, "file/" + file, ItemType::File, Severity::Error);
        refer(id, "file/" + sample_file, ItemType::File, Severity::Error);
    }
    const size_t used = bank.complete ? std::min(index.size(), bank.entries.size() * 8 + 4) : index.size();
    cover(file, index.size(), used, Bytes(index).subspan(used));
    if (samples) cover(sample_file, samples->size(), bank.used, Bytes(*samples).subspan(bank.used));
}

void Catalog::music(const fs::path& root) {
    for (int n = 0; n <= 14; ++n) {
        const std::string expected = std::format("music/{:02}.mus", n);
        const auto* data = load(root, expected, true);
        if (!data) continue;
        const std::string file = found_[expected];
        Item& i = add(ItemType::Music, std::format("music/{:02}", n), std::format("{:02}", n), file, 0, data->size());
        i.details = {{"Length", seconds(data->size())}, {"Format", "8 bit unsigned, mono, 22050 Hz"}};
        if (data->empty()) report(Severity::Error, "truncated", file + " is empty", i.id);
        refer(std::format("music/{:02}", n), "file/" + file, ItemType::File, Severity::Error);
        coverage_.push_back({file, data->size(), data->size(), 0}); // every byte is a sample
    }
}

void Catalog::executables(const fs::path& root) {
    struct Program { const char* name; bool required; };
    for (const Program p : {Program{"AirXonix.exe", true}, {"proton.dll", true}, {"proskin.dll", false}, {"start.exe", false}, {"Rekl.exe", false}}) {
        const auto* data = load(root, p.name, p.required);
        if (!data) continue;
        const std::string file = found_[p.name], file_id = "file/" + file;
        std::string error;
        const auto image = read_pe(*data, error);
        if (!image) { report(p.required ? Severity::Error : Severity::Warning, "executable", file + ": " + error, file_id); continue; }
        for (const auto& text : image->problems) report(p.required ? Severity::Error : Severity::Warning, "truncated", file + ": " + text, file_id);
        auto& details = items_[index_.at(file_id)].details;
        details.emplace_back("Image base", std::format("{:#x}", image->base));
        details.emplace_back("Link time stamp", std::format("{}", image->timestamp));
        std::string imports;
        for (const auto& i : image->imports) imports += (imports.empty() ? "" : ", ") + i;
        details.emplace_back("Imports", imports);
        size_t end = 0x1000;
        for (const auto& s : image->sections) end = std::max(end, s.offset + s.size);
        end = std::min(end, data->size());
        coverage_.push_back({file, data->size(), end, 0});
        if (end < data->size()) report(Severity::Info, "extra-data", std::format("{} has {} bytes after its last section", file, data->size() - end), file_id);
        for (const auto& r : image->resources) {
            const ItemType type = r.type == "BITMAP" ? ItemType::Bitmap : r.type == "ICON" || r.type == "CURSOR" ? ItemType::Icon : r.type == "WAVE" ? ItemType::Wave
                : r.type == "DIALOG" ? ItemType::Dialog : ItemType::OtherResource;
            Item& i = add(type, std::format("{}/{}/{}/{}", type_name(type), lower(file), lower(r.type), r.name), r.name, file, r.offset, r.size);
            i.present = !r.data.empty() || r.size == 0;
            i.details = {{"Resource type", r.type}, {"Language", std::format("{:#06x}", r.language)}, {"Data", std::format("{} bytes at {:#x}", r.size, r.offset)}};
            if (type == ItemType::Bitmap || type == ItemType::Icon) {
                if (const auto pic = picture(i, error)) i.details.emplace_back("Picture", std::format("{} x {}", pic->width, pic->height));
                else report(Severity::Warning, "picture", std::format("{} {} of {}: {}", r.type, r.name, file, error), i.id);
            } else if (type == ItemType::Wave) {
                if (const auto w = read_wave(r.data, error)) i.details.emplace_back("Format", std::format("{} bit, {} channel(s), {} Hz, {}", w->bits, w->channels, w->rate, seconds(w->samples.size() / (w->channels * w->bits / 8u), w->rate)));
                else report(Severity::Warning, "sound", std::format("{} of {}: {}", r.name, file, error), i.id);
            }
            const std::string id = i.id;
            refer(id, file_id, ItemType::File, Severity::Error);
        }
        if (!std::strcmp(p.name, "AirXonix.exe")) {
            edition_ = image->timestamp == kGameTimestamp ? "AirXonix 1.19" : "unknown edition";
            if (image->timestamp != kGameTimestamp) report(Severity::Warning, "edition", "This is not the AirXonix.exe of version 1.19. Its tables may lie elsewhere; relations may be incomplete.", file_id);
            game_references(*image);
        } else if (!std::strcmp(p.name, "proton.dll") && image->timestamp != kEngineTimestamp)
            report(Severity::Warning, "edition", "This is not the engine that belongs to version 1.19.", file_id);
    }
}

void Catalog::game_references(const PeImage& game) {
    std::string error;
    const std::string exe = "file/" + found_["AirXonix.exe"];
    records_ = read_level_records(game, error);
    if (records_.empty()) report(Severity::Error, "levels", error, exe);
    names_ = read_texture_names(game);
    if (!names_) report(Severity::Warning, "edition", "The table of level texture names was not found where version 1.19 has it.", exe);
    if (edition_ != "AirXonix 1.19") return;

    for (const SceneInfo& s : kScenes) {
        const std::string id = std::string("scene/") + s.id;
        add(ItemType::Scene, id, s.name, {}, 0, 0).details = {{"Loaded by", std::format("AirXonix.exe {:#x}", s.function)}};
        for (const char* t : s.textures) refer(id, std::string("texture/") + t, ItemType::Texture, Severity::Error);
    }
    add(ItemType::Scene, "scene/sounds", "Sound table", {}, 0, 0).details = {{"Loaded by", "AirXonix.exe 0x40f040"}, {"Numbers", "1 to 92"}};
    for (size_t i = 0; i < std::size(kSounds); ++i) {
        const std::string name = kSounds[i], id = "sound/" + name;
        // Sound 23 is asked for by the original, whose own bank does not have it.
        refer("scene/sounds", id, ItemType::Sound, name == "bon2" ? Severity::Info : Severity::Error, name == "bon2" ? "the original release lacks it as well" : "");
        items_[index_.at(id)].details.emplace_back("Number in the game", std::to_string(i + 1));
    }
    add(ItemType::Scene, "scene/music", "Music order in levels", {}, 0, 0).details = {{"Table", std::format("AirXonix.exe {:#x}, 11 pairs: day, night", kMusicPairs)}};
    Reader r(game.at_address(kMusicPairs, 88));
    for (int i = 0; i < 22; ++i)
        if (const auto n = r.read<uint32_t>(); r.ok() && n < 100) refer("scene/music", std::format("music/{:02}", n), ItemType::Music, Severity::Error);
    if (names_) {
        add(ItemType::Scene, "scene/snake", "Snake skins", {}, 0, 0).details = {{"Table", "AirXonix.exe 0x4290c4"}};
        for (const auto& n : names_->skin) refer("scene/snake", "texture/" + n, ItemType::Texture, Severity::Error);
    }

    if (records_.empty()) return;
    for (const CampaignLevel& c : campaign_levels()) {
        const LevelRecord& l = records_[c.record];
        const std::string id = std::format("level/{}/{}", lower(c.mode->name), c.number);
        Item& i = add(ItemType::Level, id, std::format("{} {}", c.mode->name, c.number), found_["AirXonix.exe"], game.find("GRAF", "GRAF")->offset + c.record * sizeof(LevelRecord), sizeof(LevelRecord));
        i.details = {{"Record", std::to_string(c.record)}, {"Camera", c.mode->distant_camera ? "distant" : "close"}, {"Required length", std::format("{:.1f} ({} fruit)", double(l.requiredLength) / 10, fruits_needed(l.requiredLength))},
            {"Fruit", std::format("{} apples, {} cherries, {} mushrooms", l.appleCount, l.cherryCount, l.mushroomCount)},
            {"Obstacles", std::format("{} stones, {} stumps", points(l.stones).size(), points(l.stumps).size())}};
        for (const Problem& p : validate(l))
            if (p.severity == Severity::Error) report(Severity::Error, "level", id + ": " + p.text, id);
        if (names_)
            for (const TextureSlot& s : texture_slots())
                if (l.*s.value < s.count) refer(id, "texture/" + ((*names_).*s.names)[l.*s.value], ItemType::Texture, Severity::Error);
        refer(id, "scene/level", ItemType::Scene, Severity::Error);
    }
}

void Catalog::saves(const fs::path& root, const fs::path& save_dir) {
    for (const char* name : {"gameinf.bin", "hscore.bin", "setup.bin"}) {
        const auto* data = load(save_dir, name, false);
        if (!data) data = load(root, name, false);
        if (!data) continue; // created by the game when it first runs
        const std::string file = found_[name], id = std::string("save/") + name;
        Item& i = add(ItemType::Save, id, name, file, 0, data->size());
        std::string error;
        std::vector<std::string> odd;
        size_t explained = data->size();
        if (i.name == "gameinf.bin") {
            if (const auto s = read_settings(*data, error)) {
                odd = check(*s);
                const auto used = std::ranges::count_if(s->slots, [](const SaveSlot& slot) { return slot.used != 0; });
                i.details = {{"Game speed", std::format("{:.0f} of 1000", s->gameSpeed)}, {"Sound, music", std::format("{:.0f}, {:.0f} of 1000", s->soundVolume, s->musicVolume)},
                    {"Violence", s->violenceOff ? "off" : "on"}, {"Skin", std::to_string(s->skin + 1)}, {"Saved games", std::to_string(used)}};
            }
        } else if (i.name == "hscore.bin") {
            if (const auto s = read_high_scores(*data, error)) {
                odd = check(*s);
                for (const ModeInfo& m : campaign()) i.details.emplace_back(m.name, std::format("best {} by {}", (*s)[size_t(m.mode)].scores[0], score_name((*s)[size_t(m.mode)], 0)));
            }
        } else if (const auto s = read_setup(*data, error)) {
            explained = data->size() - kSetupOpaque;
            i.details = {{"Sound", s->sound ? "on" : "off"}, {"Joystick", s->joystick ? "on" : "off"}, {"Display devices", std::to_string(s->devices.size())}, {"Not interpreted", std::format("last {} bytes, private to the engine", kSetupOpaque)}};
        }
        if (!error.empty()) report(Severity::Error, "save", std::string(name) + ": " + error, id);
        for (const auto& t : odd) report(Severity::Warning, "save", std::string(name) + ": " + t, id);
        coverage_.push_back({file, data->size(), error.empty() ? explained : 0, 0});
    }
}

void Catalog::other_files(const fs::path& root) {
    std::error_code ec;
    std::vector<fs::path> paths;
    for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end && paths.size() < 10000; it.increment(ec))
        if (std::error_code e; it->is_regular_file(e)) paths.push_back(it->path());
    std::ranges::sort(paths);
    for (const auto& p : paths) {
        const std::string file = p.lexically_relative(root).generic_string();
        if (index_.contains("file/" + file)) continue;
        std::error_code e;
        const auto size = fs::file_size(p, e);
        add(ItemType::File, "file/" + file, file, file, 0, e ? 0 : size).details = {{"Size", std::format("{} bytes", e ? 0 : size)}, {"Contents", "not read: not needed by the game"}};
    }
}

Catalog Catalog::open(const fs::path& root, const fs::path& save_dir) {
    Catalog c;
    std::error_code ec;
    if (!fs::is_directory(root, ec)) { c.report(Severity::Error, "missing-directory", root.string() + " is not a directory"); return c; }
    if (const auto* pack = c.load(root, "bmppack.bin", true)) c.textures(*pack, c.found_["bmppack.bin"]);
    const auto* index = c.load(root, "wavepack.fmt", true);
    const auto* samples = c.load(root, "music/29.mus", true);
    if (index) c.sounds(*index, samples, c.found_["wavepack.fmt"], samples ? c.found_["music/29.mus"] : "music/29.mus");
    c.music(root);
    c.executables(root);
    c.saves(root, save_dir);
    c.other_files(root);
    if (c.edition_ == "AirXonix 1.19")
        for (const Item& i : c.items_)
            if ((i.type == ItemType::Texture || i.type == ItemType::Sound || i.type == ItemType::Music) && i.used_by.empty() && i.present)
                c.report(Severity::Info, "unused", std::format("nothing known refers to {}", i.id), i.id);
    std::ranges::stable_sort(c.diagnostics_, std::ranges::greater{}, &Diagnostic::severity);
    return c;
}

Bytes Catalog::raw(const Item& i) const {
    const auto it = files_.find(i.file);
    if (it == files_.end() || i.offset > it->second.size() || i.size > it->second.size() - i.offset) return {};
    return Bytes(it->second).subspan(i.offset, i.size);
}
std::optional<Picture> Catalog::picture(const Item& i, std::string& error) const {
    if (i.type == ItemType::Texture) {
        const auto it = std::ranges::find(pictures_.entries, i.offset, &PackedPicture::offset);
        if (i.present && it != pictures_.entries.end()) return decode(*it);
        error = "the picture is missing";
        return std::nullopt;
    }
    if (i.type != ItemType::Bitmap && i.type != ItemType::Icon) { error = "not a picture"; return std::nullopt; }
    Bytes data = raw(i);
    if (i.id.find("/cursor/") != std::string::npos && data.size() > 4) data = data.subspan(4); // hot spot
    return decode_dib(data, i.type == ItemType::Icon, error);
}
std::optional<Pcm> Catalog::sound(const Item& i, std::string& error) const {
    const Bytes data = raw(i);
    if (i.type == ItemType::Sound || i.type == ItemType::Music) {
        if (i.present && !data.empty()) return Pcm{kSampleRate, 1, 8, data};
        error = "the samples are missing";
        return std::nullopt;
    }
    if (i.type != ItemType::Wave) { error = "not a sound"; return std::nullopt; }
    const auto w = read_wave(data, error);
    return w ? std::optional(Pcm{w->rate, w->channels, w->bits, w->samples}) : std::nullopt;
}
} // namespace airxonix::formats
