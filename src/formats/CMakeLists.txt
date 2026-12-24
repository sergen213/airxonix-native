add_library(airxonix_formats STATIC pack.cpp pe.cpp saves.cpp)
target_link_libraries(airxonix_formats PUBLIC axy_core)
# What a whole installation contains; needs the level records, whose library is defined in src/game.
if(EXISTS ${CMAKE_SOURCE_DIR}/src/game/levels.cpp)
    add_library(airxonix_catalog STATIC catalog.cpp)
    target_link_libraries(airxonix_catalog PUBLIC airxonix_formats airxonix_levels)
endif()
