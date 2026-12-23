# t4tool: the disc developer tool (info / ls / extract). Reads the user's image; never ships with the game.
# Included by the top-level CMakeLists.txt.
option(T4R_BUILD_T4TOOL "Build the disc developer tool t4tool" ON)
if(T4R_BUILD_T4TOOL)
  add_executable(t4tool ${CMAKE_CURRENT_LIST_DIR}/main.cpp ${CMAKE_CURRENT_LIST_DIR}/sha256.cpp)
  target_include_directories(t4tool PRIVATE ${CMAKE_CURRENT_LIST_DIR})
  target_link_libraries(t4tool PRIVATE t4r_disc t4r_common)
endif()
