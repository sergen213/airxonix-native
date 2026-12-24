#pragma once
// The members of the game's records, with the names a report shows.
#include <cstddef>
#include "reference/state_map.h"

namespace airxonix::reference {
#define PART(record, member) Part{#member, uint32_t(offsetof(record, member)), 1, LayoutOf<std::remove_cvref_t<decltype(std::declval<record&>().member)>>::kind}
#define PARTS(record, member, number) Part{#member, uint32_t(offsetof(record, member)), number, LayoutOf<std::remove_cvref_t<decltype(std::declval<record&>().member[0])>>::kind}
#define LAYOUT(record, ...)                                                   \
    template <> struct LayoutOf<record> {                                     \
        static constexpr Part parts[]{__VA_ARGS__};                           \
        static constexpr Layout value{uint32_t(sizeof(record)), parts};       \
    }
LAYOUT(engine::Vector, PART(engine::Vector, x), PART(engine::Vector, y), PART(engine::Vector, z));
LAYOUT(engine::Particle, PART(engine::Particle, position.x), PART(engine::Particle, position.y), PART(engine::Particle, position.z),
       PART(engine::Particle, velocity.x), PART(engine::Particle, velocity.y), PART(engine::Particle, velocity.z));
LAYOUT(engine::LitVertex, PART(engine::LitVertex, position.x), PART(engine::LitVertex, position.y), PART(engine::LitVertex, position.z),
       PART(engine::LitVertex, u), PART(engine::LitVertex, v), PART(engine::LitVertex, shade));
LAYOUT(Ball, PART(Ball, cell_x), PART(Ball, cell_z), PART(Ball, velocity_x), PART(Ball, velocity_z), PART(Ball, kind), PART(Ball, heading),
       PART(Ball, roll_angle), PART(Ball, roll_rate), PART(Ball, world_x), PART(Ball, world_z), PARTS(Ball, rotation, 10));
LAYOUT(Mine, PART(Mine, cell_x), PART(Mine, cell_z), PART(Mine, velocity_x), PART(Mine, velocity_z), PART(Mine, drop_height), PART(Mine, world_x), PART(Mine, world_z));
LAYOUT(Bonus, PART(Bonus, delay_ms), PART(Bonus, cell_x), PART(Bonus, cell_z), PART(Bonus, world_x), PART(Bonus, height), PART(Bonus, world_z));
LAYOUT(BonusLabel, PART(BonusLabel, x), PART(BonusLabel, height), PART(BonusLabel, z), PART(BonusLabel, voice_pending));
LAYOUT(TrailCell, PART(TrailCell, cell_x), PART(TrailCell, age_ms), PART(TrailCell, cell_z), PART(TrailCell, burning));
LAYOUT(SaveSlot, PART(SaveSlot, used), PART(SaveSlot, mode), PART(SaveSlot, level), PART(SaveSlot, score), PART(SaveSlot, lives), PART(SaveSlot, restarts_left));
LAYOUT(HighScoreTable, Part{"names", 0, 160, Kind::Byte}, PARTS(HighScoreTable, scores, 10));
static_assert(sizeof(engine::Random) == 4);
template <> struct LayoutOf<engine::Random> : LayoutOf<uint32_t> {};
#undef PART
#undef PARTS
#undef LAYOUT
} // namespace airxonix::reference
