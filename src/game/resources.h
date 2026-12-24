#pragma once
// Which pictures and music come next, and what is pasted where on the texture pages.
#include <array>
#include <cstdint>

namespace airxonix::game {
struct Game;
struct LevelPictures { uint32_t background = 0, floor = 0, filled = 0; }; // picture tags
struct MenuPictures { uint32_t sky = 0, ground = 0; };
struct Resources {
    static constexpr int kLevelSets = 12, kMenuSets = 8, kMusicTracks = 10;
    std::array<uint32_t, kLevelSets> level_set_uses{};  // how often each was shown: one of the least used is drawn by lot
    std::array<uint32_t, kMenuSets> menu_set_uses{};
    std::array<uint32_t, kMusicTracks> music_uses{};
    LevelPictures level;
    MenuPictures menu;
};
// Each of these pastes its pictures over what the pages hold; nothing is cleared. The ones for the menus choose a new sky and
// ground every time and set up the text with the characters they brought.
// `environment`: a custom level may ask for one of the level sets, 1 ... 12; 0 = by lot. The lot is drawn all the same, so that
// the random numbers that follow stay the same.
void load_level_textures(Game&, bool choose_new_set, int environment = 0);
void load_mode_complete_textures(Game&);                // for the end of a group, in the translated Milka editions only
void load_main_menu_textures(Game&);
void load_options_textures(Game&);
void load_text_page_textures(Game&);

int pick_next_music_track(Game&);
void reset_music_play_counts(Game&);
} // namespace airxonix::game
