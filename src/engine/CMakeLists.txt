# The native engine: geometry, drawing, text, sound, keys, clock. No code or data of the original.
# Single precision must stay single precision: see numbers.h.
add_library(airxonix_engine STATIC
    canvas.cpp clock.cpp glint.cpp keys.cpp mesh.cpp numbers.cpp panel.cpp sound.cpp text.cpp textures.cpp vector.cpp)
target_compile_options(airxonix_engine PUBLIC -ffp-contract=off -fno-fast-math)
target_link_libraries(airxonix_engine PUBLIC axy_gfx)
