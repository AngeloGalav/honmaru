# t4r_fightshot: renders one fight frame from an EE RAM capture to a PNG through SDL_GPU, for the
# J5 comparison against PCSX2 GS framebuffer captures (docs/specs/camera.md, docs/dev/PCSX2_CAPTURE.md).
# Included by the top-level CMakeLists.txt.
option(T4R_BUILD_FIGHTSHOT "Build the fight-shot comparison renderer" ON)
if(T4R_BUILD_FIGHTSHOT)
  find_package(SDL3 CONFIG REQUIRED)

  # The SPIR-V blob is generated at build time (never committed; see tools/shaders/gen.sh).
  set(FIGHT_SPV_H ${CMAKE_CURRENT_BINARY_DIR}/fight_spv.h)
  add_custom_command(
    OUTPUT ${FIGHT_SPV_H}
    COMMAND sh ${CMAKE_CURRENT_LIST_DIR}/../shaders/gen.sh ${FIGHT_SPV_H}
    DEPENDS ${CMAKE_CURRENT_LIST_DIR}/../shaders/fight.vert.glsl
            ${CMAKE_CURRENT_LIST_DIR}/../shaders/fight.frag.glsl
            ${CMAKE_CURRENT_LIST_DIR}/../shaders/gen.sh
    COMMENT "Generating fight_spv.h")
  add_custom_target(t4r_fight_spv DEPENDS ${FIGHT_SPV_H})

  add_executable(t4r_fightshot ${CMAKE_CURRENT_LIST_DIR}/main.cpp ${CMAKE_CURRENT_LIST_DIR}/chars.cpp
                 ${FIGHT_SPV_H})
  add_dependencies(t4r_fightshot t4r_fight_spv)
  target_include_directories(t4r_fightshot PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
  target_link_libraries(t4r_fightshot PRIVATE t4r_disc t4r_png SDL3::SDL3)
endif()
