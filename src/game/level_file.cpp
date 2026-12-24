// The *.axxlevel text format and *.axxpack packages. See docs/level-editor.md for the schema.
#include "game/levels.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <format>
#include <iterator>
#include <memory>
#include <archive.h>
#include <archive_entry.h>
#include <nlohmann/json.hpp>
#include "core/atomic_file.h"

namespace airxonix {
namespace {
using Json = nlohmann::ordered_json;
constexpr const char* kLevelFormat = "airxonix-level";
constexpr const char* kPackFormat = "airxonix-pack";
constexpr int kPackFormatVersion = 1;
constexpr size_t kMaxLevelBytes = 1 << 20, kMaxPackLevels = 200, kMaxText = 4000;

constexpr const char* kShapeNames[] = {"none", "rectangle", "circle"};
constexpr const char* kBonusNames[] = {"score", "time", "life", "slow", "accelerator", "surprise"}; // BonusKind

// Shortest text that reads back as the same float.
double tidy(float v) { return std::stod(std::format("{}", v)); }

// Typed access that remembers the first mistake with its place.
class Fields {
public:
    Fields(const Json& object, std::string path, std::string& error) : object_(object), path_(std::move(path)), error_(error) {
        if (!object.is_object()) fail("", "must be an object");
    }
    bool ok() const { return error_.empty(); }
    void fail(std::string_view key, std::string_view what) const {
        if (error_.empty()) error_ = std::format("{}{}{}: {}", path_, path_.empty() || key.empty() ? "" : ".", key, what);
    }
    const Json* get(const char* key) const {
        if (!object_.is_object()) return nullptr;
        const auto it = object_.find(key);
        return it == object_.end() ? nullptr : &*it;
    }
    Fields child(const char* key) const {
        static const Json kEmpty = Json::object();
        const Json* v = get(key);
        return Fields(v ? *v : kEmpty, path_.empty() ? key : path_ + "." + key, error_);
    }
    void text(const char* key, std::string& out) const {
        const Json* v = get(key);
        if (!v) return;
        if (!v->is_string()) return fail(key, "must be text");
        out = v->get<std::string>();
        if (out.size() > kMaxText) fail(key, "is too long");
    }
    template <class T> void whole(const char* key, T& out, int low, int high) const {
        const Json* v = get(key);
        if (!v) return;
        if (!read_whole(*v, low, high, out)) fail(key, std::format("must be a whole number from {} to {}", low, high));
    }
    void number(const char* key, float& out) const {
        const Json* v = get(key);
        if (!v) return;
        if (!v->is_number() || !(std::abs(v->get<double>()) < 1e6)) return fail(key, "must be a number");
        out = v->get<float>();
    }
    // Objects in a list, each with its own place in error messages.
    template <class F> void each(const char* key, size_t most, F&& read) const {
        const Json* v = get(key);
        if (!v) return;
        if (!v->is_array()) return fail(key, "must be a list");
        if (v->size() > most) return fail(key, std::format("has {} entries, at most {} fit", v->size(), most));
        for (size_t i = 0; ok() && i < v->size(); ++i) read(Fields((*v)[i], std::format("{}{}{}[{}]", path_, path_.empty() ? "" : ".", key, i), error_));
    }
    template <class T> static bool read_whole(const Json& v, int low, int high, T& out) {
        if (!v.is_number_integer() || (v.is_number_unsigned() && v.get<uint64_t>() > uint64_t(INT32_MAX))) return false;
        const auto n = v.get<int64_t>();
        if (n < low || n > high) return false;
        out = T(n);
        return true;
    }

private:
    const Json& object_; // the caller keeps it alive
    std::string path_;
    std::string& error_;
};

bool check_header(const Json& j, const char* format, int version, std::string& error) {
    if (!j.is_object() || !j.contains("format") || j["format"] != format) { error = std::format("this is not an {} file", format); return false; }
    if (!j.contains("version") || !j["version"].is_number_integer() || j["version"].get<int64_t>() < 1) { error = "the format version is missing"; return false; }
    if (j["version"].get<int64_t>() > version) { error = std::format("format version {} is newer than this program understands ({})", j["version"].get<int64_t>(), version); return false; }
    return true;
}
std::optional<std::string> read_file(const std::filesystem::path& path, size_t most, std::string& error) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    const auto size = in ? std::streamoff(in.tellg()) : -1;
    if (size < 0) { error = "cannot read " + path.string(); return std::nullopt; }
    if (size_t(size) > most) { error = path.string() + " is too large for a level"; return std::nullopt; }
    std::string s(size_t(size), '\0');
    in.seekg(0);
    if (!in.read(s.data(), size)) { error = "cannot read " + path.string(); return std::nullopt; }
    return s;
}
std::string file_stem(std::string_view name, size_t index) { // for names inside a pack
    std::string s;
    for (const char c : name.substr(0, 40)) {
        const auto u = uint8_t(c);
        if (std::isalnum(u) && u < 0x80) s += char(std::tolower(u));
        else if (!s.empty() && s.back() != '-') s += '-';
    }
    while (!s.empty() && s.back() == '-') s.pop_back();
    return std::format("{:02}-{}", index + 1, s.empty() ? "level" : s);
}
std::string dump(const Json& j) { return j.dump(1, ' ', false, Json::error_handler_t::replace) + "\n"; }
} // namespace

std::string to_text(const CustomLevel& l) {
    const LevelRecord& r = l.record;
    Json j;
    j["format"] = kLevelFormat; j["version"] = kLevelFormatVersion;
    j["name"] = l.name; j["author"] = l.author; j["description"] = l.description;
    j["balls"] = {{"speed", r.ball_speed}, {"soft", r.soft_ball_count}, {"hard", r.hard_ball_count}};
    if (!l.ball_starts.empty()) {
        Json starts = Json::array();
        for (const BallStart& b : l.ball_starts) starts.push_back({{"kind", b.hard ? "hard" : "soft"}, {"cell", {tidy(b.at.x), tidy(b.at.z)}}, {"heading", tidy(b.heading)}});
        j["balls"]["starts"] = starts;
    }
    j["mines"] = {{"speed", r.mine_speed}, {"count", r.mine_count}};
    j["chaser"] = {{"speed", r.chaser_speed}};
    j["digger"] = {{"speed", r.digger_speed}};
    j["obstacles"] = Json::array();
    for (int i = 0; i < rules::kObstacles; ++i)
        if (!is_empty_obstacle(r, i)) j["obstacles"].push_back({{"shape", kShapeNames[std::clamp<int>(r.obstacle_shape[i], 0, 2)]}, {"centre", {r.obstacle_centre_x[i], r.obstacle_centre_z[i]}}, {"size", r.obstacle_half_size[i]}});
    if (l.filled_cells.any()) {
        Json rows = Json::array();
        for (int z = kFieldCells; z-- > 0;) { // the far edge comes first, as on the screen
            std::string row;
            for (int x = 0; x < kFieldCells; ++x) row += l.filled_cells[cell_index(x, z)] ? '#' : '.';
            rows.push_back(row);
        }
        j["filled_cells"] = rows;
    }
    if (l.player_start) j["player"] = {{"start", {l.player_start->x, l.player_start->z}}};
    j["goal"] = {{"time_limit", l.time_limit}, {"required_percent", l.required_percent}};
    Json delays;
    for (size_t i = 0; i < l.first_bonus_delays.size(); ++i) if (l.first_bonus_delays[i]) delays[kBonusNames[i]] = l.first_bonus_delays[i];
    if (!delays.is_null()) j["first_bonuses_ms"] = delays;
    if (l.environment) j["environment"] = l.environment;
    return dump(j);
}

std::optional<CustomLevel> parse_level(std::string_view text, std::string& error) {
    error.clear();
    const Json j = Json::parse(text, nullptr, false, true);
    if (j.is_discarded()) { error = "the file is not valid JSON"; return std::nullopt; }
    if (!check_header(j, kLevelFormat, kLevelFormatVersion, error)) return std::nullopt;
    constexpr int kByte = INT8_MAX; // record fields are signed bytes
    CustomLevel l;
    LevelRecord& r = l.record;
    const Fields f(j, "", error);
    f.text("name", l.name); f.text("author", l.author); f.text("description", l.description);
    const Fields balls = f.child("balls");
    balls.whole("speed", r.ball_speed, 0, kByte); balls.whole("soft", r.soft_ball_count, 0, kByte); balls.whole("hard", r.hard_ball_count, 0, kByte);
    balls.each("starts", kBallCapacity, [&](const Fields& b) {
        BallStart start;
        if (const Json* kind = b.get("kind"); !kind || (*kind != "soft" && *kind != "hard")) b.fail("kind", "must be \"soft\" or \"hard\"");
        else start.hard = *kind == "hard";
        const Json* cell = b.get("cell");
        if (!cell || !cell->is_array() || cell->size() != 2 || !(*cell)[0].is_number() || !(*cell)[1].is_number()) return b.fail("cell", "must be [x, z]");
        start.at = {(*cell)[0].get<float>(), (*cell)[1].get<float>()};
        if (!(start.at.x >= 0 && start.at.x <= kFieldCells && start.at.z >= 0 && start.at.z <= kFieldCells)) return b.fail("cell", "must lie on the field, 0 to 64");
        b.number("heading", start.heading);
        l.ball_starts.push_back(start);
    });
    const Fields mines = f.child("mines");
    mines.whole("speed", r.mine_speed, 0, kByte); mines.whole("count", r.mine_count, 0, kByte);
    f.child("chaser").whole("speed", r.chaser_speed, 0, kByte);
    f.child("digger").whole("speed", r.digger_speed, 0, kByte);
    int count = 0;
    f.each("obstacles", size_t(rules::kObstacles), [&](const Fields& o) {
        const Json* shape = o.get("shape");
        const auto known = std::ranges::find_if(kShapeNames, [&](const char* name) { return shape && *shape == name; });
        if (known == std::end(kShapeNames) || known == std::begin(kShapeNames)) return o.fail("shape", "must be \"rectangle\" or \"circle\"");
        r.obstacle_shape[count] = int8_t(known - std::begin(kShapeNames));
        const Json* centre = o.get("centre");
        if (!centre || !centre->is_array() || centre->size() != 2 || !Fields::read_whole((*centre)[0], 0, kFieldCells, r.obstacle_centre_x[count]) || !Fields::read_whole((*centre)[1], 0, kFieldCells, r.obstacle_centre_z[count]))
            return o.fail("centre", "must be [x, z] with whole numbers from 0 to 64");
        o.whole("size", r.obstacle_half_size[count], 1, kFieldCells);
        ++count;
    });
    if (const Json* rows = f.get("filled_cells")) {
        bool good = rows->is_array() && rows->size() == size_t(kFieldCells);
        for (int row = 0; good && row < kFieldCells; ++row) {
            const Json& line = (*rows)[size_t(row)];
            good = line.is_string() && line.get_ref<const std::string&>().size() == size_t(kFieldCells);
            for (int x = 0; good && x < kFieldCells; ++x) {
                const char c = line.get_ref<const std::string&>()[size_t(x)];
                good = c == '#' || c == '.';
                l.filled_cells[cell_index(x, kFieldCells - 1 - row)] = c == '#';
            }
        }
        if (!good) f.fail("filled_cells", "must be 64 lines of 64 characters, '#' or '.'");
    }
    const Fields player = f.child("player");
    if (const Json* start = player.get("start")) {
        FieldCellIndex cell;
        if (!start->is_array() || start->size() != 2 || !Fields::read_whole((*start)[0], kPlayerMinimumCell, kPlayerMaximumCell, cell.x) || !Fields::read_whole((*start)[1], kPlayerMinimumCell, kPlayerMaximumCell, cell.z))
            player.fail("start", std::format("must be [x, z] with whole numbers from {} to {}", kPlayerMinimumCell, kPlayerMaximumCell));
        else l.player_start = cell;
    }
    const Fields goal = f.child("goal");
    goal.whole("time_limit", l.time_limit, rules::kMinimumTimeLimit, rules::kMaximumTimeLimit);
    goal.whole("required_percent", l.required_percent, 1, 100);
    const Fields delays = f.child("first_bonuses_ms");
    for (size_t i = 0; i < l.first_bonus_delays.size(); ++i) delays.whole(kBonusNames[i], l.first_bonus_delays[i], 0, rules::kMaximumBonusDelay);
    f.whole("environment", l.environment, 0, rules::kEnvironments);
    return error.empty() ? std::optional(std::move(l)) : std::nullopt;
}

bool save_level(const CustomLevel& level, const std::filesystem::path& path, std::string& error) {
    if (axy::write_file_atomic(path, to_text(level))) return true;
    error = "cannot write " + path.string();
    return false;
}

bool save_pack(const LevelPack& pack, const std::filesystem::path& path, std::span<const LevelRecord> originals, std::string& error) {
    if (pack.levels.empty() || pack.levels.size() > kMaxPackLevels) { error = std::format("a pack holds 1 to {} levels", kMaxPackLevels); return false; }
    for (const CustomLevel& level : pack.levels) {
        if (const auto problems = validate(level); !playable(problems)) { error = std::format("{} has errors: {}", level.name, problems.front().text); return false; }
        if (copies_original(level, originals)) { error = level.name + " is a copy of an original level"; return false; }
    }
    std::vector<std::pair<std::string, std::string>> files;
    Json index;
    index["format"] = kPackFormat; index["version"] = kPackFormatVersion;
    index["name"] = pack.name; index["author"] = pack.author; index["description"] = pack.description;
    index["levels"] = Json::array();
    for (size_t i = 0; i < pack.levels.size(); ++i) {
        const std::string name = "levels/" + file_stem(pack.levels[i].name, i) + ".axxlevel";
        index["levels"].push_back(name);
        files.emplace_back(name, to_text(pack.levels[i]));
    }
    files.emplace(files.begin(), "pack.json", dump(index));

    size_t room = 4096; // stored or deflated text never grows beyond this
    for (const auto& [name, text] : files) room += text.size() + 2 * name.size() + 1024;
    std::string zip(room, '\0');
    size_t used = 0;
    const std::unique_ptr<archive, decltype(&archive_write_free)> a(archive_write_new(), archive_write_free);
    const std::unique_ptr<archive_entry, decltype(&archive_entry_free)> e(archive_entry_new(), archive_entry_free);
    bool ok = archive_write_set_format_zip(a.get()) == ARCHIVE_OK && archive_write_open_memory(a.get(), zip.data(), zip.size(), &used) == ARCHIVE_OK;
    for (const auto& [name, text] : files) {
        archive_entry_clear(e.get());
        archive_entry_set_pathname(e.get(), name.c_str());
        archive_entry_set_size(e.get(), la_int64_t(text.size()));
        archive_entry_set_filetype(e.get(), AE_IFREG);
        archive_entry_set_perm(e.get(), 0644);
        ok = ok && archive_write_header(a.get(), e.get()) == ARCHIVE_OK && archive_write_data(a.get(), text.data(), text.size()) == la_ssize_t(text.size());
    }
    ok = ok && archive_write_close(a.get()) == ARCHIVE_OK;
    if (!ok) { error = std::format("cannot build the package: {}", archive_error_string(a.get()) ? archive_error_string(a.get()) : "unknown error"); return false; }
    if (axy::write_file_atomic(path, std::string_view(zip.data(), used))) return true;
    error = "cannot write " + path.string();
    return false;
}

std::optional<LevelPack> load_pack(const std::filesystem::path& path, std::string& error) {
    const auto file = read_file(path, 16 << 20, error);
    if (!file) return std::nullopt;
    const std::unique_ptr<archive, decltype(&archive_read_free)> a(archive_read_new(), archive_read_free);
    archive_read_support_format_zip(a.get());
    if (archive_read_open_memory(a.get(), file->data(), file->size()) != ARCHIVE_OK) { error = path.string() + " is not a level package"; return std::nullopt; }
    std::vector<std::pair<std::string, std::string>> files;
    archive_entry* e = nullptr;
    int status;
    while ((status = archive_read_next_header(a.get(), &e)) == ARCHIVE_OK) {
        const char* name = archive_entry_pathname(e);
        if (!name || archive_entry_filetype(e) != AE_IFREG) continue;
        if (files.size() > kMaxPackLevels) { error = "the package has too many files"; return std::nullopt; }
        std::string text;
        char buffer[16384];
        la_ssize_t n;
        while ((n = archive_read_data(a.get(), buffer, sizeof buffer)) > 0) {
            text.append(buffer, size_t(n));
            if (text.size() > kMaxLevelBytes) { error = std::format("{} in the package is too large", name); return std::nullopt; }
        }
        if (n < 0) { error = std::format("{} in the package is damaged", name); return std::nullopt; }
        files.emplace_back(name, std::move(text));
    }
    const auto find = [&](std::string_view name) {
        const auto it = std::ranges::find(files, name, &std::pair<std::string, std::string>::first);
        return it == files.end() ? nullptr : &it->second;
    };
    const std::string* index = find("pack.json");
    if (!index) { error = status == ARCHIVE_EOF ? path.string() + " has no pack.json" : path.string() + " is damaged"; return std::nullopt; }
    const Json j = Json::parse(*index, nullptr, false, true);
    if (j.is_discarded()) { error = "pack.json is not valid JSON"; return std::nullopt; }
    if (!check_header(j, kPackFormat, kPackFormatVersion, error)) return std::nullopt;
    LevelPack pack;
    error.clear();
    const Fields f(j, "", error);
    f.text("name", pack.name); f.text("author", pack.author); f.text("description", pack.description);
    const Json* levels = f.get("levels");
    if (!levels || !levels->is_array() || levels->empty()) f.fail("levels", "must list the level files");
    if (!error.empty()) return std::nullopt;
    for (const Json& name : *levels) {
        const std::string* text = name.is_string() ? find(name.get_ref<const std::string&>()) : nullptr;
        if (!text) { error = "pack.json lists a level that is not in the package"; return std::nullopt; }
        auto level = parse_level(*text, error);
        if (!level) { error = name.get<std::string>() + ": " + error; return std::nullopt; }
        pack.levels.push_back(std::move(*level));
    }
    return pack;
}

std::optional<CustomLevel> load_level(const std::filesystem::path& path, std::string& error) {
    if (path.extension() == kPackExtension) {
        auto pack = load_pack(path, error);
        return pack ? std::optional(std::move(pack->levels.front())) : std::nullopt;
    }
    const auto text = read_file(path, kMaxLevelBytes, error);
    if (!text) return std::nullopt;
    auto level = parse_level(*text, error);
    if (!level) error = path.filename().string() + ": " + error;
    return level;
}
} // namespace airxonix
