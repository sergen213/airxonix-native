find_package(nlohmann_json REQUIRED)
add_library(airxonix_settings STATIC settings.cpp bindings.cpp)
target_link_libraries(airxonix_settings PUBLIC axy_core)

# For the editor as well.
add_library(airxonix_replay STATIC replay.cpp)
target_link_libraries(airxonix_replay PUBLIC axy_core PRIVATE nlohmann_json::nlohmann_json)
# The game's sound for the native game.
add_library(airxonix_sound STATIC sound_output.cpp)
target_link_libraries(airxonix_sound PUBLIC airxonix_engine axy_audio)
add_library(airxonix_session STATIC keys.cpp timeline.cpp input.cpp profile_directory.cpp session.cpp)
target_link_libraries(airxonix_session PUBLIC airxonix_replay airxonix_native airxonix_presentation airxonix_settings airxonix_sound SDL3::SDL3)
add_library(airxonix_app STATIC options.cpp overlay.cpp display.cpp headless.cpp diagnostics.cpp)
target_link_libraries(airxonix_app PUBLIC airxonix_session axy_renderer airxonix_media airxonix_profiles airxonix_import_cli)
add_executable(airxonix-native main.cpp)
target_link_libraries(airxonix-native PRIVATE airxonix_app)
install(TARGETS airxonix-native RUNTIME DESTINATION bin)
