#include "app/replay.h"
#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <format>
#include <fstream>
#include <nlohmann/json.hpp>
#include <sstream>
#include "core/atomic_file.h"

namespace airxonix {
namespace {
std::string to_hex(std::string_view s) { std::string o; o.reserve(s.size() * 2); for (const char c : s) o += std::format("{:02x}", uint8_t(c)); return o; }
bool from_hex(std::string_view s, std::string& out) {
    if (s.size() % 2) return false;
    out.resize(s.size() / 2);
    for (size_t i = 0; i < out.size(); ++i) {
        uint8_t v = 0;
        const auto [p, ec] = std::from_chars(s.data() + i * 2, s.data() + i * 2 + 2, v, 16);
        if (ec != std::errc{} || p != s.data() + i * 2 + 2) return false;
        out[i] = char(v);
    }
    return true;
}
} // namespace

// Text, one record per line: "AXYREPLAY 1", a JSON header, then "<step> <kind> <fields>" in step order, and a last record "E <count>".
bool Replay::save(const std::filesystem::path& path, std::string& error) const {
    nlohmann::ordered_json h;
    h["game"] = game; h["edition"] = edition; h["application"] = application; h["created"] = created; h["step_ms"] = step_ms; h["screen_height"] = screen_height;
    h["aspect"] = aspect; h["clock_start"] = clock_start; h["steps"] = steps; h["mode"] = mode; h["level"] = level; h["score"] = score; h["profile"] = profile;
    if (!custom_level.empty()) h["custom_level"] = custom_level;
    h["files"] = nlohmann::ordered_json::object();
    for (const auto& [name, data] : files) h["files"][name] = to_hex(data);
    for (const auto& m : marks) h["marks"].push_back({{"step", m.step}, {"kind", m.kind}, {"value", m.value}});
    std::string out = std::format("AXYREPLAY {}\n{}\n", kVersion, h.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
    size_t k = 0;
    const auto hashes_until = [&](uint64_t step) { for (; k < hashes.size() && hashes[k].first <= step; ++k) out += std::format("{} H {:016x}\n", hashes[k].first, hashes[k].second); };
    for (const auto& [step, e] : events) {
        hashes_until(step);
        switch (e.type) {
        case InputEvent::Key: out += std::format("{} K {} {} {}\n", step, e.a, e.b, e.c); break;
        case InputEvent::Mouse: out += std::format("{} M {} {}\n", step, e.a, e.b); break;
        case InputEvent::Button: out += std::format("{} B {} {}\n", step, e.a, e.b); break;
        case InputEvent::Text: out += std::format("{} T {}\n", step, to_hex(e.text)); break;
        }
    }
    hashes_until(~0ull);
    out += std::format("{} E {}\n", steps, events.size() + hashes.size()); // an interrupted copy lacks this line
    if (axy::write_file_atomic(path, out)) return true;
    error = "cannot write " + path.string();
    return false;
}
bool Replay::load(const std::filesystem::path& path, Replay& r, std::string& error) {
    std::ifstream in(path, std::ios::binary);
    std::string line;
    const auto fail = [&](std::string_view why) { error = path.filename().string() + ": " + std::string(why); return false; };
    if (!std::getline(in, line) || !line.starts_with("AXYREPLAY ")) return fail("not a replay");
    if (line != std::format("AXYREPLAY {}", kVersion)) return fail("made by another version of this program");
    std::getline(in, line);
    const auto h = nlohmann::json::parse(line, nullptr, false);
    if (!h.is_object()) return fail("damaged header");
    r = {};
    try {
        r.game = h.at("game"); r.edition = h.at("edition"); r.application = h.value("application", ""); r.created = h.value("created", "");
        r.step_ms = h.at("step_ms"); r.screen_height = h.at("screen_height"); r.aspect = h.at("aspect"); r.clock_start = h.at("clock_start"); r.steps = h.at("steps");
        r.mode = h.value("mode", -1); r.level = h.value("level", 0); r.score = h.value("score", 0); r.profile = h.value("profile", ""); r.custom_level = h.value("custom_level", "");
        for (const auto& [name, data] : h.at("files").items()) {
            // Written into the game's folder later, so nothing but the game's small save files.
            if (std::ranges::find(kFiles, name) == std::end(kFiles)) return fail("unexpected file " + name);
            if (!from_hex(data.get_ref<const std::string&>(), r.files[name]) || r.files[name].size() > 65536) return fail("damaged file data");
        }
        if (h.contains("marks")) for (const auto& m : h["marks"]) r.marks.push_back({m.at("step"), m.at("kind"), m.at("value")});
    } catch (const nlohmann::json::exception&) { return fail("damaged header"); }
    if (r.step_ms < 5 || r.step_ms > 20 || r.aspect < 1 || r.aspect > 4) return fail("values out of range");
    bool complete = false;
    while (!complete && std::getline(in, line)) {
        std::istringstream s(line);
        uint64_t step = 0;
        char kind = 0;
        std::string text;
        InputEvent e;
        bool ok = bool(s >> step >> kind);
        switch (kind) {
        case 'K': e.type = InputEvent::Key; ok = ok && s >> e.a >> e.b >> e.c && e.a > 0 && e.a < 256 && e.b >= 0 && e.b <= 2; break;
        case 'M': e.type = InputEvent::Mouse; ok = ok && s >> e.a >> e.b && std::abs(e.a) < 100'000 && std::abs(e.b) < 100'000; break;
        case 'B': e.type = InputEvent::Button; ok = ok && s >> e.a >> e.b && e.a >= 0 && e.a < 3; break;
        case 'T': e.type = InputEvent::Text; ok = ok && s >> text && from_hex(text, e.text); break;
        case 'H': {
            uint64_t v = 0;
            ok = ok && s >> std::hex >> v;
            if (ok) r.hashes.emplace_back(step, v);
            break;
        }
        case 'E': {
            size_t count = 0;
            ok = ok && s >> count && count == r.events.size() + r.hashes.size();
            complete = ok;
            break;
        }
        default: ok = false;
        }
        if (!ok) return fail("damaged record");
        if (kind == 'H' || kind == 'E') continue;
        if (!r.events.empty() && step < r.events.back().step) return fail("records out of order");
        r.events.push_back({step, std::move(e)});
    }
    return complete || fail("the end of the file is missing");
}
} // namespace airxonix
