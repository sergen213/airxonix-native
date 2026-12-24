# Drives the user's own game without a window. Not part of the quick suite: a full tour takes minutes.
find_package(nlohmann_json 3 REQUIRED)
add_executable(airxonix-level-tour level_tour.cpp)
target_link_libraries(airxonix-level-tour PRIVATE airxonix_presentation nlohmann_json::nlohmann_json)
add_test(NAME game_runs.level_tour COMMAND airxonix-level-tour)
set_tests_properties(game_runs.level_tour PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 7200 LABELS "game;slow" ENVIRONMENT "SDL_AUDIO_DRIVER=dummy")
