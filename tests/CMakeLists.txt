find_package(GTest REQUIRED)
include(GoogleTest)
# Tests that need the user's game data GTEST_SKIP() when AXY_GAME_DIR is unset, so the public suite runs without it.
foreach(module core runtime gfx proton installer renderer formats game presentation game_runs app cross_game launcher editor)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${module}/CMakeLists.txt)
        add_subdirectory(${module})
    endif()
endforeach()
