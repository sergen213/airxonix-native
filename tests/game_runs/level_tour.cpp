// Plays the user's own copy without a window and reports, level by level, what was observed.
//
//   AXY_GAME_DIR=<folder with AirXonix.exe> airxonix-level-tour [--save <dir>] [--report <file.md>] [--modes 0,3] [--idle] [--trace]
//
// Everything happens through the game's own menus and keys. A mode the menu does not start is reported as BLOCKED (edition).
// Exit code: 0 all observations as expected, 1 a mismatch or crash, 77 no game data.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <numbers>
#include <sstream>
#include <thread>
#include "game/adapter.h"
#include "game/state.h"
#include "guest/guest.h"
#include "presentation/autopilot.h"
#include "presentation/snake_mesh.h"
#include "presentation/snapshot.h"
#include "presentation/surfaces.h"

using namespace axy;
using namespace airxonix;
namespace {
constexpr float kPi = std::numbers::pi_v<float>;
constexpr int kLevels[] = {5, 15, 20, 5, 15, 20}, kFirstRecord[] = {0, 10, 30, 60, 70, 90};
constexpr const char* kNames[] = {"Stroll", "Thicket", "Rainforest", "Park", "Woodlot", "Jungle"};

struct LevelReport {
    bool loaded = false, cleared = false, blocked = false;
    int attempts = 0, eaten = 0, stones = 0, bites = 0, keys = 0, deaths = 0, bonuses = 0, enemy_hits = 0;
    double body_error = 0, radius_error = 0, seam_error = 0;
    int first_clear_ms = 0, ticks = 0;
    std::vector<std::string> problems;
    void problem(std::string text) { if (problems.size() < 6 && std::ranges::find(problems, text) == problems.end()) problems.push_back(std::move(text)); }
};
struct Range { double low = 1e9, high = -1e9; int n = 0; void add(double v) { low = std::min(low, v); high = std::max(high, v); ++n; } };

struct Tour final : win32::Host {
    std::vector<int> modes;
    bool idle = false, trace = false;
    std::vector<float> body_errors;
    std::map<std::pair<int, int>, LevelReport> reports;
    Range eat_distance, cruise_error, growth, key_ms, exit_ms, clear_points, fruit_points, hit_points, edge_points, caught_distance, top_speed, recoil_speed, bite_points, closing_points;
    std::vector<int> time_limit_ms;
    uint64_t last_tick = 0;
    bool done = false;

    void present(std::shared_ptr<gfx::Frame> f) override {
        last_tick = f->tick;
        const GameState* s = state_of(f.get());
        if (s && !done) step(*f, *s);
        previous_ = f;
        if (done) guest::request_exit(0);
    }
    int message_box(std::string_view text, std::string_view, uint32_t) override { std::printf("message box: %.*s\n", int(text.size()), text.data()); return 1; }

private:
    gfx::FramePtr previous_;
    std::unique_ptr<Autopilot> pilot_;
    BodyBuilder builder_;
    size_t mode_at_ = 0;
    int sessions_ = 0;
    uint64_t called_at_ = 0, key_taken_at_ = 0, play_since_ = 0;
    bool called_ = false, checked_ = false;

    int mode() const { return modes[mode_at_]; }
    LevelReport& report(const GameState& s) { return reports[{s.mode, s.level}]; }
    void next_mode() { sessions_ = 0; pilot_.reset(); if (++mode_at_ >= modes.size()) done = true; }

    void step(const gfx::Frame& f, const GameState& s) {
        const GameState* p = state_of(previous_.get());
        if (!p || p->screen != s.screen) {
            if (p && p->screen == Screen::Play && s.screen != Screen::GameMenu) ended(s);
            if (s.screen == Screen::Closing && p) closing_points.add((s.score - p->score) / double(guest::ref<float>(kScoreFactor)) - 2000 * s.lives);
            if (s.screen == Screen::MainMenu && p && p->screen != Screen::MainMenu && played_) after_session();
            if (done) return;
        }
        if (!pilot_) { pilot_ = std::make_unique<Autopilot>(mode()); pilot_->set_steering(!idle); }
        for (const AutoKey& k : pilot_->update(s, f.tick)) win32::post_key(k.vk, 0, k.vk >= 0x25 && k.vk <= 0x28, k.down, false);
        if (pilot_->mode_refused()) {
            for (int l = 1; l <= kLevels[mode()]; ++l) reports[{mode(), l}].blocked = true;
            std::fprintf(stderr, "%s: not offered by this edition\n", kNames[mode()]);
            return next_mode();
        }
        if (s.screen == Screen::Intro && !checked_) check_start(s);
        checked_ = s.screen == Screen::Intro;
        if (s.screen != Screen::Play) return;
        played_ = true;
        if (p && p->screen == Screen::Play) play(f, *p, s);
        else { play_since_ = f.tick; called_ = false; key_taken_at_ = 0; }
    }
    bool played_ = false;
    void after_session() {
        ++sessions_; played_ = false;
        const auto last = reports.find({mode(), kLevels[mode()]});
        const bool complete = last != reports.end() && last->second.cleared;
        if (idle || complete || sessions_ >= 8) next_mode();
    }

    void check_start(const GameState& s) {
        LevelReport& r = report(s);
        ++r.attempts;
        r.loaded = true;
        if (s.mode != mode()) r.problem("unexpected mode");
        const LevelRecord& level = guest::ptr<LevelRecord>(kLevelRecords)[kFirstRecord[s.mode] + s.level - 1];
        std::map<ItemKind, uint32_t> items;
        for (uint32_t i = 0; i < s.item_count; ++i) ++items[s.items[i].kind];
        std::map<CreatureKind, uint32_t> creatures;
        for (uint32_t i = 0; i < s.creature_count; ++i) ++creatures[s.creatures[i].kind];
        const auto used = [](const auto& points) { return uint32_t(std::ranges::count_if(points, [](const Point2& p) { return p.x != 0; })); };
        const auto expect = [&](bool ok, const char* what) { if (!ok) r.problem(std::string("start: ") + what); };
        expect(!std::memcmp(level.walls, s.walls.data(), 400), "walls");
        expect(items[ItemKind::Stone] == used(level.stones), "stones");
        expect(s.stump_count == used(level.stumps), "stumps");
        expect(items[ItemKind::Apple] == level.appleCount && items[ItemKind::Cherry] == level.cherryCount && items[ItemKind::Mushroom] == level.mushroomCount, "fruit");
        expect(items[ItemKind::Key] == 1, "key");
        expect(creatures[CreatureKind::Monster] == (s.violence_off ? 0 : level.monsterCount) && creatures[CreatureKind::Butterfly] == level.butterflyCount, "monsters or butterflies");
        expect(creatures[CreatureKind::Wasp] == level.waspCount && creatures[CreatureKind::Thief] == level.thiefCount && creatures[CreatureKind::Spider] == level.spiderCount && creatures[CreatureKind::Beetle] == level.beetleCount, "insects");
        expect(std::fabs(s.required_length - float(level.requiredLength) * 0.1f) < 1e-6f, "required length");
        expect(std::fabs(s.head.x - 0.5f) < 1e-3f && std::fabs(s.head.z - 0.3f) < 1e-3f && std::fabs(s.heading - kPi / 2) < 1e-4f && s.length == 0.04f, "snake");
        const BonusKind bonus = BonusKind(level.bonusKind);
        const bool offered = bonus == BonusKind::Time || (s.first_attempt && bonus != BonusKind::None);
        expect((s.bonus != ItemKind::None) == offered, "bonus");
    }

    void play(const gfx::Frame& f, const GameState& p, const GameState& s) {
        LevelReport& r = report(s);
        ++r.ticks;
        const double u = s.frame_ms > 0 && f.step_ms ? double(guest::ref<float>(kScoreFactor)) : 1;
        const auto now_ms = [&](uint64_t since) { return double(f.tick - since) * f.step_ms; };
        if (f.world_draws.size() < 40) r.problem("few draws");
        if (s.target_length > p.target_length + 0.015f) {
            ++r.eaten;
            fruit_points.add((s.score - p.score) / u);
            // The mouth moved on since: the item was within reach of the point 0.005 ahead of the new head.
            float best = 1;
            for (uint32_t i = 0; i < p.item_count; ++i) if (p.items[i].motion == ItemMotion::Resting && s.items[i].motion != ItemMotion::Resting) {
                const float a = s.move_direction + p.head_yaw;
                best = std::min(best, std::hypot(p.items[i].position.x - s.head.x - 0.005f * std::cos(a), p.items[i].position.z - s.head.z - 0.005f * std::sin(a)));
            }
            eat_distance.add(best);
        }
        if (s.target_length < p.target_length - 1e-4f) {
            const double points = (s.score - p.score) / u, lost = p.target_length - s.target_length;
            const bool whole = p.score > 200 && s.target_length > 0.0401f; // neither score nor length stopped at its lower limit
            if (p.length - s.length > 0.012f || s.speed == -0.02f) { ++r.bites; if (whole && s.speed == -0.02f) bite_points.add(points / (p.length + 0.012 - (s.length + 0.012))); }
            else if (lost < 0.015) { ++r.enemy_hits; if (whole) hit_points.add(points); }
            else if (s.speed == -0.05f) { ++r.enemy_hits; if (whole) edge_points.add(points); }
            else ++r.stones;
        }
        const float moved = path_advance(p, s);
        top_speed.add(s.speed); if (s.speed < 0) recoil_speed.add(s.speed);
        if (s.speed > 0.0299f && p.speed == s.speed && moved > 0) cruise_error.add(moved / (double(s.speed) * s.frame_ms * 0.001) - 1);
        if (p.length < s.length && s.length < s.target_length && moved > 0) growth.add((s.length - p.length) / moved);
        if (!called_ && s.length > s.required_length) { called_ = true; called_at_ = f.tick; if (s.courier < Courier::Descending) r.problem("courier not called"); }
        if (s.courier == Courier::Leaving && p.courier == Courier::Circling) key_ms.add(now_ms(called_at_));
        if (s.exit_delay_ms > 0 && p.exit_delay_ms == 0) { ++r.keys; key_taken_at_ = f.tick; }
        if (s.exit_open && !p.exit_open) { exit_ms.add(now_ms(key_taken_at_)); if (!key_taken_at_) r.problem("exit opened without the key"); }
        if (s.bonus == ItemKind::None && p.bonus != ItemKind::None) ++r.bonuses;
        compare_body(f, s, r);
        if (trace && (f.tick % 40 == 0 || s.target_length != p.target_length)) std::fprintf(stderr, "%6.2f s  %.3f %.3f  heading %5.2f  speed %.3f  length %.2f/%.2f  exit %d courier %d  score %d  key %.3f %.3f %.3f %d\n", s.level_clock_ms / 1000.0, s.head.x, s.head.z, s.heading, s.speed, s.length, s.target_length, s.exit_open, int(s.courier), s.score,
                s.key()->position.x, s.key()->position.y, s.key()->position.z, int(s.key()->motion));
        if (f.tick - play_since_ > 125 * 240) { r.problem("no end after 240 s"); done = true; }
    }
    // The rebuilt centre line and radii against the original's own vertices of the same frame.
    void compare_body(const gfx::Frame& f, const GameState& s, LevelReport& r) {
        if (f.tick % 25 || !builder_.sections(nullptr, s, 1, {0.00025f, 12, 0})) return;
        const auto& mine = builder_.result();
        float distance = 0;
        for (const gfx::WorldDraw& d : f.world_draws) {
            if (!is_body_draw(d)) continue;
            for (uint32_t i = 0; i + 12 <= d.vertex_count; i += 12) {
                const gfx::WorldVertex* v = &f.world_vertices[d.first_vertex + i];
                gfx::Vec3 c;
                for (int k = 0; k < 12; ++k) { c.x += v[k].pos.x / 12; c.y += v[k].pos.y / 12; c.z += v[k].pos.z / 12; }
                const float radius = std::sqrt((v[0].pos.x - c.x) * (v[0].pos.x - c.x) + (v[0].pos.y - c.y) * (v[0].pos.y - c.y) + (v[0].pos.z - c.z) * (v[0].pos.z - c.z));
                distance = v->u / 55;
                const size_t at = std::min(size_t(distance / 0.00025f + 0.5f) + 1, mine.size() - 1);
                const BodySection& m = mine[at];
                const double off = std::hypot(m.centre.x - c.x, m.centre.y - c.y, m.centre.z - c.z);
                r.body_error = std::max(r.body_error, off);
                body_errors.push_back(float(off));
                if (trace && (off > 0.0003 || std::fabs(m.radius - radius) > 0.0003)) std::fprintf(stderr, "body differs at %.4f of %.4f: centre %.6f (height %.6f), radius %.6f instead of %.6f, speed %.3f\n", double(distance), double(s.length), off, double(m.centre.y - c.y), double(m.radius), double(radius), double(s.speed));
                r.radius_error = std::max(r.radius_error, double(std::fabs(m.radius - radius)));
            }
        }
        if (distance > 0 && distance < s.length - 0.02f && s.path.total() > s.length) r.problem("original body shorter than the length");
    }
    void ended(const GameState& s) {
        const GameState& p = *state_of(previous_.get());
        LevelReport& r = report(p);
        if (s.screen == Screen::LevelClear) {
            r.cleared = true;
            if (!r.first_clear_ms) r.first_clear_ms = p.level_clock_ms;
            clear_points.add((s.score - p.score) / double(guest::ref<float>(kScoreFactor)));
            if (!p.exit_open) r.problem("cleared with a closed exit");
            if (!(p.head.z > 0.67f)) r.problem("cleared away from the exit");
        } else if (s.screen == Screen::Caught || s.screen == Screen::Death || s.screen == Screen::GameOver) {
            ++r.deaths;
            if (s.screen == Screen::Caught) {
                double nearest = 1;
                for (uint32_t i = 0; i < p.creature_count; ++i) if (const Creature& c = p.creatures[i]; c.kind == CreatureKind::Monster) nearest = std::min(nearest, double(std::hypot(c.position.x - p.head.x, c.position.z - p.head.z)));
                caught_distance.add(nearest);
            }
            if (s.screen != Screen::Caught) time_limit_ms.push_back(s.level_clock_ms);
        }
        std::fprintf(stderr, "%s %d: %s at %.1f s, step %lu, %d fruit so far, length %.2f of %.2f\n", kNames[p.mode], p.level,
                     s.screen == Screen::LevelClear ? "cleared" : "life lost", p.level_clock_ms / 1000.0, (unsigned long)last_tick, r.eaten, p.length, p.required_length);
    }
};

std::string text_report(const Tour& t, bool crashed) {
    std::ostringstream o;
    o << "| Mode | Level | Status | Attempts | Fruit | Stones | Bites | Other hits | Deaths | Clear at | Body error | Problems |\n|---|---|---|---|---|---|---|---|---|---|---|---|\n";
    for (const auto& [key, r] : t.reports) {
        char line[512];
        std::string problems;
        for (const auto& p : r.problems) problems += (problems.empty() ? "" : "; ") + p;
        if (r.blocked) std::snprintf(line, sizeof line, "| %s | %d | BLOCKED (edition) | | | | | | | | | |\n", kNames[key.first], key.second);
        else std::snprintf(line, sizeof line, "| %s | %d | %s | %d | %d | %d | %d | %d | %d | %.1f s | %.6f | %s |\n", kNames[key.first], key.second, r.cleared ? "cleared" : r.loaded ? "played" : "not reached",
                           r.attempts, r.eaten, r.stones, r.bites, r.enemy_hits, r.deaths, r.first_clear_ms / 1000.0, r.body_error, problems.c_str());
        o << line;
    }
    const auto range = [&](const char* name, const Range& r) { char b[200]; std::snprintf(b, sizeof b, "- %s: %.6g .. %.6g (%d)\n", name, r.low, r.high, r.n); if (r.n) o << b; };
    o << "\n";
    range("distance of the mouth when a fruit is eaten", t.eat_distance);
    range("relative error of path advance against speed x time", t.cruise_error);
    range("growth per distance", t.growth);
    range("points per fruit / U (truncated)", t.fruit_points);
    range("points for a wall, stump or insect / U", t.hit_points);
    range("points for leaving the clearing / U", t.edge_points);
    range("points per unit of bitten-off length / U", t.bite_points);
    range("distance to the monster in the step before being caught", t.caught_distance);
    range("closing scene: points / U minus 2000 per life", t.closing_points);
    range("speed", t.top_speed);
    range("recoil speed", t.recoil_speed);
    range("points for a cleared level / U", t.clear_points);
    range("ms from the call to the drop of the key", t.key_ms);
    range("ms from the key to the open exit", t.exit_ms);
    for (const int ms : t.time_limit_ms) o << "- life lost at level clock " << ms << " ms\n";
    double radius = 0;
    for (const auto& [key, r] : t.reports) radius = std::max(radius, r.radius_error);
    if (std::vector<float> e = t.body_errors; !e.empty()) {
        std::ranges::sort(e);
        o << "- distance between the rebuilt and the original centre line, " << e.size() << " sections: median " << e[e.size() / 2] << ", 99.9 % below " << e[e.size() * 999 / 1000] << ", largest " << e.back() << "\n";
    }
    o << "- largest radius difference against the original's vertices: " << radius << "\n- ticks: " << t.last_tick << ", crashed: " << crashed << "\n";
    return o.str();
}
} // namespace

int main(int argc, char** argv) {
    const char* game = std::getenv("AXY_GAME_DIR");
    if (!game) { std::puts("SKIPPED: AXY_GAME_DIR is not set"); return 77; }
    setenv("SDL_AUDIO_DRIVER", "dummy", 1);
    static Tour tour;
    std::filesystem::path save, report;
    std::string modes = "0,1,2,3,4,5";
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--idle") tour.idle = true;
        else if (a == "--trace") tour.trace = true;
        else if (i + 1 < argc && a == "--save") save = argv[++i];
        else if (i + 1 < argc && a == "--report") report = argv[++i];
        else if (i + 1 < argc && a == "--modes") modes = argv[++i];
    }
    std::istringstream list(modes);
    for (std::string m; std::getline(list, m, ',');) if (const int v = std::atoi(m.c_str()); v >= 0 && v < 6) tour.modes.push_back(v);
    if (tour.modes.empty()) return 2;
    const bool own_save = save.empty();
    if (own_save) {
        std::string pattern = (std::filesystem::temp_directory_path() / "airxonix-tour-XXXXXX").string();
        if (!mkdtemp(pattern.data())) return 2;
        save = pattern;
    }
    StartOptions o;
    o.game_dir = game; o.save_dir = save; o.registry_file = save / "registry.ini"; o.sound = false; o.sleep_really = false; o.height = 480;
    proton::set_frame_hook(finish_frame);
    std::string error;
    if (!start_game(o, tour, error)) { std::printf("failed: %s\n", error.c_str()); return 1; }
    while (!guest::has_exited()) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    const std::string text = text_report(tour, guest::crashed());
    std::fputs(text.c_str(), stdout);
    if (!report.empty()) std::ofstream(report) << text;
    bool ok = !guest::crashed() && !tour.reports.empty();
    for (const auto& [key, r] : tour.reports) ok &= r.problems.empty() && (r.blocked || r.loaded);
    std::fflush(stdout);
    if (own_save) { std::error_code ec; std::filesystem::remove_all(save, ec); }
    _Exit(!ok);
}
