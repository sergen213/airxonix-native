# Without Qt; airxonix-native links these whether or not the launcher is built.
add_library(airxonix_media STATIC media.cpp)
target_link_libraries(airxonix_media PUBLIC axy_installer PRIVATE airxonix_data)
add_library(airxonix_profiles STATIC profiles.cpp level_groups.cpp)
target_link_libraries(airxonix_profiles PUBLIC axy_installer PRIVATE airxonix_formats airxonix_data)
add_library(airxonix_import_cli STATIC ../app/import_cli.cpp)
target_link_libraries(airxonix_import_cli PUBLIC airxonix_media airxonix_profiles airxonix_settings)

if(NOT AXY_BUILD_LAUNCHER)
    return()
endif()
find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Svg Concurrent LinguistTools)
set(CMAKE_AUTOMOC ON)

add_library(airxonix_launcher STATIC
    startup.cpp settings_store.cpp context.cpp diagnostics.cpp game_runner.cpp gamepad.cpp path_picker.cpp
    theme.cpp widgets.cpp controls.cpp import_wizard.cpp main_window.cpp
    play_page.cpp installation_page.cpp settings_pages.cpp input_page.cpp profiles_page.cpp tools_page.cpp diagnostics_page.cpp
    # listed for moc
    context.h settings_store.h game_runner.h gamepad.h import_wizard.h main_window.h path_picker.h)
target_link_libraries(airxonix_launcher PUBLIC airxonix_media airxonix_profiles airxonix_settings Qt6::Widgets Qt6::Svg Qt6::Concurrent SDL3::SDL3 axy_texture_cache)

file(GLOB launcher_art CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/art/*.svg)
qt_add_resources(airxonix_launcher launcher_art PREFIX /art BASE ${CMAKE_CURRENT_SOURCE_DIR}/art FILES ${launcher_art})
qt_add_resources(airxonix_launcher launcher_icon PREFIX /icon BASE ${CMAKE_CURRENT_SOURCE_DIR}/../../packaging/icon FILES ${CMAKE_CURRENT_SOURCE_DIR}/../../packaging/icon/airxonix-native.svg)
# After changing visible text: cmake --build <dir> --target update_translations
qt_add_translations(airxonix_launcher
    TS_FILES i18n/airxonix-launcher_de.ts i18n/airxonix-launcher_tr.ts
    PLURALS_TS_FILE i18n/airxonix-launcher_en.ts
    RESOURCE_PREFIX /i18n
    LUPDATE_OPTIONS -locations none -no-obsolete)

add_executable(airxonix-launcher main.cpp)
target_link_libraries(airxonix-launcher PRIVATE airxonix_launcher)
install(TARGETS airxonix-launcher RUNTIME DESTINATION bin)
