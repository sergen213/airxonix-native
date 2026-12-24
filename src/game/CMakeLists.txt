find_package(OpenSSL REQUIRED COMPONENTS Crypto)
find_package(nlohmann_json 3 REQUIRED)
find_package(LibArchive REQUIRED)
# Free of guest code, so that tools, launcher and editor do not link the runtime.
add_library(airxonix_builds STATIC builds.cpp)
target_link_libraries(airxonix_builds PRIVATE OpenSSL::Crypto)
add_library(airxonix_levels STATIC levels.cpp level_file.cpp)
target_link_libraries(airxonix_levels PUBLIC airxonix_formats PRIVATE nlohmann_json::nlohmann_json LibArchive::LibArchive)

add_library(airxonix_game STATIC adapter.cpp state_hash.cpp level_install.cpp)
target_link_libraries(airxonix_game PUBLIC airxonix_builds airxonix_levels axy_proton)
