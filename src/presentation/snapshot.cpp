#include "presentation/snapshot.h"
#include <algorithm>
#include <cmath>

namespace airxonix {
std::string_view screen_name(Screen s) {
    constexpr std::string_view kNames[] = {"unknown", "main_menu", "options", "controls", "game_select", "save_game", "load_game", "high_scores", "help",
                                           "intro", "play", "death", "level_clear", "mode_complete", "game_over", "pause", "game_menu", "closing"};
    static_assert(std::size(kNames) == size_t(Screen::Closing) + 1);
    return kNames[size_t(s)];
}

bool is_cut(const GameState& a, const GameState& b) {
    if (a.screen != b.screen) {
        constexpr std::pair<Screen, Screen> kFlowing[] = { // these follow each other without a jump
            {Screen::Intro, Screen::Play}, {Screen::Play, Screen::Death}, {Screen::Play, Screen::LevelClear}, {Screen::Play, Screen::ModeComplete},
            {Screen::Play, Screen::Pause}, {Screen::Pause, Screen::Play}, {Screen::Play, Screen::GameOver}, {Screen::Play, Screen::GameMenu}, {Screen::GameMenu, Screen::Play},
        };
        if (std::ranges::find(kFlowing, std::pair(a.screen, b.screen)) == std::end(kFlowing)) return true;
    }
    if (a.level != b.level || a.mode != b.mode) return true;
    if (!in_level(b.screen) || !in_level(a.screen)) return false;
    // The fastest player moves 0.043 cells per ms: 4.3 cells in the longest step the game allows.
    const float dx = b.player.position.x - a.player.position.x, dz = b.player.position.z - a.player.position.z;
    return std::hypot(dx, dz) > 6 * kCellSize;
}

const GameState* state_of(const gfx::Frame* f) { return f ? static_cast<const GameState*>(f->game.get()) : nullptr; }
} // namespace airxonix
