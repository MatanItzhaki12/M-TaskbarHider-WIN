cmake_minimum_required(VERSION 3.20)

project(MTaskbarHider
    VERSION 1.0.0
    DESCRIPTION "Hide or auto-hide the Windows taskbar on selected monitors"
    LANGUAGES CXX RC)

if(NOT WIN32)
    message(FATAL_ERROR "M-TaskbarHider is a Windows-only application.")
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Static runtime: a single self-contained .exe with no redistributables.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# The single source of truth for the version is project(VERSION) above.
# CI builds pass -DAPP_VERSION_SUFFIX=+<commit> to mark non-release builds.
set(APP_VERSION_SUFFIX "" CACHE STRING "Text appended to the displayed version, e.g. +abc1234")
set(APP_VERSION_FULL "${PROJECT_VERSION}${APP_VERSION_SUFFIX}")
message(STATUS "M-TaskbarHider version: ${APP_VERSION_FULL}")

configure_file(res/version.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/version.h @ONLY)

add_executable(MTaskbarHider WIN32
    src/main.cpp
    src/Application.cpp
    src/Config.cpp
    src/IdentifyOverlay.cpp
    src/Monitors.cpp
    src/SettingsDialog.cpp
    src/Startup.cpp
    src/TaskbarEngine.cpp
    src/TrayIcon.cpp
    src/Updater.cpp
    src/Watchdog.cpp
    res/app.rc)

set_target_properties(MTaskbarHider PROPERTIES OUTPUT_NAME "M-TaskbarHider")

target_include_directories(MTaskbarHider PRIVATE
    src
    res
    ${CMAKE_CURRENT_BINARY_DIR}/generated)

target_compile_definitions(MTaskbarHider PRIVATE
    UNICODE _UNICODE
    WIN32_LEAN_AND_MEAN NOMINMAX
    WINVER=0x0A00 _WIN32_WINNT=0x0A00)

target_link_libraries(MTaskbarHider PRIVATE
    user32 gdi32 shell32 comctl32 advapi32 ole32 uxtheme winhttp bcrypt)

if(MSVC)
    target_compile_options(MTaskbarHider PRIVATE /W4 /permissive- /utf-8 /EHsc)
    # The manifest is embedded through res/app.rc.
    target_link_options(MTaskbarHider PRIVATE /MANIFEST:NO)
else()
    target_compile_options(MTaskbarHider PRIVATE -Wall -Wextra -municode)
    target_link_options(MTaskbarHider PRIVATE -municode -static -s)
    if(CMAKE_BUILD_TYPE STREQUAL "Release")
        target_compile_options(MTaskbarHider PRIVATE -Os)
    endif()

    # MinGW-w64 GCC silently links its own default-manifest.o, which collides
    # with the manifest embedded by res/app.rc. Shadow it with an empty object
    # placed in a directory the driver searches first (-B).
    set(NO_MANIFEST_DIR ${CMAKE_CURRENT_BINARY_DIR}/no-default-manifest)
    file(MAKE_DIRECTORY ${NO_MANIFEST_DIR})
    file(WRITE ${NO_MANIFEST_DIR}/empty.cpp "")
    execute_process(
        COMMAND ${CMAKE_CXX_COMPILER} -c empty.cpp -o default-manifest.o
        WORKING_DIRECTORY ${NO_MANIFEST_DIR}
        RESULT_VARIABLE NO_MANIFEST_RESULT)
    if(NOT NO_MANIFEST_RESULT EQUAL 0)
        message(FATAL_ERROR "Could not create the empty default-manifest.o")
    endif()
    target_link_options(MTaskbarHider PRIVATE -B${NO_MANIFEST_DIR}/)
endif()

# ---------------------------------------------------------------------------
# Unit tests (console program, run with ctest). Network tests against the real
# GitHub releases only run when MTH_NETWORK_TESTS=1.
# ---------------------------------------------------------------------------
option(MTH_BUILD_TESTS "Build the unit tests" ON)
if(MTH_BUILD_TESTS)
    enable_testing()
    add_executable(MTaskbarHiderTests
        tests/UnitTests.cpp
        src/Startup.cpp
        src/Updater.cpp)
    target_include_directories(MTaskbarHiderTests PRIVATE src ${CMAKE_CURRENT_BINARY_DIR}/generated)
    target_compile_definitions(MTaskbarHiderTests PRIVATE
        UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX WINVER=0x0A00 _WIN32_WINNT=0x0A00)
    target_link_libraries(MTaskbarHiderTests PRIVATE shell32 advapi32 ole32 winhttp bcrypt)
    if(MSVC)
        target_compile_options(MTaskbarHiderTests PRIVATE /W4 /utf-8 /EHsc)
    else()
        target_compile_options(MTaskbarHiderTests PRIVATE -Wall -Wextra -municode)
        target_link_options(MTaskbarHiderTests PRIVATE -municode -static)
    endif()
    add_test(NAME unit COMMAND MTaskbarHiderTests)
endif()
