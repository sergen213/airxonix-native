#pragma once
// Which part of the game made a draw: the original's return addresses as DrawSite. The catalogue is in docs/rendering-analysis.md.
#include <cstdint>
#include <string_view>
#include "game/draw_site.h"

namespace airxonix::reference {
// `burning`: the draw shows the mesh of a burning trail post, which is drawn from the same place as the others.
DrawSite draw_site_of(uint32_t reference_caller, bool burning = false);
std::string_view name_of(DrawSite);
} // namespace airxonix::reference
