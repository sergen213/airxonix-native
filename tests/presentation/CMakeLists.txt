add_executable(test_presentation test_presentation.cpp test_scenery.cpp)
target_link_libraries(test_presentation PRIVATE airxonix_presentation GTest::gtest_main)
gtest_discover_tests(test_presentation PROPERTIES RESOURCE_LOCK graphics) # drivers refuse devices when too many are made at once
if(TARGET airxonix-native) # plays the user's game with and without the scenery; skipped without AXY_GAME_DIR
    target_compile_definitions(test_presentation PRIVATE AXY_NATIVE_PROGRAM="$<TARGET_FILE:airxonix-native>")
    add_dependencies(test_presentation airxonix-native)
endif()
