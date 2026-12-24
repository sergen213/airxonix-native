find_package(LibArchive REQUIRED)
add_executable(axy_installer_tests installer_test.cpp)
target_link_libraries(axy_installer_tests PRIVATE axy_installer LibArchive::LibArchive GTest::gtest_main)
target_compile_definitions(axy_installer_tests PRIVATE FAKE_INNOEXTRACT="${CMAKE_CURRENT_SOURCE_DIR}/fake_innoextract.sh")
gtest_discover_tests(axy_installer_tests TEST_PREFIX installer. PROPERTIES TIMEOUT 120)

# AirXonix's description, the command line and - with AXY_MEDIA_DIR=<directories with the user's archives, separated by ':'> -
# imports of the real media.
add_executable(airxonix_media_tests media_test.cpp)
target_link_libraries(airxonix_media_tests PRIVATE airxonix_import_cli airxonix_profiles airxonix_data GTest::gtest_main)
target_compile_definitions(airxonix_media_tests PRIVATE FAKE_INNOEXTRACT="${CMAKE_CURRENT_SOURCE_DIR}/fake_innoextract.sh"
    AIRXONIX_NATIVE="${CMAKE_BINARY_DIR}/src/app/airxonix-native") # built with everything else; without it that test is skipped
gtest_discover_tests(airxonix_media_tests TEST_PREFIX media. PROPERTIES TIMEOUT 300)
