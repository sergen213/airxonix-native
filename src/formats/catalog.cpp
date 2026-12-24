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
    {"texture", "Textures", "RGB565 pictures in the resource BIN/BMPPACK of program.exe"},
    {"sound", "Sounds", "8-bit mono samples at 22050 Hz: names and lengths in the resource BIN/WAVEPACK, data in music/29.mus"},
    {"music", "Music", "8-bit mono samples at 22050 Hz without a header, music/00.mus to 09.mus"},
    {"bitmap", "Bitmaps", "device-independent bitmaps in the programs' resources"},
    {"icon", "Icons", "icons and cursors in the programs' resources"},
    {"dialog", "Dialogs", "dialog templates of the engine"},
    {"resource", "Other resources", "resource groups and the three lists of the game (BIN)"},
    {"level", "Levels", "28-byte records in the resource BIN/SOUNDINF of program.exe"},
    {"scene", "Scenes", "sets of pictures or sounds the game loads together"},
    {"save", "Saves", "gameinf.bin, hscore.bin and setup.bin, written by the game"},
};

// Functions that name the pictures of a screen in their code. Addresses of the reference build; each ends where the next begins.
struct SceneInfo { const char *id, *name; uint32_t begin, end; };
constexpr SceneInfo kScenes[] = {
    {"level", "Every level", 0x4211c0, 0x4215f0},
    {"main-menu", "Main menu", 0x4215f0, 0x421810},
    {"options", "Options", 0x421810, 0x421ac0},
    {"lists", "Lists, information and saved games", 0x421ac0, 0x421bc0},
};
constexpr uint32_t kSoundNames = 0x420fb0, kSoundNamesEnd = 0x4211c0; // fills the table of names, index = sound number
constexpr uint32_t kSoundTable = 0x44bf90, kMaxSoundNumber = 127;
constexpr uint32_t kEnvironmentTable = 0x43e498, kMenuBackgroundTable = 0x43e418; // rows of 16 bytes: three names and a counter
constexpr uint32_t kMenuBackgrounds = 8;
constexpr const char* kNeverIncluded = "txr8"; // every level asks for this picture, which no known edition has
constexpr int kMusicFiles = 10;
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
std::string name_of(uint32_t tag) { // empty unless it is four characters
    std::string name;
    for (int shift = 24; shift >= 0; shift -= 8) {
        const char c = char(tag >> shift);
        if (c <= 0x20 || c > 0x7e) return {};
        name += c;
    }
    return name;
}
// Names written by the instructions of a function: into a list on the stack, a register, or a variable (`address`, else 0).
struct NameInCode { std::string name; uint32_t address = 0; };
std::vector<NameInCode> names_in(Bytes code) {
    std::vector<NameInCode> out;
    const auto number = [&](size_t at) { return Reader(code, at).read<uint32_t>(); };
    std::string in_eax;
    for (size_t i = 0; i + 5 <= code.size(); ++i) {
        size_t at = 0;
        uint32_t address = 0;
        if (code[i] == 0xc7 && code[i + 1] == 0x44 && code[i + 2] == 0x24) at = i + 4;                          // mov [esp + 8 bits], number
        else if (code[i] == 0xc7 && code[i + 1] == 0x84 && code[i + 2] == 0x24) at = i + 7;                     // mov [esp + 32 bits], number
        else if (code[i] == 0xc7 && code[i + 1] == 0x05) { at = i + 6; address = number(i + 2); }               // mov [address], number
        else if (code[i] >= 0xb8 && code[i] <= 0xbf) at = i + 1;                                                // mov register, number
        else if (code[i] == 0xa3 && !in_eax.empty()) { out.push_back({in_eax, number(i + 1)}); i += 4; continue; } // mov [address], eax
        else continue;
        const std::string name = name_of(number(at));
        if (code[i] == 0xb8) in_eax = name;
        if (name.empty()) continue;
        out.push_back({name, address});
        i = at + 3;
    }
    return out;
}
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
void Catalog::cover(const std::string& part, const std::string& file, size_t size, size_t used, Bytes rest) {
    const bool padding = all_zero(rest);
    coverage_.push_back({part, size, padding ? size : used, padding ? rest.size() : 0});
    if (!padding) report(Severity::Info, "extra-data", std::format("{} bytes at the end of {} belong to no entry of its list, so the game never uses them", rest.size(), part), "file/" + file);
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
    if (expected == "setup.bin") hide_registration(*data);
    if (real != expected) report(Severity::Info, "spelling", std::format("{} is spelled {}; it is found all the same", expected, real), "file/" + real);
    found_[expected] = real;
    Item& item = add(ItemType::File, "file/" + real, real, real, 0, data->size());
    item.details.emplace_back("Size", std::format("{} bytes", data->size()));
    return &files_.insert_or_assign(real, std::move(*data)).first->second;
}

void Catalog::textures(const PeResource& list, const std::string& file) {
    const std::string part = file + ": BIN/BMPPACK";
    pictures_ = read_picture_pack(list.data);
    if (!pictures_.error.empty()) report(Severity::Error, "truncated", part + ": " + pictures_.error, "file/" + file);
    if (pictures_.entries.size() == kMaxPackEntries) report(Severity::Warning, "full", std::format("{} has {} entries; the engine reads no more", part, kMaxPackEntries), "file/" + file);
    for (auto& e : pictures_.entries) {
        e.offset += list.offset;
        Item& i = add(ItemType::Texture, "texture/" + e.name, e.name, file, e.offset, e.pixels.size());
        i.details = {{"Picture", std::format("{} x {}", e.width, e.height)}, {"Pixel format", "RGB565, no alpha"}, {"Record", std::format("{} bytes at {:#x}", e.stored, e.offset - 16)}};
        const std::string id = i.id;
        if (id != "texture/" + e.name) report(Severity::Warning, "duplicate", std::format("{} holds two pictures named {}", part, e.name), id);
        if (e.width > 256 || e.height > 256) report(Severity::Warning, "size", std::format("texture {} is larger than a texture page", e.name), id);
        refer(id, "file/" + file, ItemType::File, Severity::Error);
    }
    if (pictures_.complete) cover(part, file, list.data.size(), pictures_.used, list.data.subspan(std::min(pictures_.used, list.data.size())));
    else coverage_.push_back({part, list.data.size(), pictures_.used, 0});
}

void Catalog::sounds(const PeResource& list, const std::vector<uint8_t>* samples, const std::string& file, const std::string& sample_file) {
    const std::string part = file + ": BIN/WAVEPACK";
    const SoundBank bank = read_sound_bank(list.data, samples ? Bytes(*samples) : Bytes{});
    if (!bank.error.empty() && (samples || !bank.complete)) report(Severity::Error, "truncated", part + ": " + bank.error, "file/" + file);
    for (const auto& s : bank.entries) {
        Item& i = add(ItemType::Sound, "sound/" + s.name, s.name, sample_file, s.offset, s.size);
        i.present = s.present;
        i.details = {{"Length", seconds(s.size)}, {"Format", "8 bit unsigned, mono, 22050 Hz"}, {"Samples", std::format("{} at {:#x}", s.size, s.offset)}};
        const std::string id = i.id;
        if (id != "sound/" + s.name) report(Severity::Warning, "duplicate", std::format("{} holds two sounds named {}", part, s.name), id);
        refer(id, "file/" + file, ItemType::File, Severity::Error);
        refer(id, "file/" + sample_file, ItemType::File, Severity::Error);
    }
    cover(part, file, list.data.size(), bank.index_used, list.data.subspan(bank.index_used));
    if (samples) cover(sample_file, sample_file, samples->size(), bank.used, Bytes(*samples).subspan(bank.used));
}

void Catalog::music(const fs::path& root) {
    for (int n = 0; n < kMusicFiles; ++n) {
        const std::string expected = std::format("music/{:02}.mus", n);
        const auto* data = load(root, expected, true);
        if (!data) continue;
        const std::string file = found_[expected], id = std::format("music/{:02}", n);
        add(ItemType::Music, id, std::format("{:02}", n), file, 0, data->size()).details = {{"Length", seconds(data->size())}, {"Format", "8 bit unsigned, mono, 22050 Hz"}};
        if (data->empty()) report(Severity::Error, "truncated", file + " is empty", id);
        refer(id, "file/" + file, ItemType::File, Severity::Error);
        coverage_.push_back({file, data->size(), data->size(), 0}); // every byte is a sample
    }
}

void Catalog::programs(const fs::path& root) {
    struct Program { const char* name; bool required; };
    for (const Program p : {Program{"program.exe", true}, {"AirXonix.exe", false}}) { // the second one only starts the first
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
            const ItemType type = r.type == "BITMAP" ? ItemType::Bitmap : r.type == "ICON" || r.type == "CURSOR" ? ItemType::Icon : r.type == "DIALOG" ? ItemType::Dialog : ItemType::OtherResource;
            Item& i = add(type, std::format("{}/{}/{}/{}", type_name(type), lower(file), lower(r.type), r.name), r.name, file, r.offset, r.size);
            i.present = !r.data.empty() || r.size == 0;
            i.details = {{"Resource type", r.type}, {"Language", std::format("{:#06x}", r.language)}, {"Data", std::format("{} bytes at {:#x}", r.size, r.offset)}};
            const std::string id = i.id;
            if (type == ItemType::Bitmap || type == ItemType::Icon) {
                if (const auto pic = picture(i, error)) i.details.emplace_back("Picture", std::format("{} x {}", pic->width, pic->height));
                else report(Severity::Warning, "picture", std::format("{} {} of {}: {}", r.type, r.name, file, error), id);
            }
            refer(id, file_id, ItemType::File, Severity::Error);
        }
        if (std::strcmp(p.name, "program.exe")) continue;
        build_ = identify_build(root / file);
        edition_ = build_ ? std::format("AirXonix 1.37, {}, {}", build_->edition, build_->language) : "unknown edition";
        if (!build_) report(Severity::Warning, "edition", "This program.exe is none of the six known builds of version 1.37. The game cannot be started with it here, and relations are not shown.", file_id);
        const auto* pictures = image->find("BIN", "BMPPACK");
        const auto* sound_list = image->find("BIN", "WAVEPACK");
        if (pictures) textures(*pictures, file); else report(Severity::Error, "missing-resource", file + " has no pictures (BIN/BMPPACK)", file_id);
        const auto* samples = load(root, "music/29.mus", true);
        if (sound_list) sounds(*sound_list, samples, file, samples ? found_["music/29.mus"] : "music/29.mus");
        else report(Severity::Error, "missing-resource", file + " has no list of sounds (BIN/WAVEPACK)", file_id);
        if (build_) references(*image);
        levels(*image);
    }
}

void Catalog::references(const PeImage& program) {
    const auto range = [&](uint32_t begin, uint32_t end) { const uint32_t from = translate(*build_, begin), to = translate(*build_, end); return from && to > from ? program.at_address(from, to - from) : Bytes{}; };
    for (const SceneInfo& s : kScenes) {
        const std::string id = std::string("scene/") + s.id;
        add(ItemType::Scene, id, s.name, {}, 0, 0).details = {{"Loaded by", std::format("program.exe {:#x}", translate(*build_, s.begin))}};
        for (const NameInCode& n : names_in(range(s.begin, s.end))) {
            const bool never = n.name == kNeverIncluded;
            refer(id, "texture/" + n.name, ItemType::Texture, never ? Severity::Info : Severity::Error, never ? "no known edition has it" : "");
        }
    }
    add(ItemType::Scene, "scene/sounds", "Sound table", {}, 0, 0).details = {{"Filled by", std::format("program.exe {:#x}", translate(*build_, kSoundNames))}};
    const uint32_t table = translate(*build_, kSoundTable);
    std::map<std::string, std::string> numbers;
    for (const NameInCode& n : names_in(range(kSoundNames, kSoundNamesEnd))) {
        const uint32_t number = (n.address - table) / 4;
        if (n.address < table || number > kMaxSoundNumber) continue;
        refer("scene/sounds", "sound/" + n.name, ItemType::Sound, Severity::Error);
        auto& text = numbers["sound/" + n.name];
        text += (text.empty() ? "" : ", ") + std::to_string(number);
    }
    for (const auto& [id, text] : numbers) items_[index_.at(id)].details.emplace_back("Number in the game", text);

    const auto rows = [&](uint32_t reference, uint32_t count, auto&& each) {
        const uint32_t address = translate(*build_, reference);
        Reader r(program.at_address(address, size_t(count) * 16));
        for (uint32_t i = 0; i < count; ++i) {
            std::array<std::string, 3> names;
            for (auto& name : names) name = name_of(r.read<uint32_t>());
            r.skip(4);
            if (r.ok()) each(i, names, address + i * 16);
        }
    };
    rows(kEnvironmentTable, uint32_t(rules::kEnvironments), [&](uint32_t i, const std::array<std::string, 3>& names, uint32_t address) {
        const std::string id = std::format("scene/environment-{}", i + 1);
        add(ItemType::Scene, id, std::format("Level pictures {}", i + 1), {}, 0, 0).details = {{"Table", std::format("program.exe {:#x}", address)}, {"Background", names[0]}, {"Open ground", names[1]}, {"Filled ground", names[2]},
            {"Choice", "by chance, among those used least"}};
        for (const auto& name : names) if (!name.empty()) refer(id, "texture/" + name, ItemType::Texture, Severity::Error);
        environments_.push_back({names[1], names[0], names[2]});
    });
    rows(kMenuBackgroundTable, kMenuBackgrounds, [&](uint32_t i, const std::array<std::string, 3>& names, uint32_t address) {
        const std::string id = std::format("scene/menu-background-{}", i + 1);
        add(ItemType::Scene, id, std::format("Menu background {}", i + 1), {}, 0, 0).details = {{"Table", std::format("program.exe {:#x}", address)}};
        for (const auto& name : names) if (!name.empty()) refer(id, "texture/" + name, ItemType::Texture, Severity::Error);
    });
    add(ItemType::Scene, "scene/music", "Music", {}, 0, 0).details = {{"Choice", "by chance, among the pieces played least"}};
    for (int n = 0; n < kMusicFiles; ++n) refer("scene/music", std::format("music/{:02}", n), ItemType::Music, Severity::Error);
}

void Catalog::levels(const PeImage& program) {
    std::string error;
    const std::string file = found_["program.exe"];
    campaign_ = read_campaign(program, error);
    if (campaign_.empty()) { report(Severity::Error, "levels", file + ": " + error, "file/" + file); return; }
    const size_t table = program.find("BIN", "SOUNDINF")->offset + offsetof(LevelTable, levels);
    for (const CampaignLevel& c : campaign_levels(campaign_)) {
        CustomLevel level;
        level.record = campaign_.records[c.record];
        const LevelRecord& r = level.record;
        const FieldAnalysis field = analyse(level);
        const std::string id = std::format("level/{}/{}", c.mode + 1, c.number);
        Item& i = add(ItemType::Level, id, std::format("{} {}", campaign_.modes[c.mode].name, c.number), file, table + c.record * sizeof(LevelRecord), sizeof(LevelRecord));
        i.details = {{"Record", std::to_string(c.record)}, {"Balls", std::format("{} soft, {} hard, {} cells per second", r.soft_ball_count, r.hard_ball_count, r.ball_speed)},
            {"Mines", std::format("{}, {} cells per second", r.mine_count, r.mine_speed)}, {"Chaser, digger", std::format("{}, {}", r.chaser_speed ? std::format("speed {}", r.chaser_speed) : "none", r.digger_speed ? std::format("speed {}", r.digger_speed) : "none")},
            {"Obstacles", std::to_string(rules::kObstacles - std::ranges::count(r.obstacle_shape, int8_t(ObstacleShape::None)))}, {"Goal", std::format("{} of {} open cells", field.goal, field.open_count)}};
        for (const Problem& p : validate(level))
            if (p.severity == Severity::Error) report(Severity::Error, "level", id + ": " + p.text, id);
        if (index_.contains("scene/level")) refer(id, "scene/level", ItemType::Scene, Severity::Error);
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
            if (const auto o = read_options(*data, error)) {
                odd = check(*o);
                const auto used = std::ranges::count_if(std::span(o->slots).first(kSaveSlotCount), [](const SaveSlot& slot) { return slot.used != 0; });
                i.details = {{"Game speed", std::format("{:.0f} of 1000", o->speed)}, {"Sound, music", std::format("{:.0f}, {:.0f} of 1000", o->sound_volume, o->music_volume)},
                    {"Speech", o->speech ? "on" : "off"}, {"Saved games", std::to_string(used)}};
            }
        } else if (i.name == "hscore.bin") {
            if (const auto scores = read_high_scores(*data, error)) {
                odd = check(*scores);
                for (size_t mode = 0; mode < campaign_.modes.size(); ++mode)
                    i.details.emplace_back(campaign_.modes[mode].name, scores->tables[mode].scores[0] ? std::format("best {} by {}", scores->tables[mode].scores[0], score_name(scores->tables[mode], 0)) : "no score");
            }
        } else if (const auto s = read_setup(*data, error)) {
            explained = offsetof(SetupFile, registration);
            i.details = {{"Sound", s->sound ? "on" : "off"}, {"Joystick", s->joystick ? "on" : "off"}, {"Display devices", std::to_string(s->devices.size())}, {"Private", std::format("last {} bytes: never read, shown or copied", sizeof(SetupFile::registration))}};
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
    c.music(root);
    c.programs(root);
    c.saves(root, save_dir);
    c.other_files(root);
    if (c.build_)
        for (const Item& i : c.items_)
            if ((i.type == ItemType::Texture || i.type == ItemType::Sound) && i.used_by.empty() && i.present)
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
    error = "not a sound";
    return std::nullopt;
}
} // namespace airxonix::formats
