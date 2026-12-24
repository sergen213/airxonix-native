#pragma once
// Every text the game prints, by meaning. The words come from the user's edition, never from this source. The names of the
// level groups are in the level table. Pictures with words (menu lines, banners) are pictures.
//
// The translated editions differ from the English ones in more than words: columns move, the first help page of two of them
// has no prompt, and the hints of the key screen take two rows.
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace airxonix::data {
// `text` has exactly the characters the game prints, blanks included, in the code page of the edition.
struct TextLine {
    std::string text;
    int column = 0, row = 0;                // row 0 where the screen counts the rows itself
    uint32_t colour = 0;                    // 0xRRGGBB; 0 where it depends on the marked line
    bool operator==(const TextLine&) const = default;
};
// Keys without a character of their own.
struct KeyName {
    uint32_t key = 0;                       // virtual key; 0 = unused entry
    std::string name;                       // eight characters, the game prints seven
    bool operator==(const KeyName&) const = default;
};

struct Texts {
    struct GameChoice {                     // "select the game"
        TextLine title, levels, load_game;  // levels: word behind the number of levels, which ends one column before it
        bool operator==(const GameChoice&) const = default;
    } game_choice;
    struct Slots {                          // the pages for loading and saving
        TextLine title, prompt;
        bool operator==(const Slots&) const = default;
    } load, save;
    TextLine empty_slot, slot_level, leave_slots; // "<empty>", "Level:" (the number stands one column behind it), "Return"
    struct HighScores {
        TextLine title, enter_name;
        bool all_characters = false;        // a name takes every character from the blank on; else 0x20-0x7a and 0xc0-0xff
        bool operator==(const HighScores&) const = default;
    } high_scores;
    std::vector<TextLine> rules;            // all lines except the prompt
    std::optional<TextLine> rules_prompt;   // "press any key"; the Bosnian and Serbian page has no room for it
    std::vector<TextLine> objects;
    TextLine objects_prompt;
    struct Controls {
        std::vector<TextLine> page;         // title, headings, names of the arrow keys
        std::vector<TextLine> choose_prompt;  // one or two lines, which pulse
        std::vector<TextLine> confirm_prompt; // stands in the same rows after the fourth key
        TextLine cancel;
        std::array<TextLine, 4> actions;    // forward, backward, left, right
        int key_column = 0;                 // of the chosen keys' names
        int marked_width = 0;               // cells of the current action's row that pulse
        bool operator==(const Controls&) const = default;
    } controls;
    std::vector<KeyName> key_names;         // in the program's order
    bool operator==(const Texts&) const = default;
};
} // namespace airxonix::data
