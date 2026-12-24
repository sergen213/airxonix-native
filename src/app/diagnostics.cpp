#include "app/diagnostics.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <regex>
#include <set>
#include <sstream>
#include <sys/utsname.h>
#include "app/replay.h"
#include "installer/child.h"
#include "launcher/media.h"
#include "launcher/profiles.h"
#include "version.h"

namespace fs = std::filesystem;
namespace gfx = axy::gfx;
namespace airxonix {
namespace {
std::string cpu_name() {
    std::ifstream in("/proc/cpuinfo");
    for (std::string l; std::getline(in, l);) if (l.starts_with("model name")) return l.substr(l.find(':') + 2);
    return "unknown";
}
std::string json_string(std::string_view s) {
    std::string r = "\"";
    for (const char c : s) {
        if (c == '"' || c == '\\') { r += '\\'; r += c; }
        else if (c == '\n') r += "\\n";
        else if (uint8_t(c) < 32) r += std::format("\\u{:04x}", int(c));
        else r += c;
    }
    return r + '"';
}
// The home directory, names of people and profiles, and where things are kept do not belong into a report.
std::string redacted(std::string s, const CommandLine* c = nullptr) {
    const auto replace_all = [&](const std::string& what, const char* with) { if (what.size() > 1) for (size_t p = 0; (p = s.find(what, p)) != s.npos; p += std::strlen(with)) s.replace(p, what.size(), with); };
    if (c) { replace_all(c->settings.game_dir.string(), "<game>"); replace_all(c->paths.data.string(), "<data>"); replace_all(c->paths.config.string(), "<config>"); }
    if (const char* home = std::getenv("HOME")) replace_all(home, "~");
    s = std::regex_replace(s, std::regex("(profile *= *|directory *= *|saves *= *|device *= *)([^\\n]+)"), "$1<set>");
    s = std::regex_replace(s, std::regex("(profiles|ghosts)/[^/\\n]+"), "$1/<name>");
    if (const char* user = std::getenv("USER"); user && std::strlen(user) > 1) s = std::regex_replace(s, std::regex("/" + std::regex_replace(std::string(user), std::regex("[^A-Za-z0-9_-]"), ".") + "(/|\\b)"), "/<user>$1");
    return s;
}
axy::installer::Installer installer(const CommandLine& c) { return {game_description(), c.paths}; }

struct Run { int status = -1; std::map<std::string, std::string> values; std::string output; double ms = 0;
    double number(const std::string& k) const { const auto i = values.find(k); return i == values.end() ? 0 : std::atof(i->second.c_str()); }
    std::string text(const std::string& k) const { const auto i = values.find(k); return i == values.end() ? "" : i->second; }
    std::vector<std::string> hashes() const { std::vector<std::string> h; for (const auto& [k, v] : values) if (k.starts_with("hash@")) h.push_back(k + " " + v); return h; }
};
} // namespace

std::string runtime_info(const CommandLine& c) {
    std::ostringstream o;
    utsname u{}; ::uname(&u);
    o << "airxonix-native " << AXY_VERSION << "\n";
    o << "system " << u.sysname << ' ' << u.release << ' ' << u.machine << "\n";
    std::ifstream os("/etc/os-release");
    for (std::string l; std::getline(os, l);) if (l.starts_with("PRETTY_NAME=")) o << "distribution " << l.substr(13, l.size() - 14) << "\n";
    o << "processor " << cpu_name() << "\n";
    const auto env = [&](const char* name) { if (const char* v = std::getenv(name)) o << name << ' ' << v << "\n"; };
    env("XDG_SESSION_TYPE"); env("XDG_CURRENT_DESKTOP"); env("SDL_VIDEO_DRIVER");
    if (std::getenv("APPIMAGE")) o << "package AppImage\n";
    const int v = SDL_GetVersion();
    o << std::format("sdl {}.{}.{}\n", SDL_VERSIONNUM_MAJOR(v), SDL_VERSIONNUM_MINOR(v), SDL_VERSIONNUM_MICRO(v));
    std::string error;
    if (const auto r = axy::render::open_offscreen(c.settings.graphics, error, c.settings.renderer)) {
        const auto& s = r->stats();
        o << "renderer " << s.backend << ", " << s.device << ", driver " << s.driver << (s.ray_query ? ", ray tracing" : "") << (s.discrete ? ", discrete" : ", integrated") << "\n";
    } else o << "renderer not available: " << error << "\n";
    o << "preset " << preset_name(c.settings.preset) << "\nsimulation_step_ms " << c.settings.step_ms << "\n";
    if (c.settings.game_dir.empty()) o << "game not imported\n";
    else { const auto g = installer(c).identify(c.settings.game_dir); o << "game " << (g.supported ? g.label : "unrecognised release") << "\n"; }
    return o.str();
}

int write_diagnostics(const CommandLine& c) {
    std::ostringstream o;
    o << runtime_info(c) << "\n[installation]\n";
    if (!c.settings.game_dir.empty()) {
        const auto v = installer(c).validate(c.settings.game_dir, true);
        o << (v.ok ? "complete" : "problems") << ", " << v.checked_files << " files checked\n";
        for (const auto& i : v.issues) o << i.file << ": " << i.detail << "\n";
    }
    o << "\n[profiles]\n";
    for (const Profile& p : Profiles(c.paths.data).list()) { o << "profile" << (p.damaged() ? " damaged" : "") << ":"; for (const auto& f : p.files) o << ' ' << f.name << ' ' << f.size; o << "\n"; }
    const auto append = [&](const char* title, const fs::path& file, size_t limit) {
        std::ifstream in(file, std::ios::binary);
        if (!in) return;
        std::string text{std::istreambuf_iterator<char>(in), {}};
        if (text.size() > limit) text = "...\n" + text.substr(text.size() - limit);
        o << "\n[" << title << "]\n" << text << "\n";
    };
    append("configuration", c.paths.config_file(), 64 * 1024);
    append("log", c.paths.log_file(), 256 * 1024);
    append("previous log", c.paths.log_file().string() + ".1", 64 * 1024);
    const std::string text = redacted(o.str(), &c);
    if (c.export_to.empty()) { std::cout << text; return 0; }
    std::ofstream out(c.export_to);
    out << text;
    out.close();
    if (!out) { std::cerr << "cannot write " << c.export_to.string() << "\n"; return 1; }
    std::cout << "Written to " << c.export_to.string() << "\n";
    return 0;
}

// Every result comes from something that was really run, most of it the user's own game in child processes (the game can
// be loaded only once per process). What was not run is UNVERIFIED, SKIPPED or BLOCKED, with the reason.
int self_test(const CommandLine& c, const fs::path& program) {
    using Clock = std::chrono::steady_clock;
    struct Test { std::string name, status, reason; double ms = 0; };
    std::vector<Test> tests;
    std::map<std::string, std::string> status;
    const auto add = [&](std::string name, std::string state, std::string reason, double ms) {
        status[name] = state;
        std::fprintf(stderr, "%-34s %-10s %6.0f ms  %s\n", name.c_str(), state.c_str(), ms, reason.c_str());
        tests.push_back({std::move(name), std::move(state), std::move(reason), ms});
    };
    std::string scratch = (fs::temp_directory_path() / "airxonix-selftest-XXXXXX").string();
    if (!::mkdtemp(scratch.data())) { std::cerr << "no temporary directory\n"; return 1; }
    int directory = 0;
    ::setenv("SDL_AUDIO_DRIVER", "dummy", 1);                               // silent
    const auto run = [&](std::vector<std::string> args) {
        const fs::path own = fs::path(scratch) / std::to_string(directory++);
        std::vector<std::string> all{"--data-dir", (own / "data").string(), "--config-dir", (own / "config").string(), "--game-dir", c.settings.game_dir.string(), "--headless", "--log-level", "warn"};
        all.insert(all.end(), args.begin(), args.end());
        Run r;
        const auto begin = Clock::now();
        const auto child = axy::installer::run_child(program, all, [&](std::string_view l, bool) { r.output.append(l); r.output += '\n'; });
        r.ms = std::chrono::duration<double, std::milli>(Clock::now() - begin).count();
        r.status = child.started ? child.exit_code : -1;
        std::istringstream in(r.output);
        for (std::string l; std::getline(in, l);) if (const auto sp = l.find(' '); sp != l.npos) r.values[l.substr(0, sp)] = l.substr(sp + 1);
        return r;
    };
    const auto last_line = [](const Run& r) { std::istringstream in(r.output); std::string l, last; while (std::getline(in, l)) if (!l.empty() && !l.starts_with("hash@")) last = l; return std::format("exit {}; {}", r.status, last); };

    // --- installation
    const bool have_game = !c.settings.game_dir.empty();
    std::string version;
    if (have_game) {
        const auto begin = Clock::now();
        const auto v = installer(c).validate(c.settings.game_dir, true);
        version = v.version.supported ? v.version.id : "";
        const std::string detail = !v.version.supported ? "not a known release" : v.issues.empty() ? std::format("{} files", v.checked_files) : v.issues.front().file + ": " + v.issues.front().detail;
        add("resource_validation", v.version.supported && v.plays_fully() ? "PASS" : "FAIL", detail, std::chrono::duration<double, std::milli>(Clock::now() - begin).count());
    } else add("resource_validation", "BLOCKED", "no AirXonix installation", 0);

    // --- renderer
    std::string error;
    axy::render::Stats device;
    for (const auto& [name, backend] : {std::pair{"renderer_opengl", axy::render::Backend::OpenGL}, {"renderer_vulkan", axy::render::Backend::Vulkan}}) {
        const auto begin = Clock::now();
        const auto r = axy::render::open_offscreen(c.settings.graphics, error, backend);
        if (r) device = r->stats();
        add(name, r ? "PASS" : "FAIL", r ? r->stats().device : error, std::chrono::duration<double, std::milli>(Clock::now() - begin).count());
    }
    const bool vulkan = status["renderer_vulkan"] == "PASS";

    const char* const needs_game[] = {"game_start", "level_start", "movement", "territory_capture", "determinism", "refresh_rate_independence", "presentation_independence", "replay", "widescreen_simulation", "level_progression", "trail_effects", "dynamic_lighting", "soft_shadows", "reflections", "ray_tracing"};
    if (!have_game) for (const char* n : needs_game) add(n, "BLOCKED", "no AirXonix installation", 0);
    else {
        const std::string replay = (fs::path(scratch) / "run.axyreplay").string();
        const Run base = run({"--autopilot", "0", "--steps", "9000", "--aspect", "original", "--record-replay", replay});
        const bool ok = base.status == 0;
        add("game_start", ok && base.number("main_menu") ? "PASS" : "FAIL", ok ? "main menu reached" : last_line(base), base.ms);
        add("level_start", base.number("levels_started") > 0 ? "PASS" : "FAIL", std::format("{} levels started", base.text("levels_started")), 0);
        const bool moves = base.number("moved_cells") > 20 && base.number("worst_step_error_cells") < 0.01;
        add("movement", moves ? "PASS" : "FAIL", std::format("{} cells travelled, at most {} beyond speed x time in one step (the original's rounding allowed for)", base.text("moved_cells"), base.text("worst_step_error_cells")), 0);
        add("territory_capture", base.number("captures") > 0 && base.number("best_percent") > 0 ? "PASS" : base.number("play_steps") > 0 ? "UNVERIFIED" : "FAIL", std::format("{} areas captured, {} %", base.text("captures"), base.text("best_percent")), 0);

        const auto reference = base.hashes();
        const auto same = [&](const char* name, std::vector<std::string> extra) {
            std::vector<std::string> args{"--autopilot", "0", "--steps", "9000", "--aspect", "original"};
            args.insert(args.end(), extra.begin(), extra.end());
            const Run r = run(args);
            const bool equal = r.status == 0 && !reference.empty() && r.hashes() == reference;
            return Test{name, equal ? "PASS" : "FAIL", equal ? std::format("{} state hashes equal", reference.size()) : r.status ? last_line(r) : "state hashes differ", r.ms};
        };
        const auto merge = [&](const char* name, const std::vector<Test>& parts, const std::string& what) {
            double ms = 0; std::string bad;
            for (const auto& t : parts) { ms += t.ms; if (t.status != "PASS" && bad.empty()) bad = t.name + ": " + t.reason; }
            add(name, bad.empty() ? "PASS" : "FAIL", bad.empty() ? what : bad, ms);
        };
        { const Test t = same("determinism", {}); add(t.name, t.status, t.reason, t.ms); }
        if (vulkan) {
            merge("refresh_rate_independence", {same("30", {"--present-fps", "30"}), same("60", {"--present-fps", "60"}), same("144", {"--present-fps", "144"}), same("240", {"--present-fps", "240"}), same("uncapped", {"--present-fps", "uncapped"})},
                  "same state hashes when 30, 60, 144, 240 and unlimited pictures per second are drawn");
            merge("presentation_independence", {same("classic", {"--present-fps", "60", "--classic"}), same("ultra", {"--present-fps", "60", "--preset", "enhanced-ultra"}), same("rt-high", {"--present-fps", "60", "--preset", "rt-high"})},
                  "same state hashes with the classic, enhanced and ray tracing presets");
        } else { add("refresh_rate_independence", "SKIPPED", "no Vulkan device", 0); add("presentation_independence", "SKIPPED", "no Vulkan device", 0); }
        {
            const Run r = run({"--play-replay", replay, "--aspect", "original"});
            add("replay", r.status == 0 && r.number("hashes_checked") > 0 && r.number("diverged_at") < 0 ? "PASS" : "FAIL", r.status ? last_line(r) : std::format("{} recorded state hashes checked", r.text("hashes_checked")), r.ms);
        }
        {
            const Run r = run({"--autopilot", "0", "--steps", "9000", "--resolution", "1280x540"});
            add("widescreen_simulation", r.status == 0 && r.number("moved_cells") > 0 && r.text("moved_cells") == base.text("moved_cells") && r.text("captures") == base.text("captures") ? "PASS" : "FAIL", std::format("21:9: {} cells travelled, 4:3: {}", r.text("moved_cells"), base.text("moved_cells")), r.ms);
        }
        {
            const Run r = run({"--autopilot", "0", "--steps", "60000"});
            const double cleared = r.number("levels_cleared");
            add("level_progression", r.status ? "FAIL" : cleared > 0 ? "PASS" : "UNVERIFIED", r.status ? last_line(r) : std::format("{} levels cleared by the program playing on its own, {} lives lost", r.text("levels_cleared"), r.text("lives_lost")), r.ms);
        }
        // The effects are judged by what they do to a picture of the user's game: each must change it, and nothing else may.
        if (!vulkan) for (const char* n : {"trail_effects", "dynamic_lighting", "soft_shadows", "reflections", "ray_tracing"}) add(n, "SKIPPED", "no Vulkan device", 0);
        else {
            const uint64_t shown_step = uint64_t(base.number("trail_step")); // the player is drawing a trail then
            const auto picture = [&](const std::string& name, const std::vector<std::string>& sets, double& ms) {
                const std::string file = (fs::path(scratch) / (name + ".png")).string();
                std::vector<std::string> args{"--autopilot", "0", "--steps", std::to_string(shown_step + 50), "--renderer", "vulkan", "--resolution", "640x480", "--preset", "enhanced-high", "--shot", std::to_string(shown_step) + ":" + file};
                for (const auto& s : sets) { args.push_back("--set"); args.push_back(s); }
                const Run r = run(args);
                ms += r.ms;
                gfx::Image image;
                if (SDL_Surface* loaded = r.status == 0 ? SDL_LoadPNG(file.c_str()) : nullptr) {
                    if (SDL_Surface* s = SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_RGBA32)) {
                        image.width = s->w; image.height = s->h; image.rgba.resize(size_t(s->w * s->h));
                        for (int y = 0; y < s->h; ++y) std::memcpy(image.rgba.data() + y * s->w, static_cast<uint8_t*>(s->pixels) + y * s->pitch, size_t(s->w) * 4);
                        SDL_DestroySurface(s);
                    }
                    SDL_DestroySurface(loaded);
                }
                return image;
            };
            double ms = 0;
            if (!shown_step) for (const char* n : {"trail_effects", "dynamic_lighting", "soft_shadows", "reflections", "ray_tracing"}) add(n, "UNVERIFIED", "no trail was drawn in the first run", 0);
            else {
            const gfx::Image with = picture("all", {}, ms);
            const auto effect = [&](const char* name, const std::vector<std::string>& off) {
                double t = ms; ms = 0;
                const gfx::Image without = picture(name, off, t);
                if (with.rgba.empty() || with.rgba.size() != without.rgba.size()) { add(name, "FAIL", "no picture", t); return; }
                size_t changed = 0;
                for (size_t i = 0; i < with.rgba.size(); ++i) {
                    int d = 0;
                    for (int k = 0; k < 24; k += 8) d = std::max(d, std::abs(int(with.rgba[i] >> k & 255) - int(without.rgba[i] >> k & 255)));
                    changed += d > 3;
                }
                const double share = 100.0 * double(changed) / double(with.rgba.size());
                add(name, share > 0.02 ? "PASS" : "FAIL", std::format("changes {:.2f} % of the picture", share), t);
            };
            effect("trail_effects", {"graphics.trail=off", "graphics.capture=off"});
            effect("dynamic_lighting", {"graphics.lighting=off"});
            effect("soft_shadows", {"graphics.shadows=off"});
            effect("reflections", {"graphics.reflections=off"});
            if (!device.ray_query) add("ray_tracing", "BLOCKED", "the graphics device or driver has no ray query", 0);
            else effect("ray_tracing", {"raytracing.shadows=on", "raytracing.reflections=on", "raytracing.ambient_occlusion=on"});
            }
        }
    }
    add("controller", "UNVERIFIED", "needs a person with a controller", 0);
    add("audible_sound", "UNVERIFIED", "needs a person who listens", 0);
    std::error_code ec;
    fs::remove_all(scratch, ec);

    const auto flag = [&](const char* n) { return status[n] == "PASS" ? "true" : "false"; };
    std::ostringstream o;
    o << "{\n  \"project\": \"airxonix-native\",\n  \"version\": " << json_string(AXY_VERSION) << ",\n  \"platform\": \"linux-x86_64\",\n";
    o << "  \"installation\": {\"detected\": " << (have_game ? "true" : "false") << ", \"validated\": " << flag("resource_validation") << ", \"game_version\": " << (version.empty() ? "null" : json_string(version)) << "},\n";
    o << "  \"renderer\": {\"backend\": " << json_string(device.backend) << ", \"device\": " << json_string(device.device) << ", \"initialized\": " << (vulkan ? "true" : "false") << "},\n";
    o << "  \"simulation\": {\"movement_verified\": " << flag("movement") << ", \"territory_capture_verified\": " << flag("territory_capture") << ", \"refresh_rate_independence\": " << json_string(status["refresh_rate_independence"]) << "},\n  \"enhancements\": {";
    bool first = true;
    for (const char* n : {"trail_effects", "dynamic_lighting", "soft_shadows", "reflections", "ray_tracing"}) { o << (first ? "" : ", ") << json_string(n) << ": " << json_string(status[n]); first = false; }
    o << "},\n  \"tests\": [\n";
    for (size_t i = 0; i < tests.size(); ++i) {
        const Test& t = tests[i];
        o << std::format("    {{\"name\": {}, \"status\": {}, \"duration_ms\": {:.0f}, \"reason\": {}}}{}\n", json_string(t.name), json_string(t.status), t.ms, json_string(redacted(t.reason)), i + 1 < tests.size() ? "," : "");
    }
    o << "  ]\n}\n";
    if (c.self_test_json.empty()) std::cout << o.str();
    else { std::ofstream out(c.self_test_json); out << o.str(); out.close(); if (!out) { std::cerr << "cannot write the results\n"; return 2; } }
    const bool failed = std::ranges::any_of(tests, [](const Test& t) { return t.status == "FAIL"; });
    return failed ? 1 : have_game ? 0 : 3;
}
} // namespace airxonix
