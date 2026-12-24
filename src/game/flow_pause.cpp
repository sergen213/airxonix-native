// What interrupts a level: pause, the menu behind Escape, and the pages for saving and loading.
#include "game/flow_level.h"
#include <algorithm>
#include <utility>
#include "engine/numbers.h"
#include "game/level_scene.h"

namespace airxonix::game {
namespace key = engine::key;

namespace {
// ---- what pause and the game menu do with the volume while their words come and go ----
void fade_volumes(Game& g, float sign_height, float sound_volume, float music_volume) {
    g.sound.effects_volume = (sign_height + 0.03f) * sound_volume * -3.7037036f;
    g.sound.music_volume = (sign_height + 0.03f) * music_volume * -3.7037036f;
}
} // namespace

Next PauseScreen::run(Game& g) {                                        // 0x41be40
    constexpr float kArrived = -0.03f;
    if (!begun) {
        begun = true;
        music_volume = g.sound.music_volume;
        sound_volume = g.sound.effects_volume;
        stop_falling_bonus_sounds(g);
        stop_time_warning(g);
        g.keys.reset();
        g.sound.play(sounds::Confirm);
    }
    const uint32_t step = next_step(g);
    const float ms = float(step);
    advance_angle(sign_angle, ms * 0.005f);
    if (leaving) {
        sign_height -= ms * 0.0004f;
        if (sign_height < -0.25f) {
            g.keys.reset();
            paint_white(g);
            g.sound.effects_volume = sound_volume;
            g.sound.music_volume = music_volume;
            return done();
        }
    } else {
        sign_height = ms * 0.0005f + sign_height;
        if (sign_height > kArrived) {
            sign_height = kArrived;
            if (std::exchange(keys_need_reset, false)) g.keys.reset();
        }
        if (sign_height == kArrived && g.keys.next_key() != 0) {
            g.sound.play(sounds::Confirm);
            leaving = true;
        }
    }
    const float blueness = 165.f - sign_height * 300.f;
    g.canvas.set_colour(blueness, blueness, 255);
    fade_volumes(g, sign_height, sound_volume, music_volume);
    look_at_field(g);

    begin_picture(g);
    draw_field_from_camera(g, step);
    look_at_signs(g, -500);
    turn_sign(g, Banner::Pause, sign_angle);
    draw_sign(g, Banner::Pause, {0, sign_height, 0.009f});
    look_at_field(g);
    draw_standing_level(g, step);
    return picture();
}

Next GameMenuScreen::run(Game& g) {                                     // 0x41c510
    if (!begun) {
        begun = true;
        music_volume = g.sound.music_volume;
        sound_volume = g.sound.effects_volume;
        stop_falling_bonus_sounds(g);
        stop_time_warning(g);
        g.keys.reset();
        g.sound.play(sounds::Confirm);
        if (g.world.input.leave_confirmed) return done(1);              // Control + Q or R, Backspace, or another game was loaded
    }
    const uint32_t step = next_step(g);
    const float ms = float(step);
    if (leaving) {
        sign_height -= ms * 0.001f;
        if (sign_height < -0.25f) return close(g);
    } else {
        sign_height = std::min(ms * 0.0008f + sign_height, -0.03f);
    }
    g.sound.effects_volume = 1;                                         // for the clicks
    if (!leaving && sign_height > -0.035f && read_key(g)) return close(g);

    if (chosen == 0) {
        const float grey = 165.f - sign_height * 300.f;
        g.canvas.set_colour(grey, 255, grey);
    } else {
        const float grey = sign_height * 566.6666f + 156.f;
        g.canvas.set_colour(grey, sign_height * 849.99994f + 255.f, grey);
    }
    fade_volumes(g, sign_height, sound_volume, music_volume);
    look_at_field(g);
    draw(g, step);
    return picture();
}

bool GameMenuScreen::read_key(Game& g) {
    const GameOptions& options = g.options;
    Input& input = g.world.input;
    const uint32_t pressed = g.keys.next_key();
    if (pressed == key::Enter || pressed == options.key_right) {
        leaving = true;
        g.sound.play(sounds::Confirm);
        chosen = GameMenuLine(line) == GameMenuLine::Quit;
        if (GameMenuLine(line) == GameMenuLine::Save) return input.pause = input.save = true;
        if (GameMenuLine(line) == GameMenuLine::Load) return input.pause = input.load = true;
    }
    if (pressed == key::Escape || pressed == options.key_left) {
        leaving = true;
        g.sound.play(sounds::Confirm);
        line = int(GameMenuLine::Load);                                 // the original marks the wrong line while the menu leaves
        chosen = 0;
    }
    if (pressed == key::Up || pressed == options.key_forward) {
        --line;
        g.sound.play(sounds::NextLine);
    }
    if (pressed == key::Down || pressed == options.key_backward) {
        ++line;
        g.sound.play(sounds::NextLine);
    }
    if (line == int(kGameMenuLineCount)) line = 0;
    else if (line == -1) line = kGameMenuLineCount - 1;
    return false;
}

Next GameMenuScreen::close(Game& g) {
    paint_white(g);
    g.sound.effects_volume = sound_volume;
    g.sound.music_volume = music_volume;
    g.keys.reset();
    return done(chosen);
}

void GameMenuScreen::draw(Game& g, uint32_t step) {
    struct Line { Banner sign; float z, z_when_marked; };
    constexpr Line kLines[kGameMenuLineCount] = {
        {Banner::QuitGame, 0.0045f, 0.0038f}, {Banner::SaveGame, 0, 0}, {Banner::LoadGame, -0.0045f, -0.0038f}, {Banner::Return, -0.009f, -0.0076f}};
    begin_picture(g);
    draw_field_from_camera(g, step);
    look_at_signs(g, -500);
    g.canvas.save_colour();
    for (int i = 0; i < int(kGameMenuLineCount); ++i) {
        const bool marked = i == line;
        paint_grey(g, marked ? 255.f : 150.f);
        const Vector at{0, marked ? engine::add(sign_height, 0.005) : sign_height, marked ? kLines[i].z_when_marked : kLines[i].z};
        g.canvas.draw(engine::Site(DrawSite::GameMenuButton), g.models.banners[kLines[i].sign], at);
    }
    g.canvas.restore_colour();
    look_at_field(g);
    draw_standing_level(g, step);
}

// ------------------------------------------------------------------------------------------------------------------------
// Saving and loading in the middle of a level
// ------------------------------------------------------------------------------------------------------------------------
namespace {
// The pages use the texture pages and the light for themselves, and are silent. Returns the volume of the music before.
float leave_level_for_page(Game& g) {
    const float music_volume = std::exchange(g.sound.music_volume, 0.f);
    stop_falling_bonus_sounds(g);
    stop_time_warning(g);
    g.sound.play(sounds::NextLine);
    load_text_page_textures(g);
    return music_volume;
}
void restore_level(Game& g) {
    light_field(g);
    load_level_textures(g, false);
}
} // namespace

Next SaveInPlay::run(Game& g) {                                         // 0x417640
    if (!page_shown) {
        page_shown = true;
        music_volume = leave_level_for_page(g);
        const World& w = g.world;
        return call(SaveGameScreen{.progress = {uint32_t(g.progress.mode), w.level_number, w.round_start_score, w.round_start_lives, g.progress.restarts_left}});
    }
    restore_level(g);
    g.keys.reset();
    g.sound.music_volume = music_volume;
    return done();
}

Next LoadInPlay::run(Game& g) {                                         // 0x417700
    if (!page_shown) {
        page_shown = true;
        music_volume = leave_level_for_page(g);
        return call(LoadGameScreen{});
    }
    const int slot = g.flow.result;
    restore_level(g);
    if (slot != -1) {
        resume_from_slot(g, slot);
        g.progress.start_again = true;
        g.world.input.leave = g.world.input.leave_confirmed = true;
    }
    g.keys.reset();
    g.sound.music_volume = music_volume;
    return done();
}
} // namespace airxonix::game
