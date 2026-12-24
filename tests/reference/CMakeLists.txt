# The native game beside the user's own copy of the original; skipped without one, see tests/original/builds_under_test.h.
if(NOT TARGET airxonix_reference)
    return()
endif()
add_executable(test_reference_prologue test_prologue.cpp)
target_link_libraries(test_reference_prologue PRIVATE airxonix_reference GTest::gtest_main)
gtest_discover_tests(test_reference_prologue TEST_PREFIX reference. DISCOVERY_TIMEOUT 30)

add_executable(test_reference_programs test_programs.cpp)
target_link_libraries(test_reference_programs PRIVATE airxonix_builds axy_core GTest::gtest_main)
target_include_directories(test_reference_programs PRIVATE ${CMAKE_SOURCE_DIR}/tests)
target_compile_definitions(test_reference_programs PRIVATE SHADOW_PROGRAM="$<TARGET_FILE:airxonix-shadow>" LOCKSTEP_PROGRAM="$<TARGET_FILE:airxonix-lockstep>")
add_dependencies(test_reference_programs airxonix-shadow airxonix-lockstep)
gtest_discover_tests(test_reference_programs TEST_PREFIX reference. PROPERTIES ENVIRONMENT "SDL_AUDIO_DRIVER=dummy" LABELS game TIMEOUT 900 DISCOVERY_TIMEOUT 30)
