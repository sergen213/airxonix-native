#pragma once
// Sparks and crumbs: small points that fly and fall.
#include <cstdint>
#include <span>
#include "engine/canvas.h"
#include "engine/random.h"

namespace airxonix::game {
struct Game;

// Names each cloud for the modern renderer, which follows it from picture to picture. Far from the numbers of the meshes.
enum class ParticleCloud : uint32_t { DiggerCrumbs = 0xffff0000, WallCrumbs, PlayerWreck, Bonus = 0xffff0100, Burst = 0xffff0200, ShockWave = 0xffff0300 };
constexpr uint32_t cloud_id(ParticleCloud cloud, uint32_t part = 0) { return uint32_t(cloud) + part; }

// `size` is a fraction of the screen's width.
void set_particle_style(Game&, float size, uint32_t colour);
// Straight on with the velocity of the last step, then a little faster downwards.
void advance_particle(engine::Particle&, float step_ms, float velocity_lost);
void advance_particles(std::span<engine::Particle>, float step_ms, float gravity);

// Random whole numbers as the original's particles use them: 0 ... 127, and -128 ... 127.
inline float random_upwards(engine::Random& random) { return float(random.next() & 0x7f); }
inline float random_sideways(engine::Random& random) { return float((random.next() & 0xff) - 0x80); }
} // namespace airxonix::game
