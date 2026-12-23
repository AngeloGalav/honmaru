# t4r_gsreplay: the display list of a save state through the engine's GS (docs/specs/gs_core.md §5).
add_executable(t4r_gsreplay ${CMAKE_CURRENT_LIST_DIR}/main.cpp ${CMAKE_CURRENT_LIST_DIR}/vu1.cpp)
target_link_libraries(t4r_gsreplay PRIVATE t4r_gs t4r_common)
