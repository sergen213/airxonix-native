#include "game/fingerprint.h"
#include <cstring>
#include <span>
#include <type_traits>
#include "game/game.h"

namespace airxonix::game {
namespace {
class Hash {
public:
    template <class... T> void add(const T&... values) { (one(values), ...); }
    uint64_t value() const { return value_; }
private:
    // The records of the field have no gaps between their members, so their bytes are their contents.
    template <class T> static constexpr bool kSolid = std::is_arithmetic_v<T> || std::is_enum_v<T> || std::is_same_v<T, Vector> || std::is_same_v<T, Ball> || std::is_same_v<T, Mine> || std::is_same_v<T, Bonus> ||
        std::is_same_v<T, BonusLabel> || std::is_same_v<T, TrailCell> || std::is_same_v<T, engine::Particle> || std::is_same_v<T, engine::LitVertex> || std::is_same_v<T, GameOptions> || std::is_same_v<T, HighScoreFile>;
    template <class T> void one(const T& v) {
        if constexpr (kSolid<T>) bytes(&v, sizeof v);
        else for (const auto& element : v) one(element);
    }
    void bytes(const void* data, size_t size) {
        const auto* p = static_cast<const uint8_t*>(data);
        uint64_t word = 0;
        for (; size >= 8; size -= 8, p += 8) { std::memcpy(&word, p, 8); mix(word); }
        word = 0;
        if (size) { std::memcpy(&word, p, size); mix(word); }
    }
    void mix(uint64_t word) { value_ = (value_ ^ word) * 1099511628211ull; value_ ^= value_ >> 29; }
    uint64_t value_ = 1469598103934665603ull;
};
} // namespace

uint64_t fingerprint(const Game& g) {
    const World& w = g.world;
    Hash h;
    h.add(g.random.state(), g.clock.now(), g.clock.mean_picture_ms(), g.canvas.brightness);
    h.add(g.options, g.high_scores, g.progress.mode, g.progress.restarts_left, g.progress.start_again, g.progress.resume);
    h.add(g.resources.level_set_uses, g.resources.menu_set_uses, g.resources.music_uses, uint32_t(g.flow.stack.size()), uint32_t(g.flow.stack.empty() ? 0 : g.flow.stack.back().index()));
    h.add(w.field, w.rising_heights, w.current_fill_value, w.filled_cells, w.initial_filled_cells, w.required_cells);
    const Player& p = w.player;
    h.add(p.from_x, p.from_z, p.to_x, p.to_z, p.cell_remainder, p.speed, p.speed_limit, p.position, p.knockback_x, p.knockback_z, p.rotor_angle, p.lamp_orbit_angle, p.died);
    h.add(std::span(w.trail.cells).first(w.trail.length), w.trail.active, w.trail.hit, w.trail.fire_timer);
    h.add(std::span(w.balls).first(w.ball_count), std::span(w.mines).first(w.mine_count), w.enemy_speed_factor);
    h.add(w.chaser.position, w.chaser.speed, w.chaser.direction_sign, w.chaser.clock, w.digger.x, w.digger.z, w.digger.speed, w.digger.distance_left, w.digger.must_turn, w.digger.particles);
    h.add(w.bonuses, w.labels, w.life_bonus_progress);
    h.add(std::span(w.effects.burst).first(w.effects.burst_count), w.effects.wall, w.effects.player_wreck, w.effects.bonus, w.effects.bonus_ages);
    h.add(w.camera.position, w.camera.yaw, w.camera.pitch, w.camera.roll, w.camera.pull_back, w.camera.sway_amplitude);
    h.add(w.step_ms, w.speed_factor, w.time_left_ms, w.lives, w.score, w.percent, w.level_number, w.shown_score, w.shown_time_left_ms);
    return h.value();
}
} // namespace airxonix::game
