#pragma once
#include "launcher/controls.h"
#include "launcher/level_groups.h"

namespace airxonix::launcher {
enum PageId { PlayPage, InstallationPage, DisplayPage, GraphicsPage, RayTracingPage, AudioPage, InputPage, ProfilesPage, ToolsPage, DiagnosticsPage, PageCount };
struct PageInfo { QString name; const char* icon; };
PageInfo page_info(PageId);
QWidget* make_page(PageId, Context&);

// The edition's own name of a group ("type of game"), or its number when the edition cannot be read.
QString level_group_name(const std::vector<LevelGroup>&, size_t group);

QWidget* make_play_page(Context&);
QWidget* make_installation_page(Context&);
QWidget* make_display_page(Context&);
QWidget* make_graphics_page(Context&);
QWidget* make_raytracing_page(Context&);
QWidget* make_audio_page(Context&);
QWidget* make_input_page(Context&);
QWidget* make_profiles_page(Context&);
QWidget* make_tools_page(Context&);
QWidget* make_diagnostics_page(Context&);

// Windows virtual-key codes, which is what the game understands. 0 for keys it cannot use.
int virtual_key(int qt_key, Qt::KeyboardModifiers);
QString virtual_key_name(int vk);
} // namespace airxonix::launcher
