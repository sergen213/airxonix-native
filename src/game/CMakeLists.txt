find_package(OpenSSL REQUIRED COMPONENTS Crypto)
# builds.cpp is free of guest code, so that tools and the launcher do not link the runtime.
add_library(airxonix_builds STATIC builds.cpp)
target_link_libraries(airxonix_builds PRIVATE OpenSSL::Crypto)
add_library(airxonix_game STATIC adapter.cpp state_hash.cpp level_install.cpp)
target_link_libraries(airxonix_game PUBLIC airxonix_builds axy_proton)

# levels.cpp is free of guest code as well, for the editor.
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/levels.cpp AND TARGET airxonix_formats)
    find_package(nlohmann_json 3 REQUIRED)
    find_package(LibArchive REQUIRED)
    add_library(airxonix_levels STATIC levels.cpp level_file.cpp)
    target_link_libraries(airxonix_levels PUBLIC airxonix_formats PRIVATE nlohmann_json::nlohmann_json LibArchive::LibArchive)
    target_sources(airxonix_game PRIVATE level_install.cpp)
    target_link_libraries(airxonix_game PUBLIC airxonix_levels)
endif()
