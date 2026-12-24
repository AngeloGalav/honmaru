# Developer-only differential test harness: runs isolated functions of the user's own SLUS_203.28 in an R5900
# interpreter to check the reimplementation. Never part of the shipped game. Included by the top-level CMakeLists.txt.
# Adapted from GT3 Revisited (MIT, see THIRD-PARTY-NOTICES.md).
option(T4R_BUILD_DIFFHARNESS "Build the developer differential test harness" ON)
file(GLOB T4R_DIFF_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_LIST_DIR}/*.cpp)
if(T4R_BUILD_DIFFHARNESS AND T4R_DIFF_SOURCES)
  add_executable(t4r_diffharness ${T4R_DIFF_SOURCES} ${CMAKE_SOURCE_DIR}/tools/gsreplay/vu1.cpp)
  target_include_directories(t4r_diffharness PRIVATE ${CMAKE_CURRENT_LIST_DIR} ${CMAKE_SOURCE_DIR}/tools/gsreplay)
  target_link_libraries(t4r_diffharness PRIVATE t4r_base_exact t4r_disc_exact t4r_fight_exact t4r_audio_exact t4r_gs_exact t4r_video_exact t4r_save_exact t4r_common_exact ${CMAKE_DL_LIBS}) # (dlopen: T4R_FLOAT_ORACLE)
endif()
