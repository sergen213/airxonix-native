#include "game/flow.h"
#include "engine/numbers.h"
#include "game/game.h"
#include "game/levels.h"
#include "game/sounds.h"

namespace airxonix::game {
bool run_until_picture(Game& g) {
    std::vector<Activity>& stack = g.flow.stack;
    while (!stack.empty()) {
        Next next = std::visit([&](auto& screen) { return screen.run(g); }, stack.back());
        switch (next.kind) {
        case Next::Picture: return true;
        case Next::Call: stack.push_back(std::move(next.screen->activity)); break;
        case Next::Done:
            g.flow.result = next.result;
            stack.pop_back();
            break;
        }
    }
    return false;
}

Shown shown_now(const Flow& flow) {
    if (flow.stack.empty()) return {};
    return std::visit([](const auto& screen) -> Shown {
        if constexpr (requires { screen.shown(); }) return screen.shown();
        else return {};
    }, flow.stack.back());
}

void light_field(Game& g) { g.canvas.set_light(engine::make_light(0.7853982f, -0.7853982f, 0.8f, 0.2f)); }

void resume_from_slot(Game& g, int slot) {
    const SaveSlot& saved = g.options.slots[slot];
    Progress& p = g.progress;
    p.resume = true;
    p.resumed_level = saved.level - 1;
    p.resumed_score = saved.score;
    p.resumed_lives = saved.lives;
    p.restarts_left = saved.restarts_left;
    p.mode = int(saved.mode);
}

void set_resumed_progress(World& w, uint32_t level, int score, int lives) { // 0x4175d0
    w.level_number = level;
    w.score = score;
    w.lives = lives;
}

// ---- the program: the part of run_game_program that shows something; the rest is the constructor of Game ----
Next Program::run(Game& g) {
    if (!menu_is_over) {
        menu_is_over = true;
        return call(MainMenuScreen{});
    }
    write_game_options(g);
    return done();
}

// ---- a session                                                                                             // 0x422710
Next Session::run(Game& g) {
    switch (stage) {
    case Stage::Begin:
        g.sound.stop_music(0.001f);
        return choose_group(g);
    case Stage::GroupChosen: return group_chosen(g);
    case Stage::SavedGameChosen:
        if (g.flow.result == -1) return choose_group(g);
        resume_from_slot(g, g.flow.result);
        reset_music_play_counts(g);
        return begin_game(g);
    case Stage::LevelOver: return level_over(g);
    case Stage::ScoresShown: return leave(g);
    }
    std::unreachable();
}

Next Session::choose_group(Game&) {
    stage = Stage::GroupChosen;
    return call(GameSelectScreen{});
}

Next Session::group_chosen(Game& g) {
    Progress& p = g.progress;
    p.mode = g.flow.result;
    if (p.mode == -1) return start_menu_music(g);
    p.resume = false;
    p.restarts_left = 5;
    if (uint32_t(p.mode) == g.data->levels.mode_count) {                // the line "load game" below the groups
        stage = Stage::SavedGameChosen;
        return call(LoadGameScreen{});
    }
    reset_music_play_counts(g);
    return begin_game(g);
}

// From the menu, and again after "restart" or loading in the middle of a level.
Next Session::begin_game(Game& g) {
    Progress& p = g.progress;
    p.start_again = false;
    mode = p.mode;
    g.options.high_score_mode = uint32_t(mode);
    const uint32_t level_count = g.data->levels.level_counts[mode];
    start_game(g, (g.options.speed - 800.f) * 0.00025f + 1.f, level_count);
    level = 0;
    if (p.resume) {
        level = p.resumed_level;
        set_resumed_progress(g.world, p.resumed_level, p.resumed_score, p.resumed_lives);
        g.world.shown_score = p.resumed_score;
        p.resume = false;
    }
    return level < level_count ? begin_level(g) : leave(g);
}

Next Session::begin_level(Game& g) {
    const LevelTable& table = g.data->levels;
    const CustomLevel* custom = level == 0 ? g.custom_level.get() : nullptr;
    load_level_textures(g, true, custom ? custom->environment : 0);
    light_field(g);
    g.world.level_time_seconds = 60;                                    // a custom level may have changed it
    start_round(g, custom ? custom->record : table.levels[table.first_levels[mode] + level]);
    stage = Stage::LevelOver;
    return call(PlayLevel{});
}

Next Session::level_over(Game& g) {
    const int result = g.flow.result;
    if (result == PlayLevel::kCleared && ++level < g.data->levels.level_counts[mode]) return begin_level(g);
    if (result != PlayLevel::kCleared) g.sound.stop_music(0.005f);
    g.canvas.brightness = 1;
    if (result == PlayLevel::kLeft) return g.progress.start_again ? begin_game(g) : leave(g);
    load_text_page_textures(g);
    stage = Stage::ScoresShown;
    return call(HighScoreScreen{.new_score = result, .mode = mode});
}

Next Session::leave(Game& g) {
    load_main_menu_textures(g);
    return start_menu_music(g);
}

Next Session::start_menu_music(Game& g) {
    g.sound.start_music(music::MainMenu, 0.001f);
    g.sound.set_music_balance(1, 1);
    return done();
}
} // namespace airxonix::game
