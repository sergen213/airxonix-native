// The two enemies that go where they like: the chaser follows the player, the digger ploughs open ways through the field.
#include <bit>
#include "game/game.h"
#include "game/particles.h"
#include "game/sounds.h"

namespace airxonix::game {
namespace {
constexpr uint32_t kCrumbsPerBite = 16;
constexpr float kSpeedUnit = 2e-06f; // world units per ms for one step of the level's number

void draw_at(Game& game, DrawSite site, const engine::Model& model, Vector at) { game.canvas.draw(engine::Site(site), model, at); }

// Adds to an angle in radians that stays below a full turn. True when it has just completed one.
bool turn_on(float& angle, float by) {
    angle = by + angle;
    return angle > 6.2831855f;
}
void take_off_full_turn(float& angle) { angle = angle - 6.2831855f; }

// A new straight run along one of the axes.
void choose_digger_run(engine::Random& random, Digger& digger) {
    const int direction = random.next() & 3;
    digger.velocity_x = direction == 0 ? digger.speed : direction == 1 ? -digger.speed : 0;
    digger.velocity_z = direction == 2 ? digger.speed : direction == 3 ? -digger.speed : 0;
}
float random_run_length(engine::Random& random) { return float(random.next() & 0x1f) * 0.0008f + 0.04f; }

void move_digger(Game& game, float step) {
    Digger& digger = game.world.digger;
    const float factor = game.world.enemy_speed_factor;
    float x = step * factor * digger.velocity_x + digger.x;
    float z = step * digger.velocity_z * factor + digger.z;
    digger.distance_left = digger.distance_left - step * factor * digger.speed;
    const auto must_turn = [&] { return x < 0.41f || x > 0.59f || z < 0.41f || z > 0.59f || digger.distance_left < 0 || digger.must_turn; };
    while (must_turn()) {
        digger.must_turn = false;
        digger.distance_left = random_run_length(game.random);
        choose_digger_run(game.random, digger);
        x = step * digger.velocity_x + digger.x; // the slow bonus does not count for the first step after a turn
        z = step * digger.velocity_z + digger.z;
    }
    digger.x = x;
    digger.z = z;
}

// Opens the 4 x 4 cells under the digger. True when there was something to break.
bool dig(World& world) {
    const int cell_x = digger_cell(world.digger.x), cell_z = digger_cell(world.digger.z);
    uint8_t broken = 0;
    for (int z = cell_z - 1; z <= cell_z + 2; ++z)
        for (int x = cell_x - 1; x <= cell_x + 2; ++x) {
            broken |= world.cell(x, z);
            world.cell(x, z) = kOpenCell;
        }
    if (broken & kTrailCell) {
        world.trail.hit = true;
        world.trail.hit_x = uint32_t(cell_x);
        world.trail.hit_z = uint32_t(cell_z);
    }
    return broken != 0;
}

void throw_crumbs(Game& game) {
    Digger& digger = game.world.digger;
    engine::Random& random = game.random;
    digger.particle_cursor = (digger.particle_cursor + kCrumbsPerBite) % uint32_t(digger.particles.size());
    game.sound.play_at(sounds::DiggerWorks, {digger.x, 0.01f, digger.z}, 1.0f);
    const auto sideways = [&] { return float((random.next() & 0x3f) - 0x20); };
    for (engine::Particle& crumb : std::span(digger.particles).subspan(digger.particle_cursor, kCrumbsPerBite)) {
        crumb.position = {digger.x, 0.008f, digger.z};
        crumb.velocity.y = sideways() * 2e-06f + 0.0002f;
        crumb.velocity.x = sideways() * 2e-07f;
        crumb.velocity.z = sideways() * 2e-07f;
    }
}

void move_and_draw_crumbs(Game& game, float step) {
    Digger& digger = game.world.digger;
    set_particle_style(game, 0.00046875002f, 0xcfaf4f);
    for (engine::Particle& crumb : digger.particles) {
        advance_particle(crumb, step, 3.5e-07f * step);
        // The original wants to stop falling crumbs, but clears only the lowest byte of the number: they fall all the same.
        if (std::signbit(crumb.velocity.y)) crumb.velocity.y = std::bit_cast<float>(std::bit_cast<uint32_t>(crumb.velocity.y) & 0xffffff00u);
    }
    game.canvas.draw_particles(engine::Site(DrawSite::Crumbs), cloud_id(ParticleCloud::DiggerCrumbs), digger.particles);
}

void draw_digger(Game& game, uint32_t step_ms) {
    Digger& digger = game.world.digger;
    engine::Model& body = game.models.digger_body;
    engine::Model& spikes = game.models.digger_spikes;
    body.light(game.canvas.light());
    draw_at(game, DrawSite::DiggerBody, body, {digger.x, 0.005f, digger.z});

    if (turn_on(digger.bob_phase, float(step_ms) * 0.018f)) take_off_full_turn(digger.bob_phase);
    digger.spin = (digger.spin + step_ms * 2) & 0x7fb; // a slip for 0x7ff: one of the binary digits is always 0
    engine::Matrix turned;
    turned.rotate_y(int(digger.spin));
    turned.scale = float(engine::cosine(digger.bob_phase) * 0.4f) + 1.0f;
    spikes.transform(turned, game.canvas.light());
    draw_at(game, DrawSite::DiggerSpikes, spikes, {digger.x, float(engine::sine(digger.bob_phase) * 0.002f) + 0.005f, digger.z});
}
} // namespace

// 0x413ae0
void reset_chaser(Game& game, int speed) {
    Chaser& chaser = game.world.chaser;
    chaser.position = {0.5f, 0.25f, 0.5f};
    chaser.direction_sign = 1;
    chaser.speed = float(speed) * kSpeedUnit;
}

// 0x4134c0
void place_digger(Game& game, int speed) {
    Digger& digger = game.world.digger;
    engine::Random& random = game.random;
    digger.distance_left = random_run_length(random);
    digger.speed = float(speed) * kSpeedUnit;
    digger.x = float(random.next() & 0x1f) * 0.0032258064f + 0.45f;
    digger.z = float(random.next() & 0x1f) * 0.0032258064f + 0.45f;
    choose_digger_run(random, digger);
    digger.particles.fill({});
}

// 0x413b30
void update_chaser(Game& game, uint32_t step_ms) {
    World& world = game.world;
    Chaser& chaser = world.chaser;
    if (chaser.speed == 0) return;
    const auto step = float(step_ms);
    const float distance = step * chaser.direction_sign * chaser.speed;

    // It aims at the player for some seconds, then keeps its course for some.
    chaser.clock += step_ms;
    if ((chaser.clock & 0x13ff) < 0xc00) {
        const float to_player_x = world.player.position.x - chaser.position.x, to_player_z = world.player.position.z - chaser.position.z;
        const float scale = world.enemy_speed_factor / std::sqrt(to_player_x * to_player_x + to_player_z * to_player_z);
        chaser.direction_x = to_player_x * scale;
        chaser.direction_z = to_player_z * scale;
    }
    chaser.position.x = chaser.direction_x * distance + chaser.position.x;
    chaser.position.z = chaser.direction_z * distance + chaser.position.z;
    if (chaser.position.y > 0.022f) chaser.position.y = chaser.position.y - step * 4e-05f;

    if (turn_on(chaser.spin, step * 0.003f)) take_off_full_turn(chaser.spin);
    game.models.chaser.turn_y(chaser.spin);
    game.models.chaser.light(game.canvas.light());
    draw_at(game, DrawSite::ChaserBody, game.models.chaser, chaser.position);

    if (turn_on(chaser.pulse_phase, step * 0.009f)) {
        game.sound.play_at(sounds::ChaserBeeps, chaser.position, 0.1f);
        take_off_full_turn(chaser.pulse_phase);
    }
    const float dome_height = float(engine::cosine(chaser.pulse_phase) * 0.001f) + chaser.position.y + 0.0017f;
    draw_at(game, DrawSite::ChaserDome, game.models.chaser_dome, {chaser.position.x, dome_height, chaser.position.z});
}

// 0x4135d0
void update_digger(Game& game, uint32_t step_ms) {
    if (game.world.digger.speed == 0) return;
    move_digger(game, float(step_ms));
    if (dig(game.world)) throw_crumbs(game);
    move_and_draw_crumbs(game, float(step_ms));
    draw_digger(game, step_ms);
}
} // namespace airxonix::game
