# The Wu Shi Recomp launcher (docs/QOL.md, section 7), its own project: scripts\build.cmd builds it into
# PS2Recomp\out\build-launcher. It uses the libraries the game uses (raylib, Dear ImGui, rlImGui); the build passes the
# game build's copies (FETCHCONTENT_SOURCE_DIR_*) so nothing is downloaded twice.
cmake_minimum_required(VERSION 3.20)
project(WuShiLauncher CXX C RC)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
endif()

include(FetchContent)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BUILD_GAMES OFF CACHE BOOL "" FORCE)
FetchContent_Declare(raylib GIT_REPOSITORY https://github.com/raysan5/raylib.git GIT_TAG 5.5 GIT_SHALLOW TRUE)
FetchContent_Declare(imgui GIT_REPOSITORY https://github.com/ocornut/imgui.git GIT_TAG v1.92.7-docking GIT_SHALLOW TRUE)
FetchContent_Declare(rlimgui GIT_REPOSITORY https://github.com/raylib-extras/rlImGui.git GIT_TAG Raylib_5_5 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(raylib)
FetchContent_GetProperties(imgui)
if(NOT imgui_POPULATED)
    FetchContent_Populate(imgui)
endif()
FetchContent_GetProperties(rlimgui)
if(NOT rlimgui_POPULATED)
    FetchContent_Populate(rlimgui)
endif()

add_library(launcher_imgui STATIC
    "${imgui_SOURCE_DIR}/imgui.cpp" "${imgui_SOURCE_DIR}/imgui_draw.cpp" "${imgui_SOURCE_DIR}/imgui_tables.cpp"
    "${imgui_SOURCE_DIR}/imgui_widgets.cpp" "${rlimgui_SOURCE_DIR}/rlImGui.cpp")
target_include_directories(launcher_imgui PUBLIC "${imgui_SOURCE_DIR}" "${rlimgui_SOURCE_DIR}")
target_link_libraries(launcher_imgui PUBLIC raylib)

# the model, without a window: shared by the launcher and its tests
add_library(launcher_core STATIC src/iso9660.cpp src/launcher_core.cpp src/saves.cpp src/steam_shortcuts.cpp src/updates.cpp)
target_include_directories(launcher_core PUBLIC src "${CMAKE_CURRENT_SOURCE_DIR}/../src")

add_executable(WuShiLauncher WIN32 src/main.cpp src/win_dialogs.cpp src/steam_windows.cpp src/launcher.rc)
target_link_libraries(WuShiLauncher PRIVATE launcher_core launcher_imgui comdlg32 shell32 advapi32)
target_link_libraries(launcher_core PUBLIC winhttp)
if(MSVC)
    # a WIN32 program with main(): the C runtime's entry point
    target_link_options(WuShiLauncher PRIVATE /ENTRY:mainCRTStartup)
    target_compile_options(launcher_core PRIVATE /W4 /utf-8)
    target_compile_options(WuShiLauncher PRIVATE /W4 /utf-8)
endif()
set_source_files_properties(src/launcher.rc PROPERTIES OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../assets/icon.ico")

add_executable(launcher_tests tests/launcher_tests.cpp)
target_link_libraries(launcher_tests PRIVATE launcher_core)
if(MSVC)
    target_compile_options(launcher_tests PRIVATE /utf-8)
endif()

# the launcher's pictures and fonts beside it (a release folder takes the same files)
add_custom_command(TARGET WuShiLauncher POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:WuShiLauncher>/assets/fonts"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/../assets/logo-1024.png" "$<TARGET_FILE_DIR:WuShiLauncher>/assets/"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/../assets/fonts/Cinzel.ttf" "${CMAKE_CURRENT_SOURCE_DIR}/../assets/fonts/OFL.txt"
            "$<TARGET_FILE_DIR:WuShiLauncher>/assets/fonts/")
