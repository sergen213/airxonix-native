find_package(GTest REQUIRED)
include(GoogleTest)
# Tests that need the user's game data GTEST_SKIP() when AIRXONIX_GAME_DIR is unset, so the public suite runs without it.
foreach(module core runtime audio gfx proton installer renderer formats game presentation game_runs app original launcher editor)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${module}/CMakeLists.txt)
        add_subdirectory(${module})
    endif()
endforeach()
