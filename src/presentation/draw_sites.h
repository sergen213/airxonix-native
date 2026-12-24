#pragma once
// Groups of the parts of the game that draw, as the modern picture tells them apart. See game/draw_site.h.
#include "game/draw_site.h"
#include "gfx/frame.h"

namespace airxonix {
constexpr DrawSite site_of(const axy::gfx::WorldDraw& d) { return d.caller < uint32_t(DrawSite::Count) ? DrawSite(d.caller) : DrawSite::Unknown; }

constexpr bool is_floor(DrawSite s) { return s == DrawSite::Floor; }
constexpr bool is_wall_shadow(DrawSite s) { return s == DrawSite::LeftWallShadows || s == DrawSite::NearWallShadows; }
constexpr bool is_territory(DrawSite s) { return s >= DrawSite::FilledTops && s <= DrawSite::RightWalls; }
// Everything of the field that Enhanced builds itself.
constexpr bool is_field(DrawSite s) { return s == DrawSite::Border || (s >= DrawSite::Floor && s <= DrawSite::NearWallShadows); }
constexpr bool is_device(DrawSite s) { return s >= DrawSite::DeviceRotor && s <= DrawSite::DeviceLamp; } // all drawn around the device's position
constexpr bool is_menu(DrawSite s) { return s >= DrawSite::MenuGround && s < DrawSite::Count; }
} // namespace airxonix
