#pragma once
// What balls and mines have in common: a place in cells, a velocity in cells per 2 ms and the way they push each other away.
#include "engine/numbers.h"
#include "game/world.h"

namespace airxonix::game {
inline constexpr uint32_t kSubStepMs = 2;

// The cell a coordinate lies in, found with 16 binary digits after the point.
inline int cell_of(float coordinate) { return engine::round_to_nearest(coordinate * 65536.0f) >> 16; }
inline float world_of(float coordinate) { return coordinate * 0.2f / 64.0f + 0.4f; }

// On one axis: when the two come closer to each other, they exchange their velocities.
inline void push_apart(float first_place, float second_place, float& first_velocity, float& second_velocity) {
    float& lower = first_place < second_place ? first_velocity : second_velocity;
    float& upper = first_place < second_place ? second_velocity : first_velocity;
    const float closing = lower - upper;
    if (closing > 0) {
        lower = lower - closing;
        upper = closing + upper;
    }
}
template <class Body> void push_apart(Body& first, Body& second) {
    push_apart(first.cell_x, second.cell_x, first.velocity_x, second.velocity_x);
    push_apart(first.cell_z, second.cell_z, first.velocity_z, second.velocity_z);
}
template <class Body> bool are_nearer(const Body& first, const Body& second, float limit_squared) {
    const float apart_x = first.cell_x - second.cell_x, apart_z = first.cell_z - second.cell_z;
    return apart_x * apart_x + apart_z * apart_z < limit_squared;
}

// Where a body goes in one sub-step, in cells.
struct CellStep {
    int from_x, from_z, to_x, to_z;
    bool changes_cell() const { return from_x != to_x || from_z != to_z; }
    bool is_diagonal() const { return from_x != to_x && from_z != to_z; }
};
template <class Body> CellStep next_step(const Body& body, float speed_factor) {
    return {cell_of(body.cell_x), cell_of(body.cell_z),
            cell_of(body.velocity_x * speed_factor + body.cell_x), cell_of(body.velocity_z * speed_factor + body.cell_z)};
}
template <class Body> void advance(Body& body, float speed_factor) {
    body.cell_x = body.velocity_x * speed_factor + body.cell_x;
    body.cell_z = body.velocity_z * speed_factor + body.cell_z;
}
// Turns a body back that cannot enter the next cell. Over a corner it keeps the direction in which `is_blocked(x, z)` finds room.
template <class Body, class IsBlocked> void bounce(Body& body, const CellStep& step, IsBlocked is_blocked) {
    bool turn_x = step.from_x != step.to_x, turn_z = step.from_z != step.to_z;
    if (step.is_diagonal()) {
        if (!is_blocked(step.from_x, step.to_z)) turn_z = false;
        else if (!is_blocked(step.to_x, step.from_z)) turn_x = false;
    }
    if (turn_x) body.velocity_x = -body.velocity_x;
    if (turn_z) body.velocity_z = -body.velocity_z;
}
} // namespace airxonix::game
