add_executable(test_audio scene_test.cpp device_test.cpp)
target_link_libraries(test_audio PRIVATE axy_audio GTest::gtest_main)
gtest_discover_tests(test_audio TEST_PREFIX audio. PROPERTIES ENVIRONMENT "SDL_AUDIO_DRIVER=dummy")
# Against the user's own copies of the game; skipped without them.
add_executable(test_audio_original original_test.cpp)
target_link_libraries(test_audio_original PRIVATE airxonix_game axy_proton axy_win32 axy_gfx GTest::gtest_main)
gtest_discover_tests(test_audio_original TEST_PREFIX audio. PROPERTIES ENVIRONMENT "SDL_AUDIO_DRIVER=dummy" LABELS game TIMEOUT 180 DISCOVERY_TIMEOUT 30)
