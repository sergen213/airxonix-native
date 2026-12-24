#include "data/text_places.h"
#include <algorithm>
#include <string_view>

namespace airxonix::data {
namespace {
// { address, length, column, row, colour }, read from the instructions that print the text.
constexpr TextPlaces kPlaces[] = {
    {
        .build = "milka-en",
        .game_title = {0x43e228, 16, 12, 5, 0x00ff00}, .levels = {0x43e220, 6, 26}, .load_game = {0x43e214, 9, 8},
        .load_title = {0x43e214, 9, 15, 1, 0xffffff}, .load_prompt = {0x43e280, 37, 1, 14, 0x00ff00},
        .save_title = {0x43e274, 9, 15, 1, 0xffffff}, .save_prompt = {0x43e254, 31, 4, 14, 0x00ff00},
        .empty_slot = {0x43e244, 7, 8}, .slot_level = {0x43e24c, 6, 23}, .leave_slots = {0x43e23c, 6, 8},
        .scores_title = {0x43dce8, 11, 15, 1, 0xff0000}, .enter_name = {0x43dcd4, 15, 12, 14, 0xff0000},
        .rules = {{
            {0x43df60, 10, 15, 0, 0x00ff00}, {0x43df34, 40, 0, 1, 0x00ffff}, {0x43df08, 40, 0, 2, 0x00ffff},
            {0x43dedc, 40, 0, 3, 0x00ffff}, {0x43deb0, 40, 0, 4, 0x00ffff}, {0x43de84, 40, 0, 5, 0x00ffff},
            {0x43de58, 40, 0, 6, 0x00ffff}, {0x43de2c, 40, 0, 7, 0x00ffff}, {0x43de00, 40, 0, 8, 0x00ffff},
            {0x43ddd4, 40, 0, 9, 0x00ffff}, {0x43dda8, 40, 0, 10, 0x00ffff}, {0x43dd7c, 40, 0, 11, 0x00ffff},
            {0x43dd50, 40, 0, 12, 0x00ffff}, {0x43dd24, 40, 0, 13, 0x00ffff},
        }},
        .rules_prompt = {0x43dd14, 13, 14, 14, 0xff0000},
        .objects = {{
            {0x43e074, 13, 14, 0, 0x00ff00}, {0x43e048, 40, 0, 2, 0x00ffff}, {0x43e01c, 40, 0, 4, 0x00ffff},
            {0x43dff0, 40, 0, 6, 0x00ffff}, {0x43dfc4, 40, 0, 8, 0x00ffff}, {0x43df98, 40, 0, 10, 0x00ffff},
            {0x43df6c, 40, 0, 12, 0x00ffff},
        }},
        .objects_prompt = {0x43dd14, 13, 14, 14, 0xff0000},
        .controls = {{
            {0x43e1e8, 40, 0, 0, 0x00ffff}, {0x43e1bc, 40, 0, 1, 0x00ffff}, {0x43e190, 40, 0, 3, 0xafafaf},
            {0x43e184, 11, 29, 5, 0x8f8f8f}, {0x43e178, 11, 29, 7, 0x8f8f8f}, {0x43e16c, 11, 29, 8, 0x8f8f8f},
            {0x43e160, 11, 29, 9, 0x8f8f8f}, {0x43e154, 11, 29, 10, 0x8f8f8f}, {0x43e148, 11, 15, 5, 0x8f8f8f},
        }},
        .choose_prompt = {{{0x43e11c, 40, 0, 12, 0x80af80}}},
        .confirm_prompt = {{{0x43e084, 40, 0, 12, 0x80af80}}},
        .cancel = {0x43e0f0, 40, 0, 14, 0xff0000},
        .actions = {{
            {0x43e0e0, 14, 0, 7, 0xcfcf40}, {0x43e0d0, 14, 0, 8, 0xcfcf40}, {0x43e0c0, 14, 0, 9, 0xcfcf40},
            {0x43e0b0, 14, 0, 10, 0xcfcf40},
        }},
        .key_names = 0x43d978, .key_column = 17, .marked_width = 22, .own_characters = false,
    },
    {
        .build = "milka-bs",
        .game_title = {0x43e2b4, 13, 14, 5, 0x00ff00}, .levels = {0x43e2ac, 5, 27}, .load_game = {0x43e2a0, 11, 8},
        .load_title = {0x43e344, 11, 14, 1, 0xffffff}, .load_prompt = {0x43e318, 40, 0, 14, 0x00ff00},
        .save_title = {0x43e308, 12, 14, 1, 0xffffff}, .save_prompt = {0x43e2e4, 33, 3, 14, 0x00ff00},
        .empty_slot = {0x43e2d0, 8, 8}, .slot_level = {0x43e2dc, 5, 23}, .leave_slots = {0x43e2c4, 8, 8},
        .scores_title = {0x43dcf4, 9, 16, 1, 0xff0000}, .enter_name = {0x43dce4, 10, 15, 14, 0xff0000},
        .rules = {{
            {0x43df88, 13, 13, 0, 0x00ff00}, {0x43df5c, 40, 0, 1, 0x00ffff}, {0x43df30, 40, 0, 2, 0x00ffff},
            {0x43df04, 40, 0, 3, 0x00ffff}, {0x43ded8, 40, 0, 4, 0x00ffff}, {0x43deac, 40, 0, 5, 0x00ffff},
            {0x43de80, 40, 0, 6, 0x00ffff}, {0x43de54, 40, 0, 7, 0x00ffff}, {0x43de28, 40, 0, 8, 0x00ffff},
            {0x43ddfc, 40, 0, 9, 0x00ffff}, {0x43ddd0, 40, 0, 10, 0x00ffff}, {0x43dda4, 40, 0, 11, 0x00ffff},
            {0x43dd78, 40, 0, 12, 0x00ffff}, {0x43dd4c, 40, 0, 13, 0x00ffff}, {0x43dd20, 40, 0, 14, 0x00ffff},
        }},
        .rules_prompt = {},
        .objects = {{
            {0x43e0bc, 15, 13, 0, 0x00ff00}, {0x43e090, 40, 0, 2, 0x00ffff}, {0x43e064, 40, 0, 4, 0x00ffff},
            {0x43e038, 40, 0, 6, 0x00ffff}, {0x43e00c, 40, 0, 8, 0x00ffff}, {0x43dfe0, 40, 0, 10, 0x00ffff},
            {0x43dfb4, 40, 0, 12, 0x00ffff},
        }},
        .objects_prompt = {0x43df98, 25, 7, 14, 0xff0000},
        .controls = {{
            {0x43e274, 40, 0, 0, 0x00ffff}, {0x43e248, 40, 0, 1, 0x00ffff}, {0x43e21c, 40, 0, 3, 0xafafaf},
            {0x43e208, 15, 23, 5, 0x8f8f8f}, {0x43e1f4, 18, 20, 7, 0x8f8f8f}, {0x43e1e0, 18, 20, 8, 0x8f8f8f},
            {0x43e1cc, 18, 20, 9, 0x8f8f8f}, {0x43e1b8, 18, 20, 10, 0x8f8f8f}, {0x43e1ac, 9, 9, 5, 0x8f8f8f},
        }},
        .choose_prompt = {{{0x43e180, 40, 0, 12, 0x80af80}, {0x43e154, 40, 0, 13, 0x80af80}}},
        .confirm_prompt = {{{0x43e0cc, 40, 0, 12, 0x80af80}, {0x43e154, 40, 0, 13, 0x80af80}}},
        .cancel = {0x43e128, 40, 0, 14, 0xff0000},
        .actions = {{
            {0x43e11c, 8, 2, 7, 0xcfcf40}, {0x43e110, 8, 2, 8, 0xcfcf40}, {0x43e104, 8, 2, 9, 0xcfcf40},
            {0x43e0f8, 8, 2, 10, 0xcfcf40},
        }},
        .key_names = 0x43d988, .key_column = 12, .marked_width = 20, .own_characters = true,
    },
    {
        .build = "milka-hr",
        .game_title = {0x43e2ac, 15, 12, 5, 0x00ff00}, .levels = {0x43e2a4, 6, 26}, .load_game = {0x43e294, 13, 8},
        .load_title = {0x43e294, 13, 13, 1, 0xffffff}, .load_prompt = {0x43e30c, 35, 2, 14, 0x00ff00},
        .save_title = {0x43e2fc, 13, 13, 1, 0xffffff}, .save_prompt = {0x43e2d8, 34, 3, 14, 0x00ff00},
        .empty_slot = {0x43e2c4, 8, 8}, .slot_level = {0x43e2d0, 7, 22}, .leave_slots = {0x43e2bc, 6, 8},
        .scores_title = {0x43dcf4, 9, 16, 1, 0xff0000}, .enter_name = {0x43dce4, 11, 15, 14, 0xff0000},
        .rules = {{
            {0x43df5c, 13, 13, 0, 0x00ff00}, {0x43df4c, 13, 13, 1, 0x00ff00}, {0x43df20, 40, 0, 2, 0x00ffff},
            {0x43def4, 40, 0, 3, 0x00ffff}, {0x43dec8, 40, 0, 4, 0x00ffff}, {0x43de9c, 40, 0, 5, 0x00ffff},
            {0x43de70, 40, 0, 6, 0x00ffff}, {0x43de44, 40, 0, 7, 0x00ffff}, {0x43de18, 40, 0, 8, 0x00ffff},
            {0x43ddec, 40, 0, 9, 0x00ffff}, {0x43ddc0, 40, 0, 10, 0x00ffff}, {0x43dd94, 40, 0, 11, 0x00ffff},
            {0x43dd68, 40, 0, 12, 0x00ffff}, {0x43dd3c, 40, 0, 13, 0x00ffff},
        }},
        .rules_prompt = {0x43dd20, 26, 7, 14, 0xff0000},
        .objects = {{
            {0x43e074, 15, 13, 0, 0x00ff00}, {0x43e048, 40, 0, 2, 0x00ffff}, {0x43e01c, 40, 0, 4, 0x00ffff},
            {0x43dff0, 40, 0, 6, 0x00ffff}, {0x43dfc4, 40, 0, 8, 0x00ffff}, {0x43df98, 40, 0, 10, 0x00ffff},
            {0x43df6c, 40, 0, 12, 0x00ffff},
        }},
        .objects_prompt = {0x43dd20, 26, 7, 14, 0xff0000},
        .controls = {{
            {0x43e268, 40, 0, 0, 0x00ffff}, {0x43e23c, 40, 0, 1, 0x00ffff}, {0x43e210, 40, 0, 3, 0xafafaf},
            {0x43e200, 15, 25, 5, 0x8f8f8f}, {0x43e1f0, 15, 25, 7, 0x8f8f8f}, {0x43e1e0, 15, 25, 8, 0x8f8f8f},
            {0x43e1d0, 15, 25, 9, 0x8f8f8f}, {0x43e1c0, 15, 25, 10, 0x8f8f8f}, {0x43e1b0, 12, 12, 5, 0x8f8f8f},
        }},
        .choose_prompt = {{{0x43e184, 40, 0, 12, 0x80af80}, {0x43e158, 40, 0, 13, 0x80af80}}},
        .confirm_prompt = {{{0x43e0b0, 40, 0, 12, 0x80af80}, {0x43e084, 40, 0, 13, 0x80af80}}},
        .cancel = {0x43e12c, 40, 0, 14, 0xff0000},
        .actions = {{
            {0x43e118, 16, 0, 7, 0xcfcf40}, {0x43e104, 16, 0, 8, 0xcfcf40}, {0x43e0f0, 16, 0, 9, 0xcfcf40},
            {0x43e0dc, 16, 0, 10, 0xcfcf40},
        }},
        .key_names = 0x43d988, .key_column = 17, .marked_width = 25, .own_characters = true,
    },
    {
        .build = "milka-sr",
        .game_title = {0x43e2a0, 13, 14, 5, 0x00ff00}, .levels = {0x43e298, 5, 27}, .load_game = {0x43e28c, 11, 8},
        .load_title = {0x43e330, 11, 14, 1, 0xffffff}, .load_prompt = {0x43e304, 40, 0, 14, 0x00ff00},
        .save_title = {0x43e2f4, 12, 14, 1, 0xffffff}, .save_prompt = {0x43e2d0, 33, 3, 14, 0x00ff00},
        .empty_slot = {0x43e2bc, 8, 8}, .slot_level = {0x43e2c8, 5, 23}, .leave_slots = {0x43e2b0, 8, 8},
        .scores_title = {0x43dcf4, 9, 16, 1, 0xff0000}, .enter_name = {0x43dce4, 10, 15, 14, 0xff0000},
        .rules = {{
            {0x43df88, 13, 13, 0, 0x00ff00}, {0x43df5c, 40, 0, 1, 0x00ffff}, {0x43df30, 40, 0, 2, 0x00ffff},
            {0x43df04, 40, 0, 3, 0x00ffff}, {0x43ded8, 40, 0, 4, 0x00ffff}, {0x43deac, 40, 0, 5, 0x00ffff},
            {0x43de80, 40, 0, 6, 0x00ffff}, {0x43de54, 40, 0, 7, 0x00ffff}, {0x43de28, 40, 0, 8, 0x00ffff},
            {0x43ddfc, 40, 0, 9, 0x00ffff}, {0x43ddd0, 40, 0, 10, 0x00ffff}, {0x43dda4, 40, 0, 11, 0x00ffff},
            {0x43dd78, 40, 0, 12, 0x00ffff}, {0x43dd4c, 40, 0, 13, 0x00ffff}, {0x43dd20, 40, 0, 14, 0x00ffff},
        }},
        .rules_prompt = {},
        .objects = {{
            {0x43e0bc, 15, 13, 0, 0x00ff00}, {0x43e090, 40, 0, 2, 0x00ffff}, {0x43e064, 40, 0, 4, 0x00ffff},
            {0x43e038, 40, 0, 6, 0x00ffff}, {0x43e00c, 40, 0, 8, 0x00ffff}, {0x43dfe0, 40, 0, 10, 0x00ffff},
            {0x43dfb4, 40, 0, 12, 0x00ffff},
        }},
        .objects_prompt = {0x43df98, 25, 7, 14, 0xff0000},
        .controls = {{
            {0x43e260, 40, 0, 0, 0x00ffff}, {0x43e234, 40, 0, 1, 0x00ffff}, {0x43e208, 40, 0, 3, 0xafafaf},
            {0x43e1f8, 15, 24, 5, 0x8f8f8f}, {0x43e1e4, 17, 21, 7, 0x8f8f8f}, {0x43e1d0, 17, 21, 8, 0x8f8f8f},
            {0x43e1bc, 17, 21, 9, 0x8f8f8f}, {0x43e1a8, 17, 21, 10, 0x8f8f8f}, {0x43e19c, 9, 8, 5, 0x8f8f8f},
        }},
        .choose_prompt = {{{0x43e170, 40, 0, 12, 0x80af80}, {0x43e144, 40, 0, 13, 0x80af80}}},
        .confirm_prompt = {{{0x43e0cc, 40, 0, 12, 0x80af80}, {0x43e144, 40, 0, 13, 0x80af80}}},
        .cancel = {0x43e118, 40, 0, 14, 0xff0000},
        .actions = {{
            {0x43e110, 7, 2, 7, 0xcfcf40}, {0x43e108, 7, 2, 8, 0xcfcf40}, {0x43e100, 7, 2, 9, 0xcfcf40},
            {0x43e0f8, 7, 2, 10, 0xcfcf40},
        }},
        .key_names = 0x43d988, .key_column = 11, .marked_width = 21, .own_characters = true,
    },
    {
        .build = "milka-sl",
        .game_title = {0x43e23c, 12, 14, 5, 0x00ff00}, .levels = {0x43e234, 7, 25}, .load_game = {0x43e228, 11, 8},
        .load_title = {0x43e228, 11, 14, 1, 0xffffff}, .load_prompt = {0x43e29c, 39, 0, 14, 0x00ff00},
        .save_title = {0x43e290, 11, 14, 1, 0xffffff}, .save_prompt = {0x43e26c, 32, 4, 14, 0x00ff00},
        .empty_slot = {0x43e254, 8, 8}, .slot_level = {0x43e260, 8, 22}, .leave_slots = {0x43e24c, 5, 8},
        .scores_title = {0x43dcf8, 9, 16, 1, 0xff0000}, .enter_name = {0x43dce4, 15, 12, 14, 0xff0000},
        .rules = {{
            {0x43df60, 12, 14, 0, 0x00ff00}, {0x43df50, 12, 14, 1, 0x00ff00}, {0x43df24, 40, 0, 2, 0x00ffff},
            {0x43def8, 40, 0, 3, 0x00ffff}, {0x43decc, 40, 0, 4, 0x00ffff}, {0x43dea0, 40, 0, 5, 0x00ffff},
            {0x43de74, 40, 0, 6, 0x00ffff}, {0x43de48, 40, 0, 7, 0x00ffff}, {0x43de1c, 40, 0, 8, 0x00ffff},
            {0x43ddf0, 40, 0, 9, 0x00ffff}, {0x43ddc4, 40, 0, 10, 0x00ffff}, {0x43dd98, 40, 0, 11, 0x00ffff},
            {0x43dd6c, 40, 0, 12, 0x00ffff}, {0x43dd40, 40, 0, 13, 0x00ffff},
        }},
        .rules_prompt = {0x43dd24, 25, 7, 14, 0xff0000},
        .objects = {{
            {0x43e078, 8, 16, 0, 0x00ff00}, {0x43e04c, 40, 0, 2, 0x00ffff}, {0x43e020, 40, 0, 4, 0x00ffff},
            {0x43dff4, 40, 0, 6, 0x00ffff}, {0x43dfc8, 40, 0, 8, 0x00ffff}, {0x43df9c, 40, 0, 10, 0x00ffff},
            {0x43df70, 40, 0, 12, 0x00ffff},
        }},
        .objects_prompt = {0x43dd24, 25, 7, 14, 0xff0000},
        .controls = {{
            {0x43e1fc, 40, 0, 0, 0x00ffff}, {0x43e1d0, 40, 0, 1, 0x00ffff}, {0x43e1a4, 40, 0, 3, 0xafafaf},
            {0x43e194, 14, 23, 5, 0x8f8f8f}, {0x43e17c, 20, 20, 7, 0x8f8f8f}, {0x43e164, 20, 20, 8, 0x8f8f8f},
            {0x43e14c, 20, 20, 9, 0x8f8f8f}, {0x43e134, 20, 20, 10, 0x8f8f8f}, {0x43e128, 11, 8, 5, 0x8f8f8f},
        }},
        .choose_prompt = {{{0x43e0fc, 40, 0, 12, 0x80af80}}},
        .confirm_prompt = {{{0x43e084, 40, 0, 12, 0x80af80}}},
        .cancel = {0x43e0d0, 40, 0, 14, 0xff0000},
        .actions = {{
            {0x43e0c8, 6, 0, 7, 0xcfcf40}, {0x43e0c0, 6, 0, 8, 0xcfcf40}, {0x43e0b8, 6, 0, 9, 0xcfcf40},
            {0x43e0b0, 6, 0, 10, 0xcfcf40},
        }},
        .key_names = 0x43d988, .key_column = 11, .marked_width = 20, .own_characters = true,
    },
};
} // namespace

const TextPlaces* text_places(const Build& build) {
    std::string_view id = build.id;
    if (id == "greenstreet-en") id = "milka-en";        // the same texts at the same addresses
    const auto found = std::ranges::find(kPlaces, id, [](const TextPlaces& p) { return std::string_view(p.build); });
    return found == std::end(kPlaces) ? nullptr : found;
}
} // namespace airxonix::data
