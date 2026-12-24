// The rules of the game beside the original's.
#include <algorithm>
#include <memory>
#include "game/game.h"
#include "reference/engine_access.h"
#include "gfx/recorder.h"
#include "reference/shadows.h"
#include "reference/watch.h"

namespace airxonix::reference {
namespace {
using game::Game;

// move_player and update_trail are no functions of the original but parts of play_level. They are compared all the same:
// from the call of one function there to the call of a later one the native game runs what lies between.
class Stretch {
public:
    explicit Stretch(std::string name) : name_(std::move(name)) {}
    void begin(const Call& c) {
        if (!is_in_play_level(c)) return;
        game_ = c.game;
        game_.sound.connect(nullptr, nullptr, sounds_);
        first_sound_ = single_sounds().size();
        picture_ = PictureMark::of(axy::gfx::recorder().frame());
        runs_ = true;
    }
    // `native` returns false when the original did something else in between, a pause for instance.
    template <class Native> void end(Call& c, Native native) {
        if (!runs_ || !is_in_play_level(c)) return;
        runs_ = false;
        sounds_->calls.clear();
        EngineAccess::begin_capture(game_.canvas);
        const bool is_comparable = native(game_);
        const auto picture = EngineAccess::end_capture(game_.canvas);
        if (!is_comparable) return;
        Differences found = differences(game_);
        const auto theirs = std::span(single_sounds()).subspan(first_sound_);
        if (!std::ranges::equal(sounds_->calls, theirs)) found.push_back({"single sounds", list(sounds_->calls), list(theirs)});
        compare_pictures(picture ? *picture : axy::gfx::Frame{}, axy::gfx::recorder().frame(), picture_, game_.models, found);
        for (Difference& d : found) c.report(name_ + ": " + d.name, std::move(d.native), std::move(d.original));
    }

private:
    struct Catcher final : engine::SoundOutput {
        std::vector<SingleSoundCall> calls;
        void play(const engine::SingleSound& s, const engine::SoundBoard&) override { calls.push_back({same_sound(s.sound), s.volumes.left, s.volumes.right}); }
        void update(const engine::SoundBoard&) override {}
    };
    static bool is_in_play_level(const Call& c) { return c.caller >= 0x417b40 && c.caller < 0x418e30; }
    static std::string list(std::span<const SingleSoundCall> sounds) {
        std::string s;
        for (const SingleSoundCall& one : sounds) s += std::to_string(one.sound) + " (" + std::to_string(one.left) + "/" + std::to_string(one.right) + ") ";
        return s;
    }
    std::string name_;
    Game game_;
    std::shared_ptr<Catcher> sounds_ = std::make_shared<Catcher>();
    size_t first_sound_ = 0;
    PictureMark picture_;
    bool runs_ = false;
};

// The direction of the trail is a local variable of play_level. It is known again as soon as the player stands on ground.
struct Movement {
    Stretch stretch{"move_player"};
    game::TrailDirection direction;
    bool is_known = false;
    bool run(Game& g) {
        game::read_play_input(g);
        if (!g.world.trail.active) is_known = true;
        if (g.world.input.pause || g.world.input.leave) is_known = false;
        if (!is_known) return false;
        game::move_player(g, direction, g.world.step_ms);
        return true;
    }
};
} // namespace

void shadow_simulation(Shadows& s) {
    const auto movement = std::make_shared<Movement>();
    const auto trail = std::make_shared<Stretch>("update_trail");

    // ---- round and player ----
    s.add("start_game", 0x4170c0, [](Call& c) { game::start_game(c.game, c.number(0), c.word(1)); });
    s.add("start_round", 0x417190, [](Call& c) { game::start_round(c.game, c.at<LevelRecord>(0)); });
    s.add("compute_step_length", 0x417a10, [](Call& c) { game::compute_step_length(c.game); });
    s.add("update_percent_and_score", 0x417a40, [](Call& c) { game::update_percent_and_score(c.game); });
    s.add("read_play_input", 0x417800, [movement](Call& c) {
        movement->stretch.begin(c);
        game::read_play_input(c.game);
    });
    s.add("request_level_restart", 0x4175f0, [](Call& c) { game::request_level_restart(c.game); });

    // ---- capture ----
    s.add("capture_enclosed_regions", 0x416860, [](Call& c) { game::capture_enclosed_regions(c.game); });
    s.add("update_rising_cells_and_effects", 0x4169a0, [movement](Call& c) {
        movement->stretch.end(c, [&](Game& g) { return movement->run(g); });
        game::update_rising_cells_and_effects(c.game, c.word(0));
    });

    // ---- enemies ----
    s.add("place_balls", 0x414230, [](Call& c) { game::place_balls(c.game, c.integer(0), c.integer(1), c.number(2)); });
    s.add("refresh_ball_rolling", 0x414160, [](Call& c) { game::refresh_ball_rolling(c.game, c.game.world.balls[c.word(0)]); });
    s.add("update_balls", 0x4147a0, [](Call& c) { game::update_balls(c.game, c.word(0)); });
    s.add("place_mines", 0x414e60, [](Call& c) { game::place_mines(c.game, c.integer(0), c.number(1)); });
    s.add("send_mines_to_start", 0x414f20, [](Call& c) { game::send_mines_to_start(c.game); });
    s.add("update_mines", 0x414fe0, [](Call& c) { game::update_mines(c.game, c.word(0)); });
    s.add("reset_chaser", 0x413ae0, [](Call& c) { game::reset_chaser(c.game, c.integer(0)); });
    s.add("place_digger", 0x4134c0, [](Call& c) { game::place_digger(c.game, c.integer(0)); });
    s.add("update_chaser", 0x413b30, [trail](Call& c) {
        trail->end(c, [](Game& g) {
            game::update_bonus_particles(g, g.world.step_ms);
            game::update_trail(g, g.world.step_ms);
            return true;
        });
        game::update_chaser(c.game, c.word(0));
    });
    s.add("update_digger", 0x4135d0, [](Call& c) { game::update_digger(c.game, c.word(0)); });

    // ---- bonuses ----
    s.add("respawn_bonus", 0x415df0, [](Call& c) { game::respawn_bonus(c.game, c.integer(0)); });
    s.add("update_bonuses", 0x415fb0, [](Call& c) { game::update_bonuses(c.game, c.word(0)); });
    s.add("apply_bonus", 0x413d60, [](Call& c) { game::apply_bonus(c.game, c.integer(0), c.vector(1)); });
    s.add("hide_bonus_labels", 0x413d40, [](Call& c) { game::hide_bonus_labels(c.game); });
    s.add("update_bonus_labels", 0x413f20, [](Call& c) { game::update_bonus_labels(c.game, c.word(0)); });

    // ---- effects ----
    s.add("burst_whole_trail", 0x415650, [](Call& c) { game::burst_whole_trail(c.game); });
    s.add("burst_burning_trail", 0x415800, [](Call& c) { game::burst_burning_trail(c.game); });
    s.add("burst_explosion", 0x4159c0, [](Call& c) { game::burst_explosion(c.game, c.vector(0)); });
    s.add("burst_player_wreck", 0x416630, [](Call& c) { game::burst_player_wreck(c.game); });
    s.add("burst_broken_cell", 0x415be0, [](Call& c) { game::burst_broken_cell(c.game, c.integer(0), c.integer(1)); });
    s.add("burst_bonus", 0x416480, [](Call& c) { game::burst_bonus(c.game, c.integer(0)); });
    s.add("start_shock_wave", 0x419fc0, [](Call& c) { game::start_shock_wave(c.game, c.vector(0), c.vector(3)); });
    s.add("update_burst_particles", 0x415aa0, [](Call& c) { game::update_burst_particles(c.game, c.word(0)); });
    s.add("update_wall_particles", 0x415d30, [](Call& c) { game::update_wall_particles(c.game, c.word(0)); });
    s.add("update_bonus_particles", 0x416550, [trail](Call& c) {
        trail->begin(c);
        game::update_bonus_particles(c.game, c.word(0));
    });
    s.add("update_player_wreck_particles", 0x4166c0, [](Call& c) { game::update_player_wreck_particles(c.game, c.word(0)); });
    s.add("update_shock_wave", 0x41a0f0, [](Call& c) { game::update_shock_wave(c.game, c.number(0)); });
}
} // namespace airxonix::reference
