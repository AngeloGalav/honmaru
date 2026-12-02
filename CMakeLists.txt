cmake_minimum_required(VERSION 3.21)
project(t4r LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Shared low-level helpers (byte access, PS2 float semantics). The engine library (t4r_engine) and the game
# executable are added here when the engine skeleton lands (docs/PLAN-2026-12-02.md, J2).
add_library(t4r_base STATIC src/base/ee_float.cpp)
target_include_directories(t4r_base PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)

# Developer tools: any tools/<name>/devtool.cmake (the differential harness today).
file(GLOB T4R_DEVTOOLS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tools/*/devtool.cmake)
foreach(t ${T4R_DEVTOOLS})
  include(${t})
endforeach()
