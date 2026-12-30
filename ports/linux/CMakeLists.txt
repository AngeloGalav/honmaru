# The PC port, for Linux and Windows: SDL3's window, pads and sound, its GPU library for the picture, FFmpeg for the films.
find_package(SDL3 CONFIG REQUIRED)

# The shaders' SPIR-V is made at build time and never committed: its words can match the program's and trip the code checker.
set(T4R_SPV_H ${CMAKE_CURRENT_BINARY_DIR}/gs_spv.h)
file(GLOB T4R_SHADERS CONFIGURE_DEPENDS shaders/*.glsl)
add_custom_command(OUTPUT ${T4R_SPV_H} COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/shaders/gen.sh ${T4R_SPV_H}
  DEPENDS ${T4R_SHADERS} ${CMAKE_CURRENT_SOURCE_DIR}/shaders/gen.sh COMMENT "Generating gs_spv.h")

# The films need FFmpeg (D14): an LGPL build, dynamically linked. Without it they are passed over.
add_library(t4r_film STATIC video/film_ffmpeg.cpp)
target_link_libraries(t4r_film PUBLIC t4r_video t4r_common)
option(T4R_FFMPEG "Play the films through FFmpeg" ON)
if(T4R_FFMPEG)
  find_package(PkgConfig)
  if(PkgConfig_FOUND)
    pkg_check_modules(FFMPEG IMPORTED_TARGET libavcodec libavutil libswscale)
  endif()
  if(FFMPEG_FOUND)
    target_link_libraries(t4r_film PRIVATE PkgConfig::FFMPEG)
    target_compile_definitions(t4r_film PRIVATE T4R_HAVE_FFMPEG)
  else()
    message(STATUS "FFmpeg not found: building without the films")
  endif()
endif()

add_executable(t4r main.cpp app.cpp aids.cpp audio/device.cpp audio/sound_out.cpp input/pad.cpp render/gpu_painter.cpp ${T4R_SPV_H})
target_include_directories(t4r PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(t4r PRIVATE t4r_game t4r_film t4r_common SDL3::SDL3)
if(WIN32)
  target_sources(t4r PRIVATE windows/t4r.rc)
  # No terminal window; GCC's own libraries inside; and as much stack as on Linux, for its threads too.
  target_link_options(t4r PRIVATE -mwindows -static -Wl,--stack,8388608)
endif()
