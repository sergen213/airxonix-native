# Loads the user's own games: AXY_GAME_DIR and AXY_AIRXONIX_DIR. Skipped for each one that is unset.
add_executable(test_cross_game test_cross_game.cpp airxonix_adapter.cpp)
target_link_libraries(test_cross_game PRIVATE airxonix_game axy_proton axy_win32 axy_gfx GTest::gtest_main)
gtest_discover_tests(test_cross_game TEST_PREFIX cross_game. PROPERTIES ENVIRONMENT "SDL_AUDIO_DRIVER=dummy" LABELS game TIMEOUT 600 DISCOVERY_TIMEOUT 30)
