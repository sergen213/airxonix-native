add_library(axy_proton STATIC proton.cpp sound.cpp)
target_link_libraries(axy_proton PUBLIC axy_win32)
