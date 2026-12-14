cmake_minimum_required(VERSION 3.20)
project(RobotEyes VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

option(ROBOTEYES_BUILD_EMULATOR "Build the desktop emulator" ON)
option(ROBOTEYES_BUILD_TESTS "Build the test suite" ON)
set(ROBOTEYES_EMULATOR_BACKEND "AUTO" CACHE STRING "Emulator window backend: AUTO, SDL2 or WIN32")
set_property(CACHE ROBOTEYES_EMULATOR_BACKEND PROPERTY STRINGS AUTO SDL2 WIN32)

function(roboteyes_warnings target)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
    target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
  endif()
endfunction()

# ---------------------------------------------------------------------------
# Core: everything shared with the ESP32 firmware. No platform dependencies.
# ---------------------------------------------------------------------------
file(GLOB ROBOTEYES_CORE_SOURCES CONFIGURE_DEPENDS
  ${CMAKE_CURRENT_SOURCE_DIR}/src/common/*.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/eyes/*.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/behavior/*.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/input/*.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/system/*.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/screens/*.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/protocol/*.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/todo/*.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/sync/*.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/media/*.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/*.cpp)
add_library(robot_eyes_core STATIC ${ROBOTEYES_CORE_SOURCES})
target_include_directories(robot_eyes_core PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/include
  ${CMAKE_CURRENT_SOURCE_DIR}/src)
roboteyes_warnings(robot_eyes_core)

# ---------------------------------------------------------------------------
# Desktop platform: Desktop* implementations of the hardware interfaces,
# PNG writer. Independent of the window backend.
# ---------------------------------------------------------------------------
file(GLOB ROBOTEYES_DESKTOP_SOURCES CONFIGURE_DEPENDS
  ${CMAKE_CURRENT_SOURCE_DIR}/src/hardware/desktop/*.cpp)
add_library(robot_eyes_desktop STATIC ${ROBOTEYES_DESKTOP_SOURCES})
target_link_libraries(robot_eyes_desktop PUBLIC robot_eyes_core)
roboteyes_warnings(robot_eyes_desktop)

# ---------------------------------------------------------------------------
# Emulator
# ---------------------------------------------------------------------------
if(ROBOTEYES_BUILD_EMULATOR)
  set(_backend "")
  if(ROBOTEYES_EMULATOR_BACKEND STREQUAL "SDL2" OR ROBOTEYES_EMULATOR_BACKEND STREQUAL "AUTO")
    find_package(SDL2 CONFIG QUIET)
    if(SDL2_FOUND)
      set(_backend SDL2)
    elseif(ROBOTEYES_EMULATOR_BACKEND STREQUAL "SDL2")
      message(FATAL_ERROR "SDL2 requested but not found. Set SDL2_DIR or CMAKE_PREFIX_PATH.")
    endif()
  endif()
  if(_backend STREQUAL "" AND WIN32)
    set(_backend WIN32)
  endif()

  if(_backend STREQUAL "")
    message(WARNING "No emulator backend available (install SDL2). Emulator not built.")
  else()
    message(STATUS "RobotEyes emulator backend: ${_backend}")
    set(_emu_sources ${CMAKE_CURRENT_SOURCE_DIR}/emulator/main.cpp)
    if(_backend STREQUAL "SDL2")
      list(APPEND _emu_sources ${CMAKE_CURRENT_SOURCE_DIR}/emulator/SdlHostWindow.cpp)
    else()
      list(APPEND _emu_sources ${CMAKE_CURRENT_SOURCE_DIR}/emulator/Win32HostWindow.cpp)
    endif()
    add_executable(RobotEyesEmulator ${_emu_sources})
    target_link_libraries(RobotEyesEmulator PRIVATE robot_eyes_desktop)
    target_include_directories(RobotEyesEmulator PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/emulator)
    roboteyes_warnings(RobotEyesEmulator)
    if(_backend STREQUAL "SDL2")
      target_compile_definitions(RobotEyesEmulator PRIVATE ROBOTEYES_BACKEND_SDL2=1)
      target_link_libraries(RobotEyesEmulator PRIVATE SDL2::SDL2)
      if(WIN32)
        target_link_libraries(RobotEyesEmulator PRIVATE psapi)
        add_custom_command(TARGET RobotEyesEmulator POST_BUILD
          COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:SDL2::SDL2> $<TARGET_FILE_DIR:RobotEyesEmulator>)
      endif()
    else()
      target_compile_definitions(RobotEyesEmulator PRIVATE ROBOTEYES_BACKEND_WIN32=1)
      target_link_libraries(RobotEyesEmulator PRIVATE user32 gdi32 winmm psapi)
    endif()
  endif()
endif()

# ---------------------------------------------------------------------------
# Tests (no ROM, no hardware, no network)
# ---------------------------------------------------------------------------
if(ROBOTEYES_BUILD_TESTS)
  enable_testing()
  file(GLOB_RECURSE ROBOTEYES_TEST_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/test/*.cpp)
  add_executable(robot_eyes_tests ${ROBOTEYES_TEST_SOURCES})
  target_link_libraries(robot_eyes_tests PRIVATE robot_eyes_desktop)
  target_include_directories(robot_eyes_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/test)
  target_compile_definitions(robot_eyes_tests PRIVATE
    ROBOTEYES_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/test/rendering/golden"
    ROBOTEYES_OUTPUT_DIR="${CMAKE_CURRENT_BINARY_DIR}/test_output")
  roboteyes_warnings(robot_eyes_tests)

  add_test(NAME unit COMMAND robot_eyes_tests unit)
  add_test(NAME integration COMMAND robot_eyes_tests integration)
  add_test(NAME rendering COMMAND robot_eyes_tests rendering)
  add_test(NAME regression COMMAND robot_eyes_tests regression)
  set_tests_properties(regression PROPERTIES TIMEOUT 1800)
endif()
