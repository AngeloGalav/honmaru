# t4r_picture_diff: the game twice, side by side, with the picture's numbers exact and in ordinary floats (docs/dev/PICTURE_FLOATS.md).
if(UNIX)
  add_executable(t4r_picture_diff ${CMAKE_CURRENT_LIST_DIR}/main.cpp)
  target_link_libraries(t4r_picture_diff PRIVATE t4r_game_exact t4r_common_exact)
endif()
