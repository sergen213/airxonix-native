find_package(nlohmann_json 3 REQUIRED)
find_package(LibArchive REQUIRED)
# Levels as data, for tools, launcher and editor as well.
add_library(airxonix_levels STATIC levels.cpp level_file.cpp)
target_link_libraries(airxonix_levels PUBLIC airxonix_formats PRIVATE nlohmann_json::nlohmann_json LibArchive::LibArchive)

# The game. Needs nothing but the data it is given.
add_library(airxonix_native STATIC
    actors_view.cpp balls.cpp bonuses.cpp capture.cpp custom_round.cpp effects.cpp field_view.cpp fingerprint.cpp flow.cpp flow_level.cpp
    flow_level_end.cpp flow_menus.cpp flow_pause.cpp game.cpp menu_scenery.cpp mines.cpp models.cpp options.cpp player.cpp resources.cpp
    roamers.cpp round.cpp)
target_link_libraries(airxonix_native PUBLIC airxonix_engine airxonix_data airxonix_levels)
