# The game, whatever it runs on (docs/ARCHITECTURE.md): no window, graphics, sound or film library, no threads of its own, no files.
# tools/check_core.py keeps it so. A port links t4r_game and gives it a Platform (platform/platform.h).

# Byte access and the PS2's floats.
add_library(t4r_base STATIC base/ee_float.cpp base/ee_vec.cpp)
target_include_directories(t4r_base PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# The disc: ISO9660, the program, the DATA.BIN archive and its formats (docs/formats/data_bin.md).
add_library(t4r_disc STATIC
  disc/iso9660.cpp disc/elf.cpp disc/data_bin.cpp disc/lz.cpp disc/tim2.cpp disc/texpkt.cpp disc/gs_vram.cpp disc/maptk4.cpp disc/chrtk4.cpp
  disc/chrmesh.cpp disc/skeleton.cpp disc/motion.cpp disc/motiondec.cpp disc/disc.cpp)
target_link_libraries(t4r_disc PUBLIC t4r_base)

# The Graphics Synthesizer: GIF packets, local memory, the rasteriser (docs/specs/gs_core.md).
add_library(t4r_gs STATIC gs/vram.cpp gs/gs.cpp gs/vif.cpp gs/geometry.cpp gs/mesh.cpp gs/material.cpp)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^arm")
  # A 32-bit ARM's vector unit only rounds to nearest and has no denormals: GCC uses it for floats when told that this is fine. It is
  # for what is only drawn.
  set_source_files_properties(gs/geometry.cpp PROPERTIES COMPILE_OPTIONS "-funsafe-math-optimizations;-fsigned-zeros;-fno-math-errno")
else()
  set_source_files_properties(gs/geometry.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off;-frounding-math")
endif()
target_link_libraries(t4r_gs PUBLIC t4r_base)

# The game's own math library (docs/specs/sdk_libm.md).
add_library(t4r_sdk STATIC
  sdk/atan2.cpp sdk/rand.cpp sdk/modf.cpp sdk/fmod.cpp sdk/trig.cpp sdk/acos.cpp sdk/asin.cpp sdk/sqrt.cpp sdk/vu0.cpp sdk/cvt.cpp)
target_link_libraries(t4r_sdk PUBLIC t4r_base)

# The game's code, ported routine by routine (docs/REVERSE_ENGINEERING.md).
add_library(t4r_fight STATIC
  fight/moveset.cpp fight/damage.cpp fight/reaction.cpp fight/input.cpp fight/facing.cpp fight/hitbox.cpp fight/bones.cpp fight/hurtbox.cpp
  fight/hittest.cpp fight/demo.cpp fight/hitconfirm.cpp fight/fighters.cpp fight/pose.cpp fight/setup.cpp fight/speed.cpp fight/opponent.cpp
  fight/keyframe.cpp fight/follow.cpp fight/yaw.cpp fight/ai.cpp fight/requirements.cpp fight/transitions.cpp fight/stage.cpp fight/launch.cpp
  fight/view.cpp fight/move_setup.cpp fight/pickup.cpp fight/conditions.cpp fight/effects.cpp fight/round.cpp fight/round_actions.cpp fight/body.cpp
  fight/tracking.cpp fight/movement.cpp fight/skeleton.cpp fight/headaim.cpp fight/frame.cpp fight/body_pose.cpp fight/rig.cpp fight/moveset_setup.cpp
  fight/fighter_init.cpp fight/motion.cpp fight/contact.cpp fight/pose_drivers.cpp fight/push.cpp fight/skeleton_steps.cpp fight/chains.cpp
  fight/rig_frame.cpp fight/hud_fill.cpp fight/hud_text.cpp fight/front_push.cpp fight/select_draw.cpp fight/layout2d.cpp fight/printer.cpp
  fight/dispatch.cpp fight/dispatch_table.cpp fight/rig_builder.cpp fight/stage_fade.cpp fight/main_menu.cpp fight/select_input.cpp
  fight/options_menu.cpp fight/loader.cpp fight/front_setup.cpp fight/mode_switch.cpp fight/menu_setup.cpp fight/boot.cpp fight/front_hooks.cpp
  fight/mode_launch.cpp fight/ladders.cpp fight/match_setup.cpp fight/fight_load.cpp fight/vs_draw.cpp fight/story_scene.cpp fight/round_begin.cpp
  fight/rig_load.cpp fight/stage_load.cpp fight/round_start.cpp fight/fighter_pose.cpp fight/camera_shots.cpp fight/fight_reset.cpp fight/hit_sparks.cpp
  fight/replay.cpp fight/film_modes.cpp fight/effect_nodes.cpp fight/stage_scene.cpp fight/fight_moments.cpp fight/fight_end.cpp fight/film_captions.cpp fight/ending.cpp
  fight/opening.cpp fight/records_screen.cpp fight/results_screen.cpp fight/results_draw.cpp fight/quick_select.cpp fight/quick_select_draw.cpp
  fight/force_target.cpp fight/force_camera.cpp fight/force_waves.cpp fight/force_setup.cpp fight/force_draw.cpp fight/force_results.cpp
  fight/main_loop.cpp fight/sound_frame.cpp fight/draw_list.cpp fight/draw_pen.cpp fight/draw_fighters.cpp fight/draw_nodes.cpp fight/draw_scene.cpp fight/draw_effects.cpp
  fight/draw_frame.cpp fight/cpu_ai.cpp fight/fighter_state.cpp fight/record_scan.cpp fight/replay_director.cpp fight/pause_control.cpp
  fight/pause_page.cpp fight/practice_menu.cpp fight/practice_page.cpp fight/practice_frame.cpp fight/training.cpp fight/options_draw.cpp
  fight/options_pages.cpp fight/records_page.cpp fight/theater.cpp fight/card.cpp fight/card_jobs.cpp fight/move_list.cpp fight/replay_progress_pump.cpp
  fight/fighter_sweep.cpp fight/round_loss_pause.cpp fight/status_flag_scan.cpp fight/record_slot_pump.cpp fight/juggle_wall_tick.cpp
  fight/dist_update.cpp fight/camera_focus.cpp fight/camera_focus_weight.cpp fight/camera_director.cpp fight/camera_height.cpp fight/camera_render.cpp
  fight/camera_record.cpp fight/camera_shot_helpers.cpp fight/camera_shot_select.cpp fight/camera_shot_record.cpp fight/camera_view.cpp)
target_link_libraries(t4r_fight PUBLIC t4r_base t4r_sdk t4r_disc)

# The memory card, on the port's store, and the console's save files (docs/specs/saves.md).
add_library(t4r_save STATIC save/memory_card.cpp save/sysdata.cpp save/cardfile.cpp)
target_link_libraries(t4r_save PUBLIC t4r_base)

# The backdrop videos' decoder and the films' stream (menus.md §9.15, docs/formats/mpeg2_fmv.md).
add_library(t4r_video STATIC video/ipu_idec.cpp video/movie_stream.cpp)
target_link_libraries(t4r_video PUBLIC t4r_base t4r_disc)

# The sound chip and the I/O processor's sound driver (docs/specs/sound.md).
add_library(t4r_audio STATIC audio/spu2.cpp audio/sound_driver.cpp)
target_link_libraries(t4r_audio PUBLIC t4r_base t4r_disc)

# The game as a port sees it: its frames, its picture, its films, its sound.
add_library(t4r_game STATIC
  game/game.cpp game/outside.cpp game/disc_loads.cpp game/picture.cpp game/texts.cpp game/film.cpp game/sound.cpp game/port_menu.cpp game/save_words.cpp
  scene/text.cpp scene/menu_letters.cpp scene/hud_lists.cpp scene/gs_sprites.cpp scene/canvas.cpp scene/backdrop.cpp scene/layout_raster.cpp)
target_link_libraries(t4r_game PUBLIC t4r_gs t4r_disc t4r_fight t4r_audio t4r_video t4r_save)
