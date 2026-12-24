find_package(OpenSSL REQUIRED COMPONENTS Crypto)
# The known editions of the program: told apart by their digest, and where each keeps what the reference edition keeps elsewhere.
add_library(airxonix_builds STATIC builds.cpp)
target_link_libraries(airxonix_builds PRIVATE OpenSSL::Crypto)
add_library(airxonix_formats STATIC pack.cpp pe.cpp saves.cpp)
target_link_libraries(airxonix_formats PUBLIC axy_core)
# What a whole installation contains.
add_library(airxonix_catalog STATIC catalog.cpp)
target_link_libraries(airxonix_catalog PUBLIC airxonix_formats airxonix_levels airxonix_builds)
