#pragma once
// All models of the game, assembled once at the start from numbers in this source, and the drawing of the field.
#include <array>
#include <string_view>
#include "engine/mesh.h"
#include "game/world.h"

namespace airxonix::game {
struct Game;

enum class Banner : uint8_t { Complete, Level, Pause, GameOver, QuitGame, Game, SaveGame, Return, LoadGame, Count };
enum class LogoPart : uint8_t { SlantedStroke, RingOfO, PostOfN, PostOfI, LetterDisc, Cube /* never drawn */, BrandPicture, Count };
enum class MenuButton : uint8_t {
    NewGame, OptionsTitle, HighScores, Information, SetControlsUnused, Exit,  // main menu; the heading of the options
    GameSpeed, SoundVolume, MusicVolume, Speech, SetControls, Return,         // options, in the order of OptionsLine
    SpeechOn, SpeechOff, Count
};
template <class Enum> struct ModelSet : std::array<engine::Model, size_t(Enum::Count)> {
    using std::array<engine::Model, size_t(Enum::Count)>::operator[];
    engine::Model& operator[](Enum e) { return (*this)[size_t(e)]; }
    const engine::Model& operator[](Enum e) const { return (*this)[size_t(e)]; }
};

struct Models {
    std::array<engine::Model, 4> balls;                 // index = BallKind
    std::array<engine::Model, kBonusCount> bonuses;     // index = BonusKind
    std::array<engine::Model, kBonusLabelCount> labels; // the last one says that the time is over
    engine::Model player_body, player_rotor, player_lamp, mine, chaser, chaser_dome, digger_body, digger_spikes, trail_post, burning_trail_post, slider_rail;
    ModelSet<Banner> banners;
    ModelSet<LogoPart> logo;
    ModelSet<MenuButton> menu_buttons;
    engine::Mesh border;                                // the frame of the field
    engine::Mesh background;                            // corners 0 to 3: near left, far left, far right, near right;
                                                        // 4 to 7: the same around the field, placed by draw_field
    engine::Mesh ball_shadow;                           // a disc; draw_ball_shadow gives it its height and shade
};
// Everything run_game_program builds. Some signs differ in shape between the editions: `edition` is GameData::edition.
Models build_models(const engine::Light&, bool high_quality, std::string_view edition);

void scroll_background(Models&, uint32_t step_ms);
void spin_player_rotor(Game&, float angle);

// field_view.cpp: the field, its walls and shadows, and the panel. `step_ms` only moves the panel's running numbers.
void draw_field(Game&, Vector camera, uint32_t step_ms);
void draw_player(Game&, Vector at, float lamp_angle, float lamp_radius);
void draw_ball_shadow(Game&, float x, float z);
} // namespace airxonix::game
