// Plays the user's own copy without a window and reports, level by level, what was observed.
//
//   AIRXONIX_GAME_DIR=<folder with program.exe> airxonix-level-tour [options]
//     --levels 0:1-7,3:12     only these (mode 0 … 4 : level or range); default: all
//     --play-through 0,1      instead of the tour: plays these modes from the first level on, as a player would
//     --lose 0                loses a game of this mode by waiting until the time is over, three times, and starts the next game
//     --seed <n>              other random numbers (the start of the simulated clock)
//     --step-ms <n>           length of a step of the simulated clock (6 … 20, default 8)
//     --tries <n>             games on one level at most, if they are lost or show no bonus (default 6)
//     --save <dir>            save directory (default: a temporary one); must be new for comparable hashes
//     --markdown <file>  --json <file>  write the report there as well
//     --merge <file.json,…>   no game: joins the reports of several partial tours
//     --trace                 events on stderr
//
// The tour goes to a level the way the game itself does when a saved game is loaded: it fills in the variables of the resumed session
// and asks to leave the round. Everything after that is real play through key presses. A check that found nothing to look at is
// UNVERIFIED, never PASS. Exit code: 0 nothing failed, 1 a check failed or the game crashed, 77 no game data.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <thread>
#include <nlohmann/json.hpp>
#include "game/adapter.h"
#include "game/state_hash.h"
#include "gfx/reference.h"
#include "guest/guest.h"
#include "presentation/autopilot.h"
#include "presentation/snapshot.h"

using namespace axy;
using namespace airxonix;
using nlohmann::json;
namespace {
constexpr const char* kModeNames[] = {"Easy", "Classic", "Modern", "Hard", "Extreme"};
constexpr int kModes = 5;

template <class T> T& at(uint32_t reference) { return guest::ref<T>(guest_address(reference)); }
int levels_in(int mode) { return int((&at<uint32_t>(kLevelCounts))[mode]); }
const LevelRecord& record_of(int mode, int level) { return (&at<LevelRecord>(kLevelTable))[(&at<uint32_t>(kFirstLevelIndexes))[mode] + uint32_t(level) - 1]; }

enum Check : size_t { Loading, Picture, PlayerStart, EnemyStart, Movement, Capture, Percent, Timer, Score, Bonus, LifeLoss, Restart, Completion, NextLevel, kChecks };
constexpr std::array<const char*, kChecks> kCheckNames{"loading", "picture", "player start", "enemy start", "movement", "capture", "percent", "timer", "score", "bonus", "life loss", "restart", "completion", "next level"};

struct Outcome {
    int seen = 0;
    std::vector<std::string> failures;
    const char* status() const { return !failures.empty() ? "FAIL" : seen ? "PASS" : "UNVERIFIED"; }
};
struct LevelReport {
    std::array<Outcome, kChecks> checks;
    int balls = 0, hard_balls = 0, mines = 0;
    bool chaser = false, digger = false;
    int games = 0, lives_lost = 0, captures = 0, best_percent = 0, clear_ms = 0, clear_percent = 0, steps = 0;
    std::set<std::string> bonuses;

    void saw(Check c) { ++checks[c].seen; }
    void expect(Check c, bool ok, const std::string& what) {
        saw(c);
        auto& f = checks[c].failures;
        if (!ok && f.size() < 4 && std::ranges::find(f, what) == f.end()) f.push_back(what);
    }
    bool cleared() const { return checks[Completion].seen > 0; }
};
std::string text(const char* format, auto... values) { char b[256]; std::snprintf(b, sizeof b, format, values...); return b; }

// The filled area at the start as the level record describes it.
std::array<uint8_t, size_t(kFieldCells * kFieldCells)> field_of(const LevelRecord& r) {
    std::array<uint8_t, size_t(kFieldCells * kFieldCells)> field{};
    const auto fill = [&](int x, int z) { if (x >= 0 && z >= 0 && x < kFieldCells && z < kFieldCells) field[size_t(z * kFieldCells + x)] = uint8_t(FieldCell::Filled); };
    for (int i = 0; i < kFieldCells; ++i) { fill(i, 0); fill(i, kFieldCells - 1); fill(0, i); fill(kFieldCells - 1, i); }
    for (int o = 0; o < 5; ++o) {
        const int cx = r.obstacle_centre_x[o], cz = r.obstacle_centre_z[o], size = r.obstacle_half_size[o];
        if (ObstacleShape(r.obstacle_shape[o]) == ObstacleShape::Rectangle) for (int z = cz - size; z < cz + size; ++z) for (int x = cx - size; x < cx + size; ++x) fill(x, z);
        if (ObstacleShape(r.obstacle_shape[o]) == ObstacleShape::Circle) for (int z = 1; z < kFieldCells - 1; ++z) for (int x = 1; x < kFieldCells - 1; ++x) if ((x - cx) * (x - cx) + (z - cz) * (z - cz) < size * size) fill(x, z);
    }
    return field;
}
int filled_in(const GameState& s) { return int(std::ranges::count_if(s.field, [](uint8_t v) { return (v & kFilledMask) != 0; })); }

struct Target { int mode, level; auto operator<=>(const Target&) const = default; };

struct Tour final : win32::Host {
    std::vector<Target> targets;             // the tour
    std::string only;                        // --levels
    std::vector<int> through;                // --play-through, --lose
    bool lose = false;                       // --lose
    bool trace = false;
    int tries = 6;
    std::map<Target, LevelReport> reports;
    std::vector<std::string> through_results;
    int names_asked = 0, names_kept = 0;
    uint64_t thinking_steps = 0, thoughts_over_8_ms = 0;
    double thinking_ms = 0, longest_thought_ms = 0;
    uint64_t steps = 0, hash = 1469598103934665603ull;
    bool done = false;

    void present(std::shared_ptr<gfx::Frame> f) override {
        ++steps;
        const GameState* s = state_of(f.get());
        if (s && !done) step(*f, *s);
        previous_ = f;
        if (done) guest::request_exit(0);
    }
    void between_steps() override { if (steps % 500 == 0) hash = (hash ^ state_hash()) * 1099511628211ull; }
    int message_box(std::string_view t, std::string_view, uint32_t) override { std::printf("message box: %.*s\n", int(t.size()), t.data()); return 1; }

private:
    enum class Stage { Travel, Arrive, LoseLife, LifeLost, Restarted, Play, Cleared, Through };
    gfx::FramePtr previous_;
    std::unique_ptr<Autopilot> pilot_;
    Stage stage_ = Stage::Travel;
    size_t at_ = 0;
    int games_ = 0, script_at_ = 0, play_steps_ = 0;
    bool prepared_ = false;
    uint32_t held_ = 0;
    GameState before_loss_;
    bool game_over_ = false;
    int through_level_ = 0, through_restarts_ = 0, through_best_ = 0;

    Target target() const { return targets[at_]; }
    LevelReport& report() { return reports[target()]; }
    void log(const GameState& s, const std::string& what) const {
        if (trace) std::fprintf(stderr, "%8lu  %s %d  %-12s %3d %%  %2d lives  %5.1f s  %s\n", (unsigned long)steps, kModeNames[std::clamp(s.mode, 0, kModes - 1)], s.level, std::string(screen_name(s.screen)).c_str(), s.percent, s.lives, s.time_left_ms / 1024.0, what.c_str());
    }
    void key(uint32_t vk, bool down) { win32::post_key(vk, 0, vk >= 0x25 && vk <= 0x28, down, false); }
    void hold(uint32_t vk) { if (vk == held_) return; if (held_) key(held_, false); held_ = vk; if (vk) key(vk, true); }
    void next_target() {
        stage_ = Stage::Travel;
        // Bonuses come at random: a level that showed none is played again, a few times.
        const bool again = report().cleared() && !report().checks[Bonus].seen && games_ < tries;
        if (!again) { games_ = 0; if (++at_ >= targets.size()) { done = true; return; } }
        drop_pilot();
    }
    void drop_pilot() { hold(0); for (uint32_t vk = 0x25; vk <= 0x28; ++vk) key(vk, false); pilot_.reset(); }

    void prepare() {
        prepared_ = true;
        if (!through.empty()) { stage_ = Stage::Through; return; }
        std::istringstream list(only);
        for (std::string part; std::getline(list, part, ',');) {
            int mode = 0, first = 0, last = 0;
            const int n = std::sscanf(part.c_str(), "%d:%d-%d", &mode, &first, &last);
            if (n < 1 || mode < 0 || mode >= kModes) continue;
            if (n == 1) { first = 1; last = levels_in(mode); } else if (n == 2) last = first;
            for (int l = std::max(first, 1); l <= std::min(last, levels_in(mode)); ++l) targets.push_back({mode, l});
        }
        if (only.empty()) for (int m = 0; m < kModes; ++m) for (int l = 1; l <= levels_in(m); ++l) targets.push_back({m, l});
        if (targets.empty()) done = true;
    }

    // What load_game_in_play (0x417700) does after a slot was chosen.
    void travel(Target t) {
        at<int32_t>(kGameMode) = t.mode;
        at<int32_t>(kResumeLevelIndex) = t.level - 1;
        at<int32_t>(kResumeScore) = 0;
        at<int32_t>(kResumeLives) = 3;
        at<int32_t>(kRestartsLeft) = 6; // leaving takes one off
        at<int32_t>(kContinueFromRecord) = 1;
        at<int32_t>(kStartAgain) = 1;
        at<int32_t>(kLeaveConfirmed) = 1;
        at<int32_t>(kLeaveRequested) = 1;
    }

    void step(const gfx::Frame& f, const GameState& s) {
        const GameState* p = state_of(previous_.get());
        const bool entered = !p || p->screen != s.screen;
        if (entered) log(s, "screen");
        if (!prepared_ && s.screen == Screen::MainMenu) prepare();
        if (done || !prepared_) return;
        if (name_since_ && !s.entering_name) check_name();
        if (stage_ == Stage::Through) return play_through(f, p, s, entered);
        const bool playing = s.screen == Screen::Play;
        switch (stage_) {
        case Stage::Travel: // through the menus to any level, then to the wanted one
            if (playing) { drop_pilot(); travel(target()); stage_ = Stage::Arrive; log(s, text("to %s %d", kModeNames[target().mode], target().level)); return; }
            drive(f, s);
            break;
        case Stage::Arrive:
            if (playing && !entered) return; // the round that is being left
            if (!playing) { if (!left_ && s.screen == Screen::Intro) check_field(f, s, Loading); left_ = true; return; }
            if (!left_) return;
            left_ = false;
            ++games_; ++report().games; play_steps_ = 0;
            check_start(f, s);
            script_at_ = 0;
            stage_ = report().checks[LifeLoss].seen ? Stage::Play : Stage::LoseLife;
            if (stage_ == Stage::Play) drive(f, s);
            break;
        case Stage::LoseLife:
            if (s.screen == Screen::Death) { hold(0); stage_ = Stage::LifeLost; return; }
            if (!playing) return;
            if (p && p->screen == Screen::Play) watch(f, *p, s);
            before_loss_ = s;
            walk_into_own_trail(s);
            if (++play_steps_ > 3000) { hold(0); log(s, "could not lose a life on purpose"); stage_ = Stage::Play; }
            break;
        case Stage::LifeLost:
            if (!playing) return;
            check_after_loss(s);
            key(0x08, true); key(0x08, false); // Backspace: the game's own restart of the level
            stage_ = Stage::Restarted;
            break;
        case Stage::Restarted:
            if (!playing) { if (!left_ && s.screen == Screen::Intro) check_field(f, s, Restart); left_ = true; return; }
            if (!left_) return;
            left_ = false;
            check_restart(s);
            stage_ = Stage::Play; play_steps_ = 0;
            drive(f, s);
            break;
        case Stage::Play: play(f, p, s, entered); break;
        case Stage::Cleared: // the next level must come by itself
            if (s.screen == Screen::Intro && s.level != target().level) {
                report().expect(NextLevel, s.level == target().level + 1 && s.mode == target().mode, "unexpected level afterwards");
                log(s, "next level"); next_target();
            } else if (s.screen == Screen::MainMenu) { report().expect(NextLevel, target().level == levels_in(target().mode), "back in the main menu"); next_target(); }
            else drive(f, s);
            break;
        case Stage::Through: break;
        }
    }
    bool left_ = false;

    void drive(const gfx::Frame&, const GameState& real) {
        if (!pilot_) pilot_ = std::make_unique<Autopilot>(through.empty() ? target().mode : through[at_]);
        GameState waiting;
        if (lose && !game_over_) { // shows the pilot an area that never stops rising: it cannot cut and only keeps out of the way of the mines
            waiting = real;
            for (uint8_t& cell : waiting.field) if (!(cell & kFilledMask)) cell = uint8_t(FieldCell::FirstRising);
            waiting.rising_heights.fill(-100);
        }
        const GameState& s = lose && !game_over_ ? waiting : real;
        if (s.entering_name && enter_name(s)) return;
        const auto begin = std::chrono::steady_clock::now();
        const std::vector<AutoKey> keys = pilot_->update(s, steps);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
        if (s.screen == Screen::Play) { ++thinking_steps; thinking_ms += ms; longest_thought_ms = std::max(longest_thought_ms, ms); thoughts_over_8_ms += ms > 8; }
        for (const AutoKey& k : keys) key(k.vk, k.down);
        if (pilot_->mode_refused()) { std::printf("the menu does not offer mode %d\n", target().mode); done = true; }
    }

    // The table must show the name and the score of this game afterwards. Returns whether the pilot has to wait.
    bool enter_name(const GameState& s) {
        if (name_since_ == 0) { name_since_ = steps; ++names_asked; score_to_find_ = s.score; }
        const uint64_t waited = steps - name_since_;
        if (!s.takes_keys || waited < 20 || waited > 200) return waited <= 200;
        if (waited % 40 == 20) { win32::post_text("PILOT"); return true; }
        if (waited % 40 == 30) { key(0x0d, true); key(0x0d, false); }
        return true;
    }
    void check_name() {
        const HighScoreTable& table = at<HighScoreTable>(kShownHighScores);
        for (size_t i = 0; i < kHighScoreRows; ++i) if (!std::memcmp(table.names[i], "PILOT", 5) && int(table.scores[i]) == score_to_find_) { ++names_kept; break; }
        name_since_ = 0;
    }
    uint64_t name_since_ = 0;
    int score_to_find_ = 0;

    void play(const gfx::Frame& f, const GameState* p, const GameState& s, bool entered) {
        LevelReport& r = report();
        if (entered && p) {
            if (p->screen == Screen::Play && (s.screen == Screen::LevelClear || s.screen == Screen::ModeComplete)) {
                r.expect(Completion, p->percent >= 100 && !p->player.drawing_trail, text("ended at %d percent", p->percent));
                r.expect(Completion, (s.screen == Screen::ModeComplete) == (target().level == levels_in(target().mode)), "wrong closing sequence");
                r.clear_ms = p->time_left_ms; r.clear_percent = p->percent;
                log(s, "cleared"); std::fflush(stderr);
                stage_ = Stage::Cleared; before_loss_ = *p;
                return drive(f, s);
            }
            if (p->screen == Screen::Play && (s.screen == Screen::Death || s.screen == Screen::GameOver)) { ++r.lives_lost; log(s, p->time_over ? "time over" : "life lost"); }
            if (p->screen == Screen::Play && s.screen == Screen::Intro) log(s, "starts the level again");
            if (s.screen == Screen::MainMenu) { // the game was lost
                if (games_ >= tries) { log(s, "given up"); return next_target(); }
                stage_ = Stage::Travel; drop_pilot();
                return;
            }
        }
        if (s.screen == Screen::Play) { ++r.steps; if (p && p->screen == Screen::Play) watch(f, *p, s); }
        drive(f, s);
    }

    // In the first picture of the level title: later, while the device comes down, hard balls and the digger already break ground.
    void check_field(const gfx::Frame&, const GameState& s, Check check) {
        LevelReport& r = report();
        const LevelRecord& level = record_of(target().mode, target().level);
        r.expect(check, s.mode == target().mode && s.level == target().level, text("arrived at mode %d level %d", s.mode, s.level));
        r.expect(check, s.levels_in_mode == levels_in(s.mode), "number of levels");
        r.expect(check, std::ranges::equal(field_of(level), s.field, [](uint8_t a, uint8_t b) { return (a != 0) == ((b & kFilledMask) != 0); }), "field differs from the level record");
        r.expect(check, s.required_cells == kFieldCells * kFieldCells - filled_in(s) - 100 * level.soft_ball_count - 120 * level.hard_ball_count - (level.digger_speed ? 100 : 0), "cells needed");
        const auto hard = std::ranges::count_if(s.all_balls(), [](const BallState& b) { return is_hard_ball(b.kind); });
        const Check enemies = check == Restart ? Restart : EnemyStart;
        r.balls = int(s.ball_count); r.hard_balls = int(hard); r.mines = int(s.mine_count); r.chaser = s.chaser.present; r.digger = s.digger.present;
        r.expect(enemies, hard == level.hard_ball_count && int(s.ball_count) - hard == level.soft_ball_count, "number of balls");
        r.expect(enemies, int(s.mine_count) == level.mine_count, "number of mines");
        r.expect(enemies, s.chaser.present == (level.chaser_speed != 0) && s.digger.present == (level.digger_speed != 0), "chaser or digger");
        const auto speed_is = [&](float vx, float vz, float cells_per_second) { return std::fabs(std::hypot(vx, vz) / kCellSize * 1000 / s.enemy_speed_factor - cells_per_second) < 0.01f * cells_per_second; };
        for (const BallState& b : s.all_balls()) r.expect(enemies, speed_is(b.velocity_x, b.velocity_z, level.ball_speed), "speed of the balls");
        for (const MineState& m : s.all_mines()) r.expect(enemies, speed_is(m.velocity_x, m.velocity_z, level.mine_speed), "speed of the mines");
        if (s.digger.present) r.expect(enemies, std::fabs(std::hypot(s.digger.velocity_x, s.digger.velocity_z) / (float(level.digger_speed) * 2e-6f) - 1) < 0.01f, "speed of the digger");
        for (size_t i = 0; i < s.ball_count; ++i) {
            const auto cell = [](float world) { return (world - kFieldMinimum) / kCellSize; };
            const float x = cell(s.balls[i].position.x), z = cell(s.balls[i].position.z);
            r.expect(enemies, !s.is_filled(int(x), int(z)), "a ball inside filled ground");
            // Placed at least 5 cells apart; one step of 8 ms has passed since.
            for (size_t j = 0; j < i; ++j) r.expect(enemies, std::hypot(x - cell(s.balls[j].position.x), z - cell(s.balls[j].position.z)) > 5 - 2 * 0.01f * level.ball_speed, "balls too close to each other");
        }
    }

    void check_start(const gfx::Frame& f, const GameState& s) {
        LevelReport& r = report();
        check_player(s, PlayerStart);
        // Drawn by the reference rasteriser, without a GPU: is there a picture with everything that has to be in it?
        const gfx::Image image = gfx::rasterize(f, 320, 240);
        std::set<uint32_t> colours(image.rgba.begin(), image.rgba.end());
        r.expect(Picture, colours.size() > 500, text("only %zu colours", colours.size()));
        r.expect(Picture, f.world_draws.size() > s.ball_count + s.mine_count, "few draws");
        log(s, "starts");
    }
    void check_player(const GameState& s, Check check) {
        LevelReport& r = report();
        r.expect(check, s.player.to == Cell{32, -3}, text("starts at %d, %d", s.player.to.x, s.player.to.z));
        r.expect(check, s.lives == 3 && s.score == 0 && s.percent == 0 && !s.player.drawing_trail, text("%d lives, %d points, %d percent", s.lives, s.score, s.percent));
        r.expect(check, std::abs(s.time_left_ms - 60 * 1024) <= 100, text("%d ms at the start", s.time_left_ms));
    }

    // Forward into the open field, then a small loop: the trail kills whoever enters it.
    void walk_into_own_trail(const GameState& s) {
        constexpr uint32_t kUp = 0x26, kLeft = 0x25, kDown = 0x28, kRight = 0x27;
        const auto& p = s.player;
        if (!p.drawing_trail) { script_at_ = 0; return hold(kUp); }
        if (script_at_ == 0) { loop_start_ = p.to; script_at_ = 1; }
        const int up = p.to.z - loop_start_.z, left = loop_start_.x - p.to.x;
        if (script_at_ == 1 && up >= 3) { script_at_ = 2; hold(kLeft); }
        else if (script_at_ == 2 && left >= 2) { script_at_ = 3; hold(kDown); }
        else if (script_at_ == 3 && up <= 1) { script_at_ = 4; hold(kRight); }
    }
    Cell loop_start_;

    void check_after_loss(const GameState& s) {
        LevelReport& r = report();
        const GameState& b = before_loss_; // the last picture of play, with the death already in it
        r.expect(LifeLoss, b.died, "no sign of the death in the last step of play");
        r.expect(LifeLoss, s.lives == b.lives - 1, text("%d lives after %d", s.lives, b.lives));
        r.expect(LifeLoss, s.time_left_ms >= 30 * 1024 - 100 && s.time_left_ms <= std::max(b.time_left_ms, 30 * 1024), text("%d ms left", s.time_left_ms));
        r.expect(LifeLoss, s.trail_count == 0 && !s.player.drawing_trail && std::ranges::find(s.field, uint8_t(FieldCell::Trail)) == s.field.end(), "trail still there");
        r.expect(LifeLoss, s.player.to.x == 32 && std::abs(s.player.to.z) <= 1, text("comes back at %d, %d", s.player.to.x, s.player.to.z));
        r.expect(LifeLoss, s.level == b.level && s.mode == b.mode, "other level");
        log(s, "back after a lost life");
    }
    void check_restart(const GameState& s) {
        check_player(s, Restart);
        log(s, "started again");
    }

    // One step of play against the rules in docs/.
    int second_ms_ = -1;
    void watch(const gfx::Frame&, const GameState& p, const GameState& s) {
        LevelReport& r = report();
        r.best_percent = std::max(r.best_percent, s.percent);
        if (p.died || s.level != p.level) { second_ms_ = -1; return; }
        // Bonuses: a record is drawn again when it is collected, so its delay jumps up.
        bool time_bonus = false, score_bonus = false, life_bonus = false, surprise = false;
        for (size_t i = 0; i < kBonusCount; ++i) {
            const BonusState &a = p.bonuses[i], &b = s.bonuses[i];
            if (!a.visible || b.visible) continue;
            const float away = std::hypot(a.position.x - s.player.position.x, a.position.z - s.player.position.z);
            if (away > 0.0071f) continue; // destroyed by an enemy
            const auto check = [&](bool ok, const char* name) { r.expect(Bonus, ok, std::string(name) + " had another effect"); r.bonuses.insert(name); log(s, std::string("collected: ") + name); };
            const bool close_call = away > 0.0069f;
            switch (BonusKind(i)) {
            case BonusKind::Score: score_bonus = true; if (!close_call) check(s.score >= p.score + 1000 - 60, "score"); break;
            case BonusKind::Time: time_bonus = true; if (!close_call) check(s.time_left_ms == p.time_left_ms - s.step_ms + 15000, "time"); break;
            case BonusKind::Life: life_bonus = true; if (!close_call) check(s.lives == p.lives + 1, "life"); break;
            case BonusKind::Slow: if (!close_call) check(s.enemy_speed_factor < 0.32f, "slow"); break;
            case BonusKind::Accelerator: if (!close_call) check(s.player.speed_limit > 0.0429f, "accelerator"); break;
            case BonusKind::Surprise: surprise = true; r.bonuses.insert("surprise"); log(s, "collected: surprise"); break;
            }
        }
        const bool any = time_bonus || score_bonus || life_bonus || surprise;
        if (!any) {
            r.expect(Timer, s.time_left_ms == std::max(0, p.time_left_ms - s.step_ms), text("%d ms after %d in a step of %d", s.time_left_ms, p.time_left_ms, s.step_ms));
            r.expect(LifeLoss, s.lives == p.lives, "lives changed during play");
            --r.checks[LifeLoss].seen; // this alone does not show a lost life
        }
        // Movement: never more than the way of one step.
        const float moved = std::hypot(s.player.position.x - p.player.position.x, s.player.position.z - p.player.position.z) / kCellSize;
        // The original cuts the time for a cell to whole milliseconds, which gives away less than one per cell.
        const float limit = std::max({s.player.speed_limit, s.player.speed, p.player.speed}) * float(s.step_ms + 1);
        r.expect(Movement, moved <= limit + 0.005f, text("moved %.3f cells in a step of %d ms", double(moved), s.step_ms));
        // Percent and score from the field itself.
        if (s.percent != p.percent || steps % 50 == 0) {
            const int gained = std::max(0, s.filled_cells - s.initial_filled_cells), broken = s.filled_cells - filled_in(s);
            r.expect(Percent, s.percent == gained * 100 / std::max(1, s.required_cells), text("%d instead of %d", s.percent, gained * 100 / std::max(1, s.required_cells)));
            // The digger breaks up to 16 cells after they have been counted.
            r.expect(Percent, s.digger.present ? broken >= 0 && broken <= 16 : broken == 0, text("%d cells counted but not there", broken));
        }
        if (!any) {
            const LevelRecord& l = record_of(s.mode, s.level);
            const float difficulty = float(l.ball_speed * l.soft_ball_count) + 1.5f * float(l.ball_speed * l.hard_ball_count) + 0.7f * float(l.mine_count * l.mine_speed) + 3.0f * float(l.chaser_speed + l.digger_speed) + 10;
            const float points = float(s.filled_cells - p.filled_cells) * 0.05f * s.speed_factor * s.speed_factor * difficulty;
            const int plain = std::max(0, p.score + int(std::lround(points))), charged = std::max(0, std::max(0, p.score - 50) + int(std::lround(points)));
            const bool as_plain = std::abs(s.score - plain) <= 1, as_charged = std::abs(s.score - charged) <= 1;
            if (s.score != p.score || points != 0) r.expect(Score, as_plain || as_charged, text("%d after %d with %.1f points for cells", s.score, p.score, double(points)));
        }
        // Capture: the trail has become ground, and no open area is left without a ball or the digger.
        if (p.player.drawing_trail && !s.player.drawing_trail) {
            const bool burned = std::ranges::any_of(p.all_trail(), [](const TrailCell& t) { return t.burning != 0; });
            if (!burned) {
                r.expect(Capture, std::ranges::find(s.field, uint8_t(FieldCell::Trail)) == s.field.end(), "trail cells left");
                r.expect(Capture, open_areas_without_enemy(p, s) == 0, "an open area without ball or digger was not captured");
                if (s.filled_cells > p.filled_cells) ++r.captures;
            }
        }
    }
    static int open_areas_without_enemy(const GameState& p, const GameState& s) {
        std::array<bool, size_t(kFieldCells * kFieldCells)> visited{};
        std::vector<int> stack;
        const auto visit = [&](int x, int z) {
            stack.assign(1, z * kFieldCells + x);
            while (!stack.empty()) {
                const int c = stack.back(); stack.pop_back();
                const int cx = c % kFieldCells, cz = c / kFieldCells;
                if (visited[size_t(c)] || s.is_filled(cx, cz)) continue;
                visited[size_t(c)] = true;
                if (cx) stack.push_back(c - 1);
                if (cx < kFieldCells - 1) stack.push_back(c + 1);
                if (cz) stack.push_back(c - kFieldCells);
                if (cz < kFieldCells - 1) stack.push_back(c + kFieldCells);
            }
        };
        // Enemies break ground around them in the same step, so everything within two cells of one counts as theirs.
        const auto around = [&](const gfx::Vec3& at) {
            const int x = int((at.x - kFieldMinimum) / kCellSize), z = int((at.z - kFieldMinimum) / kCellSize);
            for (int k = -2; k <= 3; ++k) for (int l = -2; l <= 3; ++l) if (x + l >= 0 && z + k >= 0 && x + l < kFieldCells && z + k < kFieldCells) visit(x + l, z + k);
        };
        for (const GameState* state : {&p, &s}) { for (const BallState& b : state->all_balls()) around(b.position); if (state->digger.present) around(state->digger.position); }
        int without = 0;
        for (int z = 0; z < kFieldCells; ++z) for (int x = 0; x < kFieldCells; ++x) if (!s.is_filled(x, z) && !visited[size_t(z * kFieldCells + x)]) { ++without; visit(x, z); }
        return without;
    }

    void play_through(const gfx::Frame& f, const GameState* p, const GameState& s, bool entered) {
        if (at_ >= through.size()) { done = true; return; }
        if (entered && p) {
            if (s.screen == Screen::Play) { through_level_ = s.level; through_best_ = std::max(through_best_, s.level); }
            if (p->screen == Screen::Play && s.screen == Screen::Intro && s.level == p->level) { ++through_restarts_; log(s, "starts the level again"); }
            if (s.screen == Screen::LevelClear || s.screen == Screen::ModeComplete) log(s, "cleared");
            if (s.screen == Screen::Death || s.screen == Screen::GameOver) log(s, p->time_over ? "time over" : "life lost");
            if (lose) {
                if (s.screen == Screen::Death || s.screen == Screen::GameOver) through_results.push_back(text("%s: %s with %d ms left, %d lives afterwards", kModeNames[s.mode], p->time_over ? "time over" : "killed", p->time_left_ms, s.lives));
                if (s.screen == Screen::Play && p->screen == Screen::Death) through_results.push_back(text("%s: goes on with %d ms", kModeNames[s.mode], s.time_left_ms));
                if (game_over_ && (s.screen == Screen::HighScores || s.screen == Screen::MainMenu || s.screen == Screen::GameSelect)) through_results.push_back(text("%s: then %s", kModeNames[s.mode], std::string(screen_name(s.screen)).c_str()));
                if (s.screen == Screen::GameOver) { game_over_ = true; return; }
                if (game_over_ && s.screen == Screen::Play) { through_results.push_back(text("%s: new game at level %d with %d lives, %d points", kModeNames[s.mode], s.level, s.lives, s.score)); done = true; return; }
                return drive(f, s);
            }
            const bool end = s.screen == Screen::ModeComplete || s.screen == Screen::GameOver;
            if (end) through_results.push_back(text("%s: %s, level %d of %d, %d restarts of a level", kModeNames[s.mode], s.screen == Screen::ModeComplete ? "played to the end" : "game over", s.level, s.levels_in_mode, through_restarts_) + text(", score %d", s.score));
            if (s.screen == Screen::MainMenu && through_level_) { through_level_ = through_restarts_ = 0; ++at_; drop_pilot(); if (at_ >= through.size()) { done = true; return; } }
        }
        drive(f, s);
    }
};

json to_json(const Tour& t, bool crashed) {
    json levels = json::array();
    for (const auto& [target, r] : t.reports) {
        json checks;
        for (size_t c = 0; c < kChecks; ++c) checks[kCheckNames[c]] = {{"status", r.checks[c].status()}, {"observations", r.checks[c].seen}, {"failures", r.checks[c].failures}};
        levels.push_back({{"mode", target.mode}, {"level", target.level}, {"balls", r.balls}, {"hard_balls", r.hard_balls}, {"mines", r.mines}, {"chaser", r.chaser}, {"digger", r.digger}, {"games", r.games},
                          {"lives_lost", r.lives_lost}, {"captures", r.captures}, {"best_percent", r.best_percent}, {"cleared", r.cleared()}, {"time_left_ms", r.clear_ms}, {"clear_percent", r.clear_percent}, {"bonuses", r.bonuses}, {"steps", r.steps}, {"checks", checks}});
    }
    return {{"build", running_build() ? running_build()->id : ""}, {"steps", t.steps}, {"hash", text("%016lx", (unsigned long)t.hash)}, {"crashed", crashed}, {"names_asked", t.names_asked}, {"names_kept", t.names_kept}, {"levels", levels}, {"play_through", t.through_results}};
}

std::string to_markdown(const json& report) {
    std::ostringstream o;
    o << "| Mode | Level | Balls (hard) | Mines | Others |";
    for (const char* name : kCheckNames) o << ' ' << name << " |";
    o << " Games | Lives lost | Time left | Remaining problems |\n|" ;
    for (size_t i = 0; i < 9 + kChecks; ++i) o << "---|";
    o << '\n';
    std::map<std::string, int> totals;
    int cleared = 0;
    for (const json& l : report["levels"]) {
        o << "| " << kModeNames[l["mode"].get<int>()] << " | " << l["level"] << " | " << l["balls"] << " (" << l["hard_balls"] << ") | " << l["mines"] << " | "
          << (l["chaser"] ? "chaser" : "") << (l["chaser"] && l["digger"] ? ", " : "") << (l["digger"] ? "digger" : "") << " |";
        std::string problems;
        for (const char* name : kCheckNames) {
            const json& c = l["checks"][name];
            o << ' ' << c["status"].get<std::string>() << " |";
            ++totals[c["status"].get<std::string>()];
            for (const json& f : c["failures"]) problems += (problems.empty() ? "" : "; ") + std::string(name) + ": " + f.get<std::string>();
        }
        cleared += l["cleared"].get<bool>();
        if (!l["cleared"]) problems += (problems.empty() ? "" : "; ") + text("not cleared by the pilot, best %d percent", l["best_percent"].get<int>());
        o << ' ' << l["games"] << " | " << l["lives_lost"] << " | " << (l["cleared"] ? text("%.1f s", l["time_left_ms"].get<int>() / 1024.0) : "") << " | " << problems << " |\n";
    }
    if (!report["levels"].empty()) {
        o << "\n- levels visited: " << report["levels"].size() << ", cleared by the pilot: " << cleared << "\n- checks:";
        for (const auto& [status, n] : totals) o << ' ' << n << ' ' << status << (status == totals.rbegin()->first ? "" : ",");
        o << '\n';
    }
    for (const json& line : report["play_through"]) o << "- " << line.get<std::string>() << '\n';
    o << "- names entered in the high scores: " << report["names_kept"] << " of " << report["names_asked"] << " found in the table with their score\n";
    o << "- build " << report["build"].get<std::string>() << ", " << report["steps"] << " steps, state hash " << report["hash"].get<std::string>() << ", crashed: " << (report["crashed"] ? "yes" : "no") << '\n';
    return o.str();
}
bool all_well(const json& report) {
    if (report["crashed"] || report["names_asked"] != report["names_kept"] || (report["levels"].empty() && report["play_through"].empty())) return false;
    for (const json& l : report["levels"]) for (const json& c : l["checks"]) if (c["status"] == "FAIL") return false;
    return true;
}
} // namespace

int main(int argc, char** argv) {
    setenv("SDL_AUDIO_DRIVER", "dummy", 1);
    static Tour tour;
    std::filesystem::path save, markdown, json_file;
    std::string through, merge;
    uint32_t clock_start = 60'000, step_ms = 8;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--trace") tour.trace = true;
        else if (i + 1 >= argc) return 2;
        else if (a == "--save") save = argv[++i];
        else if (a == "--markdown") markdown = argv[++i];
        else if (a == "--json") json_file = argv[++i];
        else if (a == "--levels") tour.only = argv[++i];
        else if (a == "--tries") tour.tries = std::max(1, std::atoi(argv[++i]));
        else if (a == "--play-through") through = argv[++i];
        else if (a == "--lose") { through = argv[++i]; tour.lose = true; }
        else if (a == "--step-ms") step_ms = uint32_t(std::clamp(std::atoi(argv[++i]), 6, 20));
        else if (a == "--seed") clock_start += uint32_t(std::atoi(argv[++i])) * 997;
        else if (a == "--merge") merge = argv[++i];
        else return 2;
    }
    const auto publish = [&](const json& report) {
        const std::string table = to_markdown(report);
        std::fputs(table.c_str(), stdout);
        if (!markdown.empty()) std::ofstream(markdown) << table;
        if (!json_file.empty()) std::ofstream(json_file) << report.dump(1) << '\n';
        std::fflush(stdout);
        return all_well(report) ? 0 : 1;
    };
    if (!merge.empty()) {
        json all;
        std::istringstream files(merge);
        for (std::string name; std::getline(files, name, ',');) {
            std::ifstream in(name);
            const json part = json::parse(in, nullptr, false);
            if (part.is_discarded()) { std::printf("cannot read %s\n", name.c_str()); return 2; }
            if (all.is_null()) { all = part; continue; }
            if (all["build"] != part["build"]) { std::puts("the reports belong to different builds"); return 2; }
            for (const char* list : {"levels", "play_through"}) for (const json& entry : part[list]) all[list].push_back(entry);
            all["steps"] = all["steps"].get<uint64_t>() + part["steps"].get<uint64_t>();
            all["hash"] = all["hash"].get<std::string>() + " " + part["hash"].get<std::string>();
            for (const char* sum : {"names_asked", "names_kept"}) all[sum] = all[sum].get<int>() + part[sum].get<int>();
            all["crashed"] = all["crashed"].get<bool>() || part["crashed"].get<bool>();
        }
        std::sort(all["levels"].begin(), all["levels"].end(), [](const json& a, const json& b) { return std::pair(a["mode"].get<int>(), a["level"].get<int>()) < std::pair(b["mode"].get<int>(), b["level"].get<int>()); });
        return publish(all);
    }
    const char* game = std::getenv("AIRXONIX_GAME_DIR");
    if (!game) { std::puts("SKIPPED: AIRXONIX_GAME_DIR is not set"); return 77; }
    std::istringstream list(through);
    for (std::string m; std::getline(list, m, ',');) if (const int v = std::atoi(m.c_str()); v >= 0 && v < kModes) tour.through.push_back(v);
    const bool own_save = save.empty();
    if (own_save) {
        std::string pattern = (std::filesystem::temp_directory_path() / "airxonix-tour-XXXXXX").string();
        if (!mkdtemp(pattern.data())) return 2;
        save = pattern;
    }
    StartOptions o;
    o.game_dir = game; o.save_dir = save; o.registry_file = save / "registry.ini"; o.sound = false; o.sleep_really = false; o.height = 480; o.clock_start = clock_start; o.step_ms = step_ms;
    proton::set_frame_hook(finish_frame);
    std::string error;
    if (!start_game(o, tour, error)) { std::printf("failed: %s\n", error.c_str()); return 1; }
    while (!guest::has_exited()) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    if (tour.trace && tour.thinking_steps) std::fprintf(stderr, "pilot: %.3f ms per step on average, longest %.1f ms, %.2f %% of the steps over 8 ms\n", tour.thinking_ms / double(tour.thinking_steps), tour.longest_thought_ms, 100.0 * double(tour.thoughts_over_8_ms) / double(tour.thinking_steps));
    const int result = publish(to_json(tour, guest::crashed()));
    if (own_save) { std::error_code ec; std::filesystem::remove_all(save, ec); }
    _Exit(result);
}
