# Runs the user's own copies of the original program; skipped without them, see builds_under_test.h.
foreach(name host rules)
    add_executable(test_original_${name} test_${name}.cpp)
    target_link_libraries(test_original_${name} PRIVATE airxonix_game axy_proton axy_win32 axy_gfx GTest::gtest_main)
    gtest_discover_tests(test_original_${name} TEST_PREFIX original. PROPERTIES ENVIRONMENT "SDL_AUDIO_DRIVER=dummy" LABELS game TIMEOUT 600 DISCOVERY_TIMEOUT 30)
endforeach()
