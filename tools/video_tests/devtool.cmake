# Tests of the films against the user's disc ($T4R_DISC; skipped without it), with the Linux port's decoder.
if(TARGET t4r_film)
  add_executable(t4r_video_tests ${CMAKE_CURRENT_LIST_DIR}/video_tests.cpp)
  target_link_libraries(t4r_video_tests PRIVATE t4r_film)
endif()
