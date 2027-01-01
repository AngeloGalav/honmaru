cmake_minimum_required(VERSION 3.21)
project(t4r VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Every program at the top of the build folder.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})

# core/ is the game; ports/<name>/ is what a machine gives it; tools/ is for developers (docs/ARCHITECTURE.md).
set(T4R_PORT linux CACHE STRING "The port to build: linux, windows (docker/windows.sh), or none for the core and its tests alone")
if(T4R_PORT STREQUAL "windows")
  # One game in the program: MinGW looks a thread's own variables up with a call at each use (base/bytes.h).
  add_compile_definitions(T4R_ONE_GAME NOMINMAX WIN32_LEAN_AND_MEAN)
  set(ZLIB_USE_STATIC_LIBS ON) # inside the program
endif()
add_subdirectory(core)
add_subdirectory(ports/common)
if(NOT T4R_PORT STREQUAL "none")
  add_subdirectory(ports/linux) # the PC's, on Windows too
endif()

# The core once more with the PS2's floats to the last bit, for the tools that compare with the original.
set(T4R_GAME_EXACT ${T4R_EXACT})
set(T4R_EXACT ON)
set(T4R_SET _exact)
add_subdirectory(core core_exact EXCLUDE_FROM_ALL)
add_subdirectory(ports/common common_exact EXCLUDE_FROM_ALL)
set(T4R_EXACT ${T4R_GAME_EXACT})
unset(T4R_SET)

# Developer tools: any tools/<name>/devtool.cmake (the differential harness and others).
if(NOT T4R_PORT STREQUAL "windows")
file(GLOB T4R_DEVTOOLS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tools/*/devtool.cmake)
foreach(t ${T4R_DEVTOOLS})
  include(${t})
endforeach()
endif()
