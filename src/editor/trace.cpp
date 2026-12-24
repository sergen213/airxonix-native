#include "editor/trace.h"
#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>
#include <nlohmann/json.hpp>

namespace airxonix {
namespace {
using Json = nlohmann::json;
constexpr const char* kFormat = "airxonix-trace";
constexpr size_t kMaxSamples = 200'000, kMaxLine = 1 << 20;
constexpr float kMsPerSecond = 1000;
double tidy(float v) { return std::isfinite(v) ? std::round(double(v) * 1e4) / 1e4 : 0; }

FieldPoint place_of(gfx::Vec3 p) { return {(p.x - kFieldMinimum) / kCellSize, (p.z - kFieldMinimum) / kCellSize}; }
FieldPoint cells_per_second(float x, float z) { return {x / kCellSize * kMsPerSecond, z / kCellSize * kMsPerSecond}; }

void put(Json& list, FieldPoint p) { list.push_back(tidy(p.x)); list.push_back(tidy(p.z)); }
// Reads numbers and truth values (as 0 and 1) from a list; false when one is missing.
template <class... T> bool numbers(const Json& a, T&... out) {
    if (!a.is_array() || a.size() < sizeof...(T)) return false;
    size_t i = 0;
    return ([&] { const Json& v = a[i++]; if (!v.is_number()) return false; if constexpr (std::is_same_v<T, bool>) out = v.get<double>() != 0; else out = v.get<T>(); return true; }() && ...);
}
const Json& member(const Json& j, const char* key) { static const Json kNone; const auto it = j.find(key); return it == j.end() ? kNone : *it; }
} // namespace

const char* bonus_title(size_t kind) { constexpr const char* kNames[] = {"score", "time", "life", "slow", "accelerator", "surprise"}; return kind < std::size(kNames) ? kNames[kind] : "?"; }

const char* screen_title(Screen s) {
    constexpr const char* kTitles[] = {"unknown screen", "main menu", "options", "controls", "choice of the mode", "saving", "loading", "high scores", "information",
        "the round is shown", "play", "life lost", "level done", "mode done", "game over", "pause", "leave dialogue", "closing"};
    static_assert(std::size(kTitles) == size_t(Screen::Closing) + 1);
    return size_t(s) < std::size(kTitles) ? kTitles[size_t(s)] : "?";
}

TraceSample sample_of(const GameState& s, uint64_t tick) {
    TraceSample t;
    t.tick = tick; t.screen = s.screen; t.mode = s.mode; t.level = s.level; t.lives = s.lives; t.score = s.score; t.percent = s.percent;
    t.time_left_ms = s.time_left_ms; t.step_ms = s.step_ms; t.filled = s.filled_cells; t.filled_at_start = s.initial_filled_cells; t.goal = s.required_cells;
    t.enemy_speed_factor = s.enemy_speed_factor; t.died = s.died; t.time_over = s.time_over;
    t.keys = {s.wants_left, s.wants_forward, s.wants_right, s.wants_backward};
    t.player = place_of(s.player.position);
    t.from = {s.player.from.x, s.player.from.z}; t.to = {s.player.to.x, s.player.to.z};
    t.speed = s.player.speed * kMsPerSecond; t.speed_limit = s.player.speed_limit * kMsPerSecond; t.drawing = s.player.drawing_trail;
    for (const TrailCell& c : s.all_trail()) t.trail.push_back({c.cell_x, c.cell_z, c.burning != 0});
    for (const BallState& b : s.all_balls()) t.balls.push_back({is_hard_ball(b.kind), place_of(b.position), cells_per_second(b.velocity_x, b.velocity_z)});
    for (const MineState& m : s.all_mines()) t.mines.push_back({place_of(m.position), cells_per_second(m.velocity_x, m.velocity_z), m.position.y / kCellSize});
    const auto rover = [](const RovingEnemy& e) { return TraceRover{e.present, place_of(e.position), cells_per_second(e.velocity_x, e.velocity_z)}; };
    t.digger = rover(s.digger); t.chaser = rover(s.chaser);
    for (size_t i = 0; i < t.bonuses.size(); ++i) {
        const BonusState& b = s.bonuses[i];
        t.bonuses[i] = {b.visible, b.delay_ms, {float(b.cell.x) + 0.5f, float(b.cell.z) + 0.5f}, b.position.y / kCellSize};
    }
    t.field = std::make_shared<const FieldBytes>(s.field);
    return t;
}

std::string TraceWriter::header(int step_ms, bool custom) { return Json{{"format", kFormat}, {"version", 1}, {"step_ms", step_ms}, {"custom", custom}}.dump() + "\n"; }
std::string TraceWriter::line(const TraceSample& s) {
    Json j;
    j["t"] = s.tick;
    j["game"] = {int(s.screen), s.mode, s.level, s.lives, s.score, s.percent, s.time_left_ms, s.step_ms, s.filled, s.filled_at_start, s.goal, tidy(s.enemy_speed_factor), int(s.died), int(s.time_over)};
    j["keys"] = {int(s.keys[0]), int(s.keys[1]), int(s.keys[2]), int(s.keys[3])};
    j["player"] = {tidy(s.player.x), tidy(s.player.z), s.from.x, s.from.z, s.to.x, s.to.z, tidy(s.speed), tidy(s.speed_limit), int(s.drawing)};
    Json trail = Json::array(), balls = Json::array(), mines = Json::array(), bonuses = Json::array();
    for (const auto& c : s.trail) trail.push_back({c.x, c.z, int(c.burning)});
    for (const auto& b : s.balls) { Json e{int(b.hard)}; put(e, b.at); put(e, b.velocity); balls.push_back(std::move(e)); }
    for (const auto& m : s.mines) { Json e{tidy(m.height)}; put(e, m.at); put(e, m.velocity); mines.push_back(std::move(e)); }
    for (const auto& b : s.bonuses) { Json e{int(b.visible), b.delay_ms, tidy(b.height)}; put(e, b.at); bonuses.push_back(std::move(e)); }
    j["trail"] = std::move(trail); j["balls"] = std::move(balls); j["mines"] = std::move(mines); j["bonuses"] = std::move(bonuses);
    for (const auto& [name, r] : {std::pair{"digger", &s.digger}, {"chaser", &s.chaser}}) if (r->present) { Json e = Json::array(); put(e, r->at); put(e, r->velocity); j[name] = std::move(e); }
    if (s.field && s.field != field_) { // runs of [first cell, value, value, ...]
        Json changes = Json::array();
        for (size_t i = 0; i < s.field->size(); ++i) {
            if (field_ && (*field_)[i] == (*s.field)[i]) continue;
            if (!field_ && !(*s.field)[i]) continue;
            Json run{i};
            for (; i < s.field->size() && (field_ ? (*field_)[i] != (*s.field)[i] : (*s.field)[i] != 0); ++i) run.push_back((*s.field)[i]);
            changes.push_back(std::move(run));
        }
        if (!changes.empty()) j["field"] = std::move(changes);
        field_ = s.field;
    }
    return j.dump() + "\n";
}

bool TraceReader::feed(std::string_view line, std::string& error) {
    if (line.size() > kMaxLine) { error = "a line is too long"; return false; }
    const Json j = Json::parse(line, nullptr, false);
    if (!j.is_object()) { error = "a line is not valid"; return false; }
    if (!begun_) {
        if (member(j, "format") != kFormat || member(j, "version") != 1) { error = "this is not a recording made by airxonix-trace"; return false; }
        if (const Json& ms = member(j, "step_ms"); ms.is_number_integer()) trace_.step_ms = std::clamp(ms.get<int>(), 1, 1000);
        trace_.custom = member(j, "custom") == true;
        return begun_ = true;
    }
    if (trace_.samples.size() >= kMaxSamples) { error = "the recording is too long"; return false; }
    TraceSample s;
    int screen = 0;
    const Json &t = member(j, "t"), &keys = member(j, "keys");
    bool good = t.is_number_unsigned()
        && numbers(member(j, "game"), screen, s.mode, s.level, s.lives, s.score, s.percent, s.time_left_ms, s.step_ms, s.filled, s.filled_at_start, s.goal, s.enemy_speed_factor, s.died, s.time_over)
        && numbers(keys, s.keys[0], s.keys[1], s.keys[2], s.keys[3])
        && numbers(member(j, "player"), s.player.x, s.player.z, s.from.x, s.from.z, s.to.x, s.to.z, s.speed, s.speed_limit, s.drawing)
        && screen >= 0 && screen <= int(Screen::Closing);
    const auto list = [&](const char* key, size_t most, auto&& read) {
        const Json& entries = member(j, key);
        good = good && entries.is_array() && entries.size() <= most && std::ranges::all_of(entries, read);
    };
    list("trail", kTrailCapacity, [&](const Json& e) { TraceTrailCell c; int x = 0, z = 0; if (!numbers(e, x, z, c.burning)) return false; c.x = uint8_t(x); c.z = uint8_t(z); s.trail.push_back(c); return true; });
    list("balls", kBallCapacity, [&](const Json& e) { TraceBall b; if (!numbers(e, b.hard, b.at.x, b.at.z, b.velocity.x, b.velocity.z)) return false; s.balls.push_back(b); return true; });
    list("mines", kMineCapacity, [&](const Json& e) { TraceMine m; if (!numbers(e, m.height, m.at.x, m.at.z, m.velocity.x, m.velocity.z)) return false; s.mines.push_back(m); return true; });
    size_t kind = 0;
    list("bonuses", kBonusCount, [&](const Json& e) { TraceBonus& b = s.bonuses[kind++]; return numbers(e, b.visible, b.delay_ms, b.height, b.at.x, b.at.z); });
    for (const auto& [name, rover] : {std::pair{"digger", &s.digger}, {"chaser", &s.chaser}})
        if (const Json& e = member(j, name); !e.is_null()) { rover->present = true; good = good && numbers(e, rover->at.x, rover->at.z, rover->velocity.x, rover->velocity.z); }
    s.field = trace_.samples.empty() ? std::make_shared<const FieldBytes>() : trace_.samples.back().field;
    if (const Json& changes = member(j, "field"); good && changes.is_array()) {
        auto field = std::make_shared<FieldBytes>(*s.field);
        for (const Json& run : changes) {
            good = good && run.is_array() && !run.empty() && std::ranges::all_of(run, [](const Json& v) { return v.is_number_unsigned(); }) && run[0].get<size_t>() + run.size() - 1 <= field->size();
            for (size_t i = 1; good && i < run.size(); ++i) (*field)[run[0].get<size_t>() + i - 1] = run[i].get<uint8_t>();
        }
        s.field = std::move(field);
    }
    if (!good) { error = "a line is not valid"; return false; }
    s.tick = t.get<uint64_t>();
    s.screen = Screen(screen);
    trace_.samples.push_back(std::move(s));
    return true;
}

std::optional<Trace> load_trace(const std::filesystem::path& path, std::string& error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) { error = "cannot read " + path.string(); return std::nullopt; }
    TraceReader reader;
    std::string line;
    while (reader.trace().samples.size() < kMaxSamples && std::getline(in, line)) {
        if (reader.feed(line, error)) continue;
        if (reader.begun() && in.peek() == std::char_traits<char>::eof()) break; // the recorder was stopped while writing
        error = path.string() + ": " + error;
        return std::nullopt;
    }
    if (reader.trace().samples.empty()) { error = path.string() + " holds no recorded step"; return std::nullopt; }
    return std::move(reader.trace());
}

std::vector<TraceEvent> events_between(const TraceSample& a, const TraceSample& b) {
    std::vector<TraceEvent> out;
    const auto add = [&](const char* kind, std::string text, std::optional<FieldPoint> where = {}) { out.push_back({kind, std::move(text), where}); };
    if (a.screen != b.screen) add("round", screen_title(b.screen));
    if (a.level != b.level || a.mode != b.mode) { add("round", std::format("level {} begins", b.level)); return out; } // nothing else can be compared
    if (a.keys != b.keys) {
        std::string held;
        constexpr const char* kNames[] = {"left", "away", "right", "near"};
        for (size_t i = 0; i < b.keys.size(); ++i) if (b.keys[i]) held += (held.empty() ? "" : " + ") + std::string(kNames[i]);
        add("key", held.empty() ? "no key held" : "held: " + held);
    }
    if (b.died && !a.died) add("death", b.time_over ? "time over" : "life lost", b.player);
    if (b.lives > a.lives) add("bonus", std::format("{} lives", b.lives), b.player);
    if (!a.drawing && b.drawing) add("trail", "trail begins", b.player);
    if (a.drawing && !b.drawing && !b.died && b.screen == Screen::Play) add("trail", std::format("trail of {} cells closed", a.trail.size()), b.player);
    const auto burning = [](const TraceSample& s) { return std::ranges::count(s.trail, true, &TraceTrailCell::burning); };
    if (!burning(a) && burning(b)) {
        const auto cell = std::ranges::find(b.trail, true, &TraceTrailCell::burning);
        add("fire", "the trail burns", FieldPoint{float(cell->x) + 0.5f, float(cell->z) + 0.5f});
    }
    if (b.filled > a.filled) add("capture", std::format("{} cells captured, {} percent", b.filled - a.filled, b.percent), b.player);
    if (b.filled < a.filled) add("loss", std::format("{} cells opened, {} percent", a.filled - b.filled, b.percent));
    if (a.balls.size() == b.balls.size())
        for (size_t i = 0; i < a.balls.size(); ++i) {
            const FieldPoint &v = a.balls[i].velocity, &w = b.balls[i].velocity;
            const auto turned = [](float before, float now) { return before * now < 0 || std::abs(std::abs(before) - std::abs(now)) > 1; };
            if (std::abs(a.enemy_speed_factor - b.enemy_speed_factor) < 0.1f && (turned(v.x, w.x) || turned(v.z, w.z)))
                add("bounce", std::format("ball {} bounces", i + 1), b.balls[i].at);
        }
    for (size_t i = 0; i < b.bonuses.size(); ++i) {
        if (!a.bonuses[i].visible && b.bonuses[i].visible) add("bonus", std::format("{} appears", bonus_title(i)), b.bonuses[i].at);
        else if (a.bonuses[i].visible && !b.bonuses[i].visible) {
            const FieldPoint p = a.bonuses[i].at;
            add("bonus", std::format("{} {}", bonus_title(i), std::hypot(p.x - b.player.x, p.z - b.player.z) < 4 ? "collected" : "destroyed"), p);
        }
    }
    return out;
}
} // namespace airxonix
