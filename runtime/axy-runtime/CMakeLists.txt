# Shared runtime for AxySoft's Proton games. No target here may know a particular game.
set(modules core gfx audio installer renderer)
# Runs an original Windows program inside a Linux process. Development only: the judge of a native game.
if(AXY_BUILD_REFERENCE)
    list(APPEND modules guest win32 proton)
endif()
foreach(module ${modules})
    add_subdirectory(${module})
endforeach()
