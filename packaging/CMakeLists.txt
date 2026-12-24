# Desktop files, icon and licences. The programs have their own install rules.
#   cmake --install build/linux-release --prefix ~/.local
include(GNUInstallDirs)
install(FILES airxonix-native.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES io.github.sergen213.AirXonixNative.metainfo.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
if(TARGET airxonix-editor)
    install(FILES airxonix-editor.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES io.github.sergen213.AirXonixEditor.metainfo.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
endif()
install(FILES icon/airxonix-native.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES ${PROJECT_SOURCE_DIR}/LICENSE ${PROJECT_SOURCE_DIR}/THIRD_PARTY_NOTICES.md
    DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/airxonix-native)

if(AXY_BUILD_TESTS)
    find_package(Python3 COMPONENTS Interpreter)
    if(Python3_FOUND)
        foreach(name content_gate collect_sources repository_check)
            add_test(NAME packaging.${name} COMMAND Python3::Interpreter -B ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_${name}.py)
        endforeach()
    endif()
endif()
