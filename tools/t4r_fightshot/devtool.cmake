# t4r_fightshot: renders one fight frame from an EE RAM capture to a PNG through SDL_GPU, for the
# J5 comparison against PCSX2 GS framebuffer captures (docs/specs/camera.md, docs/dev/PCSX2_CAPTURE.md).
# The GPU passes themselves live in src/render/ (t4r_render); this tool is scene assembly from the dump.
# Included by the top-level CMakeLists.txt.
option(T4R_BUILD_FIGHTSHOT "Build the fight-shot comparison renderer" ON)
if(T4R_BUILD_FIGHTSHOT)
  add_executable(t4r_fightshot ${CMAKE_CURRENT_LIST_DIR}/main.cpp ${CMAKE_CURRENT_LIST_DIR}/chars.cpp)
  target_link_libraries(t4r_fightshot PRIVATE t4r_disc t4r_png t4r_render SDL3::SDL3)
endif()
