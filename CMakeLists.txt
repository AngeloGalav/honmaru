cmake_minimum_required(VERSION 3.21)
project(t4r LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Every program at the top of the build folder.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})

# core/ is the game; ports/<name>/ is what a machine gives it; tools/ is for developers (docs/ARCHITECTURE.md).
set(T4R_PORT linux CACHE STRING "The port to build: linux, or none for the core and its tests alone")
add_subdirectory(core)
add_subdirectory(ports/common)
if(NOT T4R_PORT STREQUAL "none")
  add_subdirectory(ports/${T4R_PORT})
endif()

# Developer tools: any tools/<name>/devtool.cmake (the differential harness and others).
file(GLOB T4R_DEVTOOLS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tools/*/devtool.cmake)
foreach(t ${T4R_DEVTOOLS})
  include(${t})
endforeach()
