# The native fight renderer (docs/ARCHITECTURE.md render/): SDL_GPU pipelines fed by CPU-projected
# vertices (src/render/fight_renderer.h). Used by t4r_fightshot today and by the engine's fight
# screen (J6). The SPIR-V blob is generated at build time (never committed; see tools/shaders/gen.sh -
# small SPIR-V words can coincidentally match program instruction words and trip the code checker).
find_package(SDL3 CONFIG REQUIRED)

set(T4R_FIGHT_SPV_H ${CMAKE_CURRENT_BINARY_DIR}/fight_spv.h)
add_custom_command(
  OUTPUT ${T4R_FIGHT_SPV_H}
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tools/shaders/gen.sh ${T4R_FIGHT_SPV_H}
  DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tools/shaders/fight.vert.glsl
          ${CMAKE_CURRENT_SOURCE_DIR}/tools/shaders/fight.frag.glsl
          ${CMAKE_CURRENT_SOURCE_DIR}/tools/shaders/gs.vert.glsl
          ${CMAKE_CURRENT_SOURCE_DIR}/tools/shaders/gs.frag.glsl
          ${CMAKE_CURRENT_SOURCE_DIR}/tools/shaders/show.vert.glsl
          ${CMAKE_CURRENT_SOURCE_DIR}/tools/shaders/show.frag.glsl
          ${CMAKE_CURRENT_SOURCE_DIR}/tools/shaders/gen.sh
  COMMENT "Generating fight_spv.h")
add_custom_target(t4r_fight_spv DEPENDS ${T4R_FIGHT_SPV_H})

add_library(t4r_render STATIC src/render/fight_renderer.cpp ${T4R_FIGHT_SPV_H})
add_dependencies(t4r_render t4r_fight_spv)
target_include_directories(t4r_render PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(t4r_render PUBLIC SDL3::SDL3)
