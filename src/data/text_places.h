#pragma once
// Where each edition of program.exe keeps its texts and where on the screen it prints them. Addresses and numbers only: the
// words stay in the user's file.
#include <array>
#include <cstdint>
#include "formats/builds.h"

namespace airxonix::data {
struct TextPlace {
    uint32_t address = 0;                   // 0 = this edition has no such text
    uint8_t length = 0, column = 0, row = 0;
    uint32_t colour = 0;
};
struct TextPlaces {                         // fields as in Texts
    const char* build;
    TextPlace game_title, levels, load_game;
    TextPlace load_title, load_prompt, save_title, save_prompt;
    TextPlace empty_slot, slot_level, leave_slots;
    TextPlace scores_title, enter_name;
    std::array<TextPlace, 15> rules;
    TextPlace rules_prompt;
    std::array<TextPlace, 7> objects;
    TextPlace objects_prompt;
    std::array<TextPlace, 9> controls;
    std::array<TextPlace, 2> choose_prompt, confirm_prompt;
    TextPlace cancel;
    std::array<TextPlace, 4> actions;
    uint32_t key_names;                     // 60 times { virtual key, 8 characters }
    int key_column, marked_width;
    bool own_characters;                    // 224 Central European characters on a page of their own
};
const TextPlaces* text_places(const Build&); // nullptr for an unknown build
} // namespace airxonix::data
