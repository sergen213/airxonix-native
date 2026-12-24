# Extraction of the user's data and the native data file. Knows program.exe as a file only.
find_package(OpenSSL REQUIRED COMPONENTS Crypto)
add_library(airxonix_data STATIC extract.cpp game_data.cpp installed.cpp music_files.cpp text_places.cpp)
target_link_libraries(airxonix_data PUBLIC airxonix_engine airxonix_formats airxonix_builds PRIVATE axy_core OpenSSL::Crypto)
