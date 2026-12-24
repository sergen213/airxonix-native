add_library(axy_audio STATIC mixer.cpp)
target_link_libraries(axy_audio PUBLIC axy_core SDL3::SDL3)
