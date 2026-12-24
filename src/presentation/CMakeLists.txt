add_library(airxonix_presentation STATIC snapshot.cpp surfaces.cpp hud.cpp autopilot.cpp scene.cpp)
target_link_libraries(airxonix_presentation PUBLIC airxonix_game axy_gfx)
