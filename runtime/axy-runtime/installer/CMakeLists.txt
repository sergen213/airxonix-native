find_package(LibArchive REQUIRED)
find_package(OpenSSL REQUIRED COMPONENTS Crypto)
find_package(nlohmann_json 3.9 REQUIRED)

add_library(axy_installer STATIC archive.cpp child.cpp detect.cpp import.cpp installation.cpp locate.cpp manifest.cpp setup.cpp util.cpp)
target_link_libraries(axy_installer PUBLIC axy_core PRIVATE LibArchive::LibArchive OpenSSL::Crypto nlohmann_json::nlohmann_json)
