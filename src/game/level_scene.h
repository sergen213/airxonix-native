#pragma once
// What the screens of a level have in common: camera, signs, the player's device, the sounds that hang on it, and the parts of
// the picture that all of them draw. For flow_level.cpp, flow_level_end.cpp and flow_pause.cpp only.
#include <algorithm>
#include <utility>
#include "game/game.h"
#include "game/sounds.h"

namespace airxonix::game {
inline constexpr float kQuarterTurn = 1.5707964f, kWholeTurn = 6.2831855f;     // radians
inline constexpr float kStartX = 0.50156254f, kStartZ = 0.4015625f;            // centre of the cell where the player begins
inline constexpr int kStartCell = 32;
inline constexpr float kLandedHeight = 0.008f;                                 // of the player on the filled area
inline constexpr float kCameraHeight = 0.103f;
inline constexpr int kCameraPitch = -302;                                      // 2048 steps

inline uint32_t next_step(Game& g) {
    compute_step_length(g);
    return g.world.step_ms;
}
inline void paint_white(Game& g) { g.canvas.set_colour(255, 255, 255); }
inline void paint_grey(Game& g, float brightness) { g.canvas.set_colour(brightness, brightness, brightness); }

// ---- the camera and the ears ----
// The camera follows the player half the way.
inline void follow_player(World& w) {
    w.camera.position.x = (w.player.position.x - 0.4f) * 0.5f + 0.45f;
    w.camera.position.z = (w.player.position.z - 0.4f) * 0.5f + 0.35f;
}
// Where the camera really is: one of the surprises pulls it back and down.
inline Vector viewpoint(const Camera& c) { return {c.position.x, c.position.y - c.pull_back * 1.1f, c.pull_back + c.position.z}; }
inline void look_at_field(Game& g) {
    const Camera& c = g.world.camera;
    g.canvas.set_camera(viewpoint(c), c.yaw, c.pitch, c.sway_roll + c.roll);
}
inline void hear_from_camera(Game& g) { g.sound.move_listener(viewpoint(g.world.camera)); }

// ---- the big words ----
// They stand in front of a camera of their own, which looks down on them.
inline void look_at_signs(Game& g, int pitch = -512) { g.canvas.set_camera({}, 0, pitch, 0); }
inline void turn_sign(Game& g, Banner which, float angle) {
    engine::Model& sign = g.models.banners[which];
    sign.turn_z(angle);
    sign.light(g.canvas.light());
}
inline void draw_sign(Game& g, Banner which, Vector at) { g.canvas.draw(engine::Site(DrawSite::Sign), g.models.banners[which], at); }
inline void advance_angle(float& angle, float by) {
    angle = by + angle;
    if (kWholeTurn < angle) angle -= kWholeTurn;
}

// ---- the player ----
inline void put_player_before_field(World& w, float height) {
    Player& p = w.player;
    p.from_x = p.to_x = kStartCell;
    p.from_z = p.to_z = -3;
    p.position = {kStartX, height, 0.3921875f};
}
inline void spin_rotor_fast(Game& g, uint32_t step) {
    g.world.player.rotor_turn = std::min(float(step) * 0.04f, kQuarterTurn);
    spin_player_rotor(g, g.world.player.rotor_turn);
}
inline void circle_lamp(Game& g, uint32_t step, float speed) { advance_angle(g.world.player.lamp_orbit_angle, float(step) * speed); }
inline void start_engine_sound(Game& g, float loudness = 1) { g.world.player.engine_voice = g.sound.start_loop(sounds::PlayerEngine, g.world.player.position, loudness); }
inline void move_engine_sound(Game& g) { g.sound.move_loop(g.world.player.engine_voice, g.world.player.position); }
inline void stop_engine_sound(Game& g) {
    if (g.world.player.engine_voice != 0) g.sound.stop_loop(std::exchange(g.world.player.engine_voice, 0));
}
inline void play_at_player(Game& g, int sound, float loudness) { g.sound.play_at(sound, g.world.player.position, loudness); }

// ---- loops that must not go on while another screen is shown ----
inline void stop_falling_bonus_sounds(Game& g) {
    for (int& voice : g.world.bonus_fall_voices)
        if (voice != -1) g.sound.stop_loop(std::exchange(voice, -1));
}
inline void stop_time_warning(Game& g) {
    int& voice = g.world.time_warning_voice;
    if (voice != -1) g.sound.stop_loop(std::exchange(voice, -1));
}

// ---- parts of the picture ----
inline void draw_field_from_camera(Game& g, uint32_t panel_step) { draw_field(g, viewpoint(g.world.camera), panel_step); }
inline void draw_player_where_it_is(Game& g) {
    const Player& p = g.world.player;
    draw_player(g, p.position, p.lamp_orbit_angle, p.lamp_orbit_radius);
}
inline void draw_inhabitants(Game& g, uint32_t step, Hidden waiting_bonuses) {
    g.canvas.set_depth_test(true);
    draw_player_where_it_is(g);
    update_bonus_labels(g, step);
    draw_bonuses(g, waiting_bonuses);
    draw_mines(g);
    draw_balls(g);
    draw_glints(g, true);
}
// Pause and the game menu: nothing moves but the labels and the trail's posts, which finish coming down.
inline void draw_standing_level(Game& g, uint32_t step) {
    draw_inhabitants(g, step, Hidden::Draw);
    draw_standing_trail(g, step);
    draw_standing_roamers(g);
    draw_ball_shadows(g);
}
} // namespace airxonix::game
