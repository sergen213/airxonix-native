add_executable(axy_renderer_tests common_test.cpp texture_cache_test.cpp renderer_test.cpp)
target_include_directories(axy_renderer_tests PRIVATE ${CMAKE_SOURCE_DIR}/runtime/axy-runtime/renderer)
target_link_libraries(axy_renderer_tests PRIVATE axy_renderer axy_core GTest::gtest_main)
gtest_discover_tests(axy_renderer_tests TEST_PREFIX renderer. DISCOVERY_TIMEOUT 60 PROPERTIES RUN_SERIAL TRUE)
