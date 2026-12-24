# t4r_posecmp (J8.1): decodes the motion a fighter is playing in a capture with the engine's decoder and
# compares every body bone's local rotation with the one the game wrote (docs/PLAN-J8-fidelity.md J8.1).
# Included by the top-level CMakeLists.txt.
add_executable(t4r_posecmp ${CMAKE_CURRENT_LIST_DIR}/main.cpp)
target_link_libraries(t4r_posecmp PRIVATE t4r_disc_exact t4r_fight_exact)
