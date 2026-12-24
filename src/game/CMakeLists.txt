find_package(OpenSSL REQUIRED COMPONENTS Crypto)
find_package(nlohmann_json 3 REQUIRED)
find_package(LibArchive REQUIRED)
# Free of guest code, so that tools, launcher and editor do not link the runtime.
add_library(airxonix_builds STATIC builds.cpp)
target_link_libraries(airxonix_builds PRIVATE OpenSSL::Crypto)
add_library(airxonix_levels STATIC levels.cpp level_file.cpp)
target_link_libraries(airxonix_levels PUBLIC airxonix_formats PRIVATE nlohmann_json::nlohmann_json LibArchive::LibArchive)

# The game written anew. Must never link the runtime that runs the original.
add_library(airxonix_native STATIC
    actors_view.cpp balls.cpp custom_round.cpp fingerprint.cpp bonuses.cpp capture.cpp effects.cpp field_view.cpp flow.cpp flow_level.cpp flow_level_end.cpp flow_menus.cpp flow_pause.cpp game.cpp
    menu_scenery.cpp mines.cpp models.cpp options.cpp player.cpp resources.cpp roamers.cpp round.cpp)
target_link_libraries(airxonix_native PUBLIC airxonix_engine airxonix_data airxonix_levels)

# The original program as it runs today, and later as the reference.
add_library(airxonix_game STATIC adapter.cpp state_hash.cpp level_install.cpp)
target_link_libraries(airxonix_game PUBLIC airxonix_builds airxonix_levels axy_proton)
