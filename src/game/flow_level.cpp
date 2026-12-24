// A level: the title, the arrival, and play itself.
#include "game/flow_level.h"
#include <algorithm>
#include <utility>
#include "engine/numbers.h"
#include "game/custom_round.h"
#include "game/field_view.h"
#include "game/level_scene.h"

namespace airxonix::game {
Next PlayLevel::run(Game& g) {
    World& w = g.world;
    switch (std::exchange(stage, Stage::Playing)) {
    case Stage::Begin:
        g.canvas.prepare_glint(3.926991f, 0.7853982f, 0.96875f, 0.15625f);
        w.chaser.direction_sign = 1;
        stage = Stage::Arrived;
        return call(LevelStart{});
    case Stage::Arrived:
        w.player.knockback_x = w.player.knockback_z = 0;
        return after_life_lost(g);
    case Stage::Playing: return w.player.died ? lose_life(g) : after_life_lost(g);
    case Stage::LifeLost:
        w.chaser.direction_sign = 1;
        if (w.lives == 0) {
            stop_falling_bonus_sounds(g);
            return done(w.score);
        }
        if (w.bonuses[size_t(BonusKind::Life)].delay_ms > 1000) respawn_bonus(g, int(BonusKind::Life));
        return after_life_lost(g);
    case Stage::Cleared: return done(kCleared);
    case Stage::ModeComplete: return done(w.score);
    case Stage::Interrupted:
        (w.input.save ? w.input.save : w.input.load) = false;
        return answer_leaving(g);
    case Stage::MenuClosed:
        if (g.flow.result == 0) return finish_step(g);
        stop_engine_sound(g);
        stop_falling_bonus_sounds(g);
        return done(kLeft);
    }
    std::unreachable();
}

Next PlayLevel::lose_life(Game& g) {
    World& w = g.world;
    stop_engine_sound(g);
    stop_time_warning(g);
    --w.lives;
    const uint32_t half_the_time = w.level_time_seconds << 9;           // the least the next attempt gets
    if (uint32_t(w.time_left_ms) < half_the_time) w.time_left_ms = int(half_the_time);
    stage = Stage::LifeLost;
    return call(LifeLost{});
}

Next PlayLevel::after_life_lost(Game& g) {
    World& w = g.world;
    if (w.percent < 100 || w.trail.active) return begin_step(g);
    stop_time_warning(g);
    if (w.level_number == w.levels_in_mode) {
        stage = Stage::ModeComplete;
        return call(ModeComplete{});
    }
    stage = Stage::Cleared;
    return call(LevelClear{});
}

Next PlayLevel::begin_step(Game& g) {
    World& w = g.world;
    step = next_step(g);
    w.time_left_ms -= int(step);
    if (w.time_left_ms < 11'000) {
        if (w.time_warning_voice == -1) w.time_warning_voice = g.sound.start_loop(sounds::TimeRunsOut, {}, 1);
        const Vector& camera = w.camera.position;
        g.sound.move_loop(w.time_warning_voice, {camera.x, camera.y, float(w.time_left_ms) * 2e-05f + camera.z + 0.01f}); // comes nearer
        if (w.time_left_ms < 0) {
            apply_bonus(g, int(kTimeOverLabel), w.player.position);
            w.time_left_ms = 0;
            w.player.knockback_x = w.player.knockback_z = 0;
            w.player.died = true;
        }
    } else {
        stop_time_warning(g);
    }
    since_score_loss_ms += step;
    if (since_score_loss_ms > 1000) {
        since_score_loss_ms -= 1000;
        w.score = std::max(w.score - 50, 0);
    }
    read_play_input(g);
    if (!std::exchange(w.input.pause, false)) return answer_leaving(g);
    stage = Stage::Interrupted;
    if (w.input.save) return call(SaveInPlay{});
    if (w.input.load) return call(LoadInPlay{});
    return call(PauseScreen{});
}

Next PlayLevel::answer_leaving(Game& g) {
    if (!std::exchange(g.world.input.leave, false)) return finish_step(g);
    if (g.progress.resume) --g.progress.restarts_left;
    stage = Stage::MenuClosed;
    return call(GameMenuScreen{});
}

Next PlayLevel::finish_step(Game& g) {
    World& w = g.world;
    Player& p = w.player;
    const float ms = float(step);
    move_player(g, direction, step);
    update_rising_cells_and_effects(g, step);
    update_balls(g, step);
    update_mines(g, step);
    update_bonuses(g, step);
    scroll_background(g.models, step);

    // The player hovers higher over the open field, and its rotor turns faster there.
    const float wanted_height = w.trail.active ? 0.014f : kLandedHeight;
    if (p.position.y > wanted_height) p.position.y = std::max(p.position.y - ms * 7e-06f, wanted_height);
    else if (p.position.y < wanted_height) p.position.y = std::min(ms * 2e-05f + p.position.y, wanted_height);
    const float wanted_turn = ms * (w.trail.active ? 0.04f : 0.004f);
    p.rotor_turn = std::min(wanted_turn < p.rotor_turn ? p.rotor_turn - ms * 0.0006f : wanted_turn, kQuarterTurn);
    spin_player_rotor(g, p.rotor_turn);
    circle_lamp(g, step, float(w.trail.active) * 0.006f + 0.007f);
    p.lamp_orbit_radius = w.trail.active ? 0.0037f : 0.0047f;

    paint_white(g);
    look_at_field(g);
    hear_from_camera(g);
    begin_picture(g);
    update_percent_and_score(g);
    draw_field_from_camera(g, step);
    g.canvas.set_depth_test(true);
    draw_player_where_it_is(g);
    update_bonus_labels(g, step);
    const float field_brightness = std::exchange(g.canvas.brightness, 1.f); // the surprise "dark" spares everything that moves
    paint_white(g);
    draw_bonuses(g, Hidden::Draw);
    draw_mines(g);
    draw_balls(g);
    draw_glints(g, true);
    update_burst_particles(g, step);
    update_wall_particles(g, step);
    update_bonus_particles(g, step);
    update_trail(g, step);
    update_chaser(g, step);
    update_digger(g, step);
    g.canvas.brightness = field_brightness;
    paint_white(g);
    draw_ball_shadows(g);
    return picture();
}

// ------------------------------------------------------------------------------------------------------------------------
// Before the level
// ------------------------------------------------------------------------------------------------------------------------
namespace {
// ---- before a level begins ----
void hold_custom_level(Game& g, uint32_t step, bool landing) {
    if (const CustomLevel* custom = custom_level_of(g)) hold_custom_start(g.world, *custom, step, landing);
}
void move_before_start(Game& g, uint32_t step) {
    const CustomLevel* custom = custom_level_of(g);
    if (!custom || !balls_wait(*custom)) update_balls(g, step);
    update_bonuses(g, step);
    scroll_background(g.models, step);
    spin_rotor_fast(g, step);
    circle_lamp(g, step, 0.005f);
    g.world.player.lamp_orbit_radius = g.world.trail.active ? 0.0037f : 0.0045f;
}
void draw_field_before_start(Game& g, uint32_t step) {
    update_percent_and_score(g);
    draw_field_from_camera(g, step);
    g.canvas.set_depth_test(true);
    draw_player_where_it_is(g);
    draw_balls(g);
    draw_glints(g, false);
}

// ---- the word "level" and its number, which both kinds of title share ----
engine::Mesh level_number_mesh(Game& g) {
    const uint32_t level = g.world.level_number;
    return g.panel.number_mesh(level, level < 10 ? 1 : 2, 0.003f, 0.004f, 0.8f);
}
constexpr int kTitleLeaves = 1001;                                      // ms before the end
template <class Title> void play_title_sounds(Game& g, Title& title) {
    if (title.voice_waiting && title.time_left < 2500) {
        g.sound.play(sounds::LevelTitle);
        title.voice_waiting = false;
    }
    if (title.leave_sound_waiting && title.time_left < kTitleLeaves) {
        g.sound.play(sounds::Explosion);
        title.leave_sound_waiting = false;
    }
}
// The word comes up from below; in the last second it turns away while the number moves aside.
template <class Title> void move_title(Game& g, Title& title, uint32_t step) {
    if (title.time_left < kTitleLeaves) {
        advance_angle(title.sign_angle, float(step) * 0.01f);
        turn_sign(g, Banner::Level, title.sign_angle);
        title.sign_height -= float(step) * 6e-05f;
        title.number_shift = float(step) * 2e-05f + title.number_shift;
    } else {
        title.sign_height = std::min(float(step) * 0.0001f + title.sign_height, -0.025f);
        turn_sign(g, Banner::Level, 0);
    }
}
template <class Title> void draw_title(Game& g, const Title& title) {
    g.canvas.draw(engine::Site(DrawSite::LevelTitle), g.models.banners[Banner::Level], {-0.003f, title.sign_height, 0});
    const bool leaves = title.time_left < kTitleLeaves;
    g.canvas.draw(engine::Site(DrawSite::LevelNumber), title.number, {leaves ? title.number_shift + 0.005f : 0.005f, leaves ? -0.025f : title.sign_height, -0.0021f});
}
} // namespace

Next LevelTitle::run(Game& g) {                                         // 0x41b5b0
    World& w = g.world;
    if (!begun) {
        begun = true;
        w.chaser.direction_sign = 1;
        w.camera.pull_back = w.camera.pull_back_rate = 0;
        put_player_before_field(w, 0.32f);
        w.camera.position = {0.5f, 0.42299998f, 0.4f};
        w.camera.pitch = -450;
        g.sound.move_listener(w.camera.position);
        start_engine_sound(g, 0.1f);
        g.keys.reset();
        number = level_number_mesh(g);
    }
    const uint32_t step = next_step(g);
    const float ms = float(step);
    paint_grey(g, brightness);
    brightness = ms * brightness_speed + brightness;
    if (brightness > 255) {
        brightness = 255;
        paint_white(g);
        brightness_speed = -brightness_speed;
    } else if (brightness < 0) {
        paint_white(g);
        w.camera.pitch = kCameraPitch;
        w.camera.position.y = kCameraHeight;
        g.sound.stop_loop(std::exchange(w.player.engine_voice, 0));
        return done();
    }
    time_left -= int(step);
    w.player.position.y -= ms * 6e-05f;
    w.camera.position.y = w.player.position.y + kCameraHeight;
    play_title_sounds(g, *this);
    move_title(g, *this, step);
    hold_custom_level(g, step, false);
    move_before_start(g, step);
    look_at_field(g);
    hear_from_camera(g);

    begin_picture(g);
    draw_field_before_start(g, step);
    draw_ball_shadows(g);
    g.canvas.set_additive(true);
    look_at_signs(g);
    g.canvas.set_page(engine::Page::Atlas);
    g.canvas.set_depth_test(false);
    draw_title(g, *this);
    g.canvas.set_additive(false);
    return picture();
}

Next PlainLevelTitle::run(Game& g) {                                    // 0x41bc00
    if (!begun) {
        begun = true;
        number = level_number_mesh(g);
        look_at_signs(g);
    } else if (g.world.input.leave) {
        return done();
    }
    const uint32_t step = next_step(g);
    time_left -= int(step);
    if (time_left < 0) return done();
    play_title_sounds(g, *this);
    move_title(g, *this, step);
    paint_grey(g, (sign_height + 0.1f) * 2550.f);
    g.canvas.clear();

    begin_picture(g);
    g.canvas.set_page(engine::Page::Atlas);
    g.canvas.set_depth_test(false);
    update_bonus_particles(g, step);
    draw_counter_panel(g, step);
    draw_title(g, *this);
    return picture();
}

Next LevelStart::run(Game& g) {                                         // 0x41afe0
    World& w = g.world;
    Player& p = w.player;
    if (stage == Stage::Title) {
        stage = Stage::Arrival;
        w.chaser.direction_sign = 1;
        return g.high_quality ? call(LevelTitle{}) : call(PlainLevelTitle{});
    }
    if (stage == Stage::Arrival) {
        stage = Stage::Descent;
        w.camera.pull_back = w.camera.pull_back_rate = 0;
        g.sound.start_music(pick_next_music_track(g), 0.0003f);
        put_player_before_field(w, 0.19f);
        w.camera.position = {0.50078124f, 0.2304f, 0.34609374f};
        g.sound.move_listener(w.camera.position);
        start_engine_sound(g);
        w.level_start_comment = (w.level_start_comment - 1) & 1;
        if (g.options.speech) play_at_player(g, w.level_start_comment ? sounds::CommentLetsGo : sounds::CommentStart, 0.7f);
        g.keys.reset();
    }
    const uint32_t step = next_step(g);
    const float ms = float(step);
    if (brightness == 255) {
        paint_white(g);
        w.camera.pitch = kCameraPitch;
        w.camera.position.y = kCameraHeight;
        g.sound.stop_loop(p.engine_voice);
        play_at_player(g, sounds::PlayerLands, 1);
        p.engine_voice = 0;
        return done();
    }
    paint_grey(g, brightness);
    brightness = ms * 0.17241378f + brightness;
    if (brightness > 255) {
        brightness = 255;
        paint_white(g);
    }
    w.camera.pitch = engine::truncate(-302.f - (255.f - brightness) * 0.16666667f);
    if (p.position.y > kLandedHeight) {
        p.position.y -= ms * fall_speed;
        fall_speed -= ms * 1.05e-07f;
        p.position.y = std::max(p.position.y, kLandedHeight);
    }
    hold_custom_level(g, step, true);
    follow_player(w);
    w.camera.position.y = (p.position.y - kLandedHeight) * 0.7f + kCameraHeight;
    move_engine_sound(g);
    move_before_start(g, step);
    look_at_field(g);
    hear_from_camera(g);

    begin_picture(g);
    draw_field_before_start(g, step);
    update_chaser(g, step);
    update_digger(g, step);
    draw_ball_shadows(g);
    return picture();
}
} // namespace airxonix::game
