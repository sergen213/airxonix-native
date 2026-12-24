#pragma once
// Menus, help, scores, options, saved games. What a screen is: flow_types.h.
//
// All of them fade in, take keys once they are fully visible, and fade out before they answer.
#include <array>
#include <cstdint>
#include <string>
#include "data/texts.h"
#include "engine/keys.h"
#include "engine/mesh.h"
#include "engine/mesh.h"
#include "engine/textures.h"
#include "game/flow_types.h"

namespace airxonix::game {
// How far a page has come out of the dark.
struct PageFade {
    static constexpr int kFull = 1984;
    enum class Step { Partly, Full, Gone };

    int level = 0;                                      // 0 = black ... kFull; below 0 = the page is over
    int rate = 3;                                       // per ms; below 0 = the page is leaving
    bool takes_keys = false;                            // keys pressed while a page fades in are thrown away

    // Only `Full` allows help and scores to read keys; the menus go by `takes_keys`, which leave() clears.
    Step advance(uint32_t elapsed_ms, engine::Keys&);
    void leave(int speed = 4) { takes_keys = false; rate = -speed; }
    float colour() const { return float(level >> 3); }  // 0 ... 248
    uint32_t backdrop_colour() const { return uint32_t(level >> 4) * 0x10101; }
    uint32_t text_brightness() const { return uint32_t(level >> 6); }
};
// The marker ball beside the lines of the main menu and of the options. It rolls from line to line and has to arrive before
// the next key counts.
struct LineMarker {
    float z = 0, wanted_z = 0, angle = 0;
    bool has_arrived() const { return z == wanted_z; }
    void roll_to(float target_z, uint32_t elapsed_ms);
    void turn(Game&);                                   // turns the model of the ball for this picture
};

struct MainMenuScreen {
    int line = 0;                                       // MainMenuLine
    int chosen_line = 0;                                // what happens when the menu has faded out
    PageFade fade{.rate = 2};
    LineMarker marker;
    enum class Stage { Begin, Menu, OtherScreen } stage = Stage::Begin;
    bool closing = false;

    Next run(Game&);
    Shown shown() const { return {FlowScreen::MainMenu, line, fade.takes_keys, false, closing}; }
private:
    void read_key(Game&);
    Next open_chosen_line(Game&);
    void come_back(Game&);
    void draw(Game&);
};

struct OptionsScreen {
    int line = 0;                                       // OptionsLine
    int chosen_line = 0;                                // the marked line when a key was last read; the engine hums on "sound"
    PageFade fade{.rate = 7};
    LineMarker marker;
    int engine_voice = 0;
    enum class Stage { Begin, Menu, ControlsPage } stage = Stage::Begin;

    Next run(Game&);
    Shown shown() const { return {FlowScreen::Options, line, fade.takes_keys, false, false}; }
private:
    void begin(Game&);
    void read_keys(Game&);
    void draw(Game&);
    void draw_slider(Game&, int slider, float z);
};

struct ControlsScreen {
    std::array<uint32_t, 4> keys{};                     // forward, backward, left, right
    std::array<std::string, 4> key_names;
    int chosen_count = 0;                               // keys chosen so far; the next one is for this action
    bool confirmed = false;
    PageFade fade;
    float pulse_phase = 0;
    bool begun = false;

    Next run(Game&);
    Shown shown() const { return {FlowScreen::Controls, -1, fade.takes_keys, false, false}; }
private:
    void begin(Game&);
    void pulse(Game&);
    void read_key(Game&, uint32_t pressed);
    void choose(Game&, uint32_t pressed);
};

// A flat picture that slides behind a page of text.
struct SlidingBackdrop {
    float shift = 0;
    void draw(Game&, engine::Page, float speed, float shift_u, float repeats, const PageFade&); // shift_u: 1, 0 or -1 times the shift
};
// The slow glow of prompts.
struct Glow {
    int angle = 0;
    void advance(uint32_t elapsed_ms, int speed) { angle = int(uint32_t(angle) + elapsed_ms * uint32_t(speed)) & 0x7ff; }
    uint32_t brightness(float swing) const;             // 128 ... 128 + 2 * swing
};

struct GameSelectScreen {                               // result: the group, mode_count = "load game", -1 = left
    int line = 0;
    bool left = false;
    PageFade fade;
    Glow glow;
    SlidingBackdrop backdrop;
    int turn_angle = 0;
    bool begun = false;

    Next run(Game&);
    Shown shown() const { return {FlowScreen::GameSelect, line, fade.takes_keys, false, false}; }
private:
    void read_key(Game&);
    void print(Game&);
    void draw(Game&);
};

// The nine saved games and "return", for loading as well as for saving.
struct SlotList {
    static constexpr int kReturnLine = int(kSaveSlotCount);
    int line = 0;
    bool left = false;
    PageFade fade;
    Glow glow;
    SlidingBackdrop backdrop;
    int turn_angle = 0;
    bool begun = false;

    bool is_over(Game&);                                // one turn up to the reading of keys; true = faded out
    int chosen_slot() const { return left || line >= kReturnLine ? -1 : line; }
    void show(Game&, const data::Texts::Slots&, uint32_t line_colour);
private:
    void read_key(Game&);
};
struct LoadGameScreen {                                 // result: the slot, or -1 for none and for an empty one
    SlotList list;
    Next run(Game&);
    Shown shown() const { return {FlowScreen::LoadGame, list.line, list.fade.takes_keys, false, false}; }
};
struct SaveGameScreen {
    SavedProgress progress;
    SlotList list{};
    Next run(Game&);
    Shown shown() const { return {FlowScreen::SaveGame, list.line, list.fade.takes_keys, false, false}; }
};

struct HighScoreScreen {
    int new_score = 0, mode = 0;                        // new_score 0: only a look at the tables

    HighScoreTable table{};                             // the one on the screen; a new name is typed into it
    bool entering_name = false, has_new_name = false;
    int new_row = 0, typed = 0;                         // where the name goes, and how many characters it has
    PageFade fade{};
    Glow title_glow{}, prompt_glow{}, cursor_glow{};
    SlidingBackdrop backdrop{};
    int turn_angle = 0;
    std::array<float, 3> falling_mines{0.08f, 0.02666f, -0.02666f}, rising_mines{0.05333f, 0, -0.05333f}; // heights at the edges
    bool begun = false;

    Next run(Game&);
    Shown shown() const { return {FlowScreen::HighScores, mode, fade.takes_keys, entering_name, false}; }
private:
    void begin(Game&);
    void make_room_for_new_score();
    void print_table(Game&);
    void print_new_place(Game&);
    void type(Game&, uint32_t character);
    void confirm_name(Game&);
    void look_at_tables(Game&, uint32_t pressed);
    void colour_title(Game&);
    void print_prompt(Game&);
    void draw(Game&);
};

struct RulesPage {
    PageFade fade;
    Glow glow;
    SlidingBackdrop backdrop;
    bool begun = false;
    Next run(Game&);
    Shown shown() const { return {FlowScreen::HelpRules, -1, fade.takes_keys, false, false}; }
};
struct ObjectsPage {
    PageFade fade;
    Glow glow;
    SlidingBackdrop backdrop;
    uint32_t turn_angle = 0;
    float flight_phase = 0;                             // the device flies in circles, its lamps around it
    bool begun = false;
    Next run(Game&);
    Shown shown() const { return {FlowScreen::HelpObjects, -1, fade.takes_keys, false, false}; }
private:
    void draw(Game&);
    void draw_device(Game&);
};
struct Information {                                    // both help pages, with music of their own
    int pages_shown = 0;
    Next run(Game&);
};

// How bright and large the lines of a menu are; the marked one grows. Kept while other screens run.
template <int Lines> struct MenuLines {
    std::array<float, size_t(Lines)> brightness, scale;
    MenuLines() { brightness.fill(1); scale.fill(1); }
};
// The moving picture behind the menus and the word XONIX.
struct MenuScenery {
    uint32_t frame_ms = 0, frame_began = 0;             // length of the last picture as the menus measure it, at most 100
    float arrival = -0.5f;                              // the picture comes from far away after the start; 0 = it is there
    float drift = 0.0004f;                              // per ms; negative when the program ends
    int camera_roll = 1024;
    int clears_left = 4;                                // the first pictures wipe the whole screen
    MenuLines<int(kMainMenuLineCount)> main_lines;
    MenuLines<int(kOptionsLineCount)> options_lines;

    bool rolls_in = false;                              // drawn by lot at the start: the picture turns upright as it comes
    engine::Mesh ground, sky;                           // two planes that meet at the horizon; their pictures run
    float title_yaw_phase = 0, title_pitch_phase = 0, swing_phase = 0; // radians; what the word and the things around it follow
    int title_turn = 0;                                 // of the letters and things that spin, 2048 per turn
};
void init_menu_backdrop(Game&);
uint32_t measure_menu_frame(Game&);
void draw_menu_backdrop(Game&, uint32_t elapsed_ms);
void draw_menu_title(Game&, uint32_t elapsed_ms);

// ---- options.cpp: the player's files ----
void read_game_options(Game&);                          // writes the defaults when gameinf.bin is missing or too short
void write_game_options(Game&);
void read_high_score_file(Game&);                       // the same for hscore.bin
void write_high_score_file(Game&);
float loudness(float volume_option);                    // of the sound board for a slider at 0 ... 1000
} // namespace airxonix::game
