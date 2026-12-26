cmake_minimum_required(VERSION 3.20)

project(NeuralAmpModelerTests LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(PROJECT_DIR "${CMAKE_CURRENT_LIST_DIR}/..")
set(REPO_ROOT "${PROJECT_DIR}/..")

add_executable(NeuralAmpModeler-Tests
  test_main.cpp
  test_build_script_guards.cpp
  test_nam_rigs.cpp
  test_process_io.cpp
  test_volum_chunk_version.cpp
  test_volum_paths.cpp
  test_volum_http_get_linux.cpp
  test_volum_settings_atomic_write.cpp
  test_volum_machine_settings_writer.cpp
  test_volum_update_check.cpp
  test_volum_user_settings_io.cpp
  test_volum_ui_regressions.cpp
  test_volum_atlas_map.cpp
  test_volum_atlas_custom.cpp
  test_volum_signal_line.cpp
  test_volum_ui_sync_plan.cpp
  test_volum_host_restore_gate.cpp
  test_volum_upgrade_migration.cpp
  test_volum_input_calibration.cpp
  test_volum_diag_log.cpp
  test_volum_latency_report.cpp
  test_volum_amp_list_scroll.cpp
  test_volum_dual_amp_input.cpp
  test_volum_amp_catalog.cpp
  test_volum_art_anim.cpp
  test_delay_reverb_dsp.cpp
  test_reverb_diffusion.cpp
  test_reverb_stereo_input.cpp
  test_volum_pre_effects.cpp
  test_golden_dsp.cpp
  test_golden_rigs.cpp
  test_golden_presets.cpp
  test_volum_golden_render.cpp
  test_keyboard_steps.cpp
  test_eparam_order.cpp
  test_tuner_dsp.cpp
  test_volum_tuner_burst.cpp
  test_metronome_dsp.cpp
  test_tone_stack.cpp
  test_volum_filter_core.cpp
  test_volum_pre_pedal_captures.cpp
  test_volum_custom_content.cpp
  test_volum_content_store.cpp
  test_volum_content_crud_edge.cpp
  test_volum_rig_repair.cpp
  test_volum_pack.cpp
  test_volum_pack_machine_settings.cpp
  test_volum_ir_shaping.cpp
  test_volum_processing_plan.cpp
  test_volum_dsp_cache_params.cpp
  test_volum_dsp_staging.cpp
  test_volum_reset_exclusion.cpp
  test_volum_rt_alloc.cpp
  test_volum_output_mode.cpp
  test_volum_master_safety.cpp
  test_volum_master_volume.cpp
  test_volum_chunk_codec.cpp
  test_volum_state_roundtrip.cpp
  test_volum_pitch.cpp
  test_volum_pitch_artifacts.cpp
  test_volum_pitch_high_notes.cpp
  test_volum_pitch_burst.cpp
  test_volum_realtime_budget.cpp
  test_volum_nam_exact.cpp
  test_volum_nam_idle_skip.cpp
  test_volum_resampling_nam.cpp
  test_volum_self_capture_format.cpp
  test_volum_tremolo.cpp
  test_volum_chorus.cpp
  test_volum_ir_file_guard.cpp
  test_volum_import_naming.cpp
  test_volum_pre_post_lock.cpp
  test_volum_name_dialog.cpp
  test_volum_nan_guard.cpp
  test_volum_bypass_identity.cpp
  test_volum_level_mute.cpp
  test_volum_knob_wheel.cpp
  test_iplug_app_vector_accumulator.cpp
  test_iplug_app_shutdown.cpp
  test_iplug_app_host_policy.cpp
  test_iplug_linux_runloop.cpp
  test_iplug_app_linux_policy.cpp
  test_iplug_linux_dialogs.cpp
  test_volum_preset_bar.cpp
  test_volum_factory_presets.cpp
  test_volum_play.cpp
  test_volum_play_prefill.cpp
  test_volum_uat_layout.cpp
  test_volum_modal_input.cpp
  test_volum_chunk_safe_read.cpp
  test_volum_overlay_action_codes.cpp
  test_volum_numeric_entry.cpp
  test_volum_window_fit.cpp
  test_volum_cab_step.cpp
  test_volum_wav_downmix.cpp
  test_volum_write_debounce.cpp
  test_volum_loopback_detect.cpp
  test_volum_midi_decoder.cpp
  test_volum_vst3_midi_params.cpp
  test_volum_midi_handoff.cpp
  test_volum_midi_footswitch.cpp
  test_volum_meter_sender.cpp
  test_volum_meter_dirty.cpp
  test_volum_loader_prefetch.cpp
  test_volum_shared_dsp_cache.cpp
  test_volum_text_fit.cpp
  test_volum_tuner_overlay.cpp
  test_volum_win_chrome.cpp
  "${REPO_ROOT}/AudioDSPTools/dsp/dsp.cpp"
  "${REPO_ROOT}/AudioDSPTools/dsp/Delay.cpp"
  "${REPO_ROOT}/AudioDSPTools/dsp/ImpulseResponse.cpp"
  "${REPO_ROOT}/AudioDSPTools/dsp/Reverb.cpp"
  "${REPO_ROOT}/AudioDSPTools/dsp/NoiseGate.cpp"
  "${REPO_ROOT}/AudioDSPTools/dsp/RecursiveLinearFilter.cpp"
  "${REPO_ROOT}/AudioDSPTools/dsp/wav.cpp"
  "${REPO_ROOT}/NeuralAmpModelerCore/NAM/activations.cpp"
  "${REPO_ROOT}/NeuralAmpModelerCore/NAM/convnet.cpp"
  "${REPO_ROOT}/NeuralAmpModelerCore/NAM/conv1d.cpp"
  "${REPO_ROOT}/NeuralAmpModelerCore/NAM/container.cpp"
  "${REPO_ROOT}/NeuralAmpModelerCore/NAM/dsp.cpp"
  "${REPO_ROOT}/NeuralAmpModelerCore/NAM/get_dsp.cpp"
  "${REPO_ROOT}/NeuralAmpModelerCore/NAM/lstm.cpp"
  "${REPO_ROOT}/NeuralAmpModelerCore/NAM/ring_buffer.cpp"
  "${REPO_ROOT}/NeuralAmpModelerCore/NAM/wavenet/a2_fast.cpp"
  "${REPO_ROOT}/NeuralAmpModelerCore/NAM/wavenet/model.cpp"
  "${REPO_ROOT}/NeuralAmpModelerCore/NAM/wavenet/slimmable.cpp"
  "${PROJECT_DIR}/ToneStack.cpp"
)

target_include_directories(NeuralAmpModeler-Tests PRIVATE
  "${PROJECT_DIR}"
  "${CMAKE_CURRENT_LIST_DIR}/third_party"
  "${PROJECT_DIR}/third_party/signalsmith"
  "${REPO_ROOT}/eigen"
  "${REPO_ROOT}/NeuralAmpModelerCore/NAM"
  "${REPO_ROOT}/iPlug2/IPlug/APP"
  "${REPO_ROOT}/iPlug2/WDL"
  "${REPO_ROOT}/iPlug2/Dependencies/Extras"
  "${REPO_ROOT}/iPlug2/Dependencies/Extras/nlohmann"
  "${REPO_ROOT}/iPlug2/Dependencies/IPlug/VST3_SDK"
)

target_compile_definitions(NeuralAmpModeler-Tests PRIVATE
  NAM_ENABLE_A2_FAST
  _CRT_SECURE_NO_DEPRECATE
  _CRT_NONSTDC_NO_DEPRECATE
)

if(APPLE)
  enable_language(OBJCXX)
  target_sources(NeuralAmpModeler-Tests PRIVATE
    test_volum_http_get_mac.mm
    "${PROJECT_DIR}/VoLumHttpGet.mm"
  )
  set_source_files_properties(test_volum_http_get_mac.mm "${PROJECT_DIR}/VoLumHttpGet.mm"
    PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  target_link_libraries(NeuralAmpModeler-Tests PRIVATE "-framework CoreFoundation" "-framework Foundation" "-framework Accelerate")
else()
  # Windows links VoLumHttpGet.cpp from the vcxproj. On Linux that translation
  # unit has no VolumHttpGetString; VoLumHttpGetLinux.cpp is the dlopen client.
  # Mac uses the .mm above.
  target_sources(NeuralAmpModeler-Tests PRIVATE "${PROJECT_DIR}/VoLumHttpGet.cpp")
endif()

if(UNIX AND NOT APPLE)
  target_sources(NeuralAmpModeler-Tests PRIVATE "${PROJECT_DIR}/VoLumHttpGetLinux.cpp")
  # GCC 15 does not expose malloc/free through the headers WDL includes.
  # heapbuf.h calls them anyway. iPlug2 is not edited here.
  target_compile_options(NeuralAmpModeler-Tests PRIVATE -include cstdlib)
  find_package(Threads REQUIRED)
  # 16-byte std::atomic in the tuner is not inlined by GCC/Clang on x86_64.
  find_package(X11 REQUIRED)
  target_link_libraries(NeuralAmpModeler-Tests PRIVATE Threads::Threads ${CMAKE_DL_LIBS} atomic X11::X11)
endif()

if(VOLUM_ENABLE_SANITIZERS)
  if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_definitions(NeuralAmpModeler-Tests PRIVATE VOLUM_TEST_SANITIZERS)
    target_compile_options(NeuralAmpModeler-Tests PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(NeuralAmpModeler-Tests PRIVATE -fsanitize=address,undefined)
  else()
    message(FATAL_ERROR "VOLUM_ENABLE_SANITIZERS requires Clang")
  endif()
endif()

# Clang source-based coverage (off by default). Driven by run-coverage-mac.sh,
# which configures a dedicated build dir so it never collides with the normal or
# sanitizer builds. Independent of VOLUM_ENABLE_SANITIZERS.
if(VOLUM_ENABLE_COVERAGE)
  if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(NeuralAmpModeler-Tests PRIVATE -fprofile-instr-generate -fcoverage-mapping -O0 -g)
    target_link_options(NeuralAmpModeler-Tests PRIVATE -fprofile-instr-generate -fcoverage-mapping)
  else()
    message(FATAL_ERROR "VOLUM_ENABLE_COVERAGE requires Clang")
  endif()
endif()

