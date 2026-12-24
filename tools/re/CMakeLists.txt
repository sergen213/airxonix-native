if(NOT AXY_BUILD_REFERENCE)
    return()
endif()
# Plays a recorded reference run on the native runtime; the recorder itself is a Windows program, see scripts/reference.sh.
add_executable(airxonix-reference-replay reference_replay.cpp)
target_link_libraries(airxonix-reference-replay PRIVATE airxonix_game axy_gfx)
