// The choice of pictures and music, and the lists of what lies where on the texture pages.
#include "game/resources.h"

#include <algorithm>
#include <span>
#include "game/game.h"

namespace airxonix::game {
using engine::Page;

namespace {
constexpr uint32_t tag(const char (&name)[5]) { return engine::picture_tag(name); }

// One picture and its place on the atlas, in pixels.
struct Placement {
    uint32_t picture;
    int x, y;
};

// Colours and marks that every screen needs for the things of the game: balls, colour swatches, "!" and "$".
constexpr Placement kThings[] = {{tag("ball"), 0, 0}, {tag("xoni"), 32, 0}, {tag("spee"), 0, 32}, {tag("mony"), 32, 32}};

constexpr Placement kLevelAtlas[] = {
    {tag("xon1"), 0, 224},      // name plate
    {tag("vzrv"), 240, 32},     // white disc: particles and glints
    // the counter panel: digits, heart, clock, "Level:", a coin nobody uses, the percent sign
    {tag("cnt2"), 64, 0}, {tag("hear"), 64, 32}, {tag("clck"), 96, 32}, {tag("levl"), 128, 32}, {tag("scor"), 192, 32}, {tag("perc"), 216, 32},
    // signs that rise from bonuses: score, time, life, slow; further down "time is out" and speed
    {tag("inf$"), 0, 64}, {tag("inft"), 64, 64}, {tag("infl"), 128, 64}, {tag("infs"), 192, 64},
    {tag("tout"), 0, 88},
    {tag("comp"), 128, 88}, {tag("gm02"), 128, 136}, {tag("gove"), 128, 112}, {tag("paus"), 64, 112}, {tag("gm01"), 0, 136},
    {tag("infa"), 0, 112},
    {tag("lvzr"), 192, 160},    // soft ring: shock wave
    {tag("game"), 0, 184}, {tag("gm03"), 0, 160}, {tag("gm04"), 64, 184},
};
// "Complete" agrees with "level" in the translated editions, and with "game" it is another word.
constexpr Placement kGameCompleteWord{tag("gcom"), 128, 88};

constexpr Placement kLetterDiscs[] = {{tag("aaaa"), 64, 0}, {tag("rrrr"), 64, 32}};
constexpr Placement kBrandPicture{tag("milk"), 128, 144}, kUnusedBadge{tag("nreg"), 128, 144}; // Milka; Greenstreet, never shown
constexpr Placement kMainMenuButtons[] = {{tag("m101"), 128, 0}, {tag("m102"), 128, 24}, {tag("m103"), 128, 48}, {tag("m104"), 128, 72}, {tag("m106"), 128, 120}};
constexpr Placement kOptionsButtons[] = {
    {tag("m205"), 128, 96}, {tag("m206"), 128, 120}, {tag("m204"), 0, 64}, {tag("m201"), 0, 88}, {tag("m202"), 0, 112}, {tag("m203"), 0, 136},
    {tag("m102"), 128, 24},     // the heading
    {tag("on++"), 128, 48}, {tag("off+"), 168, 48},
};

// The characters of the menus and those of the text pages. The translated editions have one set, on a page of its own.
struct Characters {
    int rows;
    uint32_t picture;
    int y;
};
constexpr Characters kMenuCharacters{6, tag("font"), 160}, kTextPageCharacters{10, tag("fnt2"), 96};

constexpr LevelPictures kLevelSets[] = { // background, floor, filled area
    {tag("0034"), tag("tst1"), tag("0057")}, {tag("vol3"), tag("tst2"), tag("0212")}, {tag("sky7"), tag("tst3"), tag("0007")}, {tag("vol9"), tag("tst4"), tag("0214")},
    {tag("sky3"), tag("tst8"), tag("0040")}, {tag("vol2"), tag("0205"), tag("0117")}, {tag("sk02"), tag("0205"), tag("0031")}, {tag("vol0"), tag("0212"), tag("0049")},
    {tag("sk01"), tag("0052"), tag("0057")}, {tag("vol4"), tag("0106"), tag("0217")}, {tag("sky7"), tag("0031"), tag("0049")}, {tag("sk01"), tag("tst4"), tag("0117")},
};
static_assert(std::size(kLevelSets) == Resources::kLevelSets);
constexpr MenuPictures kMenuSets[] = { // sky, ground
    {tag("sky3"), tag("vol4")}, {tag("sk01"), tag("vol2")}, {tag("sk01"), tag("vol0")}, {tag("sk02"), tag("vol2")},
    {tag("sk02"), tag("vol9")}, {tag("sky7"), tag("0052")}, {tag("sky7"), tag("0049")}, {tag("sky3"), tag("0007")},
};
static_assert(std::size(kMenuSets) == Resources::kMenuSets);

// Counts on through the entries used least often, by a random number of them, and marks the one it ends at as used.
template <size_t N> size_t pick_among_least_used(std::array<uint32_t, N>& uses, uint32_t random) {
    const uint32_t least = *std::ranges::min_element(uses);
    size_t entry = 0;
    for (uint32_t still_to_pass = random + 1; still_to_pass > 0;) {
        entry = (entry + 1) % N;
        if (uses[entry] == least) still_to_pass--;
    }
    uses[entry]++;
    return entry;
}

// 0x420e10
void pick_level_textures(Game& game) {
    Resources& resources = game.resources;
    resources.level = kLevelSets[pick_among_least_used(resources.level_set_uses, uint32_t(game.random.next()) & 7)];
}
// 0x420d90
void pick_menu_backdrop(Game& game) {
    Resources& resources = game.resources;
    resources.menu = kMenuSets[pick_among_least_used(resources.menu_set_uses, uint32_t(game.random.next()) & 7)];
}

void paste(Game& game, Page page, const Placement& placement) {
    game.textures.paste(page, placement.x, placement.y, game.data->picture(placement.picture));
}
void paste_on_atlas(Game& game, std::span<const Placement> placements) {
    for (const Placement& placement : placements) paste(game, Page::Atlas, placement);
}
void publish(Game& game) {
    game.textures.publish();
    game.canvas.set_textures(game.textures);
}

void paste_level_pictures(Game& game) {
    paste(game, Page::Floor, {game.resources.level.floor, 0, 0});
    paste(game, Page::Background, {game.resources.level.background, 0, 0});
    paste(game, Page::Filled, {game.resources.level.filled, 0, 0});
    paste_on_atlas(game, kThings);
    paste_on_atlas(game, kLevelAtlas);
}

// What all pages of the menus have in common.
void paste_menu_pictures(Game& game, const Characters& characters) {
    pick_menu_backdrop(game);
    paste(game, Page::Floor, {game.resources.menu.ground, 0, 0});
    paste(game, Page::Background, {game.resources.menu.sky, 0, 0});
    paste(game, Page::Atlas, {tag("temp"), 0, characters.y - 4});       // a strip above the characters
    if (game.data->characters.own_page) paste(game, Page::Characters, {tag("fnt2"), 0, 0});
    else paste(game, Page::Atlas, {characters.picture, 0, characters.y});
    paste_on_atlas(game, kThings);
}
void set_up_text(Game& game, const Characters& characters) {
    engine::CharacterSet set = game.data->characters;
    if (!set.own_page) set.rows = characters.rows;
    game.text.set_up(set, game.canvas.width(), game.canvas.height());
}
void load_menu_with_buttons(Game& game, std::span<const Placement> buttons) {
    paste_menu_pictures(game, kMenuCharacters);
    paste_on_atlas(game, kLetterDiscs);
    paste_on_atlas(game, buttons);
    paste(game, Page::Atlas, game.data->has_brand_picture ? kBrandPicture : kUnusedBadge);
    publish(game);
    set_up_text(game, kMenuCharacters);
}
} // namespace

// 0x4211c0
void load_level_textures(Game& game, bool choose_new_set, int environment) {
    if (choose_new_set) {
        pick_level_textures(game);
        if (environment >= 1 && environment <= Resources::kLevelSets) game.resources.level = kLevelSets[environment - 1];
    }
    paste_level_pictures(game);
    publish(game);
}

// `milka-sl` 0x421580
void load_mode_complete_textures(Game& game) {
    if (!game.data->characters.own_page) return;
    paste_level_pictures(game);
    paste(game, Page::Atlas, kGameCompleteWord);
    publish(game);
}

// 0x4215f0
void load_main_menu_textures(Game& game) { load_menu_with_buttons(game, kMainMenuButtons); }

// 0x421810
void load_options_textures(Game& game) { load_menu_with_buttons(game, kOptionsButtons); }

// 0x421ac0. The buttons of the menu before stay on the atlas: the heading of the choice of the game is one of them.
void load_text_page_textures(Game& game) {
    paste_menu_pictures(game, kTextPageCharacters);
    publish(game);
    set_up_text(game, kTextPageCharacters);
}

// 0x420d30. The mask is not a power of two less one, so some numbers come up more often than others.
int pick_next_music_track(Game& game) { return int(pick_among_least_used(game.resources.music_uses, uint32_t(game.random.next()) & 0x15)); }

// 0x420cf0. The first track counts as played, because it plays in the menu.
void reset_music_play_counts(Game& game) {
    game.resources.music_uses.fill(0);
    game.resources.music_uses[0] = 1;
}
} // namespace airxonix::game
