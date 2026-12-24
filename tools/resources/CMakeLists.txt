find_package(nlohmann_json 3 REQUIRED)
add_executable(airxonix-resources main.cpp)
target_link_libraries(airxonix-resources PRIVATE airxonix_catalog nlohmann_json::nlohmann_json)
install(TARGETS airxonix-resources RUNTIME DESTINATION bin)
