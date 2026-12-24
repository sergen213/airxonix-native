#pragma once
// The program's flow: a stack of screens, of which the last one runs. See flow_types.h for what a screen is.
#include <utility>
#include <variant>
#include <vector>
#include "game/flow_level.h"
#include "game/flow_menus.h"
#include "game/flow_types.h"

namespace airxonix::game {
using Activity = std::variant<
    Program,
    MainMenuScreen, OptionsScreen, ControlsScreen, GameSelectScreen, LoadGameScreen, SaveGameScreen, HighScoreScreen, RulesPage, ObjectsPage, Information,
    Session, PlayLevel, LevelStart, LevelTitle, PlainLevelTitle, LifeLost, LevelClear, ModeComplete, PauseScreen, GameMenuScreen, SaveInPlay, LoadInPlay>;

struct Flow {
    std::vector<Activity> stack;
    int result = 0;                                     // of the screen that was over last
};
struct ActivityBox { Activity activity; };

template <class Screen> Next call(Screen screen) { return {Next::Call, 0, std::make_shared<ActivityBox>(ActivityBox{std::move(screen)})}; }

// Runs the flow until a picture is complete. False when the program is over.
bool run_until_picture(Game&);
Shown shown_now(const Flow&);
} // namespace airxonix::game
