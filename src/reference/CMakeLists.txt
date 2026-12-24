# Development only: the original program as the judge of the native game. No shipped program links it.
if(NOT AXY_BUILD_REFERENCE)
    return()
endif()
# The running original: files, addresses, dialogs, state.
add_library(airxonix_game STATIC adapter.cpp state_hash.cpp)
target_link_libraries(airxonix_game PUBLIC airxonix_builds airxonix_levels axy_proton)
# Of the presentation only the files that describe a game and play it.
add_library(airxonix_reference STATIC
    ../presentation/snapshot.cpp ../presentation/observe.cpp ../presentation/autopilot.cpp
    canvas_stream.cpp draw_site_map.cpp engine_access.cpp lockstep.cpp model_map.cpp original_player.cpp original_state.cpp picture.cpp prologue.cpp shadow.cpp state_map.cpp watch.cpp)
target_link_libraries(airxonix_reference PUBLIC airxonix_native airxonix_game axy_proton)
add_executable(airxonix-shadow shadow_main.cpp
    shadows_harness.cpp shadows_geometry.cpp shadows_canvas.cpp shadows_field_view.cpp shadows_simulation.cpp shadows_level_flow.cpp shadows_menu_flow.cpp shadows_data_sound.cpp)
target_link_libraries(airxonix-shadow PRIVATE airxonix_reference airxonix_sound)
add_executable(airxonix-original-probe original_probe.cpp)
target_link_libraries(airxonix-original-probe PRIVATE airxonix_game)
add_executable(airxonix-lockstep lockstep_main.cpp)
target_link_libraries(airxonix-lockstep PRIVATE airxonix_reference)
add_executable(airxonix-canvas-stream canvas_stream_main.cpp)
target_link_libraries(airxonix-canvas-stream PRIVATE airxonix_reference)
