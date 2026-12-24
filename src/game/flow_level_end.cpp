// How an attempt ends: a life is lost, the level is done, the group of levels is done.
#include "game/flow_level.h"
#include <algorithm>
#include <cmath>
#include <utility>
#include "engine/numbers.h"
#include "game/level_scene.h"

namespace airxonix::game {
using engine::truncate;

namespace {
constexpr float kAwayHeight = 0.5f;                                     // where the wrecked player waits, out of sight

// ---- after a level ----
void add_bonus_for_time_and_surplus(World& w) {
    w.score += w.time_left_ms * 50 / 1000;
    w.score = truncate(float(w.percent * 1000 - 100'000) * w.speed_factor + float(w.score));
}
void leave_finished_level(Game& g, float full_volume) {
    stop_falling_bonus_sounds(g);
    g.world.camera.position.y = kCameraHeight;
    g.sound.effects_volume = full_volume;
}
} // namespace

// ------------------------------------------------------------------------------------------------------------------------
// A life is lost                                                                                         // 0x41a240
// ------------------------------------------------------------------------------------------------------------------------
Next LifeLost::run(Game& g) {
    World& w = g.world;
    if (!begun) begin(g);
    const uint32_t step = next_step(g);
    const float ms = float(step);
    if (time_left > 0) read_play_input(g);
    time_left -= int(step);
    if (comment_waiting && time_left < 3850) {
        comment_waiting = false;
        if (g.options.speech) {
            constexpr int kComments[] = {sounds::CommentOut, sounds::CommentAaah, sounds::CommentOhOh, sounds::CommentOyOy};
            w.life_lost_comment = (w.life_lost_comment + 1) & 3;
            play_at_player(g, kComments[w.life_lost_comment], 1.5f);
        }
    }
    w.camera.position.y = kCameraHeight;
    if (!wrecked) fall(g, ms);
    w.player.lamp_orbit_radius = 0.0057f;
    shake_camera(g, step);
    if (time_left >= 1000) {
        if (wrecked) fly_back(g, ms);
    } else if (w.lives == 0 ? show_game_over(g, ms) : bring_player_back(g, ms)) {
        return done();
    }
    follow_player(w);

    update_rising_cells_and_effects(g, step);
    update_balls(g, step);
    if (wrecked) {                                                      // the mines go up and come down again later
        for (uint32_t i = 0; i < w.mine_count; ++i) w.mines[i].drop_height = ms * 0.00015f + w.mines[i].drop_height;
    } else {
        update_mines(g, step);
    }
    update_bonuses(g, step);
    scroll_background(g.models, step);
    spin_rotor_fast(g, step);
    circle_lamp(g, step, float(w.trail.active) * 0.006f + 0.007f);
    g.canvas.set_colour(255, green, green);
    look_at_field(g);
    hear_from_camera(g);
    draw(g, step);
    return picture();
}

void LifeLost::begin(Game& g) {
    World& w = g.world;
    begun = true;
    g.canvas.brightness = 0.8f;
    w.brightness_recovery = 0.00028f;
    w.chaser.direction_sign = -1;                                       // it flees
    play_at_player(g, sounds::Explosion, 1);
    falling_voice = g.sound.start_loop(sounds::PlayerFalls, w.player.position, 1);
    if (w.effects.burst_time_left_ms < 1000) burst_whole_trail(g);
    remove_trail(g);
    w.player.died = false;
    if (std::exchange(w.player.died_by_contact, false)) start_shock_wave(g, {w.player.position.x, 0.025f, w.player.position.z}, {255, 50, 0});
}

void LifeLost::fall(Game& g, float step) {
    World& w = g.world;
    Vector& at = w.player.position;
    at.y = step * rise_speed + at.y;
    at.x = std::clamp(step * w.player.knockback_x + at.x, 0.39f, 0.61f);
    at.z = std::clamp(step * w.player.knockback_z + at.z, 0.39f, 0.61f);
    w.camera.position.y = (at.y - kLandedHeight) * 0.5f + kCameraHeight;
    rise_speed -= step * 3.5e-07f;
    if (at.y < kLandedHeight) crash(g);
}

void LifeLost::crash(Game& g) {
    Player& p = g.world.player;
    start_shock_wave(g, {p.position.x, 0.025f, p.position.z}, {0, 255, 255});
    g.sound.stop_loop(falling_voice);
    play_at_player(g, sounds::PlayerCrashed, 1.3f);
    burst_player_wreck(g);
    wrecked = true;
    p.position.y = kAwayHeight;
    g.canvas.brightness = 0.55f;
    shake = 13;
    shake_phase = 0;
    p.from_x = truncate((p.position.x - 0.40156f) * 320.f);
    p.from_z = truncate((p.position.z - 0.40156f) * 320.f);
    return_speed_x = (kStartX - p.position.x) * 0.0007f;
    return_speed_z = (kStartZ - p.position.z) * 0.0007f;
    rotor_x = p.position.x;
    rotor_y = 0.015f;
    rotor_z = p.position.z;
}

void LifeLost::shake_camera(Game& g, uint32_t step) {
    World& w = g.world;
    shake = std::max(shake - float(step) * 0.01f, 0.f);
    shake_phase = float(step) * 0.01f + shake_phase;
    w.camera.roll = truncate(float(engine::sine(shake_phase) * shake));
    if (w.lives == 0) {
        tilt = std::min(tilt + step, uint32_t(engine::kFullTurn));
        w.camera.roll += int(tilt);
    }
}

void LifeLost::fly_back(Game& g, float step) {
    Vector& at = g.world.player.position;
    at.x = step * return_speed_x + at.x;
    at.z = step * return_speed_z + at.z;
    if ((kStartX - at.x) * return_speed_x < 0) at.x = kStartX;
    if ((kStartZ - at.z) * return_speed_z < 0) at.z = kStartZ;
    rotor_y = step * 5e-05f + rotor_y;
    rotor_z -= step * 3e-05f;
    rotor_wobble = step * 0.007f + rotor_wobble;
}

bool LifeLost::show_game_over(Game& g, float step) {
    if (final_sound_waiting) {
        g.sound.play(sounds::Laughter);
        g.sound.stop_music(0.0003f);
        final_sound_waiting = false;
    }
    advance_angle(sign_angle, step * 0.003f);
    sign_height = std::min(step * 0.0003f + sign_height, -0.03f);
    green = 165.f - sign_height * 300.f;
    if (time_left < 0) {
        if (!accepts_keys) {
            g.keys.reset();
            accepts_keys = true;
            if (g.options.speech) g.sound.play(sounds::GameOver);
        }
        if (g.keys.next_key() != 0) {
            g.sound.play(sounds::Confirm);
            return true;
        }
    }
    return time_left < -60'000;
}

bool LifeLost::bring_player_back(Game& g, float step) {
    World& w = g.world;
    Player& p = w.player;
    if (p.position.y == kAwayHeight) {
        p.position.y = 0.1f;
        start_engine_sound(g);
    }
    p.from_x = p.to_x = kStartCell;
    p.from_z = p.to_z = 0;
    if (p.position.y > kLandedHeight) {
        p.position.y = std::max(p.position.y - step * 9e-05f, kLandedHeight);
        move_engine_sound(g);
    }
    p.lamp_orbit_radius = 0.0037f;
    if (time_left >= 0) return false;
    play_at_player(g, sounds::PlayerLands, 1);
    g.sound.stop_loop(p.engine_voice);                                  // the number stays, as in the original
    send_mines_to_start(g);
    p.died = false;
    w.chaser.direction_sign = 1;
    return true;
}

void LifeLost::draw(Game& g, uint32_t step) {
    begin_picture(g);
    if (g.world.lives != 0) update_percent_and_score(g);
    draw_field_from_camera(g, step);
    if (sign_height > -0.3f) {
        paint_white(g);
        look_at_signs(g, -510);
        turn_sign(g, Banner::GameOver, sign_angle);
        draw_sign(g, Banner::GameOver, {0, sign_height, 0.003f});
        look_at_field(g);
        g.canvas.set_colour(255, green, green);
    }
    draw_inhabitants(g, step, Hidden::Skip);
    if (wrecked) {
        update_player_wreck_particles(g, step);
        const float x = float(engine::sine(rotor_wobble) * 0.01f) + rotor_x;
        const float z = float(engine::cosine(rotor_wobble) - 1) * 0.01f + rotor_z;
        g.canvas.draw(engine::Site(DrawSite::DeviceWreck), g.models.player_rotor, {x, rotor_y, z});
    }
    update_burst_particles(g, step);
    update_wall_particles(g, step);
    update_bonus_particles(g, step);
    update_chaser(g, step);
    update_digger(g, step);
    update_shock_wave(g, float(step));
    draw_ball_shadows(g);
}

// ------------------------------------------------------------------------------------------------------------------------
// The level is done                                                                                      // 0x418e30
// ------------------------------------------------------------------------------------------------------------------------
Next LevelClear::run(Game& g) {
    World& w = g.world;
    Player& p = w.player;
    if (!begun) {
        begun = true;
        full_volume = g.sound.effects_volume;
        w.chaser.direction_sign = -1;
        add_bonus_for_time_and_surplus(w);
        w.trail.active = false;
        p.died = false;
        g.sound.play(sounds::LevelComplete);
        g.sound.stop_music(0.001f);
        start_engine_sound(g);
    }
    const uint32_t step = next_step(g);
    const float ms = float(step);
    time_left -= int(step);
    if (time_left < 0) {
        send_mines_to_start(g);
        p.died = false;
        g.sound.stop_loop(std::exchange(p.engine_voice, 0));
        leave_finished_level(g, full_volume);
        return done();
    }
    if (comment_waiting && time_left < 3000) {
        constexpr int kComments[] = {sounds::CommentComeOn, sounds::CommentYes, sounds::CommentCool, sounds::CommentThatsIt};
        comment_waiting = false;
        w.level_clear_comment = (w.level_clear_comment + 1) & 3;
        if (g.options.speech) play_at_player(g, kComments[w.level_clear_comment], 1.5f);
    }
    if (time_left < 2550) {                                             // picture and sound fade out
        g.sound.effects_volume = float(time_left) * full_volume * 0.00039215686f;
        paint_grey(g, float(time_left) * 0.1f);
    }
    sign_height = std::min(ms * 8e-05f + sign_height, -0.038f);
    p.position.y = ms * 2.2e-05f + p.position.y;
    p.lamp_orbit_radius = 0.0037f;
    follow_player(w);
    w.camera.position.y = (p.position.y - 0.013f) * 0.5f + kCameraHeight;
    move_engine_sound(g);
    update_rising_cells_and_effects(g, step);
    update_balls(g, step);
    update_mines(g, step);
    update_bonuses(g, step);
    scroll_background(g.models, step);
    spin_rotor_fast(g, step);
    circle_lamp(g, step, 0.013f);
    look_at_field(g);
    hear_from_camera(g);

    begin_picture(g);
    draw_field_from_camera(g, step);
    look_at_signs(g);
    draw_sign(g, Banner::Complete, {0, sign_height, 0});
    look_at_field(g);
    draw_inhabitants(g, step, Hidden::Skip);
    if (time_left > 2000) update_wall_particles(g, step);
    update_bonus_particles(g, step);
    update_chaser(g, step);
    update_digger(g, step);
    draw_ball_shadows(g);
    return picture();
}

// ------------------------------------------------------------------------------------------------------------------------
// The group of levels is done                                                                            // 0x4195d0
// ------------------------------------------------------------------------------------------------------------------------
void ModeComplete::begin(Game& g) {
    World& w = g.world;
    const Vector at = w.player.position;
    begun = true;
    load_mode_complete_textures(g);
    full_volume = g.sound.effects_volume;
    w.chaser.direction_sign = -1;
    add_bonus_for_time_and_surplus(w);
    w.score = truncate(float(uint32_t(w.lives * 5000)) * w.speed_factor + float(w.score));
    w.score = truncate(w.speed_factor * 5000.f + float(w.score));
    height = at.y;
    w.trail.active = false;
    w.player.died = false;
    const float x = at.x - 0.5f, z = at.z - 0.5f;                       // from the centre of the field
    orbit_radius = std::max(std::sqrt(x * x + z * z), 0.0001f);
    orbit_angle = float(std::acos(engine::Extended(x / orbit_radius)));
    if (at.z < 0.5f) orbit_angle = -orbit_angle;
    g.sound.play(sounds::ModeComplete);
    g.sound.stop_music(0.001f);
    g.sound.start_music(music::PagesAndEnd, 0.0005f);
    start_engine_sound(g);
}

Next ModeComplete::run(Game& g) {
    World& w = g.world;
    if (!begun) begin(g);
    const uint32_t step = next_step(g);
    const float ms = float(step);
    sign_height = std::min(ms * sign_speed + sign_height, -0.033f);
    height = ms * 2e-05f + height;
    if (height <= 0.1f) {
        update_rising_cells_and_effects(g, step);
    } else {
        height = 0.1f;
        elapsed_ms += int(step);
        bool leaves = elapsed_ms > 90'000;
        if (elapsed_ms > 7000) {
            if (!accepts_keys) {
                g.sound.stop_loop(std::exchange(w.player.engine_voice, 0));
                g.keys.reset();
                accepts_keys = true;
            }
            if (g.keys.next_key() != 0) leaves = true;
        }
        if (leaves) {
            fade_rate = 0.1f;
            sign_speed = -3e-05f;
        }
        rain_bonuses(g);
    }
    const float dimmed = brightness > 200 ? brightness - ms * 0.05f : brightness;
    brightness = dimmed - ms * fade_rate;
    if (brightness < 0) {
        send_mines_to_start(g);
        w.player.died = false;
        leave_finished_level(g, full_volume);
        return done();
    }
    g.sound.effects_volume = brightness * full_volume * 0.003921569f;
    fly(g, ms);
    update_balls(g, step);
    update_mines(g, step);
    update_bonuses(g, step);
    scroll_background(g.models, step);
    spin_rotor_fast(g, step);
    circle_lamp(g, step, 0.013f);
    look_at_field(g);
    hear_from_camera(g);

    begin_picture(g);
    paint_grey(g, brightness);
    draw_field_from_camera(g, step * 2);                                // the score runs up twice as fast
    look_at_signs(g);
    draw_sign(g, Banner::Game, {0, sign_height, 0});
    draw_sign(g, Banner::Complete, {0, sign_height, -0.008f});
    look_at_field(g);
    draw_inhabitants(g, step, Hidden::Skip);
    if (elapsed_ms > 2000) update_wall_particles(g, step);
    update_bonus_particles(g, step);
    update_chaser(g, step);
    update_digger(g, step);
    draw_ball_shadows(g);
    return picture();
}

// Every bonus that reaches the ground bursts and falls again soon.
void ModeComplete::rain_bonuses(Game& g) {
    for (int kind = 0; kind < int(kBonusCount); ++kind) {
        Bonus& bonus = g.world.bonuses[size_t(kind)];
        if (bonus.delay_ms > 1000) bonus.delay_ms = (g.random.next() & 63) * 8 + 400;
        if (bonus.height < 0.01f) {
            if (brightness > 100) burst_bonus(g, kind);
            respawn_bonus(g, kind);
        }
    }
}

// The player circles around the centre of the field while the camera rises.
void ModeComplete::fly(Game& g, float step) {
    World& w = g.world;
    Vector& at = w.player.position;
    at.y = std::min(height, 0.04f);
    orbit_angle -= step * 0.0004f;
    if (orbit_angle < 0) orbit_angle += kWholeTurn;
    const float wanted_tilt = (at.x - 0.5f) * 150.f;
    if (wanted_tilt > tilt) tilt = std::min(step * 0.01f + tilt, wanted_tilt);
    else if (wanted_tilt < tilt) tilt = std::max(tilt - step * 0.01f, wanted_tilt);
    w.camera.roll = truncate(tilt);
    w.player.lamp_orbit_radius = 0.0037f;
    at.x = float(engine::cosine(orbit_angle) * orbit_radius) + 0.5f;
    at.z = float(engine::sine(orbit_angle) * orbit_radius) + 0.5f;
    follow_player(w);
    w.camera.position.z -= height - kLandedHeight;
    w.camera.position.y = (height - 0.013f) * 0.5f + kCameraHeight;
    if (w.player.engine_voice != 0) move_engine_sound(g);
    // After the engine has stopped, the original goes on moving "loop 0". There is none; in its memory the listener stands there.
    // The bouncing mines are heard from this odd place, until the camera takes the listener back.
    else g.sound.move_listener({g.sound.listener().position.x, at.x, at.y});
    const float side = (at.x - 0.5f) * 3.f;
    g.sound.set_music_balance(side + 0.8f, 0.8f - side);
}
} // namespace airxonix::game
