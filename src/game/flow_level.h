#pragma once
// The program around the menus, a session of levels, and the screens inside a level. The members of a screen are what it
// remembers from one picture to the next; see flow_types.h.
#include "engine/mesh.h"
#include "game/flow_types.h"
#include "game/simulation.h"

namespace airxonix::game {
// The whole program: welcome, main menu, and the options written at the end.
struct Program {
    bool menu_is_over = false;
    Next run(Game&);
};

// Menu line "New Game": choice of the group, its levels one after the other, the high scores.
struct Session {
    enum class Stage { Begin, GroupChosen, SavedGameChosen, LevelOver, ScoresShown } stage = Stage::Begin;
    int mode = 0;                       // the group being played; progress.mode may already name the next one
    uint32_t level = 0;                 // from 0
    int level_result = -1;
    Next run(Game&);
private:
    Next choose_group(Game&), group_chosen(Game&), saved_game_chosen(Game&), begin_game(Game&), begin_level(Game&), level_over(Game&),
         leave(Game&), start_menu_music(Game&);
};

// One level. Every picture is one step of the simulation.
struct PlayLevel {
    static constexpr int kCleared = 1, kLeft = -1;      // results; any other number is the final score
    enum class Stage { Begin, Arrived, Playing, LifeLost, Cleared, ModeComplete, Interrupted, MenuClosed } stage = Stage::Begin;
    TrailDirection direction;
    uint32_t since_score_loss_ms = 0;   // every second costs 50 points
    uint32_t step = 0;                  // length of the current step; the screens in between have steps of their own
    Next run(Game&);
    Shown shown() const { return {FlowScreen::Play}; }
private:
    Next lose_life(Game&), after_life_lost(Game&), begin_step(Game&), answer_leaving(Game&), finish_step(Game&);
};

// "Level n" over the field.
struct LevelTitle {
    bool begun = false, voice_waiting = true, leave_sound_waiting = true;
    int time_left = 3000;
    float brightness = 0, brightness_speed = 0.135f;
    float sign_height = -0.1f, sign_angle = 0, number_shift = 0;
    engine::Mesh number;
    Next run(Game&);
    Shown shown() const { return {FlowScreen::LevelTitle}; }
};
// The same on black, for the low quality.
struct PlainLevelTitle {
    bool begun = false, voice_waiting = true, leave_sound_waiting = true;
    int time_left = 3000;
    float sign_height = -0.1f, sign_angle = 0, number_shift = 0;
    engine::Mesh number;
    Next run(Game&);
    Shown shown() const { return {FlowScreen::LevelTitlePlain}; }
};
// The title, then the player comes down to the edge of the field.
struct LevelStart {
    enum class Stage { Title, Arrival, Descent } stage = Stage::Title;
    float brightness = 0, fall_speed = 0.0002f;
    Next run(Game&);
    Shown shown() const { return {FlowScreen::LevelStart}; }
};

// The player falls, crashes and comes back; without a life left the sign "game over" follows.
struct LifeLost {
    bool begun = false, wrecked = false, comment_waiting = true, final_sound_waiting = true, accepts_keys = false;
    int time_left = 4000, falling_voice = 0;
    float rise_speed = 0.00018f;
    float return_speed_x = 0, return_speed_z = 0;       // flight of the camera back to the start
    float shake = 0, shake_phase = 0;                   // of the camera, after the impact
    uint32_t tilt = 0;                                  // the field turns upside down when the game is over
    float rotor_x = 0, rotor_y = 0, rotor_z = 0, rotor_wobble = 0; // the player's rotor flies on alone
    float sign_height = -0.3f, sign_angle = 0, green = 255;
    Next run(Game&);
    Shown shown() const { return {FlowScreen::LifeLost}; }
private:
    void begin(Game&), fall(Game&, float step), crash(Game&), shake_camera(Game&, uint32_t step), fly_back(Game&, float step);
    bool show_game_over(Game&, float step), bring_player_back(Game&, float step); // true: the screen is over
    void draw(Game&, uint32_t step);
};

// "Complete" and the bonus for time and surplus.
struct LevelClear {
    bool begun = false, comment_waiting = true;
    int time_left = 4000;
    float full_volume = 0, sign_height = -0.1f;
    Next run(Game&);
    Shown shown() const { return {FlowScreen::LevelClear}; }
};

// After the last level of a group: the camera circles over the field, bonuses rain, until a key is pressed.
struct ModeComplete {
    bool begun = false, accepts_keys = false;
    float full_volume = 0, brightness = 255;
    float fade_rate = 0;                                // per ms; the original forgets to set it, and finds next to nothing there
    float sign_height = -0.12f, sign_speed = 2e-05f;
    float height = 0;                                   // of the camera's flight; the player stops at 0.04
    float orbit_radius = 0, orbit_angle = 0, tilt = 0;
    int elapsed_ms = 0;                                 // since the final height was reached
    Next run(Game&);
    Shown shown() const { return {FlowScreen::ModeComplete}; }
private:
    void begin(Game&), rain_bonuses(Game&), fly(Game&, float step);
};

struct PauseScreen {
    bool begun = false, leaving = false, keys_need_reset = true;
    float sound_volume = 0, music_volume = 0;           // to be restored
    float sign_height = -0.3f, sign_angle = 0;
    Next run(Game&);
    Shown shown() const { return {FlowScreen::Pause}; }
};

// Escape during play. Result: 1 = leave the round.
struct GameMenuScreen {
    bool begun = false, leaving = false;
    float sound_volume = 0, music_volume = 0;           // to be restored
    float sign_height = -0.25f;
    int line = 0, chosen = 0;
    Next run(Game&);
    Shown shown() const { return {FlowScreen::GameMenu, line}; }
private:
    bool read_key(Game&);                               // true: saving or loading, which closes the menu at once
    Next close(Game&);
    void draw(Game&, uint32_t step);
};

// F2, F3 and the lines of the game menu: the page for saving or loading in the middle of a level.
struct SaveInPlay {
    bool page_shown = false;
    float music_volume = 0;
    Next run(Game&);
};
struct LoadInPlay {
    bool page_shown = false;
    float music_volume = 0;
    Next run(Game&);
};

void light_field(Game&);                // the light of the levels; the menus have others
// Makes the state in `slot` the next game to begin.
void resume_from_slot(Game&, int slot);
void set_resumed_progress(World&, uint32_t level, int score, int lives); // `level` from 0, start_round counts it up
} // namespace airxonix::game
