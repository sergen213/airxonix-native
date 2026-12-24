// The player's files: gameinf.bin (options, keys, saved games) and hscore.bin. Both are plain images of the records.
#include <algorithm>
#include <cstring>
#include "game/game.h"

namespace airxonix::game {
namespace {
constexpr const char* kOptionsFile = "gameinf.bin";
constexpr const char* kHighScoreFileName = "hscore.bin";

// 0x4092f0. A longer file is accepted. Of a shorter one the record gets what there is.
template <class Record> bool load(Game& g, const char* name, Record& record) {
    const auto contents = g.files->read(name);
    if (!contents) return false;
    std::memcpy(&record, contents->data(), std::min(contents->size(), sizeof record));
    return contents->size() >= sizeof record;
}
// 0x409360. Writes over the existing file without shortening it.
template <class Record> void save(Game& g, const char* name, const Record& record) {
    std::string contents = g.files->read(name).value_or(std::string());
    contents.resize(std::max(contents.size(), sizeof record));
    std::memcpy(contents.data(), &record, sizeof record);
    g.files->write(name, contents);
}

// 0x420e90. The saved games are only marked as empty.
void reset_game_options(GameOptions& o) {
    o.speed = 800;
    o.sound_volume = 1000;
    o.music_volume = 800;
    o.game_select_line = 0;
    o.high_score_mode = 0;
    o.key_forward = 'A';
    o.key_backward = 'Z';
    o.key_left = 'X';
    o.key_right = 'C';
    o.speech = 1;
    for (SaveSlot& slot : o.slots) slot.used = 0;
    o.last_slot = 0;
}
} // namespace

// 0x420f30
void read_game_options(Game& g) {
    if (load(g, kOptionsFile, g.options)) return;
    reset_game_options(g.options);
    write_game_options(g);
}
void write_game_options(Game& g) { save(g, kOptionsFile, g.options); }              // 0x420f10

// 0x40e750
void read_high_score_file(Game& g) {
    if (load(g, kHighScoreFileName, g.high_scores)) return;
    for (HighScoreTable& table : g.high_scores.tables) {
        std::memset(table.names, '.', sizeof table.names);
        std::ranges::fill(table.scores, 0u);
    }
    write_high_score_file(g);
}
void write_high_score_file(Game& g) { save(g, kHighScoreFileName, g.high_scores); } // 0x40e730

// A slider that is not quite at zero is already a quarter as loud as one at the other end.
float loudness(float volume_option) { return volume_option == 0 ? 0 : volume_option * 0.00075f + 0.25f; }
} // namespace airxonix::game
