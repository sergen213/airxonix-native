#include "app/bindings.h"
#include <algorithm>

namespace airxonix {
namespace {
// Buttons by SDL_GamepadButton: 0 south, 1 east, 2 west, 3 north, 4 back, 6 start, 9 and 10 shoulders, 11 to 14 directions.
constexpr std::array<ActionInfo, kActionCount> kActions{{
    {Action::Up, "up", "Forward", 0x26, 11, 0x26},
    {Action::Down, "down", "Backward", 0x28, 12, 0x28},
    {Action::Left, "left", "Left", 0x25, 13, 0x25},
    {Action::Right, "right", "Right", 0x27, 14, 0x27},
    {Action::Accept, "accept", "Choose", 0x0d, 0, 0x0d},
    {Action::Back, "back", "Back, game menu", 0x1b, 1, 0x1b},
    {Action::Pause, "pause", "Pause", 0x50, 6, 0x13},
    {Action::RestartLevel, "restart_level", "Restart the level", 0x08, 4, 0x08},
    {Action::SaveGame, "save_game", "Save the game", 0x71, -1, 0x71},
    {Action::LoadGame, "load_game", "Load a game", 0x72, -1, 0x72},
    {Action::NextTrack, "next_track", "Next piece of music", 0, 3, 'M', true},
    {Action::ToggleEnhanced, "toggle_enhanced", "Classic or Enhanced picture", 0x75, 2},
    {Action::Screenshot, "screenshot", "Screenshot", 0x7b, -1},
    {Action::Overlay, "overlay", "Developer overlay", 0x79, -1},
    {Action::Fullscreen, "fullscreen", "Full screen", 0x7a, -1},
    {Action::SaveCheckpoint, "save_checkpoint", "Save a checkpoint (practice)", 0x74, 9},
    {Action::LoadCheckpoint, "load_checkpoint", "Load the checkpoint (practice)", 0x78, 10},
}};
static_assert([] { for (size_t i = 0; i < kActionCount; ++i) if (size_t(kActions[i].action) != i) return false; return true; }());

std::optional<Action> find(const Bindings& b, int Binding::* member, int value, std::optional<Action> except = {}) {
    for (size_t i = 0; i < kActionCount; ++i) if (b.of[i].*member == value && except != Action(i)) return Action(i);
    return std::nullopt;
}
} // namespace

std::span<const ActionInfo, kActionCount> all_actions() { return kActions; }
const ActionInfo& info(Action a) { return kActions[size_t(a)]; }

Bindings::Bindings() { for (const ActionInfo& a : kActions) of[size_t(a.action)] = {a.default_key, a.default_button}; }
std::optional<Action> Bindings::by_key(int key) const { return key > 0 ? find(*this, &Binding::key, key) : std::nullopt; }
std::optional<Action> Bindings::by_button(int button) const { return button >= 0 ? find(*this, &Binding::button, button) : std::nullopt; }
std::optional<Action> Bindings::assign_key(Action a, int key) {
    const auto before = key > 0 ? find(*this, &Binding::key, key, a) : std::nullopt;
    if (before) (*this)[*before].key = 0;
    (*this)[a].key = key;
    return before;
}
std::optional<Action> Bindings::assign_button(Action a, int button) {
    const auto before = button >= 0 ? find(*this, &Binding::button, button, a) : std::nullopt;
    if (before) (*this)[*before].button = -1;
    (*this)[a].button = button;
    return before;
}
} // namespace airxonix
