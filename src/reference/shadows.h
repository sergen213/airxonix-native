#pragma once
// One function for each package, in a file its owner keeps: shadows_<package>.cpp.
#include "reference/shadow.h"

namespace airxonix::reference {
void shadow_geometry(Shadows&);
void shadow_canvas(Shadows&);
void shadow_field_view(Shadows&);
void shadow_simulation(Shadows&);
void shadow_level_flow(Shadows&);
void shadow_menu_flow(Shadows&);
void shadow_data_sound(Shadows&);
// Three functions that are right and the same three made wrong on purpose: the harness has to tell them apart.
void shadow_harness(Shadows&);
void shadow_all(Shadows&);
} // namespace airxonix::reference
