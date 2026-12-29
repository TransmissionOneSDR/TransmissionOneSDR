find_package(Qt6 REQUIRED COMPONENTS Widgets OpenGL OpenGLWidgets)
# QRhi rendering rewrite (2026-09-03, Phase 1 - see the plan this session
# worked from) - ShaderTools provides the qt_add_shaders() CMake function
# and the qsb offline shader-baking tool QRhi needs (portable .qsb bundles
# compiled from GLSL source, consumed via QShader::fromSerialized at
# runtime - QRhi does NOT compile raw GLSL strings at runtime the way
# QOpenGLShaderProgram does above). Was not previously a dependency of this
# project at all - added to vcpkg.json alongside this. A throwaway smoke-
# test shader pair (shaders/_smoketest.*) below proves the toolchain itself
# works, deliberately isolated from any real rendering code so a failure
# here is unambiguously a build/vcpkg problem, not a rendering-code one -
# both the CMake target and the shader files are deleted once Phase 2's
# real spectrum shaders replace them.
find_package(Qt6 REQUIRED COMPONENTS ShaderTools)
# Qt6::OpenGL only provides the Qt wrapper classes (QOpenGLFunctions et al.);
# plain GL entry points called directly need opengl32.lib, which CMake's own
# FindOpenGL module supplies.
find_package(OpenGL REQUIRED)
# Weather badge (2026-08-30) - QNetworkAccessManager for the Open-Meteo poll, see
# weather_client.hpp's own remarks. Nothing else in this app has needed
# Qt6::Network before now (DX cluster is a raw TCP telnet client, the
# Live Map tab's spot data is baked into local HTML/JS, not fetched via
# Qt), so this is a genuinely new dependency, not a redundant re-find.
find_package(Qt6 REQUIRED COMPONENTS Network)
find_package(Qt6 REQUIRED COMPONENTS Svg)   # the imported button icon pack (button_icons.cpp: QSvgRenderer)
# Redundant with src/CMakeLists.txt's own find_package for hl2_hardware -
# find_package-created imported targets aren't guaranteed visible across
# sibling directory scopes, so this app also finds them directly rather
# than assuming hl2_hardware's own find_package already made
# Qt6::SerialPort/Qt6::WebSockets globally visible here.
find_package(Qt6 REQUIRED COMPONENTS SerialPort WebSockets)
# Live map tab (LiveMapWidget, QWebEngineView-hosted Leaflet/OSM spot map),
# 2026-08-16 - the qtwebengine/qtwebchannel vcpkg dependency this needs
# previously hit a real MSVC build failure (see maps_window.hpp's own
# history/remarks) - re-added once that build succeeded. WebEngineCore
# isn't listed explicitly (WebEngineWidgets already depends on it and Qt6's
# own package config brings the imported target transitively, same as
# OpenGLWidgets implying OpenGL above), matching this file's own existing
# "only list what's actually used" convention.
#
# HL2_ENABLE_LIVE_MAP, 2026-08-17 - qtwebengine is a genuinely separate,
# multi-hour Chromium compile (see this project's own session notes) -
# a build tree that hasn't paid that cost yet (or is mid-build) still
# needs to be able to build every OTHER target/feature, e.g. for same-day
# fixes unrelated to this tab. Defaults ON (this tab's own real, intended
# default) - pass -DHL2_ENABLE_LIVE_MAP=OFF to build without it. Guards
# the find_package below, the live_map_widget.cpp source, the
# Qt6::WebEngineWidgets link, and every WebEngine-specific POST_BUILD copy
# step further down - maps_window.cpp's own #ifdef HL2_ENABLE_LIVE_MAP
# guard (compile definition set below) is the C++-side half of this.
option(HL2_ENABLE_LIVE_MAP "Build the Maps Live tab (requires Qt6 WebEngineWidgets/qtwebengine)" ON)
if(HL2_ENABLE_LIVE_MAP)
    find_package(Qt6 REQUIRED COMPONENTS WebEngineWidgets)
endif()
# Same reasoning - hl2_logbook's own find_package(unofficial-sqlite3)
# isn't guaranteed visible here either, and this target's own POST_BUILD
# DLL-copy step below references unofficial::sqlite3::sqlite3 directly.
find_package(unofficial-sqlite3 CONFIG REQUIRED)
# Same reasoning again - hl2_audio's own find_package(portaudio), see its
# CMakeLists remarks - this target's own POST_BUILD DLL-copy step below
# references the portaudio imported target directly.
if(WIN32)
    find_package(portaudio CONFIG REQUIRED)
endif()
# Weather badge (2026-08-30) - Qt6::QTlsBackendOpenSSLPlugin (copied below)
# is itself linked against OpenSSL's runtime DLLs, but nothing was putting
# libssl-3-x64.dll/libcrypto-3-x64.dll next to hl2_gui.exe (found a
# genuinely fresh build tree is missing libssl-3-x64.dll entirely - a
# stale libcrypto-3-x64.dll happened to be sitting in this dev machine's
# build output from 2026-08-15's own unrelated work, which hid half this
# gap on THIS machine but wouldn't help a real end-user install).
# find_package(OpenSSL) itself does NOT help here despite finding it fine
# (confirmed via a throwaway file(GENERATE) probe) - this vcpkg/CMake
# combination exposes OpenSSL::SSL/OpenSSL::Crypto as UNKNOWN IMPORTED
# targets whose IMPORTED_LOCATION is the *.lib* import library, not the
# runtime DLL, so $<TARGET_FILE:OpenSSL::SSL> resolves to libssl.lib, not
# libssl-3-x64.dll - the DLLs are copied by literal filename from Qt6's
# own bin directory below instead (same vcpkg install tree Qt6 itself
# lives in, since Qt's own TLS plugin needs these same two DLLs to be
# right next to it).
find_package(OpenSSL REQUIRED)

# WIN32 - no console window on launch (Windows GUI subsystem, not console
# subsystem). Was missing before - user noticed a raw console popping up
# alongside the real GUI window showing qDebug/qWarning spam (repeated
# "No functional TLS backend was found" among it). Nothing in this app
# reads argv for CLI output/relies on an attached console (main.cpp is a
# plain QApplication entry point) - safe to drop.
# Application icon resource (app_icon.rc -> icon.ico); the RC language must be enabled for the .rc to be compiled.
if(WIN32)
    enable_language(RC)
endif()
add_executable(hl2_gui WIN32
    main.cpp
    $<$<BOOL:${WIN32}>:app_icon.rc>
    main_window.cpp
    main_window_window_huds.cpp
    heard_window.cpp
    shortwave_window.cpp
    cw_skimmer_window.cpp
    cw_skimmer_controller.cpp
    text_mode_rx_controller.cpp
    sstv_rx_controller.cpp
    reminder_service.cpp
    reminders_window.cpp
    beacon_window.cpp
    beacon_map_widget.cpp
    radio_link.cpp
    dab_window.cpp
    hf_weather_window.cpp
    dab_view.cpp
    dab_eq_panel.cpp
    aircraft_window.cpp
    spectrum_widget.cpp
    tx_outline.cpp
    tx_looks.cpp
    tx_board.cpp
    meter_gradients.cpp
    rx_board.cpp
    amp_board.cpp
    decode_board.cpp
    table_look_board.cpp
    readout_boards.cpp
    swr_looks.cpp
    look_preview.cpp
    caption_board.cpp
    caption_feed.hpp
    live_captions_window.cpp
    look_presets.cpp
    coverage_looks.cpp
    dx_board.cpp
    auto_mode_badges.cpp
    spectrum_data_layer.cpp
    notch_overlay.cpp
    jt_rx_controller.cpp
    psk_map_window.cpp
    qsl_cards.cpp
    qsl_viewer_window.cpp
    slice_overlay.cpp
    slices_window.cpp
    spectrum_insight_overlay.cpp
    logo_window.cpp
    cat_serial_port.cpp
    cat_tcp_server.cpp
    system_monitor_window.cpp
    cross_needle_meter.cpp
    wsjtx_link.cpp
    wsjtx_link_protocol.cpp
    opengl_spectrum_renderer.cpp
    video_background.cpp
    camera_capture.cpp
    camera_window.cpp
    qrhi_spectrum_renderer.cpp
    waterfall_3d_widget.cpp
    qrhi_waterfall_3d_widget.cpp
    globe_3d_widget.cpp
    qrhi_globe_3d_widget.cpp
    gradient_strip_widget.cpp
    gradient_box_widget.cpp
    waterfall_widget.cpp
    vfo_favorites.cpp
    touch_console_window.cpp
    touch_console_extra.cpp
    nav_icons.cpp
    meter_widget.cpp
    effect_meters.cpp
    interface_panel.cpp
    oc_led_strip_widget.cpp
    radio_constants.cpp
    receiver_panel.cpp
    rx1_window.cpp
    rx2_window.cpp
    settings_window.cpp
    midi_setup_window.cpp
    cfc_config_window.cpp
    tx_meters_window.cpp
    tx_log.cpp
    tx_log_window.cpp
    custom_meters_window.cpp
    rx_meters_window.cpp
    vfo_favorites_window.cpp
    ps_spectrum_view.cpp
    ps_amp_view.cpp
    ps_graphs.cpp
    audio_scope_widget.cpp
    ps_window.cpp
    freedv_reporter_window.cpp
    place_lookup.cpp
    antenna_switch_window.cpp
    antenna_analyzer_window.cpp
    antenna_designer_window.cpp
    tx_mic_wizard_window.cpp
    rx_eq_wizard_window.cpp
    swr_sweep_chart_widget.cpp
    smith_chart_widget.cpp
    amplifier_window.cpp
    atr1000_window.cpp
    plugin_manager.cpp
    vfo_display.cpp
    logbook_window.cpp
    main_window_help.cpp
    propagation_feed.cpp
    main_window_voice.cpp
    main_window_display_mode.cpp
    accessibility_names.cpp
    accessibility_auto_namer.cpp
    band_conditions.cpp
    band_conditions_service.cpp
    support_report.cpp
    system_info_dialog.cpp
    dx_cluster_panel.cpp
    hamqth_service.cpp
    rx_spots_panel.cpp
    rx_spots_window.cpp
    audio_file_decoder.cpp
    digital_decodes_window.cpp
    tuning_dial_window.cpp
    loupedeck_layout.cpp
    loupedeck_setup.cpp
    loupedeck_layout_window.cpp
    table_data.cpp
    rotator_dial_widget.cpp
    world_clock.cpp
    front_guard.cpp
    contact_distance.cpp
    contact_time.cpp
    tx_audio_check.cpp
    param_row.cpp
    rotator_window.cpp
    rig_window.cpp
    kiwi_window.cpp
    kiwi_views.cpp
    second_receiver_dsp.cpp
    second_receiver_window.cpp
    rotator_map_widget.cpp
    rotator_pointing.cpp
    stats_window.cpp
    coverage_map_widget.cpp
    maps_window.cpp
    spot_json.cpp
    eq_band_meter.cpp
    eq_curve_widget.cpp
    eq_style_widget.cpp
    weather_forecast.cpp
    weather_client.cpp
    solar_weather_parse.cpp
    solar_weather_client.cpp
    ft8_tx_sequencer.cpp
    translation_service.cpp
    shortwave_schedule.cpp
    translation_window.cpp
    tooltip_catalog.cpp
    tooltip_catalog_data.cpp
    tooltip_data_main.cpp
    tooltip_data_windows.cpp
    tooltip_data_settings_tx.cpp
    tooltip_data_settings_rx.cpp
    tooltip_data_settings_system.cpp
    tooltip_data_extra.cpp
    weather_popup.cpp
    weather_map_widget.cpp
    youtube_chat_window.cpp
    operator_profile.cpp
    window_reset.cpp
    saved_layouts.cpp
    log_upload.cpp
    whats_new.cpp
    update_check.cpp
    mp3_encoder.cpp
    stream_encoders.cpp
    app_window_capture.cpp
    live_streamer.cpp
    go_live_window.cpp
    obs_mic.cpp
    obs_mic_window.cpp
    spoken_spot.cpp
    button_icons.cpp
    hud_options_menu.cpp
    hud_resize.cpp
    settings_links.cpp
    view_menu_layout.cpp
    keyboard_shortcuts.cpp
    agc_lines_overlay.cpp
    tone_finder.cpp
    setup_notice.cpp
    find_anything.cpp
    health_check.cpp
    main_window_assist.cpp
    eq_response.cpp
    window_options_menu.cpp
    spectrum_rows_overlay.cpp
    waterfall_3d_decor.cpp
    voice_finishing_preview.cpp
    gpu_detection.cpp
    render_benchmark.cpp
    first_run_wizard.cpp
    ft8_rx_controller.cpp
    jtty_rx_controller.cpp
    cw_rx_controller.cpp
    optional_hardware.cpp
    ntp_clock_check.cpp
    ft4_rx_controller.cpp
    wspr_rx_controller.cpp
    ft_qso_tracker.cpp
    wsprnet_uploader.cpp
    pskreporter_packet.cpp
    pskreporter_uploader.cpp
    solar_position.cpp
)
if(HL2_ENABLE_LIVE_MAP)
    target_sources(hl2_gui PRIVATE live_map_widget.cpp)
    target_compile_definitions(hl2_gui PRIVATE HL2_ENABLE_LIVE_MAP)
endif()

set_target_properties(hl2_gui PROPERTIES
    AUTOMOC ON
)

if(NOT WIN32)   # Linux: the parts not ported yet are left out and answered by one file of stand-ins
    get_target_property(_sources hl2_gui SOURCES)
    list(REMOVE_ITEM _sources video_background.cpp camera_capture.cpp audio_file_decoder.cpp mp3_encoder.cpp stream_encoders.cpp
         live_streamer.cpp app_window_capture.cpp)
    set_property(TARGET hl2_gui PROPERTY SOURCES ${_sources})
    target_sources(hl2_gui PRIVATE linux/not_yet_ported.cpp)
    # Audio files and MP3 need libsndfile1-dev and libmp3lame-dev; without them the stand-ins answer.
    find_path(T1_SNDFILE_INCLUDE sndfile.h)
    find_library(T1_SNDFILE_LIBRARY sndfile)
    find_path(T1_LAME_INCLUDE lame/lame.h)
    find_library(T1_LAME_LIBRARY mp3lame)
    if(T1_SNDFILE_INCLUDE AND T1_SNDFILE_LIBRARY AND T1_LAME_INCLUDE AND T1_LAME_LIBRARY)
        target_sources(hl2_gui PRIVATE linux/audio_files.cpp)
        target_compile_definitions(hl2_gui PRIVATE T1_LINUX_AUDIO_FILES)
        target_include_directories(hl2_gui PRIVATE "${T1_SNDFILE_INCLUDE}" "${T1_LAME_INCLUDE}")
        target_link_libraries(hl2_gui PRIVATE "${T1_SNDFILE_LIBRARY}" "${T1_LAME_LIBRARY}")
    else()
        message(STATUS "Audio files and MP3 left out: install libsndfile1-dev and libmp3lame-dev")
    endif()
    target_include_directories(hl2_gui PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_sources(hl2_gui PRIVATE linux/device_watch.cpp)   # says when a chosen sound device has gone
    find_library(T1_PULSE_LIBRARY pulse REQUIRED)
    target_link_libraries(hl2_gui PRIVATE "${T1_PULSE_LIBRARY}")
endif()

# Precompiled header, 2026-12-20 - the Qt widget headers that most of the ~200 GUI files include (counted from the
# sources) plus common standard headers, compiled once instead of in every file. C++ only (the target also holds C).
target_precompile_headers(hl2_gui PRIVATE
    "$<$<COMPILE_LANGUAGE:CXX>:<QApplication$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<QWidget$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<QSettings$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<QPainter$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<QTimer$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<QMenu$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<QLabel$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<QPushButton$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<QComboBox$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<QCheckBox$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<QVBoxLayout$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<QHBoxLayout$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<QDateTime$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<QString$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<algorithm$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<memory$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<string$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<vector$<ANGLE-R>>"
)

# QRhi rendering rewrite, Phase 2 (2026-09-03) - QRhiSpectrumRenderer's
# shader pair (see that class's own header remarks for why ALL of its
# draws - trace fill/line, peak hold, noise floor, grid, tuning line,
# RX/TX passband shading - share this one shader across 4 pipeline objects
# that only differ in primitive topology). Supersedes Phase 1's throwaway
# smoketest target (shaders/_smoketest.*, deleted) now that real QRhi
# rendering code exists to prove the toolchain against instead.
qt_add_shaders(hl2_gui "hl2_shaders_spectrum"
    PREFIX "/shaders"
    FILES
        shaders/spectrum_shape.vert
        shaders/spectrum_shape.frag
        shaders/spectrum_image.vert
        shaders/spectrum_image.frag
)

# QRhi rendering rewrite, Phase 3 (2026-09-03) - QRhiWaterfall3DWidget's
# shader pairs: the 3D waterfall's lines, and the starfield backdrop (now used
# by the globe view only).
qt_add_shaders(hl2_gui "hl2_shaders_waterfall3d"
    PREFIX "/shaders"
    FILES
        shaders/waterfall3d_terrain.vert
        shaders/waterfall3d_terrain.frag
        shaders/waterfall3d_starfield.vert
        shaders/waterfall3d_starfield.frag
)

# QRhi rendering rewrite, Phase 4 (2026-09-03) - QRhiGlobe3DWidget's own
# sphere+marker shader pairs (see that class's own header remarks). The
# starfield backdrop deliberately reuses Phase 3's already-baked
# hl2_shaders_waterfall3d resource (byte-identical source) rather than
# baking a duplicate copy under a second resource name.
qt_add_shaders(hl2_gui "hl2_shaders_globe3d"
    PREFIX "/shaders"
    FILES
        shaders/globe_sphere.vert
        shaders/globe_sphere.frag
        shaders/globe_marker.vert
        shaders/globe_marker.frag
        shaders/globe_tracking_line.vert
        shaders/globe_tracking_line.frag
)

target_compile_definitions(hl2_gui PRIVATE HL2_APP_VERSION="${PROJECT_VERSION}")
# The SDRplay helper (sdrplay_helper/) goes in sdrplay beside the program, where the program looks for it.
if(TARGET t1_sdrplay_helper)
    add_custom_target(t1_sdrplay_copy
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:hl2_gui>/sdrplay"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:t1_sdrplay_helper>" "$<TARGET_FILE_DIR:hl2_gui>/sdrplay"
        COMMENT "Copying the SDRplay helper into sdrplay beside hl2_gui.exe")
    add_dependencies(hl2_gui t1_sdrplay_copy)
endif()
# The RTL-SDR and RX-888 helpers (usb_helpers/), likewise, in rtlsdr and rx888.
foreach(_radio rtlsdr rx888)
    if(NOT TARGET t1_${_radio}_helper)
        continue()   # not ported yet
    endif()
    add_custom_target(t1_${_radio}_copy
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:hl2_gui>/${_radio}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:t1_${_radio}_helper>" "$<TARGET_FILE_DIR:hl2_gui>/${_radio}"
        COMMENT "Copying the ${_radio} helper beside hl2_gui.exe")
    add_dependencies(hl2_gui t1_${_radio}_copy)
endforeach()
set(_hl2_helper_libs "")
if(TARGET hl2_helper)
    set(_hl2_helper_libs hl2_helper)
endif()
if(TARGET hl2_sdrplay)
    list(APPEND _hl2_helper_libs hl2_sdrplay)
endif()
target_link_libraries(hl2_gui PRIVATE Qt6::WebSockets Qt6::Widgets Qt6::Svg Qt6::OpenGL Qt6::OpenGLWidgets Qt6::Network OpenGL::GL hl2_protocol hl2_protocol2 hl2_wdsp hl2_audio hl2_hardware hl2_tci hl2_cat hl2_logbook hl2_dxcluster hl2_midi hl2_freedv hl2_translate hl2_ft8 hl2_jtty hl2_wspr hl2_jt hl2_rade hl2_stream hl2_rx888 ${_hl2_helper_libs} hl2_dab hl2_dv hl2_adsb hl2_ais hl2_vdl2 hl2_sensors)
if(WIN32)
    target_link_libraries(hl2_gui PRIVATE advapi32 crypt32 iphlpapi dxgi winmm mf mfplat mfreadwrite mfuuid strmiids dwmapi propsys ole32)
endif()

# QRhi rendering rewrite (2026-09-03) - qrhi_spectrum_renderer.cpp includes
# <rhi/qrhi.h>, which lives under Qt6::Gui's own versioned "private-style"
# include path (.../include/Qt6/QtGui/<version>/QtGui/rhi/qrhi.h) - NOT
# exposed by the plain Qt6::Gui/Qt6::Widgets INTERFACE_INCLUDE_DIRECTORIES
# (confirmed directly against Qt6GuiTargets.cmake: only ".../include/Qt6/
# QtGui" and ".../include/Qt6" are public). This vcpkg Qt6 build doesn't
# generate a separate GuiPrivate CMake target the way an official Qt
# installer does, so the versioned dir is added directly here instead -
# globbed rather than hardcoding the Qt point version, so a future Qt bump
# within this same vcpkg baseline doesn't silently break this.
get_target_property(_qtGuiIncludeDirs Qt6::Gui INTERFACE_INCLUDE_DIRECTORIES)
list(GET _qtGuiIncludeDirs 0 _qtGuiBaseIncludeDir)
file(GLOB _qtGuiVersionedIncludeDir "${_qtGuiBaseIncludeDir}/*/QtGui")
target_include_directories(hl2_gui PRIVATE ${_qtGuiVersionedIncludeDir})
if(HL2_ENABLE_LIVE_MAP)
    target_link_libraries(hl2_gui PRIVATE Qt6::WebEngineWidgets)
endif()

# Wisdom cache directory is computed at RUNTIME (main.cpp, via
# QStandardPaths::AppDataLocation) rather than baked in here as a
# compile-time define - unlike hl2_tests.exe/tx_audio_bench (internal dev
# tools that only ever run from this build tree), hl2_gui is the app that
# actually ships in the installer and must regenerate its own wisdom cache
# in a location that exists on the end user's machine, not this dev
# machine's own CMAKE_BINARY_DIR.

if(NOT WIN32)
    # Function names in the freeze recorder's stacks (freeze_recorder.hpp). Must be above the return() below.
    set_property(TARGET hl2_gui PROPERTY ENABLE_EXPORTS ON)
    # The maps' images and place list, beside the program as on Windows.
    add_custom_command(TARGET hl2_gui POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:hl2_gui>/resources"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/resources/world_terrain.png"
            "${CMAKE_CURRENT_SOURCE_DIR}/resources/world_night_lights.png" "${CMAKE_CURRENT_SOURCE_DIR}/resources/world_terrain_bump.png"
            "${CMAKE_CURRENT_SOURCE_DIR}/resources/places.tsv" "$<TARGET_FILE_DIR:hl2_gui>/resources")
    if(HL2_ENABLE_LIVE_MAP)
        add_custom_command(TARGET hl2_gui POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/resources/live_map.html"
                "${CMAKE_CURRENT_SOURCE_DIR}/resources/rotator_map.html" "$<TARGET_FILE_DIR:hl2_gui>/resources")
    endif()
    # The speech engine's libraries go beside the program; llama.cpp's are in a folder of their own on Ubuntu.
    set_property(TARGET hl2_gui PROPERTY BUILD_RPATH "$ORIGIN")
    set_property(TARGET hl2_gui PROPERTY INSTALL_RPATH "$ORIGIN;/usr/lib/x86_64-linux-gnu/llama")
    if(HL2_SHERPA_RUNTIME_LIBRARIES)
        add_custom_command(TARGET hl2_gui POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${HL2_SHERPA_RUNTIME_LIBRARIES} "$<TARGET_FILE_DIR:hl2_gui>")
    endif()
    # DeepFilterNet (third_party/deepfilter/README.md); without it the DFN box stays off.
    if(EXISTS "${CMAKE_SOURCE_DIR}/third_party/deepfilter/libdeep_filter_ladspa.so")
        add_custom_command(TARGET hl2_gui POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/third_party/deepfilter/libdeep_filter_ladspa.so"
                "$<TARGET_FILE_DIR:hl2_gui>")
    else()
        message(WARNING "third_party/deepfilter/libdeep_filter_ladspa.so is missing (see the README there): DFN will be off.")
    endif()
    # The RTL-SDR helper, in rtlsdr/ beside the program as on Windows.
    add_dependencies(hl2_gui t1_rtlsdr_helper)
    add_custom_command(TARGET hl2_gui POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:hl2_gui>/rtlsdr"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:t1_rtlsdr_helper>" "$<TARGET_FILE_DIR:hl2_gui>/rtlsdr")
    if(TARGET t1_sdrplay_helper)   # in sdrplay/, when SDRplay's headers were there to build it
        add_dependencies(hl2_gui t1_sdrplay_helper)
        add_custom_command(TARGET hl2_gui POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:hl2_gui>/sdrplay"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:t1_sdrplay_helper>" "$<TARGET_FILE_DIR:hl2_gui>/sdrplay")
    endif()
    # main.cpp tells the window manager which window lies over which.
    find_library(HL2_XCB_LIBRARY xcb REQUIRED)
    target_link_libraries(hl2_gui PRIVATE "${HL2_XCB_LIBRARY}")
    return()   # Linux: what follows copies Windows runtime files beside the program
endif()

if(WDSP_RUNTIME_DLLS)
    add_custom_command(TARGET hl2_gui POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${WDSP_RUNTIME_DLLS} "$<TARGET_FILE_DIR:hl2_gui>"
        COMMENT "Copying wdsp's runtime DLL dependencies next to hl2_gui.exe")
endif()

# FreeDV (2026-09-04, RADE added 2026-09-15) - hl2_freedv's codec2 AND RADE
# boundaries are both MinGW-built DLLs, see src/CMakeLists.txt's own
# HL2_FREEDV_RUNTIME_DLLS remarks - must sit next to hl2_gui.exe the same
# way wdsp's own DLLs do above.
if(HL2_FREEDV_RUNTIME_DLLS)
    add_custom_command(TARGET hl2_gui POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${HL2_FREEDV_RUNTIME_DLLS} "$<TARGET_FILE_DIR:hl2_gui>"
        COMMENT "Copying codec2/RADE's runtime DLL dependencies next to hl2_gui.exe")
endif()

# vcpkg's sqlite3 port builds as a shared library on this triplet
# (sqlite3.dll) - same "must sit next to the exe" requirement as WDSP's
# own fftw3 DLL fallback above, see hl2_logbook's own CMakeLists remarks.
if(WIN32)
    add_custom_command(TARGET hl2_gui POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:unofficial::sqlite3::sqlite3>
            "$<TARGET_FILE_DIR:hl2_gui>"
        COMMENT "Copying sqlite3's runtime DLL next to hl2_gui.exe")
endif()

# Whisper (live captions, see translation_service.hpp) is a shared library in vcpkg: whisper.dll plus the ggml DLLs it
# needs must sit next to the exe (and are then captured by the install(DIRECTORY ...) rule in the top-level CMakeLists).
find_package(whisper CONFIG QUIET)
if(WIN32 AND whisper_FOUND)
    set(_hl2_whisper_bin "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}$<$<CONFIG:Debug>:/debug>/bin")
    add_custom_command(TARGET hl2_gui POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${_hl2_whisper_bin}/whisper.dll" "${_hl2_whisper_bin}/ggml.dll"
            "${_hl2_whisper_bin}/ggml-base.dll" "${_hl2_whisper_bin}/ggml-cpu.dll" "${_hl2_whisper_bin}/ggml-vulkan.dll"
            "$<TARGET_FILE_DIR:hl2_gui>"
        COMMENT "Copying whisper.cpp's runtime DLLs next to hl2_gui.exe")
endif()

if(WIN32 AND HL2_SHERPA_RUNTIME_DLLS)
    add_custom_command(TARGET hl2_gui POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${HL2_SHERPA_RUNTIME_DLLS} "$<TARGET_FILE_DIR:hl2_gui>"
        COMMENT "Copying sherpa-onnx's runtime DLLs next to hl2_gui.exe")
endif()

# PortAudio (ASIO device support, see asio_device.hpp) also builds as a
# shared library on this triplet (portaudio.dll) - same "must sit next to
# the exe" requirement as sqlite3's own copy step just above.
if(WIN32)
    add_custom_command(TARGET hl2_gui POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:portaudio>
            "$<TARGET_FILE_DIR:hl2_gui>"
        COMMENT "Copying portaudio's runtime DLL next to hl2_gui.exe")
endif()

# Qt6's own shared DLLs (Core/Gui/Widgets/...) also need to be next to the
# exe - windeployqt is the standard tool for this, but it isn't available
# until Qt is actually built/installed. Fall back to a plain DLL copy of
# whatever Qt6::Widgets and its dependencies resolve to, mirroring the
# WDSP_RUNTIME_DLLS pattern above rather than depending on windeployqt
# being on PATH.
if(WIN32)
    set(_qtRuntimeDlls
        $<TARGET_FILE:Qt6::Core> $<TARGET_FILE:Qt6::Gui> $<TARGET_FILE:Qt6::Widgets>
        $<TARGET_FILE:Qt6::SerialPort> $<TARGET_FILE:Qt6::WebSockets> $<TARGET_FILE:Qt6::Network> $<TARGET_FILE:Qt6::Svg>)
    if(HL2_ENABLE_LIVE_MAP)
        list(APPEND _qtRuntimeDlls $<TARGET_FILE:Qt6::WebEngineWidgets> $<TARGET_FILE:Qt6::WebEngineCore>)
    endif()
    add_custom_command(TARGET hl2_gui POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${_qtRuntimeDlls}
            "$<TARGET_FILE_DIR:hl2_gui>"
        COMMENT "Copying Qt6 runtime DLLs next to hl2_gui.exe")

    # Without the platform plugin, a Qt GUI app fails to even start on
    # Windows ("no Qt platform plugin could be initialized") - this is the
    # one piece windeployqt normally handles that a plain DLL copy alone
    # (above) doesn't cover. Qt6::QWindowsIntegrationPlugin is the CMake
    # imported target for it when the qtbase "gui" feature's platform
    # plugin is built (the default on Windows).
    if(TARGET Qt6::QWindowsIntegrationPlugin)
        add_custom_command(TARGET hl2_gui POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:hl2_gui>/platforms"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_FILE:Qt6::QWindowsIntegrationPlugin>
                "$<TARGET_FILE_DIR:hl2_gui>/platforms"
            COMMENT "Copying Qt6 Windows platform plugin next to hl2_gui.exe")
    endif()

    # Picture-format plugins (2026-10-10, user: "when i select a background image it does not display"): PNG and BMP are built into Qt, but
    # JPEG (the most common picture format) and GIF each need their own plugin in <exe dir>/imageformats, which was never deployed - so a JPG
    # chosen as the spectrum background (or the logo) silently failed to load. The install rule copies this folder along with the rest.
    foreach(_imgPlugin Qt6::QJpegPlugin Qt6::QGifPlugin Qt6::QIcoPlugin Qt6::QSvgPlugin)
        if(TARGET ${_imgPlugin})
            add_custom_command(TARGET hl2_gui POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:hl2_gui>/imageformats"
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    $<TARGET_FILE:${_imgPlugin}>
                    "$<TARGET_FILE_DIR:hl2_gui>/imageformats"
                COMMENT "Copying Qt6 picture-format plugin ${_imgPlugin} next to hl2_gui.exe")
        endif()
    endforeach()
    # The JPEG plugin loads libjpeg at run time (vcpkg's jpeg62.dll, in the same bin folder as Qt6Core.dll); without it next to the exe the
    # plugin above fails to load and JPEG pictures still do not show.
    if(TARGET Qt6::QJpegPlugin)
        add_custom_command(TARGET hl2_gui POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "$<TARGET_FILE_DIR:Qt6::Core>/jpeg62.dll"
                "$<TARGET_FILE_DIR:hl2_gui>"
            COMMENT "Copying libjpeg (jpeg62.dll) next to hl2_gui.exe")
    endif()

    # Weather badge (2026-08-30) - QNetworkAccessManager needs a real TLS
    # backend to make the Open-Meteo HTTPS request; without this plugin
    # present at runtime it's the exact "No functional TLS backend was
    # found" failure already seen from Qt's own console spam elsewhere in
    # this app (main.cpp's WIN32 subsystem switch just hid the warning, it
    # never fixed the underlying missing-plugin gap). Qt6::QTlsBackendOpenSSL
    # is the imported target for it (this vcpkg build has openssl_linked=ON,
    # confirmed via CMakeCache.txt) - same "make_directory + copy_if_different
    # into a Qt-plugin-subfolder-named dir" pattern as the platform plugin
    # above, just "tls" instead of "platforms".
    if(TARGET Qt6::QTlsBackendOpenSSLPlugin)
        add_custom_command(TARGET hl2_gui POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:hl2_gui>/tls"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_FILE:Qt6::QTlsBackendOpenSSLPlugin>
                "$<TARGET_FILE_DIR:hl2_gui>/tls"
            COMMENT "Copying Qt6 OpenSSL TLS backend plugin next to hl2_gui.exe")
    endif()
    # libssl/libcrypto themselves - the plugin above load-fails without
    # these actually sitting next to hl2_gui.exe (see find_package(OpenSSL)
    # remarks above for why TARGET_FILE can't be used here and why this
    # copies by literal filename out of Qt6::Core's own bin directory
    # instead - vcpkg builds Qt6 against this exact OpenSSL, so the two
    # DLLs are guaranteed to live right alongside Qt6Core.dll).
    add_custom_command(TARGET hl2_gui POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE_DIR:Qt6::Core>/libssl-3-x64.dll"
            "$<TARGET_FILE_DIR:Qt6::Core>/libcrypto-3-x64.dll"
            "$<TARGET_FILE_DIR:hl2_gui>"
        COMMENT "Copying OpenSSL runtime DLLs next to hl2_gui.exe")
endif()

# Coverage map terrain background (CoverageMapWidget loads this via
# applicationDirPath() + "resources/world_terrain.png", see that class's
# own remarks) - NOT gated on HL2_ENABLE_LIVE_MAP, the Coverage tab is the
# always-built native tab (Tab 2/"Live" is the qtwebengine one). PNG
# specifically, not JPEG - PNG decoding is always built into Qt6::Gui
# itself (already deployed, no imageformats plugin needed); JPEG would
# need a separate optional Qt plugin this app doesn't currently deploy.
# Same "plain copy next to the exe" convention as live_map.html below, no
# Qt resource (.qrc) system used anywhere in this project yet.
add_custom_command(TARGET hl2_gui POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:hl2_gui>/resources"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/world_terrain.png"
        "$<TARGET_FILE_DIR:hl2_gui>/resources"
    COMMENT "Copying world_terrain.png next to hl2_gui.exe")

# Towns for the FreeDV Reporter's Location column (place_lookup.cpp).
add_custom_command(TARGET hl2_gui POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/places.tsv"
        "$<TARGET_FILE_DIR:hl2_gui>/resources"
    COMMENT "Copying places.tsv next to hl2_gui.exe")

# Globe night-lights + terrain-relief textures, 2026-09-10 (user: "is
# there a more detailed 3d globe") - the nicer look comes from an atmosphere
# glow, a night-side city-lights texture, and a bump/relief map, all sourced
# from three-globe's own CDN example assets - see Globe3DWidget's own
# CompileShaders remarks for how these get used). Same PNG-only reasoning
# as world_terrain.png just above - the night-lights source was JPEG,
# converted to PNG once at fetch time rather than deploying a JPEG plugin
# this app doesn't otherwise need.
add_custom_command(TARGET hl2_gui POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:hl2_gui>/resources"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/world_night_lights.png"
        "$<TARGET_FILE_DIR:hl2_gui>/resources"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/world_terrain_bump.png"
        "$<TARGET_FILE_DIR:hl2_gui>/resources"
    COMMENT "Copying globe night-lights/bump-map textures next to hl2_gui.exe")

if(HL2_ENABLE_LIVE_MAP)
# Live map HTML/JS (LiveMapWidget loads this via applicationDirPath() +
# "resources/live_map.html", see that class's own remarks) - same "plain
# copy next to the exe" convention as every DLL copy step above, no Qt
# resource (.qrc) system used anywhere in this project yet.
add_custom_command(TARGET hl2_gui POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:hl2_gui>/resources"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/live_map.html"
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/rotator_map.html"
        "$<TARGET_FILE_DIR:hl2_gui>/resources"
    COMMENT "Copying live_map.html next to hl2_gui.exe")

# QtWebEngine's own runtime footprint, 2026-08-16 - genuinely different
# from every other Qt module linked above: it's a Chromium embed, so it
# needs its own out-of-process renderer executable
# (QtWebEngineProcess.exe), ICU data, and V8/Blink resource paks/locale
# files alongside the exe, not just a DLL. vcpkg's own qtwebengine port
# installs these under its own share/qtwebengineprocess-arch-specific tool
# path + share/qt6/resources + share/qt6/translations - copying the whole
# thing wholesale (rather than hand-picking files) since the exact file
# set is Chromium's own internal implementation detail, not something this
# project should hardcode a brittle list for.
if(TARGET Qt6::WebEngineCore)
    get_target_property(_qtWebEngineCoreLoc Qt6::WebEngineCore IMPORTED_LOCATION_RELEASE)
    if(NOT _qtWebEngineCoreLoc)
        get_target_property(_qtWebEngineCoreLoc Qt6::WebEngineCore IMPORTED_LOCATION)
    endif()
    if(_qtWebEngineCoreLoc)
        get_filename_component(_qtBinDir "${_qtWebEngineCoreLoc}" DIRECTORY)
        get_filename_component(_qtInstalledRoot "${_qtBinDir}/.." ABSOLUTE)
        if(EXISTS "${_qtInstalledRoot}/tools/Qt6/bin/QtWebEngineProcess.exe")
            add_custom_command(TARGET hl2_gui POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${_qtInstalledRoot}/tools/Qt6/bin/QtWebEngineProcess.exe"
                    "$<TARGET_FILE_DIR:hl2_gui>"
                COMMENT "Copying QtWebEngineProcess.exe next to hl2_gui.exe")
        endif()
        # Real bug found + fixed 2026-09-10 (first live launch after
        # qtwebengine's own multi-hour vcpkg build FINALLY completed -
        # crashed with a Qt qFatal() inside WebEngineLibraryInfo::
        # getResolvedLocale/getPath, real WinDbg stack trace confirmed -
        # this copy logic had never actually been exercised end-to-end
        # before now, every prior session got stuck earlier in the
        # Chromium compile itself). The ORIGINAL paths here
        # (${_qtInstalledRoot}/resources and
        # ${_qtInstalledRoot}/translations/qtwebengine_locales) don't
        # exist in vcpkg's own qtwebengine port layout - confirmed via a
        # real `find` over vcpkg_installed/x64-windows: the actual files
        # live one level deeper, under share/Qt6/resources and
        # translations/Qt6/qtwebengine_locales. The EXISTS guards were
        # silently false the whole time, so `resources/` got created but
        # left empty and `translations/` never got created at all -
        # QtWebEngine's own startup fatal-errors the instant it tries to
        # actually load a page (first real QWebEngineView::setUrl call),
        # not at construction, which is why this went unnoticed until a
        # real live test.
        if(EXISTS "${_qtInstalledRoot}/share/Qt6/resources")
            add_custom_command(TARGET hl2_gui POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_directory
                    "${_qtInstalledRoot}/share/Qt6/resources"
                    "$<TARGET_FILE_DIR:hl2_gui>/resources"
                COMMENT "Copying QtWebEngine's own resource paks next to hl2_gui.exe")
        endif()
        if(EXISTS "${_qtInstalledRoot}/translations/Qt6/qtwebengine_locales")
            add_custom_command(TARGET hl2_gui POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_directory
                    "${_qtInstalledRoot}/translations/Qt6/qtwebengine_locales"
                    "$<TARGET_FILE_DIR:hl2_gui>/translations/qtwebengine_locales"
                COMMENT "Copying QtWebEngine's own locale data next to hl2_gui.exe")
        endif()
    endif()
endif()
endif() # HL2_ENABLE_LIVE_MAP

if(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS)
    add_custom_command(TARGET hl2_gui POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS} "$<TARGET_FILE_DIR:hl2_gui>"
        COMMENT "Copying the Visual C++ runtime next to hl2_gui")
endif()

# DeepFilterNet3 (noise reduction, third_party/deepfilter/README.md): the plugin and its notice beside the program, from where
# the installer takes them.
if(EXISTS "${CMAKE_SOURCE_DIR}/third_party/deepfilter/deep_filter_ladspa.dll")
    add_custom_command(TARGET hl2_gui POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/third_party/deepfilter/deep_filter_ladspa.dll" "$<TARGET_FILE_DIR:hl2_gui>"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/third_party/deepfilter/README.md" "$<TARGET_FILE_DIR:hl2_gui>/DeepFilterNet-notice.txt")
else()
    message(WARNING "third_party/deepfilter/deep_filter_ladspa.dll is missing (see the README there): DFN will be off.")
endif()

# The DAB decoder's libraries go beside the program.
if(TARGET dab_cmdline)
    add_custom_command(TARGET hl2_gui POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/build/vcpkg_dab/x64-windows/bin/faad-2.dll"
            "${CMAKE_SOURCE_DIR}/third_party/fftw/win64/libfftw3f-3.dll" "$<TARGET_FILE_DIR:hl2_gui>")
endif()
