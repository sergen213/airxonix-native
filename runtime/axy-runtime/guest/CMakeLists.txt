add_library(axy_guest STATIC switch.S thread.cpp memory.cpp loader.cpp hook.cpp sync.cpp snapshot.cpp)
target_link_libraries(axy_guest PUBLIC axy_core)
# Guest transitions switch stacks, which a CET shadow stack would reject.
target_compile_options(axy_guest PRIVATE -fcf-protection=none)
