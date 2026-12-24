# The user's own game in the real window, in a private desktop. Long runs: scripts/soak.sh.
add_executable(airxonix-display-check display_check.cpp)
target_link_libraries(airxonix-display-check PRIVATE airxonix_app)
foreach(run "latency;smooth;60;40" "latency;low-latency;60;40" "loads;20")
    string(REPLACE ";" "_" name "${run}")
    add_test(NAME stability.${name} COMMAND ${CMAKE_SOURCE_DIR}/scripts/gpu.sh ${CMAKE_SOURCE_DIR}/scripts/headless.sh --size 1280x800 -- $<TARGET_FILE:airxonix-display-check> ${run})
    set_tests_properties(stability.${name} PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600 LABELS "game;window;slow" RUN_SERIAL TRUE ENVIRONMENT "SDL_AUDIO_DRIVER=dummy")
endforeach()
# Missing, damaged and read-only configuration, save and cache directories.
add_test(NAME stability.files COMMAND ${CMAKE_SOURCE_DIR}/scripts/soak.sh --build ${CMAKE_BINARY_DIR} files)
set_tests_properties(stability.files PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600 LABELS "game;window;slow" RUN_SERIAL TRUE)
