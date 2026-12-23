# Unit tests for core/disc. Disc-dependent tests read $T4R_DISC and skip without it.
# Included by the top-level CMakeLists.txt.
option(T4R_BUILD_DISC_TESTS "Build the core/disc unit tests" ON)
if(T4R_BUILD_DISC_TESTS)
  add_executable(t4r_disc_tests ${CMAKE_CURRENT_LIST_DIR}/disc_tests.cpp)
  target_link_libraries(t4r_disc_tests PRIVATE t4r_disc t4r_common)
endif()
