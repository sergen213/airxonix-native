#include "editor/trace.h"
#include <cmath>
#include <fstream>
#include <nlohmann/json.hpp>

namespace airxonix {
namespace {
using Json = nlohmann::json;
constexpr const char* kFormat = "airxonix-trace";
constexpr size_t kMaxSamples = 200'000, kMaxLine = 1 << 20;
double tidy(float v) { return std::round(double(v) * 1e6) / 1e6; }

// Reads numbers from an array; false when one is missing.
template <class... T> bool numbers(const Json& a, T&... out) {
    if (!a.is_array() || a.size() < sizeof...(T)) return false;
    size_t i = 0;
    return ([&] { const Json& v = a[i++]; if (!v.is_number()) return false; out = v.get<T>(); return true; }() && ...);
}
} // namespace

std::string trace_header(const Trace& t) {
    Json stumps = Json::array();
    for (const auto& s : t.stumps) stumps.push_back({tidy(s.x), tidy(s.z)});
    std::string walls;
    for (const uint8_t w : t.walls) walls += w ? '#' : '.';
    return Json{{"format", kFormat}, {"version", 1}, {"mode", t.mode}, {"step_ms", t.step_ms}, {"required", tidy(t.required_length)}, {"walls", walls}, {"stumps", stumps}}.dump() + "\n";
}
std::string trace_line(const TraceSample& s) {
    Json nodes = Json::array(), items = Json::array();
    for (const auto& n : s.nodes) nodes.push_back({tidy(n.x), tidy(n.y), tidy(n.z), tidy(n.heading), tidy(n.distance)});
    for (const auto& i : s.items) items.push_back({i.kind, tidy(i.x), tidy(i.y), tidy(i.z)});
    return Json{{"t", s.tick}, {"game", {s.screen, s.level, s.score, s.lives, int(s.exit_open)}},
        {"snake", {tidy(s.length), tidy(s.target_length), tidy(s.speed), tidy(s.heading), tidy(s.direction), tidy(s.head_yaw), tidy(s.mouth), tidy(s.time_left)}},
        {"nodes", nodes}, {"items", items}}.dump() + "\n";
}

std::optional<Trace> load_trace(const std::filesystem::path& path, std::string& error) {
    std::ifstream in(path, std::ios::binary);
    std::string line;
    if (!in || !std::getline(in, line)) { error = "cannot read " + path.string(); return std::nullopt; }
    const Json h = Json::parse(line, nullptr, false);
    if (!h.is_object() || h.value("format", Json()) != kFormat || h.value("version", Json()) != 1) { error = path.string() + " is not a recording made by airxonix-trace"; return std::nullopt; }
    Trace t;
    if (h.contains("mode") && h["mode"].is_number_integer()) t.mode = h["mode"].get<int>();
    if (h.contains("step_ms") && h["step_ms"].is_number_integer()) t.step_ms = h["step_ms"].get<int>();
    if (h.contains("required") && h["required"].is_number()) t.required_length = h["required"].get<float>();
    if (h.contains("walls") && h["walls"].is_string() && h["walls"].get_ref<const std::string&>().size() == 400)
        for (const char c : h["walls"].get_ref<const std::string&>()) t.walls.push_back(c == '#');
    else t.walls.assign(400, 0);
    if (h.contains("stumps") && h["stumps"].is_array())
        for (const Json& s : h["stumps"]) { axy::gfx::Vec3 p; if (numbers(s, p.x, p.z)) t.stumps.push_back(p); }
    while (t.samples.size() < kMaxSamples && std::getline(in, line)) {
        if (line.size() > kMaxLine) { error = path.string() + " is damaged"; return std::nullopt; }
        const Json j = Json::parse(line, nullptr, false);
        TraceSample s;
        int open = 0;
        const bool good = j.is_object() && j.contains("t") && j["t"].is_number_unsigned() && j.contains("game") && j.contains("snake") && j.contains("nodes") && j["nodes"].is_array()
            && numbers(j["game"], s.screen, s.level, s.score, s.lives, open)
            && numbers(j["snake"], s.length, s.target_length, s.speed, s.heading, s.direction, s.head_yaw, s.mouth, s.time_left);
        if (!good) {
            if (in.peek() == std::char_traits<char>::eof()) break; // the recorder was stopped while writing
            error = path.string() + " is damaged";
            return std::nullopt;
        }
        s.tick = j["t"].get<uint64_t>();
        s.exit_open = open;
        for (const Json& n : j["nodes"]) { TraceNode v; if (numbers(n, v.x, v.y, v.z, v.heading, v.distance)) s.nodes.push_back(v); }
        if (j.contains("items") && j["items"].is_array())
            for (const Json& n : j["items"]) { TraceItem v; if (numbers(n, v.kind, v.x, v.y, v.z)) s.items.push_back(v); }
        t.samples.push_back(std::move(s));
    }
    if (t.samples.empty()) { error = path.string() + " holds no recorded step"; return std::nullopt; }
    return t;
}
} // namespace airxonix
