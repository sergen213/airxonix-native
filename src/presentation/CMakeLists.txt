add_library(airxonix_presentation STATIC snapshot.cpp surfaces.cpp hud.cpp motion.cpp backdrop.cpp counters.cpp ball_mesh.cpp field_mesh.cpp effects.cpp autopilot.cpp scene.cpp)
target_link_libraries(airxonix_presentation PUBLIC airxonix_game axy_gfx)
