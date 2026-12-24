# Parts of the platform on the C++ library, for the ports that have its files and threads, and for the tools.
find_package(Threads REQUIRED)
find_package(ZLIB REQUIRED)
add_library(t4r_common${T4R_SET} STATIC files.cpp png.cpp)
target_include_directories(t4r_common${T4R_SET} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(t4r_common${T4R_SET} PUBLIC t4r_disc${T4R_SET} Threads::Threads ZLIB::ZLIB)
