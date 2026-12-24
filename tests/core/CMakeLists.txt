add_executable(axy_core_tests core_test.cpp)
target_link_libraries(axy_core_tests PRIVATE axy_core GTest::gtest_main)
gtest_discover_tests(axy_core_tests TEST_PREFIX core.)
