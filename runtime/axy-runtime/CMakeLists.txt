# Shared runtime for AxySoft's Proton games. No target here may know a particular game.
foreach(module core gfx guest audio win32 proton installer renderer)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${module}/CMakeLists.txt)
        add_subdirectory(${module})
    endif()
endforeach()
