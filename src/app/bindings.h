#pragma once
// Everything a key or a controller button can be assigned to. No SDL and no guest code: the launcher uses it as well.
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace airxonix {
enum class Action : uint8_t {
    Up, Down, Left, Right, Accept, Back, Pause, RestartLevel, SaveGame, LoadGame, NextTrack,          // go to the game
    ToggleEnhanced, Screenshot, Overlay, Fullscreen, SaveCheckpoint, LoadCheckpoint,                  // belong to this program
    Count
};
inline constexpr size_t kActionCount = size_t(Action::Count);

struct ActionInfo {
    Action action;
    std::string_view id;            // in the settings file: "keys.<id>", "pad.<id>"
    std::string_view title;         // English; translated by the launcher
    int default_key, default_button; // Windows virtual-key code, 0 = none; SDL_GamepadButton, -1 = none
    int game_key = 0;               // what the original expects; 0 = handled by this program
    bool with_control = false;      // the original wants Ctrl held with it
};
std::span<const ActionInfo, kActionCount> all_actions();
const ActionInfo& info(Action);

struct Binding { int key = 0, button = -1; bool operator==(const Binding&) const = default; };
struct Bindings {
    std::array<Binding, kActionCount> of;
    Bindings();                     // the defaults
    Binding& operator[](Action a) { return of[size_t(a)]; }
    const Binding& operator[](Action a) const { return of[size_t(a)]; }
    std::optional<Action> by_key(int virtual_key) const;   // the first one in the order of Action
    std::optional<Action> by_button(int button) const;
    // Assigns and takes the key or button away from any other action that had it; returns that action.
    std::optional<Action> assign_key(Action, int virtual_key);
    std::optional<Action> assign_button(Action, int button);
    bool operator==(const Bindings&) const = default;
};
} // namespace airxonix
