# Parts of the platform on the C++ library, for the ports that have its files and threads, and for the tools.
find_package(Threads REQUIRED)
find_package(ZLIB REQUIRED)
add_library(t4r_common STATIC files.cpp png.cpp)
target_include_directories(t4r_common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(t4r_common PUBLIC t4r_disc Threads::Threads ZLIB::ZLIB)
