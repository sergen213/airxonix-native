add_executable(test_runtime test_runtime.cpp)
target_link_libraries(test_runtime PRIVATE axy_guest GTest::gtest_main)
gtest_discover_tests(test_runtime)
