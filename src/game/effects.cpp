// Everything that flies about: sparks of the trail, of mines and bonuses, crumbs of broken cells, the wreck of the player, and the
// shock wave.
#include <algorithm>
#include "game/game.h"
#include "game/particles.h"
#include "game/sounds.h"

namespace airxonix::game {
namespace {
constexpr int kBurstLifeMs = 2500;
constexpr uint32_t kBonusBurstLifeMs = 2500;
constexpr uint32_t kTrailSparkColour = 0xdfdf8f, kExplosionColour = 0xff8f8f, kCrumbColour = 0xcfaf4f;
constexpr std::array<uint32_t, kBonusCount> kBonusSparkColours{0xfffff8f, 0x8f8fff, 0xff5f5f, 0xffffff, 0x8fff8f, 0xff8fff}; // the first with the original's slip

// The longer the trail, the fewer sparks from each of its cells.
uint32_t sparks_per_trail_cell(const Game& game) {
    if (game.high_quality) return std::clamp(512 / game.world.trail.length, Effects::kBurstParticlesPerCell, 80u);
    return std::clamp(300 / game.world.trail.length, 6u, 40u);
}

// Returns the number of sparks.
template <class Choice> uint32_t burst_trail_cells(Game& game, Choice is_chosen) {
    World& world = game.world;
    engine::Random& random = game.random;
    const uint32_t per_cell = sparks_per_trail_cell(game);
    uint32_t used = 0;
    for (const TrailCell& cell : std::span(world.trail.cells).first(world.trail.length)) {
        if (!is_chosen(cell)) continue;
        const Vector start{trail_cell_centre(cell.cell_x), 0.001f, trail_cell_centre(cell.cell_z)};
        for (engine::Particle& spark : std::span(world.effects.burst).subspan(used, per_cell)) {
            spark.position = start;
            spark.velocity.x = random_sideways(random) * 3e-07f;
            spark.velocity.y = random_upwards(random) * 1e-06f + 8e-05f;
            spark.velocity.z = random_sideways(random) * 3e-07f;
        }
        used += per_cell;
    }
    return used;
}

void start_burst(Effects& effects, uint32_t count, uint32_t colour) {
    effects.burst_count = count;
    effects.burst_time_left_ms = kBurstLifeMs;
    effects.burst_colour = colour;
}
} // namespace

void set_particle_style(Game& game, float size, uint32_t colour) {
    game.canvas.set_particle_style({0.939453125f, 0.126953125f, 0.05859375f, float(game.canvas.width()) * size, colour});
}

void advance_particle(engine::Particle& particle, float step_ms, float velocity_lost) {
    particle.position.x = particle.velocity.x * step_ms + particle.position.x;
    particle.position.y = particle.velocity.y * step_ms + particle.position.y;
    particle.position.z = particle.velocity.z * step_ms + particle.position.z;
    particle.velocity.y = particle.velocity.y - velocity_lost;
}

void advance_particles(std::span<engine::Particle> particles, float step_ms, float gravity) {
    const float velocity_lost = gravity * step_ms;
    for (engine::Particle& particle : particles) advance_particle(particle, step_ms, velocity_lost);
}

// 0x415650  Silent: the crash has a sound of its own.
void burst_whole_trail(Game& game) {
    if (game.world.trail.length == 0) return;
    const uint32_t used = burst_trail_cells(game, [](const TrailCell&) { return true; });
    start_burst(game.world.effects, used, kTrailSparkColour);
}

// 0x415800
void burst_burning_trail(Game& game) {
    if (game.world.trail.length == 0) return;
    const uint32_t used = burst_trail_cells(game, [](const TrailCell& cell) { return cell.burning != 0; });
    if (used == 0) return;
    start_burst(game.world.effects, used, kTrailSparkColour);
    game.sound.play(sounds::Explosion);
}

// 0x4159c0
void burst_explosion(Game& game, Vector at) {
    constexpr uint32_t kSparks = 512;
    engine::Random& random = game.random;
    for (engine::Particle& spark : std::span(game.world.effects.burst).first(kSparks)) {
        spark.position = at;
        const float outward = random_sideways(random) * 9e-07f;
        const float direction = float((random.next() & 0xff) * 2) * 3.1415927f * 0.003921569f;
        spark.velocity.x = float(engine::cosine(direction) * outward);
        spark.velocity.y = random_upwards(random) * 2e-07f + 0.00015f;
        spark.velocity.z = float(engine::sine(direction) * outward);
    }
    start_burst(game.world.effects, kSparks, kExplosionColour);
    game.sound.play(sounds::Explosion);
}

// 0x416630
void burst_player_wreck(Game& game) {
    engine::Random& random = game.random;
    for (engine::Particle& piece : game.world.effects.player_wreck) {
        piece.position = game.world.player.position;
        piece.velocity.x = random_sideways(random) * 5e-07f;
        piece.velocity.y = random_upwards(random) * 1.5e-06f;
        piece.velocity.z = random_sideways(random) * 5e-07f;
    }
}

// 0x415be0  Up to 16 crumbs, as many as are free, and a sound at most every 20 ms.
void burst_broken_cell(Game& game, int x, int z) {
    Effects& effects = game.world.effects;
    engine::Random& random = game.random;
    const Vector start{float(x) * 0.003125f + 0.4f, 0.006f, float(z) * 0.003125f + 0.4f};
    const uint32_t now = game.clock.now();
    if (now - effects.last_break_sound > 20) {
        effects.break_sound_variant = (effects.break_sound_variant + 1) & 3;
        game.sound.play_at(sounds::CellBroken + int(effects.break_sound_variant), {start.x, 0.008f, start.z}, 0.5f);
        effects.last_break_sound = now;
    }
    int thrown = 0;
    for (engine::Particle& crumb : effects.wall) {
        if (crumb.position.y > 0.005f) continue; // still in the air
        crumb.position = start;
        crumb.velocity.x = random_sideways(random) * 2e-07f;
        crumb.velocity.z = random_sideways(random) * 2e-07f;
        crumb.velocity.y = random_upwards(random) * 5e-07f + 7e-05f;
        if (++thrown == 16) return;
    }
}

// 0x416480
void burst_bonus(Game& game, int kind) {
    engine::Random& random = game.random;
    const Bonus& bonus = game.world.bonuses[size_t(kind)];
    const Vector place{bonus.world_x, bonus.height, bonus.world_z};
    game.world.effects.bonus_ages[size_t(kind)] = 0;
    for (engine::Particle& spark : game.world.effects.bonus[size_t(kind)]) {
        spark.position = place;
        spark.velocity.x = random_sideways(random) * 4e-07f;
        spark.velocity.y = random_upwards(random) * 1e-06f;
        spark.velocity.z = random_sideways(random) * 4e-07f;
    }
    game.sound.play_at(sounds::BonusBursts, place, 1.0f);
}

// 0x419fc0
void start_shock_wave(Game& game, Vector at, Vector colour) {
    if (!game.high_quality) return;
    constexpr float kReach = 0.01f;                                                             // at the start
    constexpr float kLeft = 0.75390625f, kRight = 0.99609375f, kTop = 0.62890625f, kBottom = 0.87109375f; // on the texture page
    ShockWave& wave = game.world.effects.shock_wave;
    wave.active = true;
    wave.position = at;
    wave.colour = colour;
    wave.shade = 1;
    const auto set_corner = [&](size_t corner, float x, float z, float u, float v) {
        wave.corners[corner].position = {x, 0, z};
        wave.corners[corner].u = u;
        wave.corners[corner].v = v;
    };
    set_corner(0, -kReach, kReach, kLeft, kTop);
    set_corner(1, kReach, kReach, kRight, kTop);
    set_corner(2, kReach, -kReach, kRight, kBottom);
    set_corner(3, -kReach, -kReach, kLeft, kBottom);
}

// 0x415aa0
void update_burst_particles(Game& game, uint32_t step_ms) {
    constexpr size_t kBatch = 120, kLargestLastBatch = 140;
    Effects& effects = game.world.effects;
    effects.burst_time_left_ms = std::max(effects.burst_time_left_ms - int(step_ms), 0);
    if (effects.burst_time_left_ms == 0) return;
    set_particle_style(game, 0.000625f, effects.burst_colour);
    auto waiting = std::span(effects.burst).first(effects.burst_count);
    for (uint32_t batch_number = 0; !waiting.empty(); ++batch_number) {
        const bool is_last = waiting.size() <= kLargestLastBatch;
        const auto batch = waiting.first(is_last ? waiting.size() : kBatch);
        advance_particles(batch, float(step_ms), 3.5e-07f);
        game.canvas.draw_particles(engine::Site(DrawSite::Sparks), cloud_id(ParticleCloud::Burst, batch_number), batch, is_last ? 1 : 0); // see Canvas
        waiting = waiting.subspan(batch.size());
    }
}

// 0x415d30
void update_wall_particles(Game& game, uint32_t step_ms) {
    auto& crumbs = game.world.effects.wall;
    const auto step = float(step_ms);
    set_particle_style(game, 0.00053125f, kCrumbColour);
    for (engine::Particle& crumb : crumbs) {
        if (std::signbit(crumb.position.y)) crumb.position.y = -0.5f; // below the floor: free for the next broken cell
        else advance_particle(crumb, step, 4e-07f * step);
    }
    game.canvas.draw_particles(engine::Site(DrawSite::Crumbs), cloud_id(ParticleCloud::WallCrumbs), crumbs);
}

// 0x416550
void update_bonus_particles(Game& game, uint32_t step_ms) {
    Effects& effects = game.world.effects;
    for (uint32_t kind = 0; kind < kBonusCount; ++kind) {
        if (effects.bonus_ages[kind] >= kBonusBurstLifeMs) continue;
        effects.bonus_ages[kind] += step_ms;
        set_particle_style(game, 0.00053125f, kBonusSparkColours[kind]);
        advance_particles(effects.bonus[kind], float(step_ms), 1e-07f);
        game.canvas.draw_particles(engine::Site(DrawSite::Sparks), cloud_id(ParticleCloud::Bonus, kind), effects.bonus[kind]);
    }
}

// 0x4166c0  A third each in green, red and grey, like the device.
void update_player_wreck_particles(Game& game, uint32_t step_ms) {
    constexpr std::array<uint32_t, 3> kColours{0x5fdf5f, 0xff7f7f, 0xdfdfdf};
    const auto pieces = std::span(game.world.effects.player_wreck);
    const size_t of_one_colour = pieces.size() / kColours.size();
    advance_particles(pieces, float(step_ms), 1.5e-07f);
    for (uint32_t i = 0; i < kColours.size(); ++i) {
        set_particle_style(game, 0.00053125f, kColours[i]);
        game.canvas.draw_particles(engine::Site(DrawSite::Crumbs), cloud_id(ParticleCloud::PlayerWreck, i), pieces.subspan(i * of_one_colour, of_one_colour));
    }
}

// 0x41a0f0
void update_shock_wave(Game& game, float step_ms) {
    ShockWave& wave = game.world.effects.shock_wave;
    engine::Canvas& canvas = game.canvas;
    if (!wave.active) return;
    if (double(wave.corners[0].position.z) > 0.025) wave.shade = wave.shade - step_ms * 0.004f; // large enough: fades
    if (wave.shade < 0) {
        wave.active = false;
        return;
    }
    const float growth = step_ms * 0.0002f;
    for (engine::LitVertex& corner : wave.corners) {
        corner.position.x = corner.position.x < 0 ? corner.position.x - growth : corner.position.x + growth;
        corner.position.z = corner.position.z < 0 ? corner.position.z - growth : corner.position.z + growth;
        corner.shade = wave.shade;
    }
    canvas.set_additive(true);
    canvas.save_colour();
    canvas.set_colour(wave.colour.x, wave.colour.y, wave.colour.z);
    canvas.draw_squares(engine::Site(DrawSite::ShockWave), cloud_id(ParticleCloud::ShockWave), wave.corners, wave.position);
    canvas.restore_colour();
    canvas.set_additive(false);
}
} // namespace airxonix::game
