#pragma once
#include <SDL3/SDL_scancode.h>
#include <cstdint>
#include <optional>
#include <string_view>

namespace airxonix {
struct WinKey { uint32_t vk, scancode; bool extended; };
std::optional<WinKey> from_scancode(SDL_Scancode);
std::optional<WinKey> from_name(std::string_view); // SDL scancode names: "Left", "Return", "A"

// Which one of the game's four directions a stick means; 0 inside the dead zone. `held` is the last answer: its sector is
// wider by `stickiness` (share of a sector, 0 .. 0.4), so a stick resting on a border does not flicker between two keys.
enum StickDirection : int { kStickUp = 1, kStickDown = 2, kStickLeft = 4, kStickRight = 8 };
int stick_direction(double x, double y, double dead_zone, double stickiness, int held);
} // namespace airxonix
