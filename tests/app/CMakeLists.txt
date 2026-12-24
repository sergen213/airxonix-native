add_executable(test_app test_app.cpp)
target_link_libraries(test_app PRIVATE airxonix_app GTest::gtest_main)
gtest_discover_tests(test_app TEST_PREFIX app. PROPERTIES ENVIRONMENT "SDL_AUDIO_DRIVER=dummy" DISCOVERY_TIMEOUT 30)
# Loads the user's own game: one process per test. Skipped without AIRXONIX_GAME_DIR.
add_executable(test_session test_session.cpp)
target_link_libraries(test_session PRIVATE airxonix_app GTest::gtest_main)
gtest_discover_tests(test_session TEST_PREFIX session. PROPERTIES ENVIRONMENT "SDL_AUDIO_DRIVER=dummy" LABELS game TIMEOUT 300 DISCOVERY_TIMEOUT 30)
# A real window in a private desktop; skipped where no such desktop can be started.
add_executable(test_window test_window.cpp)
target_link_libraries(test_window PRIVATE airxonix_app GTest::gtest_main)
add_test(NAME window.controller COMMAND ${CMAKE_SOURCE_DIR}/scripts/gpu.sh ${CMAKE_SOURCE_DIR}/scripts/headless.sh --size 1280x800 -- $<TARGET_FILE:test_window>)
add_test(NAME window.real_input COMMAND ${CMAKE_SOURCE_DIR}/scripts/gpu.sh ${CMAKE_SOURCE_DIR}/scripts/headless.sh --size 1280x800 -- ${CMAKE_SOURCE_DIR}/scripts/tests/real-input.sh ${CMAKE_BINARY_DIR} --classic)
set_tests_properties(window.controller window.real_input PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 200 LABELS "game;window" RUN_SERIAL TRUE ENVIRONMENT "SDL_AUDIO_DRIVER=dummy")
set_tests_properties(window.controller PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED") # GoogleTest leaves with 0 when it skips
