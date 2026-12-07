# t4r_chars: renders the two skinned fighters of an EE RAM capture in the fight camera to a PNG (CPU
# rasteriser), for the J5 silhouette comparison against a save state's screenshot
# (docs/specs/character_render.md). The skinning module lives in tools/t4r_fightshot/chars.* so the
# SDL_GPU fight-shot renderer can use it too. Included by the top-level CMakeLists.txt.
option(T4R_BUILD_CHARS "Build the skinned-fighter renderer" ON)
if(T4R_BUILD_CHARS)
  add_executable(t4r_chars ${CMAKE_CURRENT_LIST_DIR}/main.cpp ${CMAKE_CURRENT_LIST_DIR}/../t4r_fightshot/chars.cpp)
  target_include_directories(t4r_chars PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../t4r_fightshot)
  target_link_libraries(t4r_chars PRIVATE t4r_disc t4r_png)
endif()
