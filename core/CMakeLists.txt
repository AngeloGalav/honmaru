# The game, whatever it runs on (docs/ARCHITECTURE.md): no window, graphics, sound or film library, no threads of its own, no files.
# tools/check_core.py keeps it so. A port links t4r_game and gives it a Platform (platform/platform.h).

# T4R_EXACT: the game's floats bit for bit the PS2's, and slower (base/ee_float.h, docs/dev/GAME_FLOATS.md). T4R_SET: an ending for the
# libraries' names, for whoever wants them both ways.
option(T4R_EXACT "The PS2's floats to the last bit, for comparisons" OFF)

# Byte access and the PS2's floats.
add_library(t4r_base${T4R_SET} STATIC base/ee_float.cpp base/ee_vec.cpp)
target_include_directories(t4r_base${T4R_SET} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
if(T4R_EXACT)
  target_compile_definitions(t4r_base${T4R_SET} PUBLIC T4R_EXACT)
endif()

# The disc: ISO9660, the program, the DATA.BIN archive and its formats (docs/formats/data_bin.md).
add_library(t4r_disc${T4R_SET} STATIC
  disc/iso9660.cpp disc/elf.cpp disc/data_bin.cpp disc/lz.cpp disc/tim2.cpp disc/texpkt.cpp disc/gs_vram.cpp disc/maptk4.cpp disc/chrtk4.cpp
  disc/chrmesh.cpp disc/skeleton.cpp disc/motion.cpp disc/motiondec.cpp disc/disc.cpp)
target_link_libraries(t4r_disc${T4R_SET} PUBLIC t4r_base${T4R_SET})

# The Graphics Synthesizer: GIF packets, local memory, the rasteriser (docs/specs/gs_core.md).
add_library(t4r_gs${T4R_SET} STATIC gs/vram.cpp gs/gs.cpp gs/vif.cpp gs/geometry.cpp gs/mesh.cpp gs/material.cpp gs/solid.cpp gs/join.cpp gs/runs.cpp gs/sheet.cpp gs/pack.cpp gs/hides.cpp)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^arm")
  # A 32-bit ARM's vector unit only rounds to nearest and has no denormals: GCC uses it for floats when told that this is fine. It is
  # for what is only drawn.
  set_source_files_properties(gs/geometry.cpp PROPERTIES COMPILE_OPTIONS "-funsafe-math-optimizations;-fsigned-zeros;-fno-math-errno")
else()
  set_source_files_properties(gs/geometry.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off;-frounding-math")
endif()
target_link_libraries(t4r_gs${T4R_SET} PUBLIC t4r_base${T4R_SET})

# The game's own math library (docs/specs/sdk_libm.md).
add_library(t4r_sdk${T4R_SET} STATIC
  sdk/atan2.cpp sdk/rand.cpp sdk/modf.cpp sdk/fmod.cpp sdk/trig.cpp sdk/acos.cpp sdk/asin.cpp sdk/sqrt.cpp sdk/vu0.cpp sdk/cvt.cpp)
target_link_libraries(t4r_sdk${T4R_SET} PUBLIC t4r_base${T4R_SET})

# The game's code, ported routine by routine (docs/REVERSE_ENGINEERING.md).
add_library(t4r_fight${T4R_SET} STATIC
  fight/moveset.cpp fight/damage.cpp fight/reaction.cpp fight/input.cpp fight/facing.cpp fight/hitbox.cpp fight/bones.cpp fight/hurtbox.cpp
  fight/hittest.cpp fight/demo.cpp fight/hitconfirm.cpp fight/fighters.cpp fight/pose.cpp fight/setup.cpp fight/speed.cpp fight/opponent.cpp
  fight/keyframe.cpp fight/follow.cpp fight/yaw.cpp fight/ai.cpp fight/requirements.cpp fight/transitions.cpp fight/stage.cpp fight/launch.cpp
  fight/view.cpp fight/move_setup.cpp fight/pickup.cpp fight/conditions.cpp fight/effects.cpp fight/round.cpp fight/round_actions.cpp fight/body.cpp
  fight/tracking.cpp fight/movement.cpp fight/skeleton.cpp fight/headaim.cpp fight/frame.cpp fight/body_pose.cpp fight/rig.cpp fight/moveset_setup.cpp
  fight/fighter_init.cpp fight/motion.cpp fight/contact.cpp fight/pose_drivers.cpp fight/push.cpp fight/skeleton_steps.cpp fight/chains.cpp
  fight/rig_frame.cpp platform/side.cpp fight/second_motion.cpp fight/second_pose.cpp fight/hud_fill.cpp fight/hud_text.cpp fight/front_push.cpp fight/select_draw.cpp fight/layout2d.cpp fight/printer.cpp
  fight/dispatch.cpp fight/direct.cpp fight/dispatch_table.cpp fight/rig_builder.cpp fight/stage_fade.cpp fight/stage_walk.cpp fight/main_menu.cpp fight/select_input.cpp
  fight/options_menu.cpp fight/loader.cpp fight/front_setup.cpp fight/mode_switch.cpp fight/menu_setup.cpp fight/boot.cpp fight/front_hooks.cpp
  fight/mode_launch.cpp fight/ladders.cpp fight/match_setup.cpp fight/fight_load.cpp fight/vs_draw.cpp fight/story_scene.cpp fight/round_begin.cpp
  fight/rig_load.cpp fight/stage_load.cpp fight/round_start.cpp fight/fighter_pose.cpp fight/camera_shots.cpp fight/fight_reset.cpp fight/hit_sparks.cpp
  fight/replay.cpp fight/film_modes.cpp fight/effect_nodes.cpp fight/stage_scene.cpp fight/fight_moments.cpp fight/fight_end.cpp fight/film_captions.cpp fight/ending.cpp
  fight/opening.cpp fight/records_screen.cpp fight/results_screen.cpp fight/results_draw.cpp fight/quick_select.cpp fight/quick_select_draw.cpp
  fight/force_target.cpp fight/force_camera.cpp fight/force_waves.cpp fight/force_setup.cpp fight/force_draw.cpp fight/force_results.cpp
  fight/main_loop.cpp fight/sound_frame.cpp fight/draw_list.cpp fight/draw_pen.cpp fight/draw_fighters.cpp fight/draw_nodes.cpp fight/draw_prepare.cpp fight/draw_scene.cpp fight/draw_effects.cpp
  fight/draw_frame.cpp fight/cpu_ai.cpp fight/fighter_state.cpp fight/record_scan.cpp fight/replay_director.cpp fight/pause_control.cpp
  fight/pause_page.cpp fight/practice_menu.cpp fight/practice_page.cpp fight/practice_frame.cpp fight/training.cpp fight/options_draw.cpp
  fight/options_pages.cpp fight/records_page.cpp fight/theater.cpp fight/card.cpp fight/card_jobs.cpp fight/move_list.cpp fight/replay_progress_pump.cpp
  fight/fighter_sweep.cpp fight/round_loss_pause.cpp fight/status_flag_scan.cpp fight/record_slot_pump.cpp fight/juggle_wall_tick.cpp
  fight/dist_update.cpp fight/camera_focus.cpp fight/camera_focus_weight.cpp fight/camera_director.cpp fight/camera_height.cpp fight/camera_render.cpp
  fight/camera_record.cpp fight/camera_shot_helpers.cpp fight/camera_shot_select.cpp fight/camera_shot_record.cpp fight/camera_view.cpp)
target_link_libraries(t4r_fight${T4R_SET} PUBLIC t4r_base${T4R_SET} t4r_sdk${T4R_SET} t4r_disc${T4R_SET})

# The memory card, on the port's store, and the console's save files (docs/specs/saves.md).
add_library(t4r_save${T4R_SET} STATIC save/memory_card.cpp save/sysdata.cpp save/cardfile.cpp)
target_link_libraries(t4r_save${T4R_SET} PUBLIC t4r_base${T4R_SET})

# The backdrop videos' decoder and the films' stream (menus.md §9.15, docs/formats/mpeg2_fmv.md).
add_library(t4r_video${T4R_SET} STATIC video/ipu_idec.cpp video/movie_stream.cpp)
target_link_libraries(t4r_video${T4R_SET} PUBLIC t4r_base${T4R_SET} t4r_disc${T4R_SET})

# The sound chip and the I/O processor's sound driver (docs/specs/sound.md).
add_library(t4r_audio${T4R_SET} STATIC audio/spu2.cpp audio/sound_driver.cpp)
target_link_libraries(t4r_audio${T4R_SET} PUBLIC t4r_base${T4R_SET} t4r_disc${T4R_SET})

# The game as a port sees it: its frames, its picture, its films, its sound.
add_library(t4r_game${T4R_SET} STATIC
  game/game.cpp game/outside.cpp game/disc_loads.cpp game/picture.cpp game/texts.cpp game/film.cpp game/sound.cpp game/port_menu.cpp game/save_words.cpp
  scene/text.cpp scene/menu_letters.cpp scene/hud_lists.cpp scene/gs_sprites.cpp scene/canvas.cpp scene/backdrop.cpp scene/layout_raster.cpp)
target_link_libraries(t4r_game${T4R_SET} PUBLIC t4r_gs${T4R_SET} t4r_disc${T4R_SET} t4r_fight${T4R_SET} t4r_audio${T4R_SET} t4r_video${T4R_SET} t4r_save${T4R_SET})

# What does the game's sums: they are chopped (base/rounding.h), one operation at a time.
if(NOT MSVC)
  foreach(lib base sdk fight game)
    target_compile_options(t4r_${lib}${T4R_SET} PRIVATE -frounding-math -ffp-contract=off)
  endforeach()
endif()

# On a 32-bit ARM the fight's files whose routines run once or twice a frame call one copy of the PS2's sum and product (base/ee_float.h):
# all but those below, which are busy with them.
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^arm")
  get_target_property(far t4r_fight${T4R_SET} SOURCES)
  list(REMOVE_ITEM far fight/rig_builder.cpp fight/second_pose.cpp fight/rig.cpp fight/direct.cpp fight/yaw.cpp fight/stage.cpp fight/hurtbox.cpp
    fight/cpu_ai.cpp fight/draw_effects.cpp fight/draw_nodes.cpp fight/draw_scene.cpp fight/chains.cpp fight/facing.cpp fight/keyframe.cpp fight/view.cpp fight/effect_nodes.cpp)
  set_property(SOURCE ${far} APPEND PROPERTY COMPILE_DEFINITIONS T4R_EE_FAR)
  # The game's memory without a look at its end at each read and write (base/bytes.h).
  option(T4R_CHECK_ADDRESSES "Look at every address of the game's memory, on a 32-bit ARM too" OFF)
  if(NOT T4R_EXACT AND NOT T4R_CHECK_ADDRESSES)
    target_compile_definitions(t4r_fight${T4R_SET} PRIVATE T4R_TRUST_ADDRESSES)
    target_compile_definitions(t4r_sdk${T4R_SET} PRIVATE T4R_TRUST_ADDRESSES)
  endif()
endif()
