# Tests of the FMV path against the user's disc ($T4R_DISC; skipped without it). Included by CMakeLists.txt.
add_executable(t4r_video_tests ${CMAKE_CURRENT_LIST_DIR}/video_tests.cpp)
target_link_libraries(t4r_video_tests PRIVATE t4r_video t4r_disc)
