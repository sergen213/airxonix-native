add_library(axy_core STATIC log.cpp paths.cpp config.cpp atomic_file.cpp)
target_link_libraries(axy_core PUBLIC Threads::Threads)
