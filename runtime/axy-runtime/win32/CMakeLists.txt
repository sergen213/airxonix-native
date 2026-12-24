add_library(axy_win32 STATIC kernel32.cpp files.cpp locale.cpp user32.cpp dialogs.cpp misc.cpp ddraw7.cpp dsound.cpp)
target_link_libraries(axy_win32 PUBLIC axy_guest axy_audio axy_gfx axy_core)
