// The field, the player, the menu's scenery and the texture pages beside the original's. The parts of draw_field (floor, tops,
// walls, shadows, panel) are compared through draw_field, which draws nothing else.
#include <format>
#include "game/field_view.h"
#include "game/game.h"
#include "gfx/recorder.h"
#include "guest/guest.h"
#include "reference/model_map.h"
#include "reference/shadows.h"

namespace airxonix::reference {
namespace {
namespace guest = axy::guest;
using engine::Page;
using engine::TexturePages;

// Variables of the original.
constexpr uint32_t kMenuGround = 0x53fb70, kMenuSky = 0x53fd08;
constexpr uint32_t kUploadSurfaces = 0x44b18c;                          // a system memory surface for each page
constexpr uint32_t kCellEdges = 0x57e7c8, kCellEdgeTextures = 0x57e8cc, kFloorShade = 0x5aff70;

void load_planes(game::Game& game) {
    load_mesh(game.menu.ground, guest_address(kMenuGround));
    load_mesh(game.menu.sky, guest_address(kMenuSky));
}

int page_count(const game::Game& game) { return game.data->characters.own_page ? 5 : 4; }

// What lies on the original's pages now, published by a set of native pages. IDirectDrawSurface7::Lock tells where it is.
TexturePages original_pages(int count) {
    constexpr uint32_t kDescriptionSize = 0x7c, kLock = 25, kUnlock = 32;
    TexturePages pages;
    const guest::addr description = guest::alloc(kDescriptionSize);
    for (int i = 0; i < count; i++) {
        const uint32_t surface = guest::ref<uint32_t>(guest_address(kUploadSurfaces) + uint32_t(i) * 4); // the fifth has no place in the reference build
        if (!surface) continue;
        const uint32_t methods = guest::ref<uint32_t>(surface);
        guest::ref<uint32_t>(description) = kDescriptionSize;
        guest::call(guest::ref<uint32_t>(methods + kLock * 4), {surface, 0, description, 1, 0});
        const int height = guest::ref<int>(description + 8), width = guest::ref<int>(description + 12), pitch = guest::ref<int>(description + 16);
        const uint32_t pixels = guest::ref<uint32_t>(description + 0x24);
        pages.set_size(Page(i), width, height);
        for (int y = 0; y < height; y++) pages.paste(Page(i), 0, y, {width, 1, {&guest::ref<uint16_t>(pixels + uint32_t(y * pitch)), size_t(width)}});
        guest::call(guest::ref<uint32_t>(methods + kUnlock * 4), {surface, 0});
    }
    guest::free(description);
    pages.publish();
    return pages;
}

void compare_pages(Call& call, const TexturePages& native, const TexturePages& original, int count) {
    for (int i = 0; i < count; i++) {
        const auto &ours = native.published()[size_t(i)], &theirs = original.published()[size_t(i)];
        call.equal(std::format("width of page {}", i), ours.width, theirs.width);
        call.equal(std::format("height of page {}", i), ours.height, theirs.height);
        if (ours.rgba->size() != theirs.rgba->size()) continue;
        for (size_t p = 0; p < ours.rgba->size(); p++)
            if ((*ours.rgba)[p] != (*theirs.rgba)[p]) {
                call.report(std::format("page {}, first at {}, {}", i, p % size_t(ours.width), p / size_t(ours.width)), std::format("{:08x}", (*ours.rgba)[p]), std::format("{:08x}", (*theirs.rgba)[p]));
                break;
            }
    }
}

// The four lists. Both sides start with the same pages, because the old contents show wherever nothing is pasted.
template <class Load> void add_texture_list(Shadows& s, const char* name, uint32_t address, Load load) {
    s.add_custom(name, address, [load](Call& c, const Shadows::Original& run_original) {
        const int count = page_count(c.game);
        c.game.textures = original_pages(count);
        load(c);
        run_original();
        compare_pages(c, c.game.textures, original_pages(count), count);
        c.check_state();                                                // the chosen set, how often each was used, the random state, the text
    });
}
// The translated editions have one more list, for the end of a group. The autopilot rarely gets that far, so it is called
// here, right after the list of the level, and the pictures of the level are put back.
void compare_mode_complete_textures(Call& call) {
    constexpr uint32_t kLoadLevelTextures = 0x4211c0, kBehindIt = 0x430;    // the same distance in all four
    const guest::addr load_level = guest_address(kLoadLevelTextures);
    game::load_mode_complete_textures(call.game);
    guest::call(load_level + kBehindIt, {0});
    compare_pages(call, call.game.textures, original_pages(5), 5);
    guest::call(load_level, {0});
}
} // namespace

void shadow_field_view(Shadows& s) {
    // ---- the field ----
    s.add_custom("init_field_tables", 0x41cfb0, [](Call& c, const Shadows::Original& run_original) {
        run_original();
        const game::FieldTables& ours = game::field_tables();
        for (uint32_t i = 0; i <= uint32_t(kFieldCells); i++) {
            c.equal(std::format("cell edge {}", i), ours.edge[i], original<float>(kCellEdges + i * 4));
            c.equal(std::format("texture at cell edge {}", i), ours.texture[i], original<float>(kCellEdgeTextures + i * 4));
        }
        c.equal("floor shade", ours.floor_shade, original<float>(kFloorShade));
    });
    s.add("draw_field", 0x41e400, [](Call& c) { game::draw_field(c.game, c.vector(0), c.word(3)); });
    s.add("draw_player", 0x41eaf0, [](Call& c) { game::draw_player(c.game, c.vector(0), c.number(3), c.number(4)); });
    s.add("draw_ball_shadow", 0x420c30, [](Call& c) { game::draw_ball_shadow(c.game, c.number(0), c.number(1)); });
    s.add("build_counter_panel", 0x421bc0, [](Call& c) { game::build_counter_panel(c.game); });
    s.add("draw_counter_panel", 0x422100, [](Call& c) { game::draw_counter_panel(c.game, c.word(0)); });

    // ---- the menu's scenery ----
    s.add_custom("init_menu_backdrop", 0x412f60, [](Call& c, const Shadows::Original& run_original) {
        game::init_menu_backdrop(c.game);
        run_original();
        compare_mesh("menu.ground", c.game.menu.ground, guest_address(kMenuGround), c.differences(), true);
        compare_mesh("menu.sky", c.game.menu.sky, guest_address(kMenuSky), c.differences(), true);
        c.check_state();
    });
    s.add("measure_menu_frame", 0x40e6f0, [](Call& c) { game::measure_menu_frame(c.game); });
    s.add("draw_menu_backdrop", 0x411200, [](Call& c) {
        load_planes(c.game);
        game::draw_menu_backdrop(c.game, c.word(0));
    });
    s.add("draw_menu_title", 0x411370, [](Call& c) { game::draw_menu_title(c.game, c.word(0)); });

    // ---- pictures and music ----
    s.add_custom("load_level_textures", 0x4211c0, [putting_back = false](Call& c, const Shadows::Original& run_original) mutable {
        const int count = page_count(c.game);
        c.game.textures = original_pages(count);
        game::load_level_textures(c.game, c.flag(0));
        run_original();
        compare_pages(c, c.game.textures, original_pages(count), count);
        c.check_state();
        if (count == 4 || putting_back) return;
        putting_back = true;                                            // the call below comes here again
        compare_mode_complete_textures(c);
        putting_back = false;
    });
    add_texture_list(s, "load_main_menu_textures", 0x4215f0, [](Call& c) { game::load_main_menu_textures(c.game); });
    add_texture_list(s, "load_options_textures", 0x421810, [](Call& c) { game::load_options_textures(c.game); });
    add_texture_list(s, "load_text_page_textures", 0x421ac0, [](Call& c) { game::load_text_page_textures(c.game); });
    s.add("pick_next_music_track", 0x420d30, [](Call& c) { return game::pick_next_music_track(c.game); });
    s.add("reset_music_play_counts", 0x420cf0, [](Call& c) { game::reset_music_play_counts(c.game); });
}
} // namespace airxonix::reference
