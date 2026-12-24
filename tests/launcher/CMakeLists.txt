add_executable(test_profiles test_profiles.cpp)
target_link_libraries(test_profiles PRIVATE airxonix_profiles GTest::gtest_main)
gtest_discover_tests(test_profiles TEST_PREFIX profiles.)

if(NOT TARGET airxonix_launcher) # AXY_BUILD_LAUNCHER=OFF
    return()
endif()
find_package(Qt6 REQUIRED COMPONENTS Test)
add_executable(test_launcher test_ui.cpp)
target_link_libraries(test_launcher PRIVATE airxonix_launcher Qt6::Test GTest::gtest)
target_compile_definitions(test_launcher PRIVATE AXY_GAME_PROGRAM="$<TARGET_FILE:airxonix-native>")
add_dependencies(test_launcher airxonix-native)
# Offscreen, no sound card, no desktop scaling. Every test uses its own temporary XDG directories.
set(launcher_environment "QT_QPA_PLATFORM=offscreen;SDL_AUDIO_DRIVER=dummy;LC_ALL=C.UTF-8;QT_ACCESSIBILITY=0")
gtest_discover_tests(test_launcher TEST_PREFIX launcher. PROPERTIES ENVIRONMENT "${launcher_environment}" TIMEOUT 60 DISCOVERY_MODE PRE_TEST)

# Renders every page and wizard state to PNG files; see the head of the file.
add_executable(launcher_capture capture.cpp)
target_link_libraries(launcher_capture PRIVATE airxonix_launcher Qt6::Test)
