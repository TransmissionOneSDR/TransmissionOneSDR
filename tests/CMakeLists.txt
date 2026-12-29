find_package(Catch2 3 CONFIG REQUIRED)
# hl2_tests also links hl2_logbook (transitively pulls in sqlite3) and
# needs unofficial::sqlite3::sqlite3 visible directly for its own
# POST_BUILD DLL-copy step below - see app/hl2_gui/CMakeLists.txt's own
# identical remark for why this is repeated per-target rather than
# assumed inherited.
find_package(unofficial-sqlite3 CONFIG REQUIRED)

# Maps Phase 1 (2026-08-14) - gui/spot_json_tests.cpp exercises
# app/hl2_gui/spot_json.cpp directly (compiled into THIS executable too,
# see the source list below - not linked from hl2_gui.exe, each target
# gets its own object file, same "no shared GUI library" precedent as the
# rest of app/hl2_gui). That file only needs QtCore (QJsonDocument/
# QJsonObject/QString) - deliberately NOT Qt6::Widgets/WebEngineWidgets,
# so this test target stays light regardless of whether the heavier
# qtwebengine vcpkg port is available.
#
# Gui component added 2026-08-31 (3D waterfall rework) -
# gui/waterfall_3d_render_utils_tests.cpp pulls in custom_gradient.hpp,
# which needs QColor (Qt6::Gui) for its LerpGradientStops helpers - still
# well short of pulling in Qt6::Widgets/WebEngineWidgets, so this target
# stays light.
find_package(Qt6 REQUIRED COMPONENTS Core Gui Network)

add_executable(hl2_tests
    freedv_reporter_client_tests.cpp
    protocol/command_control_frame_tests.cpp
    protocol/iq_packet_parser_tests.cpp
    protocol/hl2_native_swr_tests.cpp
    protocol/metis_frames_tests.cpp
    protocol/metis_discovery_tests.cpp
    flex/flex_protocol_tests.cpp
    audio/rx_denoiser_tests.cpp
    audio/pro_audio_thread_tests.cpp
    protocol/radio_model_tests.cpp
    # TRX Duo (2nd radio, 2026-09-08) - p2_discovery.hpp/.cpp's own real,
    # confirmed Protocol 2 discovery wire format (see docs/trx_duo/
    # protocol_notes.md). Never live-verified against real hardware yet;
    # this only exercises the pure/deterministic TryParseReply parsing,
    # same "verify what can be verified without hardware" bar as
    # metis_discovery_tests.cpp above.
    protocol/p2_discovery_tests.cpp
    protocol/p2_packets_tests.cpp
    protocol/p2_session_tests.cpp
    protocol/p2_alex_tests.cpp
    protocol/radio_session_tests.cpp
    protocol/sequence_tracker_tests.cpp
    protocol/tx_iq_frame_tests.cpp
    protocol/tx_frame_sender_tests.cpp
    protocol/swr_trip_monitor_tests.cpp
    protocol/tx_safety_timer_tests.cpp
    protocol/auto_attenuate_controller_tests.cpp
    wdsp/wdsp_channel_tests.cpp
    wdsp/wdsp_tx_channel_tests.cpp
    wdsp/puresignal_control_tests.cpp
    wdsp/puresignal_capture_tests.cpp
    wdsp/ps_spectrum_tests.cpp
    wdsp/spectrum_analyzer_tests.cpp
    wdsp/noise_floor_tracker_tests.cpp
    wdsp/slice_bank_tests.cpp
    jt/jt_codec_tests.cpp
    jt/jt_modem_tests.cpp
    rade/rade_channel_tests.cpp
    hardware/antenna_band_mapper_tests.cpp
    hardware/antenna_switch_message_parser_tests.cpp
    hardware/antenna_switch_lock_tests.cpp
    hardware/station_control_tests.cpp
    hardware/juma_line_parser_tests.cpp
    hardware/amp_band_follow_tests.cpp
    dxcluster/log_servers_tests.cpp
    hardware/rotator_line_parser_tests.cpp
    hardware/rotator_protocol_tests.cpp
    kiwi/kiwi_tests.cpp
    rigs/rig_protocol_tests.cpp
    hardware/atr1000_message_parser_tests.cpp
    tci/tci_access_policy_tests.cpp
    tci/tci_discovery_tests.cpp
    tci/tci_command_tests.cpp
    tci/tci_server_access_tests.cpp
    tci/tci_server_remote_tests.cpp
    tci/tci_iq_stream_tests.cpp
    tci/tci_audio_stream_tests.cpp
    tci/tci_remote_tx_gate_tests.cpp
    tci/tci_tx_audio_tests.cpp
    tci/tci_remote_access_tests.cpp
    tci/remote_hardware_tests.cpp
    tci/tci_server_remote_tx_tests.cpp
    tci/tci_mode_mapper_tests.cpp
    cat/kenwood_cat_tests.cpp
    cat/rigctl_tests.cpp
    cat/cat_tx_gate_tests.cpp
    protocol/constant_power_controller_tests.cpp
    audio/audio_devices_tests.cpp
    audio/replay_buffer_tests.cpp
    audio/wav_recorder_tests.cpp
    audio/iq_wav_tests.cpp
    audio/roger_beep_tests.cpp
    audio/peak_limiter_tests.cpp
    audio/tx_deesser_tests.cpp
    audio/tx_exciter_tests.cpp
    audio/band_level_meter_tests.cpp
    audio/filter_fit_tests.cpp
    audio/rx_assist_tests.cpp
    audio/tx_plate_reverb_tests.cpp
    audio/tx_finishing_chain_tests.cpp
    audio/tx_mic_analysis_tests.cpp
    audio/tx_mic_checks_tests.cpp
    audio/tx_mic_explain_tests.cpp
    audio/tx_noise_reducer_tests.cpp
    cw/cw_decoder_tests.cpp
    cw/cw_skimmer_tests.cpp
    textmodes/rtty_decoder_tests.cpp
    textmodes/psk31_decoder_tests.cpp
    textmodes/text_modulators_tests.cpp
    textmodes/sstv_modulator_tests.cpp
    textmodes/sstv_decoder_tests.cpp
    cw/morse_keyer_tests.cpp
    antenna/wire_antenna_tests.cpp
    audio/rx_eq_analysis_tests.cpp
    logbook/qso_repository_tests.cpp
    logbook/dxcc_lookup_tests.cpp
    logbook/adif_tests.cpp
    logbook/cabrillo_tests.cpp
    logbook/csv_tests.cpp
    logbook/geo_math_tests.cpp
    logbook/heard_report_tests.cpp
    logbook/callsign_finder_tests.cpp
    logbook/map_projection_tests.cpp
    dxcluster/spot_parser_tests.cpp
    dxcluster/cluster_connection_tests.cpp
    swl/eibi_tests.cpp
    swl/reminders_tests.cpp
    swl/calendar_events_tests.cpp
    gui/nnr_blend_tests.cpp
    gui/second_receiver_dsp_tests.cpp
    ../app/hl2_gui/second_receiver_dsp.cpp
    gui/spot_json_tests.cpp
    ../app/hl2_gui/spot_json.cpp
    # Weather badge (2026-08-30) - weather_forecast.cpp is the same "pure,
    # QtCore-only" split as spot_json.cpp above (see weather_forecast.hpp's
    # own remarks), so it slots into this same light test target rather
    # than needing Qt6::Widgets/Network here too - weather_client.cpp
    # (the actual QNetworkAccessManager poller) deliberately isn't
    # compiled into this target, same reasoning as not testing
    # cluster_connection's live socket I/O directly above.
    gui/weather_forecast_tests.cpp
    ../app/hl2_gui/weather_forecast.cpp
    # Solar flux index / K-index (2026-10-03) - solar_weather_parse.cpp is
    # the same "pure, QtCore-only" split as weather_forecast.cpp above;
    # solar_weather_client.cpp (the actual QNetworkAccessManager poller)
    # deliberately isn't compiled into this target, same reasoning as
    # weather_client.cpp just above.
    gui/solar_weather_parse_tests.cpp
    ../app/hl2_gui/solar_weather_parse.cpp
    # Tooltip catalogue (2026-09-25) - the table and key normaliser are QtCore-only; the widget-walking hover filter
    # (tooltip_catalog.cpp) needs Qt6::Widgets and stays out of this target.
    # Live translation core (2026-09-25): segmenter, hallucination filter, model catalogue, caption pipeline.
    translate/translate_tests.cpp
    gui/band_conditions_tests.cpp
    ../app/hl2_gui/band_conditions.cpp
    gui/accessibility_names_tests.cpp
    ../app/hl2_gui/accessibility_names.cpp
    gui/propagation_feed_tests.cpp
    ../app/hl2_gui/propagation_feed.cpp
    gui/support_report_tests.cpp
    ../app/hl2_gui/support_report.cpp
    gui/tooltip_catalog_tests.cpp
    ../app/hl2_gui/tooltip_catalog_data.cpp
    ../app/hl2_gui/tooltip_data_main.cpp
    ../app/hl2_gui/tooltip_data_windows.cpp
    ../app/hl2_gui/tooltip_data_settings_tx.cpp
    ../app/hl2_gui/tooltip_data_settings_rx.cpp
    ../app/hl2_gui/tooltip_data_settings_system.cpp
    ../app/hl2_gui/tooltip_data_extra.cpp
    # Operator Profile export/import (2026-08-30) - same "pure logic, no
    # QWidget dialogs" split, tested against temporary IniFormat files
    # rather than the real registry (QTemporaryDir, QtCore-only).
    gui/operator_profile_tests.cpp
    ../app/hl2_gui/operator_profile.cpp
    gui/tx_limits_tests.cpp
    gui/window_reset_tests.cpp
    ../app/hl2_gui/window_reset.cpp
    gui/saved_layouts_tests.cpp
    ../app/hl2_gui/saved_layouts.cpp
    gui/log_upload_tests.cpp
    ../app/hl2_gui/log_upload.cpp
    gui/freedv_auto_tune_tests.cpp
    gui/freedv_sort_tests.cpp
    gui/freedv_mode_follow_tests.cpp
    gui/table_data_tests.cpp
    gui/dithered_gradient_tests.cpp
    gui/digital_filter_width_tests.cpp
    gui/render_benchmark_tests.cpp
    ../app/hl2_gui/table_data.cpp
    ../app/hl2_gui/contact_time.cpp
    gui/qsl_cards_tests.cpp
    ../app/hl2_gui/qsl_cards.cpp
    gui/whats_new_tests.cpp
    ../app/hl2_gui/whats_new.cpp
    gui/update_check_tests.cpp
    ../app/hl2_gui/update_check.cpp
    gui/mp3_encoder_tests.cpp
    ../app/hl2_gui/mp3_encoder.cpp
    gui/stream_encoders_tests.cpp
    ../app/hl2_gui/stream_encoders.cpp
    gui/live_streamer_tests.cpp
    ../app/hl2_gui/live_streamer.cpp
    gui/tx_log_tests.cpp
    ../app/hl2_gui/tx_log.cpp
    # FT8/FT4 TX auto-sequencer (2026-10-03) - pure state machine, no Qt
    # dependency beyond what hl2_ft8 itself already needs (linked below).
    gui/ft8_tx_sequencer_tests.cpp
    ../app/hl2_gui/ft8_tx_sequencer.cpp
    # TX Power/TUNE/2-Tone drive-level dead-zone fix + RX AF Volume audio
    # taper (2026-09-12) - both pure functions (no QWidget), same "pure
    # logic split out for testability" precedent as spot_json.cpp/
    # weather_forecast.cpp/operator_profile.cpp above. Only needs
    # hl2_wdsp's headers (TxMode/RxMode enums) and QtCore (QString), both
    # already linked into this target.
    gui/radio_constants_tests.cpp
    ../app/hl2_gui/radio_constants.cpp
    ../app/hl2_gui/eq_response.cpp
    # 3D waterfall rework (2026-08-31) - waterfall_3d_render_utils.hpp is
    # header-only (all inline, QtCore-only - QColor/QSettings/QString, no
    # QOpenGLWidget/GL), same "pure logic split out for testability"
    # precedent as weather_forecast.hpp/operator_profile.hpp just above -
    # no matching .cpp to add, the header pulls in custom_gradient.hpp
    # (also header-only) via the include path added below.
    gui/waterfall_3d_render_utils_tests.cpp
    # Spectrum Insight (2026-10-17) - header-only persistence grid + peak finder, same include path.
    gui/spectrum_insight_tests.cpp
    # FreeDV (2026-09-04) - Resampler wraps WDSP's own resampleF (pure
    # C++/WDSP, no codec2 involved), FreeDvEncoder/FreeDvDecoder cross the
    # MinGW-DLL boundary described in hl2_freedv's own CMakeLists.txt
    # remarks (src/CMakeLists.txt). Both are plain hl2_freedv unit tests,
    # no GUI/QOpenGLWidget involved - same "pure logic split out for
    # testability" tier as the gui/ tests just above.
    freedv/freedv_resampler_tests.cpp
    freedv/freedv_modem_tests.cpp
    freedv/rade_codec_tests.cpp
    # FT8/FT4 (2026-10-01/02) - plain C++, no Qt/WDSP dependency; see
    # hl2_ft8's own remarks in src/CMakeLists.txt.
    jtty/jtty_tests.cpp
    ft8/ft8_crc_tests.cpp
    ft8/ft8_message_tests.cpp
    ft8/ft8_ldpc_tests.cpp
    ft8/ft8_symbols_tests.cpp
    ft8/ft8_modulator_tests.cpp
    ft8/ft8_rx_tests.cpp
    # Ft8RxController (2026-10-02): the RX wiring harness (slot timing +
    # resampling + decode-thread hop) lives in app/hl2_gui since it's
    # specific to this app's own audio pipeline, not general FT8 protocol
    # logic - same split as band_conditions.cpp/operator_profile.cpp above.
    ft8/ft8_qso_tests.cpp
    ft8/ft8_fft_tests.cpp
    ft8/ft4_symbols_tests.cpp
    ft8/ft4_modulator_tests.cpp
    ft8/ft4_rx_tests.cpp
    ft8/ft8_multi_tests.cpp
    gui/ft_tx_timing_tests.cpp
    gui/tx_profile_names_tests.cpp
    gui/waiting_spot_speech_tests.cpp
    gui/ft8_rx_controller_tests.cpp
    ../app/hl2_gui/ft8_rx_controller.cpp
    gui/ft4_rx_controller_tests.cpp
    ../app/hl2_gui/ft4_rx_controller.cpp
    # WSPR (2026-10-02) - plain C++, no Qt/WDSP dependency; see hl2_wspr's
    # own remarks in src/CMakeLists.txt.
    stream/stream_tests.cpp
    rx888/rx888_tests.cpp
    rtlsdr/rtlsdr_tests.cpp
    sdrplay/sdrplay_tests.cpp
    sonde/rs41_tests.cpp
    helper/helper_tests.cpp
    dab/dab_tests.cpp
    dv/dv_tests.cpp
    adsb/adsb_tests.cpp
    ais/ais_tests.cpp
    rds/rds_tests.cpp
    acars/acars_tests.cpp
    vdl2/vdl2_tests.cpp
    aprs/aprs_tests.cpp
    hf/hf_tests.cpp
    sensors/sensor_tests.cpp
    wspr/wspr_message_tests.cpp
    wspr/wspr_fec_tests.cpp
    wspr/wspr_modulator_tests.cpp
    wspr/wspr_tx_tests.cpp
    wspr/wspr_rx_tests.cpp
    wspr/wspr_slot_tests.cpp
    gui/wspr_rx_controller_tests.cpp
    gui/optional_hardware_tests.cpp
    gui/video_background_tests.cpp
    gui/camera_capture_tests.cpp
    gui/download_checksum_tests.cpp
    gui/spoken_spot_tests.cpp
    ../app/hl2_gui/spoken_spot.cpp
    gui/voice_finishing_preview_tests.cpp
    ../app/hl2_gui/voice_finishing_preview.cpp
    gui/obs_mic_tests.cpp
    ../app/hl2_gui/obs_mic.cpp
    ../app/hl2_gui/video_background.cpp
    ../app/hl2_gui/camera_capture.cpp
    ../app/hl2_gui/optional_hardware.cpp
    ../app/hl2_gui/wspr_rx_controller.cpp
    gui/ft_qso_tracker_tests.cpp
    ../app/hl2_gui/ft_qso_tracker.cpp
    gui/wsjtx_link_tests.cpp
    gui/system_monitor_math_tests.cpp
    gui/cross_needle_math_tests.cpp
    ../app/hl2_gui/wsjtx_link.cpp
    ../app/hl2_gui/wsjtx_link_protocol.cpp
    gui/pskreporter_packet_tests.cpp
    ../app/hl2_gui/pskreporter_packet.cpp
    gui/solar_position_tests.cpp
    ../app/hl2_gui/solar_position.cpp
    gui/audio_file_decoder_tests.cpp
    ../app/hl2_gui/audio_file_decoder.cpp
    gui/midi_import_tests.cpp
    gui/midi_engine_tests.cpp
    gui/midi_all_actions_tests.cpp
    gui/loupedeck_fresh_profile_tests.cpp
    gui/loupedeck_setup_tests.cpp
    ../app/hl2_gui/loupedeck_setup.cpp
    gui/loupedeck_ct_check_tests.cpp
    ../app/hl2_gui/loupedeck_layout.cpp
    gui/settings_load_guard_tests.cpp
)
target_include_directories(hl2_tests PRIVATE "${CMAKE_SOURCE_DIR}/app/hl2_gui")

set_target_properties(hl2_tests PROPERTIES AUTOMOC ON)   # obs_mic.hpp is a QObject (the OBS microphone test links its source)
target_link_libraries(hl2_tests PRIVATE hl2_protocol hl2_flex trx_duo_protocol hl2_protocol2 hl2_wdsp hl2_hardware hl2_tci hl2_cat hl2_audio hl2_logbook hl2_dxcluster hl2_freedv hl2_translate hl2_ft8 hl2_jtty hl2_wspr hl2_jt hl2_stream hl2_rx888 hl2_rtlsdr hl2_sdrplay hl2_dab hl2_dv hl2_adsb hl2_ais hl2_vdl2 hl2_sensors hl2_rade hl2_midi Qt6::Core Qt6::Gui Qt6::Network mf mfplat mfreadwrite mfuuid strmiids propsys ole32 Catch2::Catch2WithMain)
target_compile_definitions(hl2_tests PRIVATE HL2_LOUPEDECK_ASSETS="${CMAKE_SOURCE_DIR}/installer/loupedeck")
target_compile_definitions(hl2_tests PRIVATE HL2_DEEPFILTER_DLL=L"${CMAKE_SOURCE_DIR}/third_party/deepfilter/deep_filter_ladspa.dll")
if(MSVC)
  target_compile_definitions(hl2_tests PRIVATE _CRT_SECURE_NO_WARNINGS)   # the tests' own getenv / fopen
endif()

# Absolute path (not relative) so the FFTW wisdom cache is shared
# regardless of which working directory this executable is invoked from
# (running it directly vs. via ctest use different cwds) - see
# LoadOrCreateWisdom's own remarks. Trailing slash required (WDSP's own
# wisdom.c does a raw strcat, no separator added).
target_compile_definitions(hl2_tests PRIVATE WDSP_WISDOM_DIR="${CMAKE_BINARY_DIR}/wdsp-wisdom/")

if(WDSP_RUNTIME_DLLS)
    add_custom_command(TARGET hl2_tests POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${WDSP_RUNTIME_DLLS} "$<TARGET_FILE_DIR:hl2_tests>"
        COMMENT "Copying wdsp's runtime DLL dependencies next to hl2_tests.exe")
endif()

# FreeDV (2026-09-04) - hl2_freedv's codec2 boundary is a MinGW-built DLL
# (see src/CMakeLists.txt's own HL2_FREEDV_RUNTIME_DLLS remarks) - must
# sit next to hl2_tests.exe the same way wdsp's own DLLs do above.
if(HL2_SHERPA_RUNTIME_DLLS)
    add_custom_command(TARGET hl2_tests POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${HL2_SHERPA_RUNTIME_DLLS} "$<TARGET_FILE_DIR:hl2_tests>"
        COMMENT "Copying sherpa-onnx runtime DLLs next to hl2_tests.exe")
endif()

if(HL2_FREEDV_RUNTIME_DLLS)
    add_custom_command(TARGET hl2_tests POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${HL2_FREEDV_RUNTIME_DLLS} "$<TARGET_FILE_DIR:hl2_tests>"
        COMMENT "Copying codec2's runtime DLL dependencies next to hl2_tests.exe")
endif()

if(WIN32)
    add_custom_command(TARGET hl2_tests POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:unofficial::sqlite3::sqlite3>
            "$<TARGET_FILE_DIR:hl2_tests>"
        COMMENT "Copying sqlite3's runtime DLL next to hl2_tests.exe")

    # Maps Phase 1 (2026-08-14) - gui/spot_json_tests.cpp above needs
    # Qt6Core.dll at runtime now that this target links Qt6::Core - same
    # "must sit next to the exe" requirement as sqlite3's own DLL above.
    add_custom_command(TARGET hl2_tests POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:Qt6::Core>
            "$<TARGET_FILE_DIR:hl2_tests>"
        COMMENT "Copying Qt6Core's runtime DLL next to hl2_tests.exe")

    # 3D waterfall rework (2026-08-31) - Qt6::Gui now linked too (custom_
    # gradient.hpp's QColor), same "must sit next to the exe" requirement.
    add_custom_command(TARGET hl2_tests POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:Qt6::Gui>
            "$<TARGET_FILE_DIR:hl2_tests>"
        COMMENT "Copying Qt6Gui's runtime DLL next to hl2_tests.exe")

    # hl2_audio now links portaudio (ASIO support, see asio_device.hpp)
    # which builds as a shared library on this triplet - same "must sit
    # next to the exe" requirement as sqlite3/Qt6Core's own DLLs above.
    find_package(portaudio CONFIG REQUIRED)
    add_custom_command(TARGET hl2_tests POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:portaudio>
            "$<TARGET_FILE_DIR:hl2_tests>"
        COMMENT "Copying portaudio's runtime DLL next to hl2_tests.exe")
endif()

include(CTest)
include(Catch)
if(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS)
    add_custom_command(TARGET hl2_tests POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS} "$<TARGET_FILE_DIR:hl2_tests>"
        COMMENT "Copying the Visual C++ runtime next to hl2_tests")
endif()
# Two kinds of test cannot share the machine with others running at the same time (ctest -j): the radio-session tests all bind UDP port 1024,
# and the DeepFilterNet test checks how fast frames are handled. Those run on their own; the rest in parallel as usual.
catch_discover_tests(hl2_tests TEST_SPEC "~[radio_session] ~[deepfilter]")
catch_discover_tests(hl2_tests TEST_SPEC "[radio_session],[deepfilter]" PROPERTIES RUN_SERIAL TRUE)

# Widget-level tests (2026-11-07): they drive REAL Qt widgets, so they need QApplication
# and Qt6::Widgets - which hl2_tests deliberately does not link. Kept as its own small executable, built from just the two sources it tests.
find_package(Qt6 REQUIRED COMPONENTS Widgets Svg OpenGL OpenGLWidgets)
add_executable(hl2_widget_tests
    widgets/tx_profile_tone_tests.cpp
    widgets/pulse_highlight_tests.cpp
    widgets/window_placement_tests.cpp
    widgets/meter_over_tests.cpp
    widgets/meter_colour_tests.cpp
    widgets/rx_offset_buttons_tests.cpp
    widgets/rit_retune_tests.cpp
    widgets/new_spot_tests.cpp
    widgets/button_icons_tests.cpp
    widgets/param_row_tests.cpp
    widgets/touch_console_layout_tests.cpp
    ../app/hl2_gui/param_row.cpp
    widgets/hud_options_menu_tests.cpp
    widgets/hud_resize_tests.cpp
    widgets/view_menu_tests.cpp
    widgets/hud_tab_row_tests.cpp
    widgets/keyboard_shortcuts_tests.cpp
    widgets/agc_lines_tests.cpp
    widgets/tone_finder_tests.cpp
    widgets/anti_vox_tests.cpp
    widgets/clock_matcher_tests.cpp
    widgets/setup_notice_tests.cpp
    widgets/find_anything_tests.cpp
    widgets/health_check_tests.cpp
    widgets/eq_response_tests.cpp
    widgets/settings_links_tests.cpp
    widgets/window_options_menu_tests.cpp
    widgets/spectrum_rows_overlay_tests.cpp
    widgets/tx_outline_tests.cpp
    ../app/hl2_gui/tx_outline.cpp
    ../app/hl2_gui/tx_looks.cpp
    ../app/hl2_gui/tx_board.cpp
    ../app/hl2_gui/meter_gradients.cpp
    ../app/hl2_gui/rx_board.cpp
    ../app/hl2_gui/amp_board.cpp
    ../app/hl2_gui/decode_board.cpp
    ../app/hl2_gui/table_look_board.cpp
    ../app/hl2_gui/readout_boards.cpp
    ../app/hl2_gui/swr_looks.cpp
    ../app/hl2_gui/look_preview.cpp
    ../app/hl2_gui/caption_board.cpp
    ../app/hl2_gui/caption_feed.hpp
    ../app/hl2_gui/look_presets.cpp
    ../app/hl2_gui/swr_sweep_chart_widget.cpp
    ../src/hl2/antenna/wire_antenna.cpp
    ../app/hl2_gui/beacon_map_widget.cpp
    ../app/hl2_gui/coverage_looks.cpp
    ../app/hl2_gui/dx_board.cpp
    widgets/auto_mode_badges_tests.cpp
    ../app/hl2_gui/auto_mode_badges.cpp
    widgets/waterfall_drag_tests.cpp
    widgets/tuning_dial_tests.cpp
    widgets/design_sheet_tests.cpp
    ../app/hl2_gui/slices_window.cpp
    ../app/hl2_gui/slice_overlay.cpp
    ../app/hl2_gui/rotator_dial_widget.cpp
    widgets/rotator_pointing_tests.cpp
    ../app/hl2_gui/rotator_pointing.cpp
    ../app/hl2_gui/radio_constants.cpp
    widgets/place_lookup_tests.cpp
    widgets/receiver_list_tests.cpp
    widgets/swr_mode_strip_tests.cpp
    ../app/hl2_gui/place_lookup.cpp
    ../app/hl2_gui/caption_hud_window.cpp
    ../app/hl2_gui/heard_window.cpp
    ../app/hl2_gui/tuning_dial_window.cpp
    widgets/world_clock_tests.cpp
    widgets/front_guard_tests.cpp
    widgets/whole_text_tests.cpp
    widgets/dab_view_tests.cpp
    ../app/hl2_gui/dab_view.cpp
    ../app/hl2_gui/spectrum_widget.cpp
    ../app/hl2_gui/spectrum_widget.hpp
    ../app/hl2_gui/video_background.cpp
    ../app/hl2_gui/video_background.hpp
    ../app/hl2_gui/spectrum_data_layer.cpp
    widgets/monitor_spot_colour_tests.cpp
    widgets/slice_mute_tests.cpp
    widgets/cross_needle_meter_tests.cpp
    ../app/hl2_gui/cross_needle_meter.cpp
    ../app/hl2_gui/system_monitor_window.cpp
    ../app/hl2_gui/world_clock.cpp
    ../app/hl2_gui/front_guard.cpp
    widgets/trace_smoothing_tests.cpp
    widgets/mirror_check_tests.cpp
    widgets/dfn_notice_tests.cpp
    widgets/effect_meters_tests.cpp
    widgets/meter_board_hud_tests.cpp
    widgets/wide_zoom_tests.cpp
    widgets/interface_panel_tests.cpp
    ../app/hl2_gui/effect_meters.cpp
    ../app/hl2_gui/interface_panel.cpp
    widgets/contact_distance_tests.cpp
    ../app/hl2_gui/contact_distance.cpp
    ../app/hl2_gui/contact_time.cpp
    widgets/decode_board_tests.cpp
    widgets/tx_audio_check_tests.cpp
    ../app/hl2_gui/tx_audio_check.cpp
    widgets/loupedeck_layout_tests.cpp
    ../app/hl2_gui/loupedeck_layout.cpp
    ../app/hl2_gui/loupedeck_layout_window.cpp
    ../app/hl2_gui/waterfall_widget.cpp
    ../app/hl2_gui/waterfall_3d_widget.cpp
    ../app/hl2_gui/waterfall_3d_widget.hpp
    ../app/hl2_gui/waterfall_3d_decor.cpp
    ../app/hl2_gui/window_options_menu.cpp
    ../app/hl2_gui/spectrum_rows_overlay.cpp
    widgets/eq_style_animation_tests.cpp
    widgets/ps_graphs_tests.cpp
    widgets/audio_scope_tests.cpp
    "${CMAKE_SOURCE_DIR}/app/hl2_gui/audio_scope_widget.cpp"
    "${CMAKE_SOURCE_DIR}/app/hl2_gui/ps_graphs.cpp"
    "${CMAKE_SOURCE_DIR}/app/hl2_gui/ps_amp_view.cpp"
    "${CMAKE_SOURCE_DIR}/app/hl2_gui/ps_spectrum_view.cpp"
    "${CMAKE_SOURCE_DIR}/app/hl2_gui/ps_spectrum_view.hpp"
    "${CMAKE_SOURCE_DIR}/app/hl2_gui/ps_amp_view.hpp"
    "${CMAKE_SOURCE_DIR}/app/hl2_gui/ps_graphs.hpp"
    "${CMAKE_SOURCE_DIR}/app/hl2_gui/ps_window.cpp"
    "${CMAKE_SOURCE_DIR}/app/hl2_gui/ps_window.hpp"
    "${CMAKE_SOURCE_DIR}/src/hl2/wdsp/ps_spectrum.cpp"
    "${CMAKE_SOURCE_DIR}/src/hl2/wdsp/puresignal_control.cpp"
    ../app/hl2_gui/eq_style_widget.cpp
    ../app/hl2_gui/hud_options_menu.cpp
    ../app/hl2_gui/hud_resize.cpp
    ../app/hl2_gui/settings_links.cpp
    ../app/hl2_gui/view_menu_layout.cpp
    ../app/hl2_gui/keyboard_shortcuts.cpp
    ../app/hl2_gui/agc_lines_overlay.cpp
    ../app/hl2_gui/tone_finder.cpp
    ../app/hl2_gui/setup_notice.cpp
    ../app/hl2_gui/find_anything.cpp
    ../app/hl2_gui/health_check.cpp
    ../app/hl2_gui/eq_response.cpp
    ../app/hl2_gui/eq_curve_widget.cpp
    ../app/hl2_gui/button_icons.cpp
    ../app/hl2_gui/meter_widget.cpp
)
set_target_properties(hl2_widget_tests PROPERTIES AUTOMOC ON)
target_include_directories(hl2_widget_tests PRIVATE "${CMAKE_SOURCE_DIR}/app/hl2_gui" "${CMAKE_SOURCE_DIR}/include")
target_link_libraries(hl2_widget_tests PRIVATE hl2_logbook Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Svg Qt6::Network Qt6::OpenGL Qt6::OpenGLWidgets Catch2::Catch2WithMain)
if(WIN32)
    target_link_libraries(hl2_widget_tests PRIVATE iphlpapi mf mfplat mfreadwrite mfuuid propsys ole32)
endif()
if(WIN32)
    foreach(_qt Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Svg Qt6::OpenGL Qt6::OpenGLWidgets)
        add_custom_command(TARGET hl2_widget_tests POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:${_qt}> "$<TARGET_FILE_DIR:hl2_widget_tests>"
            COMMENT "Copying ${_qt}'s runtime DLL next to hl2_widget_tests.exe")
    endforeach()
    if(TARGET Qt6::QWindowsIntegrationPlugin)   # QApplication needs a platform plugin, even for widgets that are never shown
        add_custom_command(TARGET hl2_widget_tests POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:hl2_widget_tests>/platforms"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:Qt6::QWindowsIntegrationPlugin> "$<TARGET_FILE_DIR:hl2_widget_tests>/platforms"
            COMMENT "Copying Qt6 Windows platform plugin next to hl2_widget_tests.exe")
    endif()
endif()
if(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS)
    add_custom_command(TARGET hl2_widget_tests POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS} "$<TARGET_FILE_DIR:hl2_widget_tests>"
        COMMENT "Copying the Visual C++ runtime next to hl2_widget_tests")
endif()
catch_discover_tests(hl2_widget_tests)

target_compile_definitions(hl2_widget_tests PRIVATE HL2_SETTINGS_WINDOW_SOURCE="${CMAKE_SOURCE_DIR}/app/hl2_gui/settings_window.cpp")

target_compile_definitions(hl2_widget_tests PRIVATE HL2_MAIN_WINDOW_SOURCE="${CMAKE_SOURCE_DIR}/app/hl2_gui/main_window.cpp"
    HL2_MAIN_WINDOW_VOICE_SOURCE="${CMAKE_SOURCE_DIR}/app/hl2_gui/main_window_voice.cpp")

if(TARGET dab_cmdline)
    add_custom_command(TARGET hl2_tests PRE_LINK COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_SOURCE_DIR}/build/vcpkg_dab/x64-windows/bin/faad-2.dll" "${CMAKE_SOURCE_DIR}/third_party/fftw/win64/libfftw3f-3.dll" "$<TARGET_FILE_DIR:hl2_tests>")
endif()

# RTL-SDR and RX-888: a pretend helper for the program's side.
add_executable(t1_usb_fake_helper helper/fake_helper.cpp ${CMAKE_SOURCE_DIR}/usb_helpers/server.cpp)
target_include_directories(t1_usb_fake_helper PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/usb_helpers ${CMAKE_SOURCE_DIR}/sdrplay_helper)
target_link_libraries(hl2_tests PRIVATE hl2_helper)
target_compile_definitions(hl2_tests PRIVATE HL2_FAKE_USB_HELPER="$<TARGET_FILE:t1_usb_fake_helper>")
add_dependencies(hl2_tests t1_usb_fake_helper)

# SDRplay: the helper's own code, and a pretend helper for the program's side.
if(TARGET t1_sdrplay_helper)
    add_executable(t1_sdrplay_fake_helper sdrplay/fake_helper.cpp ${CMAKE_SOURCE_DIR}/sdrplay_helper/server.cpp ${CMAKE_SOURCE_DIR}/sdrplay_helper/device.cpp)
    target_include_directories(t1_sdrplay_fake_helper PRIVATE ${CMAKE_SOURCE_DIR}/sdrplay_helper)
    target_include_directories(t1_sdrplay_fake_helper SYSTEM PRIVATE "${SDRPLAY_INCLUDE_DIR}")
    target_sources(hl2_tests PRIVATE ${CMAKE_SOURCE_DIR}/sdrplay_helper/device.cpp)
    target_include_directories(hl2_tests PRIVATE ${CMAKE_SOURCE_DIR}/sdrplay_helper)
    target_include_directories(hl2_tests SYSTEM PRIVATE "${SDRPLAY_INCLUDE_DIR}")
    target_compile_definitions(hl2_tests PRIVATE HL2_HAVE_SDRPLAY HL2_SDRPLAY_FAKE_HELPER="$<TARGET_FILE:t1_sdrplay_fake_helper>")
    add_dependencies(hl2_tests t1_sdrplay_fake_helper)
endif()
