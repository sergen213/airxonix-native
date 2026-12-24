#include "game/flow_menus.h"
#include <algorithm>
#include <cstring>
#include "engine/numbers.h"
#include "game/game.h"
#include "game/sounds.h"

namespace airxonix::game {
using engine::Matrix;
using engine::Page;
using engine::Site;
namespace key = engine::key;

// ---- what the screens share ------------------------------------------------------------------------------------------
namespace {
constexpr float kQuarterPi = 0.7853982f, kFullCircle = 6.2831855f;
constexpr uint32_t kWhite = 0xffffff, kRed = 0xff0000, kCyan = 0x00ffff, kYellow = 0xffff00, kBlue = 0x0000ff;
constexpr int kDown90 = -0x200;                         // the menus lie on the ground and are seen from above
constexpr int kPromptRow = 14;
constexpr int kModeNameLength = 11;

constexpr Site site(DrawSite s) { return Site(s); }

// The four directions count as the arrow keys do, but the player may have given them other keys.
bool is_forward(const Game& g, uint32_t k) { return k == key::Up || k == g.options.key_forward; }
bool is_backward(const Game& g, uint32_t k) { return k == key::Down || k == g.options.key_backward; }
bool is_confirm(const Game& g, uint32_t k) { return k == key::Enter || k == key::Space || k == g.options.key_right; }

// Up and down in a list that stops at both ends.
void move_line(Game& g, uint32_t pressed, int& line, int last_line) {
    if (is_forward(g, pressed) && line > 0) { --line; g.sound.play(sounds::NextLine); }
    if (is_backward(g, pressed) && line < last_line) { ++line; g.sound.play(sounds::NextLine); }
}

void approach(float& value, float target, float step) {
    if (value < target) value = std::min(value + step, target);
    else if (value > target) value = std::max(value - step, target);
}

void set_light(Game& g, float azimuth, float elevation) { g.canvas.set_light(engine::make_light(azimuth, elevation, 0.7f, 0.3f)); }
void look_down_on_menu(Game& g) {
    g.canvas.set_camera({0, 0.018f, 0}, 0, kDown90, 0);
    set_light(g, -kQuarterPi, -kQuarterPi);
}
void look_straight_ahead(Game& g) { g.canvas.set_camera({0, 0, 0}, 0, 0, 0); }
void set_grey(Game& g, float level) { g.canvas.set_colour(level, level, level); }

void print(Game& g, const data::TextLine& line) { g.text.print(line.text, line.colour, line.column, line.row); }
void print(Game& g, const data::TextLine& line, uint32_t colour, int row) { g.text.print(line.text, colour, line.column, row); }
// Prints a number so that it ends before `end_column`. 0x408ee0
void print_number(Game& g, int number, uint32_t colour, int end_column, int row) {
    const std::string digits = std::to_string(number);
    g.text.print(digits, colour, end_column - int(digits.size()), row);
}
std::string_view mode_name(const Game& g, uint32_t mode) {
    if (mode >= kModeCapacity) return "           ";    // a damaged saved game
    return {g.data->levels.mode_names[mode], size_t(kModeNameLength)};
}

Page character_page(const Game& g) { return g.data->characters.own_page ? Page::Characters : Page::Atlas; }
// The text glows on top of the backdrop.
void draw_text(Game& g, const PageFade& fade) {
    g.canvas.set_page(character_page(g));
    g.canvas.set_additive(true);
    g.text.draw(g.canvas, fade.text_brightness());
    g.canvas.set_additive(false);
}
// The same before models are drawn, whose pictures are on the atlas.
void draw_text_before_models(Game& g, const PageFade& fade) {
    draw_text(g, fade);
    g.canvas.set_page(Page::Atlas);
}
void draw_turned(Game& g, DrawSite what, engine::Model& model, const Matrix& turn, engine::Vector at) {
    model.transform(turn, g.canvas.light());
    g.canvas.draw(site(what), model, at);
}
} // namespace

PageFade::Step PageFade::advance(uint32_t elapsed_ms, engine::Keys& keys) {
    level += int(elapsed_ms) * rate;
    if (level < 0) return Step::Gone;
    if (level <= kFull) return Step::Partly;
    level = kFull;
    if (!takes_keys) keys.reset();
    takes_keys = true;
    return Step::Full;
}

void LineMarker::roll_to(float target_z, uint32_t elapsed_ms) {
    wanted_z = target_z;
    approach(z, wanted_z, float(elapsed_ms) * 0.00005f);
}
void LineMarker::turn(Game& g) {
    angle = float(g.menu.frame_ms * 2) + angle;
    Matrix m;
    m.rotate_x(engine::truncate(angle));
    m.scale = 0.2f;
    g.models.balls[0].transform(m, g.canvas.light());
}

void SlidingBackdrop::draw(Game& g, Page page, float speed, float shift_u, float repeats, const PageFade& fade) {
    g.canvas.set_depth_test(false);
    if (!g.high_quality) return;
    g.canvas.set_page(page);
    shift = float(g.menu.frame_ms) * speed + shift;
    if (shift > 1) shift -= 1;
    g.canvas.draw_backdrop(site(DrawSite::MenuBackdrop), shift * shift_u, -shift, repeats, repeats, fade.backdrop_colour());
}

uint32_t Glow::brightness(float swing) const { return uint32_t(engine::truncate((engine::sine_cosine(angle).sine + 1.0f) * swing + 128.0f)); }

// ---- main menu and options -------------------------------------------------------------------------------------------
namespace {
constexpr float kMarkedSize = 1.15f, kUnmarkedBrightness = 0.6f;

// The marked line becomes brighter and larger, the others go back. Returns the turned and scaled button's matrix.
template <int Lines> Matrix grow_line(MenuLines<Lines>& lines, int line, bool marked, uint32_t elapsed_ms) {
    float& brightness = lines.brightness[size_t(line)];
    float& scale = lines.scale[size_t(line)];
    approach(brightness, marked ? 1.0f : kUnmarkedBrightness, float(elapsed_ms) * 0.002f);
    approach(scale, marked ? kMarkedSize : 1.0f, float(elapsed_ms) * 0.001f);
    Matrix m;
    m.scale = scale;
    return m;
}
void draw_menu_scenery(Game& g) {
    g.canvas.set_depth_test(false);
    draw_menu_backdrop(g, g.menu.frame_ms);
    g.canvas.set_depth_test(true);
    g.canvas.set_page(Page::Atlas);
    draw_menu_title(g, g.menu.frame_ms);
}
} // namespace

// 0x411e50
Next MainMenuScreen::run(Game& g) {
    if (stage == Stage::Begin) {
        load_main_menu_textures(g);
        look_straight_ahead(g);
        stage = Stage::Menu;
    }
    if (stage == Stage::OtherScreen) {
        come_back(g);
        stage = Stage::Menu;
    } else {
        measure_menu_frame(g);
        if (fade.advance(g.menu.frame_ms, g.keys) == PageFade::Step::Gone) return open_chosen_line(g);
        if (fade.takes_keys) {
            read_key(g);
            marker.roll_to(float(-line) * 0.003f, g.menu.frame_ms);
        }
    }
    draw(g);
    return picture();
}

void MainMenuScreen::read_key(Game& g) {
    if (!marker.has_arrived()) return;
    const auto marked_line = MainMenuLine(line);
    const uint32_t pressed = g.keys.next_key();
    move_line(g, pressed, line, int(MainMenuLine::Exit));
    if (is_confirm(g, pressed) || pressed == key::Right) {
        fade.leave(marked_line == MainMenuLine::Options ? 7 : marked_line == MainMenuLine::Exit ? 2 : 4);
        if (marked_line == MainMenuLine::Exit) {
            closing = true;
            g.menu.drift = -0.0004f;
            g.sound.stop_music(0.001f);
            if (g.options.speech) g.sound.play(sounds::CommentByeBye);
        }
        g.sound.play(sounds::Confirm);
    }
    chosen_line = int(marked_line);
    if ((pressed == key::Escape || pressed == key::Backspace) && marked_line != MainMenuLine::Exit) {
        g.sound.play(sounds::NextLine);
        line = chosen_line = int(MainMenuLine::Exit);
        marker.z = -0.012f;                             // the marker jumps there
    }
}

Next MainMenuScreen::open_chosen_line(Game& g) {
    stage = Stage::OtherScreen;
    switch (MainMenuLine(chosen_line)) {
    case MainMenuLine::NewGame:
        load_text_page_textures(g);
        return call(Session{});
    case MainMenuLine::Options:
        return call(OptionsScreen{});
    case MainMenuLine::HighScores:
        load_text_page_textures(g);
        return call(HighScoreScreen{0, int(g.options.high_score_mode)});
    case MainMenuLine::Information:
        load_text_page_textures(g);
        return call(Information{});
    case MainMenuLine::Exit:
        break;
    }
    return done();
}
void MainMenuScreen::come_back(Game& g) {
    const bool from_options = MainMenuLine(chosen_line) == MainMenuLine::Options;
    if (!from_options) load_main_menu_textures(g);      // the options have already done it
    fade = {.level = 0, .rate = from_options ? 7 : 4};
}

void MainMenuScreen::draw(Game& g) {
    marker.turn(g);
    const float grey = fade.colour();
    set_grey(g, grey);
    if (g.menu.clears_left != 0) {
        g.canvas.clear();
        --g.menu.clears_left;
    }
    begin_picture(g);
    draw_menu_scenery(g);
    g.canvas.set_camera({0, 0.018f - g.menu.arrival * 0.1f, -0.003f}, 0, kDown90, g.menu.camera_roll);
    set_light(g, -kQuarterPi, -kQuarterPi);
    for (int i = 0; i < int(kMainMenuLineCount); ++i) {
        const Matrix size = grow_line(g.menu.main_lines, i, i == line, g.menu.frame_ms);
        set_grey(g, grey * g.menu.main_lines.brightness[size_t(i)]);
        const bool is_exit = MainMenuLine(i) == MainMenuLine::Exit;
        const float z = is_exit ? -0.0135f : float(i) * -0.003f - 0.0015f;
        draw_turned(g, DrawSite::MenuButton, g.models.menu_buttons[is_exit ? MenuButton::Exit : MenuButton(i)], size, {0, 0, z});
    }
    set_grey(g, grey);
    for (const float x : {-0.009f, 0.009f}) g.canvas.draw(site(DrawSite::MenuBall), g.models.balls[0], {x, 0, marker.z - 0.0015f});
}

// 0x4124a0
Next OptionsScreen::run(Game& g) {
    if (stage == Stage::Begin) begin(g);
    if (stage == Stage::ControlsPage) {
        load_options_textures(g);
        stage = Stage::Menu;
    } else {
        measure_menu_frame(g);
        const bool hears_engine = OptionsLine(chosen_line) == OptionsLine::Sound;
        g.sound.move_loop(engine_voice, {0, 0, hears_engine ? 0.1f : 5.0f});
        if (fade.advance(g.menu.frame_ms, g.keys) == PageFade::Step::Gone) {
            if (OptionsLine(chosen_line) == OptionsLine::Controls) {
                fade = {.level = 0, .rate = 6};
                stage = Stage::ControlsPage;
                load_text_page_textures(g);
                return call(ControlsScreen{});
            }
            write_game_options(g);
            g.sound.stop_loop(engine_voice);
            load_main_menu_textures(g);
            return done();
        }
        if (fade.takes_keys) {
            if (marker.has_arrived()) read_keys(g);
            marker.roll_to(float(-line) * 0.0028f, g.menu.frame_ms);
        }
    }
    draw(g);
    return picture();
}

// An engine far away starts to hum: on the line of the sound volume it comes near, so that the change can be heard.
void OptionsScreen::begin(Game& g) {
    stage = Stage::Menu;
    load_options_textures(g);
    look_straight_ahead(g);
    g.sound.move_listener({0, 0, 0});
    g.sound.turn_listener(0, 0, 0);
    engine_voice = g.sound.start_loop(sounds::PlayerEngine, {0, 0, 5}, 1);
}

void OptionsScreen::read_keys(Game& g) {
    const auto marked_line = OptionsLine(line);
    GameOptions& o = g.options;
    chosen_line = line;
    const uint32_t pressed = g.keys.next_key();
    move_line(g, pressed, line, int(OptionsLine::Return));

    // The sliders follow the held keys.
    const float step = float(g.menu.frame_ms) * 0.6f;
    const auto slide = [&](auto&& change) {
        if (marked_line == OptionsLine::Speed) o.speed = change(o.speed);
        if (marked_line == OptionsLine::Sound) g.sound.effects_volume = loudness(o.sound_volume = change(o.sound_volume));
        if (marked_line == OptionsLine::Music) g.sound.music_volume = loudness(o.music_volume = change(o.music_volume));
    };
    if (g.keys.is_down(key::Left) || g.keys.is_down(o.key_left)) slide([&](float value) { return std::max(value - step, 0.0f); });
    if (g.keys.is_down(key::Right) || g.keys.is_down(o.key_right)) slide([&](float value) { return std::min(value + step, 1000.0f); });

    const auto switch_speech = [&] { o.speech = !o.speech; g.sound.play(sounds::Confirm); };
    if ((pressed == key::Left || pressed == o.key_left) && marked_line == OptionsLine::Speech) switch_speech();
    if (is_confirm(g, pressed) || pressed == key::Right) {
        if (marked_line == OptionsLine::Speech) switch_speech();
        if (marked_line == OptionsLine::Controls || marked_line == OptionsLine::Return) {
            fade.leave(6);
            g.sound.play(sounds::Confirm);
        }
    }
    if (pressed == key::Escape || pressed == key::Backspace) {
        line = chosen_line = int(OptionsLine::Return);
        fade.leave(6);
        g.sound.play(sounds::Confirm);
    }
}

void OptionsScreen::draw(Game& g) {
    marker.turn(g);
    const float grey = fade.colour();
    set_grey(g, grey);
    begin_picture(g);
    draw_menu_scenery(g);
    g.canvas.set_camera({0, 0.018f, marker.z * 0.22f - 0.003f}, 0, kDown90, 0);
    set_light(g, -kQuarterPi, -kQuarterPi);
    for (int i = 0; i < int(kOptionsLineCount); ++i) {
        const Matrix size = grow_line(g.menu.options_lines, i, i == line, g.menu.frame_ms);
        set_grey(g, grey * g.menu.options_lines.brightness[size_t(i)]);
        const float z = float(i) * -0.0028f - 0.004f;
        draw_turned(g, DrawSite::MenuButton, g.models.menu_buttons[MenuButton(int(MenuButton::GameSpeed) + i)], size, {-0.006f, 0, z});
        if (OptionsLine(i) == OptionsLine::Speech) {
            const MenuButton state = g.options.speech ? MenuButton::SpeechOn : MenuButton::SpeechOff;
            draw_turned(g, DrawSite::MenuButton, g.models.menu_buttons[state], size, {0.005f, 0, -0.012399999f});
        } else if (i < int(OptionsLine::Speech)) {
            draw_slider(g, i, z);
        }
    }
    set_grey(g, grey);
    g.canvas.draw(site(DrawSite::MenuButton), g.models.menu_buttons[MenuButton::OptionsTitle], {0, 0, 0});
    g.canvas.draw(site(DrawSite::MenuBall), g.models.balls[0], {-0.015f, 0, marker.z - 0.004f});
}

void OptionsScreen::draw_slider(Game& g, int slider, float z) {
    constexpr float kBallZ[] = {-0.004f, -0.0068f, -0.0096f}; // not the sums that `z` is made of: they differ in the last bit
    const float values[] = {g.options.speed, g.options.sound_volume, g.options.music_volume};
    Matrix rail;
    rail.rotate_z(0x200);
    rail.scale = 0.16f;
    draw_turned(g, DrawSite::MenuSlider, g.models.slider_rail, rail, {0.009f, 0, z});
    Matrix ball;
    ball.rotate_z(0x200);
    ball.rotate_x(engine::truncate(marker.angle));
    ball.scale = 0.15f;
    draw_turned(g, DrawSite::MenuBall, g.models.balls[3], ball, {(values[slider] - 500.0f) * 0.00001f + 0.009f, 0, kBallZ[slider]});
}

// ---- choosing keys ---------------------------------------------------------------------------------------------------
namespace {
constexpr size_t kKeyNameLength = 7;
constexpr uint32_t kKeyNameColour = 0x9f9fff;

bool is_letter_or_digit(uint32_t k) { return (k >= '0' && k <= '9') || (k >= 'A' && k <= 'Z'); }
const data::KeyName* find_key_name(const Game& g, uint32_t k) {
    const auto& names = g.data->texts.key_names;
    const auto found = std::ranges::find(names, k, &data::KeyName::key);
    return found == names.end() ? nullptr : &*found;
}
std::string key_name(const Game& g, uint32_t k) {
    std::string name;
    if (is_letter_or_digit(k)) name = char(k);
    else if (const data::KeyName* special = find_key_name(g, k)) name = special->name;
    name.resize(kKeyNameLength, ' ');
    return name;
}
} // namespace

void ControlsScreen::begin(Game& g) {
    begun = true;
    g.keys.read_characters(false);
    g.keys.reset();
    keys = {g.options.key_forward, g.options.key_backward, g.options.key_left, g.options.key_right};
    std::ranges::transform(keys, key_names.begin(), [&](uint32_t k) { return key_name(g, k); });
    g.sound.stop_music(0.001f);

    const auto& texts = g.data->texts.controls;
    g.text.clear();
    for (const auto& line : texts.page) print(g, line);
    for (const auto& line : texts.choose_prompt) print(g, line);
    print(g, texts.cancel);
}

// 0x40ff10
Next ControlsScreen::run(Game& g) {
    if (!begun) begin(g);
    const auto& texts = g.data->texts.controls;
    for (size_t i = 0; i < keys.size(); ++i) {
        print(g, texts.actions[i]);
        g.text.print(key_names[i], kKeyNameColour, texts.key_column, texts.actions[i].row);
    }
    measure_menu_frame(g);
    if (fade.advance(g.menu.frame_ms, g.keys) == PageFade::Step::Gone) {
        if (confirmed) {
            g.options.key_forward = keys[0];
            g.options.key_backward = keys[1];
            g.options.key_left = keys[2];
            g.options.key_right = keys[3];
            write_game_options(g);
        }
        g.sound.start_music(music::MainMenu, 0.001f);
        g.keys.reset();
        return done();
    }
    pulse(g);
    if (fade.takes_keys) {
        if (const uint32_t pressed = g.keys.next_key()) read_key(g, pressed);
    }
    set_grey(g, fade.colour());
    begin_picture(g);
    g.canvas.set_page(character_page(g));
    g.canvas.set_depth_test(false);
    g.text.draw(g.canvas, fade.text_brightness());
    return picture();
}

// The row of the action that waits for a key glows, and against it the prompt. After the fourth key it is the empty row below.
void ControlsScreen::pulse(Game& g) {
    const auto& texts = g.data->texts.controls;
    pulse_phase = float(g.menu.frame_ms) * 0.01f + pulse_phase;
    if (pulse_phase > kFullCircle) pulse_phase -= kFullCircle;
    const uint32_t grey = uint32_t(engine::truncate(float(engine::cosine(pulse_phase) + 1) * 90.0f + 75.0f));
    for (int column = 0; column < texts.marked_width; ++column) g.text.set_colour(grey * 0x10101, column, texts.actions[0].row + chosen_count);
    const uint32_t green = uint32_t(engine::truncate(float(engine::sine(pulse_phase) + 1) * 90.0f + 70.0f));
    for (const auto& line : texts.choose_prompt) g.text.set_row_colour(green * 0x100 + 0x820082, line.row);
}

void ControlsScreen::read_key(Game& g, uint32_t pressed) {
    if (pressed == key::Escape) {
        g.sound.play(sounds::Confirm);
        fade.leave();
        confirmed = false;
    }
    if (chosen_count < int(keys.size())) {
        choose(g, pressed);
    } else if (pressed == key::Enter) {
        g.sound.play(sounds::Confirm);
        fade.leave();
        confirmed = true;
    }
}
void ControlsScreen::choose(Game& g, uint32_t pressed) {
    const auto chosen_end = keys.begin() + chosen_count;
    if (std::find(keys.begin(), chosen_end, pressed) != chosen_end) return;
    const bool has_character = is_letter_or_digit(pressed) && pressed != 'P';       // P is the pause
    const bool is_special = find_key_name(g, pressed) && g.keys.is_down(pressed);   // a key let go too quickly does not count
    if (!has_character && !is_special) return;
    keys[size_t(chosen_count)] = pressed;
    key_names[size_t(chosen_count)] = key_name(g, pressed);
    ++chosen_count;
    g.sound.play(sounds::NextLine);
    if (chosen_count == int(keys.size()))
        for (const auto& line : g.data->texts.controls.confirm_prompt) print(g, line);
}

// ---- choice of the game ----------------------------------------------------------------------------------------------
namespace {
constexpr int kListColumn = 8;                          // where the lines of all lists begin
}

// 0x4104a0
Next GameSelectScreen::run(Game& g) {
    if (!begun) {
        begun = true;
        look_down_on_menu(g);
        line = int(g.options.game_select_line);
    }
    measure_menu_frame(g);
    if (fade.advance(g.menu.frame_ms, g.keys) == PageFade::Step::Gone) {
        if (left) return done(-1);
        g.options.game_select_line = uint32_t(line);
        write_game_options(g);
        return done(line);
    }
    if (fade.takes_keys) read_key(g);
    print(g);
    set_grey(g, fade.colour());
    glow.advance(g.menu.frame_ms, 2);
    g.text.set_row_colour(glow.brightness(31) << 16, kPromptRow);
    begin_picture(g);
    draw(g);
    return picture();
}

void GameSelectScreen::read_key(Game& g) {
    const uint32_t pressed = g.keys.next_key();
    if (pressed == key::Escape || pressed == key::Backspace || pressed == g.options.key_left) {
        fade.leave();
        left = true;
        g.sound.play(sounds::Confirm);
    }
    move_line(g, pressed, line, int(g.data->levels.mode_count));
    if (is_confirm(g, pressed)) {
        fade.leave();
        g.sound.play(sounds::Confirm);
    }
}

void GameSelectScreen::print(Game& g) {
    constexpr int kFirstRow = 7;
    constexpr uint32_t kLineColour = 0x008fff;
    const auto& texts = g.data->texts.game_choice;
    const LevelTable& levels = g.data->levels;
    const int mode_count = int(levels.mode_count);
    g.text.clear();
    game::print(g, texts.title);
    for (int mode = 0; mode < mode_count; ++mode) {
        const uint32_t colour = mode == line ? kWhite : kLineColour;
        g.text.print(mode_name(g, uint32_t(mode)), colour, kListColumn, kFirstRow + mode);
        print_number(g, int(levels.level_counts[mode]), colour, texts.levels.column - 1, kFirstRow + mode);
        game::print(g, texts.levels, colour, kFirstRow + mode);
    }
    game::print(g, texts.load_game, line == mode_count ? kWhite : kLineColour, kFirstRow + mode_count + 1);
}

void GameSelectScreen::draw(Game& g) {
    backdrop.draw(g, Page::Floor, 0.0005f, 0, 4, fade);
    draw_text_before_models(g, fade);
    g.canvas.draw(site(DrawSite::MenuButton), g.models.menu_buttons[MenuButton::NewGame], {0, 0, 0.008f});

    turn_angle += int(g.menu.frame_ms * 2);
    Matrix roll;
    roll.rotate_x(turn_angle);
    roll.scale = 0.13f;
    float z = float(line) * -0.00176f;
    if (line == int(g.data->levels.mode_count)) z -= 0.00179f;  // an empty row stands before "load game"
    draw_turned(g, DrawSite::MenuBall, g.models.balls[0], roll, {-0.013f, 0, z});
    g.canvas.draw(site(DrawSite::MenuBall), g.models.balls[0], {0.013f, 0, z});

    g.canvas.set_depth_test(true);
    Matrix breathe;
    breathe.rotate_x(0x200);
    breathe.rotate_z(turn_angle);
    const float phase = float(engine::Extended(uint32_t(turn_angle)) * 0.005f);
    breathe.scale = float(engine::sine(phase) * 0.05f) + 0.15f;
    draw_turned(g, DrawSite::MenuMine, g.models.mine, breathe, {-0.01f, 0, 0.008f});
    g.canvas.draw(site(DrawSite::MenuMine), g.models.mine, {0.0095f, 0, 0.008f});
}

// ---- saved games -----------------------------------------------------------------------------------------------------
bool SlotList::is_over(Game& g) {
    if (!begun) {
        begun = true;
        look_down_on_menu(g);
        line = int(g.options.last_slot);
    }
    measure_menu_frame(g);
    if (fade.advance(g.menu.frame_ms, g.keys) == PageFade::Step::Gone) return true;
    if (fade.takes_keys) read_key(g);
    return false;
}
void SlotList::read_key(Game& g) {
    const uint32_t pressed = g.keys.next_key();
    if (pressed == key::Escape || pressed == key::Backspace || pressed == g.options.key_left) {
        fade.leave();
        left = true;
        g.sound.play(sounds::Confirm);
    }
    move_line(g, pressed, line, kReturnLine);
    if (is_confirm(g, pressed)) {
        fade.leave();
        g.sound.play(sounds::Confirm);
        g.options.last_slot = uint32_t(line);
    }
}

void SlotList::show(Game& g, const data::Texts::Slots& texts, uint32_t line_colour) {
    constexpr int kFirstRow = 3;
    const auto& all = g.data->texts;
    g.text.clear();
    print(g, texts.title);
    print(g, texts.prompt);
    for (int i = 0; i < kReturnLine; ++i) {
        const SaveSlot& slot = g.options.slots[i];
        const uint32_t colour = i == line ? kWhite : line_colour;
        const int row = kFirstRow + i;
        if (!slot.used) {
            print(g, all.empty_slot, colour, row);
            continue;
        }
        g.text.print(mode_name(g, slot.mode), colour, kListColumn, row);
        g.text.print(std::to_string(int(slot.level)), colour, all.slot_level.column + int(all.slot_level.text.size()) + 1, row);
        print(g, all.slot_level, colour, row);
    }
    print(g, all.leave_slots, line == kReturnLine ? kWhite : kRed, kFirstRow + kReturnLine);
    glow.advance(g.menu.frame_ms, 2);
    g.text.set_row_colour(glow.brightness(31) * 0x10100, kPromptRow);

    set_grey(g, fade.colour());
    begin_picture(g);
    backdrop.draw(g, Page::Floor, 0.0005f, 0, 4, fade);
    draw_text_before_models(g, fade);
    turn_angle += int(g.menu.frame_ms * 2);
    Matrix roll;
    roll.rotate_x(turn_angle);
    roll.scale = 0.13f;
    draw_turned(g, DrawSite::MenuBall, g.models.balls[0], roll, {-0.013f, 0, 0.0073f - float(line) * 0.00179f});
}

// 0x410df0
Next LoadGameScreen::run(Game& g) {
    if (list.is_over(g)) {
        const int slot = list.chosen_slot();
        return done(slot >= 0 && g.options.slots[slot].used ? slot : -1);
    }
    list.show(g, g.data->texts.load, 0x00af3f);
    return picture();
}
// 0x4109b0. Writes over a used slot without a question.
Next SaveGameScreen::run(Game& g) {
    if (list.is_over(g)) {
        if (const int slot = list.chosen_slot(); slot >= 0) {
            g.options.slots[slot] = {1, progress.mode, progress.level, progress.score, progress.lives, progress.restarts_left};
            write_game_options(g);
        }
        return done();
    }
    list.show(g, g.data->texts.save, 0x002fff);
    return picture();
}

// ---- high scores -----------------------------------------------------------------------------------------------------
namespace {
constexpr int kFirstPlaceRow = 3, kNameColumn = 7, kDotsColumn = 23, kScoreEnd = 33;    // of the high-score table
constexpr int kTitleRow = 1, kTitleColumn = 15, kTitleWidth = 11;                       // the cells that shimmer
constexpr int kUpperLineRow = 2, kLowerLineRow = 13;
constexpr int kMaxNameLength = int(kHighScoreNameLength);

void print_place(Game& g, const HighScoreTable& table, int place, uint32_t name_colour, uint32_t score_colour) {
    const int row = kFirstPlaceRow + place;
    g.text.print({table.names[place], kHighScoreNameLength}, name_colour, kNameColumn, row);
    g.text.print("..........", name_colour, kDotsColumn, row);
    print_number(g, int(table.scores[place]), score_colour, kScoreEnd, row);
}
// The name up to its first blank, in the middle of eleven characters. 0x40e840
std::string centred_mode_name(const Game& g, int mode) {
    std::string_view name = mode_name(g, uint32_t(mode));
    name = name.substr(0, name.find(' '));
    std::string centred(size_t(kModeNameLength), ' ');
    centred.replace((centred.size() - name.size()) / 2, name.size(), name);
    return centred;
}
bool is_name_character(const Game& g, uint32_t c) {
    if (g.data->texts.high_scores.all_characters) return c >= ' ';
    return (c >= ' ' && c <= 'z') || (c >= 0xc0 && c <= 0xff);
}
} // namespace

void HighScoreScreen::begin(Game& g) {
    begun = true;
    read_high_score_file(g);
    table = g.high_scores.tables[mode];
    if (uint32_t(new_score) > table.scores[kHighScoreRows - 1]) make_room_for_new_score();

    g.text.clear();
    print(g, g.data->texts.high_scores.title);
    for (const int row : {kUpperLineRow, kLowerLineRow}) g.text.print(std::string(26, '-'), kBlue, kNameColumn, row);
    print_table(g);
    set_light(g, kQuarterPi, -kQuarterPi);
    look_straight_ahead(g);
    g.keys.read_characters(true);
}
// Behind equal scores; the last place is lost.
void HighScoreScreen::make_room_for_new_score() {
    entering_name = has_new_name = true;
    new_row = int(kHighScoreRows) - 1;
    for (; new_row > 0 && uint32_t(new_score) > table.scores[new_row - 1]; --new_row) {
        table.scores[new_row] = table.scores[new_row - 1];
        std::memcpy(table.names[new_row], table.names[new_row - 1], kHighScoreNameLength);
    }
    table.scores[new_row] = uint32_t(new_score);
    std::memset(table.names[new_row], '.', kHighScoreNameLength);
}
void HighScoreScreen::print_table(Game& g) {
    for (int place = 0; place < int(kHighScoreRows); ++place) print_place(g, table, place, kCyan, kYellow);
    for (const int row : {kUpperLineRow, kLowerLineRow}) g.text.print(centred_mode_name(g, mode), kWhite, kTitleColumn, row);
}

// 0x40e8a0
Next HighScoreScreen::run(Game& g) {
    if (!begun) begin(g);
    measure_menu_frame(g);
    if (entering_name) print_new_place(g);
    switch (fade.advance(g.menu.frame_ms, g.keys)) {
    case PageFade::Step::Gone:
        if (has_new_name) write_high_score_file(g);
        g.keys.read_characters(false);
        return done();
    case PageFade::Step::Full:
        if (entering_name) type(g, g.keys.next_character());
        else look_at_tables(g, g.keys.next_key());
        break;
    case PageFade::Step::Partly:
        break;
    }
    set_grey(g, fade.colour());
    colour_title(g);
    print_prompt(g);
    begin_picture(g);
    draw(g);
    return picture();
}

void HighScoreScreen::print_new_place(Game& g) {
    cursor_glow.advance(g.menu.frame_ms, 5);
    const uint32_t glowing = cursor_glow.brightness(63) * 0x10101;
    print_place(g, table, new_row, kWhite, glowing);
    g.text.print("_", glowing, kNameColumn + typed, kFirstPlaceRow + new_row);
}

void HighScoreScreen::type(Game& g, uint32_t character) {
    char (&name)[kHighScoreNameLength] = table.names[new_row];
    if (character == 0) return;
    if (character == key::Backspace) {
        if (typed == 0) return;
        name[--typed] = '.';
        g.sound.play(sounds::NextLine);
    } else if (character == key::Escape) {              // gives up, but only while the field is empty
        if (typed != 0) return;
        g.sound.play(sounds::Confirm);
        fade.rate = -4;
        entering_name = has_new_name = false;
    } else if (character == key::Enter) {
        confirm_name(g);
    } else if (typed < kMaxNameLength) {
        name[typed++] = is_name_character(g, character) ? char(character) : '~';
        g.sound.play(sounds::NextLine);
    }
}
void HighScoreScreen::confirm_name(Game& g) {
    char (&name)[kHighScoreNameLength] = table.names[new_row];
    int length = kMaxNameLength;
    while (length > 0 && (name[length - 1] == ' ' || name[length - 1] == '.')) name[--length] = '.';
    if (length == 0) {                                  // a name has to be given
        typed = 0;
        return;
    }
    g.sound.play(sounds::Confirm);
    g.keys.reset();
    entering_name = false;
    g.high_scores.tables[mode] = table;
    print_place(g, table, new_row, kCyan, kYellow);
}

void HighScoreScreen::look_at_tables(Game& g, uint32_t pressed) {
    const GameOptions& o = g.options;
    const bool is_direction = pressed == o.key_forward || pressed == o.key_backward || pressed == o.key_left || pressed == o.key_right;
    const auto leave = [&] { g.sound.play(sounds::Confirm); fade.rate = -4; };
    if (pressed == key::Escape || pressed == key::Backspace || pressed == key::Enter) leave();
    if (pressed > key::FirstJoystick && !is_direction) leave();

    const int mode_count = int(g.data->levels.mode_count);
    const auto turn_page = [&](int next_mode) {
        g.sound.play(sounds::NextLine);
        mode = next_mode;
        table = g.high_scores.tables[mode];
        print_table(g);
    };
    if (pressed == key::Left || pressed == key::Down || pressed == o.key_left || pressed == o.key_backward) turn_page(mode > 0 ? mode - 1 : mode_count - 1);
    if (pressed == key::Right || pressed == key::Up || pressed == o.key_right || pressed == o.key_forward) turn_page(mode + 1 == mode_count ? 0 : mode + 1);
}

// Waves from red to green run through the letters of the title.
void HighScoreScreen::colour_title(Game& g) {
    title_glow.advance(g.menu.frame_ms, 4);
    Glow letter = title_glow;
    for (int i = 0; i < kTitleWidth; ++i) {
        const uint32_t green = letter.brightness(63);
        g.text.set_colour((0xff - green) << 16 | green << 8, kTitleColumn + i, kTitleRow);
        letter.advance(1, 400);
    }
}
void HighScoreScreen::print_prompt(Game& g) {
    const data::TextLine& prompt = g.data->texts.high_scores.enter_name;
    prompt_glow.advance(g.menu.frame_ms, 2);
    if (entering_name) {
        print(g, prompt);
        g.text.set_row_colour(prompt_glow.brightness(31) * 0x10101, prompt.row);
    } else {
        g.text.print(std::string(size_t(kNamePromptLength), ' '), kRed, kNamePromptCell % kTextColumns, kNamePromptCell / kTextColumns);
    }
}

void HighScoreScreen::draw(Game& g) {
    backdrop.draw(g, Page::Background, 0.0003f, -1, 3, fade);
    draw_text_before_models(g, fade);

    turn_angle += int(g.menu.frame_ms * 3 / 2);
    for (const bool is_right : {true, false}) {
        Matrix tilt;
        tilt.rotate_z(is_right ? turn_angle : 200 - turn_angle);
        tilt.rotate_x(400);
        draw_turned(g, DrawSite::MenuBonus, g.models.bonuses[0], tilt, {is_right ? 0.035f : -0.035f, 0.048f, 0.08f});
    }
    g.canvas.set_depth_test(true);
    Matrix tumble;
    tumble.rotate_z(turn_angle);
    tumble.rotate_x(int(uint32_t(turn_angle) >> 1));
    g.models.mine.transform(tumble, g.canvas.light());
    const float way = float(g.menu.frame_ms) * 0.00004f;
    for (float& height : rising_mines) if (height = way + height; double(height) > 0.08) height -= 0.16f;
    for (float& height : falling_mines) if (height = height - way; double(height) < -0.08) height += 0.16f;
    for (const float height : falling_mines) g.canvas.draw(site(DrawSite::MenuMine), g.models.mine, {0.08f, height, 0.1f});
    for (const float height : rising_mines) g.canvas.draw(site(DrawSite::MenuMine), g.models.mine, {-0.08f, height, 0.1f});

    // Two balls stand in the lower corners, unless a prompt of full length needs the room.
    const bool prompt_is_short = int(g.data->texts.high_scores.enter_name.text.size()) < kNamePromptLength;
    if (entering_name && !prompt_is_short) return;
    draw_turned(g, DrawSite::MenuBall, g.models.balls[0], tumble, {0.08f, -0.095f, 0.14f});
    draw_turned(g, DrawSite::MenuBall, g.models.balls[2], tumble, {-0.08f, -0.095f, 0.14f});
}

// ---- information -----------------------------------------------------------------------------------------------------
namespace {
// Any key ends a help page.
bool help_page_is_over(Game& g, PageFade& fade) {
    measure_menu_frame(g);
    const PageFade::Step step = fade.advance(g.menu.frame_ms, g.keys);
    if (step == PageFade::Step::Full && g.keys.next_key() != 0) {
        g.sound.play(sounds::Confirm);
        fade.rate = -4;
    }
    return step == PageFade::Step::Gone;
}
void pulse_prompt(Game& g, Glow& glow, const data::TextLine& prompt) {
    glow.advance(g.menu.frame_ms, 2);
    g.text.set_row_colour(glow.brightness(31) << 16, prompt.row);
}
} // namespace

// 0x40f530
Next RulesPage::run(Game& g) {
    const auto& texts = g.data->texts;
    if (!begun) {
        begun = true;
        g.text.clear();
        for (const auto& line : texts.rules) print(g, line);
        if (texts.rules_prompt) print(g, *texts.rules_prompt);
    }
    if (help_page_is_over(g, fade)) return done();
    set_grey(g, fade.colour());
    if (texts.rules_prompt) pulse_prompt(g, glow, *texts.rules_prompt);
    begin_picture(g);
    backdrop.draw(g, Page::Floor, 0.0003f, 1, 3, fade);
    draw_text(g, fade);
    return picture();
}

// 0x40f820
Next ObjectsPage::run(Game& g) {
    const auto& texts = g.data->texts;
    if (!begun) {
        begun = true;
        g.text.clear();
        for (const auto& line : texts.objects) print(g, line);
        print(g, texts.objects_prompt);
    }
    if (help_page_is_over(g, fade)) return done();
    set_grey(g, fade.colour());
    pulse_prompt(g, glow, texts.objects_prompt);
    begin_picture(g);
    backdrop.draw(g, Page::Background, 0.0003f, 1, 3, fade);
    draw_text_before_models(g, fade);
    draw(g);
    draw_device(g);
    return picture();
}

void ObjectsPage::draw(Game& g) {
    Models& m = g.models;
    turn_angle += g.menu.frame_ms * 3 / 2;
    const int angle = int(turn_angle);
    Matrix roll;
    roll.rotate_z(angle);
    draw_turned(g, DrawSite::MenuBall, m.balls[2], roll, {-0.1f, 0.013f, 0.12f});
    draw_turned(g, DrawSite::MenuBall, m.balls[0], roll, {-0.1f, 0.037f, 0.12f});
    g.canvas.set_depth_test(true);
    Matrix tumble;
    tumble.rotate_z(angle);
    tumble.rotate_x(int(turn_angle >> 1));
    draw_turned(g, DrawSite::MenuMine, m.mine, tumble, {0.019f, 0.012f, 0.1f});

    const auto draw_bonus = [&](BonusKind kind, const Matrix& turn, float x, float y) {
        draw_turned(g, DrawSite::MenuBonus, m.bonuses[size_t(kind)], turn, {x, y, 0.1f});
    };
    constexpr float kLeft = -0.081f, kRight = 0.019f;
    Matrix one_way, other_way, upright;
    one_way.rotate_z(angle);
    one_way.rotate_x(400);
    other_way.rotate_z(200 - angle);
    other_way.rotate_x(400);
    upright.rotate_y(-angle);
    draw_bonus(BonusKind::Score, one_way, kRight, -0.03f);
    draw_bonus(BonusKind::Surprise, one_way, kLeft, -0.0099f);
    draw_bonus(BonusKind::Slow, one_way, kRight, -0.05f);
    draw_bonus(BonusKind::Time, other_way, kLeft, -0.05f);
    draw_bonus(BonusKind::Accelerator, other_way, kRight, -0.0099f);
    draw_bonus(BonusKind::Life, upright, kLeft, -0.03f);
}

// The device flies a small ellipse, seen from above; four lamps circle around it.
void ObjectsPage::draw_device(Game& g) {
    constexpr float kCentreZ = 0.1f, kLampY = -0.044f;
    const float centre_x = g.data->characters.own_page ? 0.045f : 0.04f; // the translated editions move it a little to the right
    g.canvas.set_camera({0, 0, 0}, 0, -0x104, 0);
    flight_phase = float(g.menu.frame_ms) * 0.005f + flight_phase;
    const float lamp_x = float(engine::cosine(flight_phase) * 0.004f), lamp_z = float(engine::sine(flight_phase) * 0.004f);
    const float slow_phase = flight_phase * -0.2f;
    const float x = float(engine::cosine(slow_phase) * 0.03f), z = float(engine::sine(slow_phase) * 0.02f);
    g.models.player_rotor.turn_y(flight_phase * -5.0f);
    g.models.player_rotor.light(g.canvas.light());
    const engine::Vector centre{x + centre_x, -0.05f, z + kCentreZ};
    g.canvas.draw(site(DrawSite::MenuDevice), g.models.player_rotor, centre);
    g.canvas.draw(site(DrawSite::MenuDevice), g.models.player_body, centre);
    // The sums stand in the order of the original: every other one would differ in the last bit.
    for (const engine::Vector lamp : {engine::Vector{x + lamp_x + centre_x, kLampY, z + lamp_z + kCentreZ},
                                      engine::Vector{x + lamp_z + centre_x, kLampY, (kCentreZ - lamp_x) + z},
                                      engine::Vector{(centre_x - lamp_z) + x, kLampY, z + lamp_x + kCentreZ},
                                      engine::Vector{(centre_x - lamp_x) + x, kLampY, (kCentreZ - lamp_z) + z}})
        g.canvas.draw(site(DrawSite::MenuLamp), g.models.player_lamp, lamp);
    look_straight_ahead(g);
}

// 0x40fea0
Next Information::run(Game& g) {
    switch (pages_shown++) {
    case 0:
        g.sound.stop_music(0.001f);
        g.sound.start_music(music::PagesAndEnd, 0.001f);
        set_light(g, 1.1780972f, -kQuarterPi);
        look_straight_ahead(g);
        return call(RulesPage{});
    case 1:
        return call(ObjectsPage{});
    default:
        g.sound.stop_music(0.002f);
        g.sound.start_music(music::MainMenu, 0.0015f);
        return done();
    }
}
} // namespace airxonix::game
