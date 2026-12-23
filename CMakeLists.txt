cmake_minimum_required(VERSION 3.21)
project(t4r LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Shared low-level helpers (byte access, PS2 float semantics). The engine library (t4r_engine) and the game
# executable are added here when the engine skeleton lands (docs/PLAN-2026-12-02.md, J2).
add_library(t4r_base STATIC src/base/ee_float.cpp)
target_include_directories(t4r_base PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)

# Disc access: ISO9660, the boot ELF, the DATA.BIN archive (docs/formats/data_bin.md). Joins t4r_engine at J2.
add_library(t4r_disc STATIC src/disc/iso9660.cpp src/disc/elf.cpp src/disc/data_bin.cpp src/disc/lz.cpp src/disc/tim2.cpp src/disc/texpkt.cpp src/disc/gs_vram.cpp src/disc/maptk4.cpp src/disc/chrtk4.cpp src/disc/chrmesh.cpp src/disc/skeleton.cpp src/disc/motion.cpp src/disc/motiondec.cpp src/disc/disc.cpp)
target_link_libraries(t4r_disc PUBLIC t4r_base)

# The Graphics Synthesizer: GIF packets, local memory, the threaded rasteriser (docs/specs/gs_core.md).
find_package(Threads REQUIRED)
add_library(t4r_gs STATIC src/gs/vram.cpp src/gs/gs.cpp src/gs/vif.cpp src/gs/geometry.cpp)
set_source_files_properties(src/gs/geometry.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off;-frounding-math")
target_link_libraries(t4r_gs PUBLIC t4r_base Threads::Threads)

# SDK libm: the game's own math library routines (docs/specs/sdk_libm.md).
add_library(t4r_sdk STATIC src/sdk/atan2.cpp src/sdk/rand.cpp src/sdk/modf.cpp src/sdk/fmod.cpp src/sdk/trig.cpp src/sdk/acos.cpp src/sdk/asin.cpp src/sdk/sqrt.cpp src/sdk/vu0.cpp src/sdk/cvt.cpp)
target_link_libraries(t4r_sdk PUBLIC t4r_base)

# Fight core: the exact game logic, ported routine by routine (docs/REVERSE_ENGINEERING.md). Joins t4r_engine as routines land.
add_library(t4r_fight STATIC src/fight/moveset.cpp src/fight/damage.cpp src/fight/reaction.cpp src/fight/input.cpp src/fight/facing.cpp src/fight/hitbox.cpp src/fight/bones.cpp src/fight/hurtbox.cpp src/fight/hittest.cpp src/fight/demo.cpp src/fight/hitconfirm.cpp src/fight/fighters.cpp src/fight/pose.cpp src/fight/setup.cpp src/fight/speed.cpp src/fight/opponent.cpp src/fight/keyframe.cpp src/fight/follow.cpp src/fight/yaw.cpp src/fight/ai.cpp src/fight/requirements.cpp src/fight/transitions.cpp src/fight/stage.cpp src/fight/launch.cpp src/fight/view.cpp src/fight/move_setup.cpp src/fight/pickup.cpp src/fight/conditions.cpp src/fight/effects.cpp src/fight/round.cpp src/fight/round_actions.cpp src/fight/body.cpp src/fight/tracking.cpp src/fight/movement.cpp src/fight/skeleton.cpp src/fight/headaim.cpp src/fight/frame.cpp src/fight/body_pose.cpp src/fight/rig.cpp src/fight/moveset_setup.cpp src/fight/fighter_init.cpp src/fight/motion.cpp src/fight/contact.cpp src/fight/pose_drivers.cpp src/fight/push.cpp src/fight/skeleton_steps.cpp src/fight/chains.cpp src/fight/rig_frame.cpp src/fight/hud_fill.cpp src/fight/hud_text.cpp src/fight/front_push.cpp src/fight/select_draw.cpp src/fight/layout2d.cpp src/fight/printer.cpp src/fight/dispatch.cpp src/fight/dispatch_table.cpp src/fight/rig_builder.cpp src/fight/stage_fade.cpp src/fight/main_menu.cpp src/fight/select_input.cpp src/fight/options_menu.cpp src/fight/loader.cpp src/fight/front_setup.cpp src/fight/mode_switch.cpp src/fight/menu_setup.cpp src/fight/boot.cpp src/fight/front_hooks.cpp src/fight/mode_launch.cpp src/fight/ladders.cpp src/fight/match_setup.cpp src/fight/fight_load.cpp src/fight/vs_draw.cpp src/fight/story_scene.cpp src/fight/round_begin.cpp src/fight/rig_load.cpp src/fight/stage_load.cpp src/fight/round_start.cpp src/fight/fighter_pose.cpp src/fight/camera_shots.cpp src/fight/fight_reset.cpp src/fight/hit_sparks.cpp src/fight/replay.cpp src/fight/film_modes.cpp src/fight/effect_nodes.cpp src/fight/stage_scene.cpp src/fight/fight_moments.cpp src/fight/fight_end.cpp src/fight/ending.cpp src/fight/opening.cpp src/fight/records_screen.cpp src/fight/results_screen.cpp src/fight/results_draw.cpp src/fight/quick_select.cpp src/fight/quick_select_draw.cpp src/fight/force_target.cpp src/fight/force_camera.cpp src/fight/force_waves.cpp src/fight/force_setup.cpp src/fight/force_draw.cpp src/fight/force_results.cpp src/fight/main_loop.cpp src/fight/sound_frame.cpp src/fight/draw_list.cpp src/fight/draw_fighters.cpp src/fight/draw_nodes.cpp src/fight/draw_scene.cpp src/fight/draw_effects.cpp src/fight/draw_frame.cpp src/fight/cpu_ai.cpp src/fight/fighter_state.cpp src/fight/record_scan.cpp src/fight/replay_director.cpp src/fight/pause_control.cpp src/fight/pause_page.cpp src/fight/practice_menu.cpp src/fight/practice_page.cpp src/fight/practice_frame.cpp src/fight/training.cpp src/fight/options_draw.cpp src/fight/options_pages.cpp src/fight/records_page.cpp src/fight/theater.cpp src/fight/card.cpp src/fight/card_jobs.cpp src/fight/move_list.cpp src/fight/replay_progress_pump.cpp src/fight/fighter_sweep.cpp src/fight/round_loss_pause.cpp src/fight/status_flag_scan.cpp src/fight/record_slot_pump.cpp src/fight/juggle_wall_tick.cpp src/fight/dist_update.cpp src/fight/camera_focus.cpp src/fight/camera_focus_weight.cpp src/fight/camera_director.cpp src/fight/camera_height.cpp src/fight/camera_render.cpp src/fight/camera_record.cpp src/fight/camera_shot_helpers.cpp src/fight/camera_shot_select.cpp src/fight/camera_shot_record.cpp src/fight/camera_view.cpp)
target_link_libraries(t4r_fight PUBLIC t4r_base t4r_sdk t4r_disc)

# The IPU's IDEC (the front end's backdrop videos, menus.md §9.15) and the FMV player (J6.5).
# FMV pictures need FFmpeg (D14): an LGPL build, dynamically linked. Optional: without it movies are skipped.
add_library(t4r_save STATIC src/save/memory_card.cpp)
target_include_directories(t4r_save PUBLIC src)
target_link_libraries(t4r_save PUBLIC t4r_base)

add_library(t4r_video STATIC src/video/ipu_idec.cpp src/video/movie_stream.cpp src/video/fmv.cpp)
target_link_libraries(t4r_video PUBLIC t4r_base t4r_disc)
option(T4R_FFMPEG "Play the FMVs through FFmpeg" ON)
if(T4R_FFMPEG)
  find_package(PkgConfig)
  if(PkgConfig_FOUND)
    pkg_check_modules(FFMPEG IMPORTED_TARGET libavcodec libavutil libswscale)
  endif()
  if(FFMPEG_FOUND)
    target_link_libraries(t4r_video PRIVATE PkgConfig::FFMPEG)
    target_compile_definitions(t4r_video PRIVATE T4R_HAVE_FFMPEG)
  else()
    message(STATUS "FFmpeg not found: building without movie playback")
  endif()
endif()

# The sound chip and the I/O processor's sound driver (docs/specs/sound.md), platform-free: they give PCM.
add_library(t4r_audio STATIC src/audio/spu2.cpp src/audio/sound_driver.cpp)
target_link_libraries(t4r_audio PUBLIC t4r_base t4r_disc)

# Minimal PNG writer, shared by the engine (--shot) and t4tool (tex export).
find_package(ZLIB REQUIRED)
add_library(t4r_png STATIC src/app/png.cpp)
target_link_libraries(t4r_png PUBLIC t4r_base ZLIB::ZLIB)

# The native fight renderer (SDL_GPU pipelines, CPU-projected vertices). Built before the engine,
# which links it; t4r_fightshot uses it too.
include(src/render/render.cmake)

# The engine (plan J2): SDL3 window + loop, screen stack, asset browser, virtual pad, audio, VFS.
option(T4R_BUILD_ENGINE "Build the engine (t4r_engine and the t4r app)" ON)
if(T4R_BUILD_ENGINE)
  find_package(SDL3 CONFIG REQUIRED)
  add_library(t4r_engine STATIC
    src/vfs/vfs.cpp src/input/pad.cpp src/audio/audio.cpp src/audio/sound_system.cpp
    src/scene/fight_scene.cpp src/scene/tex_atlas.cpp src/scene/fight_char.cpp src/scene/text.cpp src/scene/hud.cpp src/scene/hud_lists.cpp src/scene/gs_sprites.cpp src/scene/canvas.cpp src/scene/backdrop.cpp src/scene/layout_raster.cpp src/scene/fight_state.cpp
    src/save/sysdata.cpp src/save/rankings.cpp src/save/cardfile.cpp
    src/app/framebuffer.cpp src/app/browser.cpp src/app/fight_screen.cpp src/app/text_screen.cpp src/app/game_picture.cpp src/app/select_screen.cpp src/app/mode_screen.cpp src/app/title_screen.cpp src/app/movie_screen.cpp src/render/gpu_painter.cpp src/app/engine.cpp)
  target_link_libraries(t4r_engine PUBLIC t4r_gs t4r_disc t4r_fight t4r_audio t4r_video t4r_save t4r_png t4r_render SDL3::SDL3)
  add_executable(t4r src/app/main.cpp)
  target_link_libraries(t4r PRIVATE t4r_engine)
endif()

# Developer tools: any tools/<name>/devtool.cmake (the differential harness today).
file(GLOB T4R_DEVTOOLS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tools/*/devtool.cmake)
foreach(t ${T4R_DEVTOOLS})
  include(${t})
endforeach()
