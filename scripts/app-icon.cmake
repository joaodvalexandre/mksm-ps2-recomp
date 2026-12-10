# The game's icon as the runner's resource GLFW_ICON (assets/icon.ico, written from the colour logo by
# tools/make_icon.py). GLFW's window class loads the resource of that name from the executable, so one resource gives
# the executable, its window and the taskbar the icon. scripts/build.ps1 includes this file as the last step of
# project(PS2Runtime ...) (CMAKE_PROJECT_PS2Runtime_INCLUDE, beside tools/vu1gen's hook) with MKSM_APP_ICON set; the
# deferred call runs at the end of ps2xRuntime/CMakeLists.txt, when ps2EntryRunner exists. A resource script is not
# a C++ source, so the runner's unity batches do not change.
include_guard(GLOBAL)

function(mksm_add_app_icon)
    if(NOT WIN32 OR NOT TARGET ps2EntryRunner OR NOT EXISTS "${MKSM_APP_ICON}")
        return()
    endif()
    set(rc "${CMAKE_CURRENT_BINARY_DIR}/mksm_app_icon.rc")
    file(TO_CMAKE_PATH "${MKSM_APP_ICON}" icon)
    file(CONFIGURE OUTPUT "${rc}" CONTENT "GLFW_ICON ICON \"${icon}\"\n" @ONLY)
    target_sources(ps2EntryRunner PRIVATE "${rc}")
    set_source_files_properties("${rc}" PROPERTIES OBJECT_DEPENDS "${MKSM_APP_ICON}")
endfunction()

cmake_language(DEFER CALL mksm_add_app_icon)
