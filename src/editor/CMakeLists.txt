if(NOT AXY_BUILD_EDITOR)
    return()
endif()
find_package(nlohmann_json 3 REQUIRED)
find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets)

add_library(airxonix_trace STATIC trace.cpp)
target_link_libraries(airxonix_trace PUBLIC airxonix_levels axy_gfx PRIVATE nlohmann_json::nlohmann_json)
add_library(airxonix_moment STATIC moment.cpp)
target_link_libraries(airxonix_moment PUBLIC airxonix_presentation axy_gfx)
# Runs the original without a window for the pages that need live data; its own process, because the game needs fixed addresses.
add_executable(airxonix-trace trace_main.cpp)
target_link_libraries(airxonix-trace PRIVATE airxonix_trace airxonix_moment airxonix_session)
# Draws with the graphics card for the graphics page; its own process, because a driver may fail.
add_executable(airxonix-render render_main.cpp)
target_link_libraries(airxonix-render PRIVATE airxonix_moment airxonix_settings axy_renderer nlohmann_json::nlohmann_json)

add_library(airxonix_editor STATIC
    widgets.cpp map_view.cpp mesh_view.cpp level_panel.cpp level_document.cpp level_canvas.cpp project.cpp main_window.cpp
    resources_page.cpp meshes_page.cpp levels_page.cpp simulation_page.cpp replays_page.cpp graphics_page.cpp custom_page.cpp
    # listed for moc
    widgets.h map_view.h mesh_view.h level_panel.h level_document.h level_canvas.h project.h main_window.h pages.h)
set_target_properties(airxonix_editor PROPERTIES AUTOMOC ON)
target_compile_definitions(airxonix_editor PUBLIC QT_NO_KEYWORDS) # the game's settings have a member named slots
target_link_libraries(airxonix_editor PUBLIC airxonix_catalog airxonix_settings airxonix_replay airxonix_trace axy_gfx Qt6::Widgets SDL3::SDL3 PRIVATE nlohmann_json::nlohmann_json)
add_executable(airxonix-editor main.cpp)
target_link_libraries(airxonix-editor PRIVATE airxonix_editor)
install(TARGETS airxonix-editor airxonix-trace airxonix-render RUNTIME DESTINATION bin)
