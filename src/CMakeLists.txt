# Core radio engine, built first per the chosen build order (see
# docs/architecture.md) - protocol layer now, DSP wrapper and audio I/O
# next. No GUI target here yet.

add_library(hl2_protocol STATIC
    hl2/protocol/metis_discovery.cpp
    hl2/protocol/radio_session.cpp
    hl2/protocol/tx_safety_timer.cpp
    hl2/protocol/auto_attenuate_controller.cpp
)

target_include_directories(hl2_protocol PUBLIC "${CMAKE_SOURCE_DIR}/include")
target_compile_definitions(hl2_protocol PUBLIC ASIO_STANDALONE ASIO_NO_DEPRECATED)
if(WIN32)
    # Windows 10+ - silences asio's own "assuming Windows 7" build warning.
    target_compile_definitions(hl2_protocol PUBLIC _WIN32_WINNT=0x0A00)
endif()

find_package(asio CONFIG REQUIRED)
target_link_libraries(hl2_protocol PUBLIC asio::asio)

if(WIN32)
    target_link_libraries(hl2_protocol PUBLIC ws2_32 wsock32 iphlpapi)
endif()

# TRX Duo (2nd radio) - real openHPSDR "Protocol 2" wire format, genuinely
# different from HL2's own Protocol 1 (see docs/trx_duo/protocol_notes.md
# and this library's own p2_discovery.hpp top-of-file remarks). Deliberately
# a SEPARATE library/namespace, not folded into hl2_protocol above - see
# the project's standing rule: HL2 stays
# priority #1, TRX Duo support must be additive-only, never touching the
# existing HL2 protocol code. Research-stage only as of 2026-09-08 - not
# yet wired into hl2_gui/MainWindow, not yet live-verified against real
# hardware (the user's TRX Duo wasn't powered on during this research).
add_library(trx_duo_protocol STATIC
    trx_duo/protocol/p2_discovery.cpp
)

target_include_directories(trx_duo_protocol PUBLIC "${CMAKE_SOURCE_DIR}/include")
target_compile_definitions(trx_duo_protocol PUBLIC ASIO_STANDALONE ASIO_NO_DEPRECATED)
if(WIN32)
    target_compile_definitions(trx_duo_protocol PUBLIC _WIN32_WINNT=0x0A00)
endif()

target_link_libraries(trx_duo_protocol PUBLIC asio::asio)
if(WIN32)
    target_link_libraries(trx_duo_protocol PUBLIC ws2_32 wsock32 iphlpapi)
endif()

# FlexRadio (SmartSDR) support - see docs/FLEX_SUPPORT.md.
add_library(hl2_flex STATIC
    hl2/flex/flex_protocol.cpp
)
target_include_directories(hl2_flex PUBLIC ${CMAKE_SOURCE_DIR}/include)

# openHPSDR Protocol 2 (Apache Labs ANAN family) - packet layer + receive-only session, 2026-10-22. Separate from hl2_protocol on purpose.
add_library(hl2_protocol2 STATIC
    hl2/protocol2/p2_session.cpp
    hl2/protocol2/p2_discovery.cpp
)
target_include_directories(hl2_protocol2 PUBLIC "${CMAKE_SOURCE_DIR}/include")
target_compile_definitions(hl2_protocol2 PUBLIC ASIO_STANDALONE ASIO_NO_DEPRECATED)
if(WIN32)
    target_compile_definitions(hl2_protocol2 PUBLIC _WIN32_WINNT=0x0A00)
    target_link_libraries(hl2_protocol2 PUBLIC ws2_32 wsock32 iphlpapi)
endif()
target_link_libraries(hl2_protocol2 PUBLIC asio::asio hl2_protocol)

add_library(hl2_wdsp STATIC
    hl2/wdsp/wdsp_channel.cpp
    hl2/wdsp/wdsp_tx_channel.cpp
    hl2/wdsp/radio_extras.cpp
    hl2/wdsp/ps_correction_file.cpp
    hl2/wdsp/puresignal_control.cpp
    hl2/wdsp/puresignal_capture.cpp
    hl2/wdsp/ps_spectrum.cpp
    hl2/wdsp/spectrum_analyzer.cpp
    hl2/wdsp/noise_floor_tracker.cpp
    hl2/wdsp/slice_bank.cpp
)
target_include_directories(hl2_wdsp PUBLIC "${CMAKE_SOURCE_DIR}/include")
target_link_libraries(hl2_wdsp PRIVATE wdsp)

# RadeChannel (2026-10-04) - the first real C++ port of the RADE TX/RX
# pipeline, built and unit-tested in isolation (tests/rade/) - NOT yet
# wired into hl2_gui's own audio chains or any GUI. See
# include/hl2/rade/rade_channel.hpp's own remarks and project memory's
# project_hl2_cpp23_rade_real_architecture_20261004.md for the full
# design rationale. Every dependency here (radae_c/opus_dnn/r8brain/
# rade_text/radae_micdsp) was vendored and proven working earlier this
# same project phase - see third_party/README.md.
add_library(hl2_rade STATIC
    hl2/rade/rade_channel.cpp
    # RX-only IVoiceDecoder adapter wrapping RadeChannel (2026-10-04) -
    # kept HERE rather than in hl2_freedv deliberately: hl2_freedv is
    # already linked (transitively) into hl2_gui, and this is explicitly
    # NOT yet wired into the app's own FreeDV mode switch. Only needs
    # freedv_modem.hpp's pure-abstract IVoiceDecoder interface (no .cpp
    # of its own to link), already reachable via hl2_rade's own
    # PUBLIC include/ path below.
    hl2/freedv/rade_v2_decoder.cpp
)
target_include_directories(hl2_rade PUBLIC "${CMAKE_SOURCE_DIR}/include")
target_include_directories(hl2_rade PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/opus_dnn/dnn"
    "${CMAKE_SOURCE_DIR}/third_party/opus_dnn/include"
    "${CMAKE_SOURCE_DIR}/third_party/opus_dnn/celt"
)
target_link_libraries(hl2_rade PRIVATE radae_c opus r8brain rade_text radae_micdsp)

# FreeDV (2026-09-04) - codec2 cannot be compiled by MSVC (C99 complex.h/
# _Complex unsupported in any conformance mode - confirmed, not guessed).
# Solved by splitting the toolchain rather than patching codec2's source:
# third_party/codec2-mingw-prebuilt/ carries a real MinGW-w64-GCC-built
# codec2.dll plus an MSVC-compatible import lib generated from its exports
# via `lib.exe /def:... /machine:x64` - the exact same pattern this
# project already uses for third_party/fftw/. See
# third_party/README.md's own codec2-mingw-prebuilt/ section for the full
# regeneration steps and the one real gotcha (cc1.exe needs mingw64/bin on
# PATH or it fails with STATUS_DLL_NOT_FOUND). hl2_freedv itself is a
# normal MSVC-built static lib like every other engine library here - only
# the codec2 boundary crosses toolchains, via a plain C function-call ABI.
add_library(hl2_freedv STATIC
    hl2/freedv/freedv_resampler.cpp
    hl2/freedv/freedv_modem.cpp
    # RADE V1: the official rade_c built from source (third_party/radae_c), with Opus's LPCNet / FARGAN around it.
    hl2/freedv/rade_codec.cpp
)
target_include_directories(hl2_freedv PUBLIC "${CMAKE_SOURCE_DIR}/include")
if(WIN32)
    target_include_directories(hl2_freedv PRIVATE "${CMAKE_SOURCE_DIR}/third_party/codec2-mingw-prebuilt")
    target_link_libraries(hl2_freedv PRIVATE "${CMAKE_SOURCE_DIR}/third_party/codec2-mingw-prebuilt/lib/codec2.lib")
else()
    target_link_libraries(hl2_freedv PRIVATE codec2)
endif()
target_include_directories(hl2_freedv PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/opus_dnn/dnn"
    "${CMAKE_SOURCE_DIR}/third_party/opus_dnn/include"
    "${CMAKE_SOURCE_DIR}/third_party/opus_dnn/celt"
)
target_link_libraries(hl2_freedv PRIVATE wdsp radae_c opus)


# FT8/FT4 digital modes (2026-10-01) - user: "bring digital modes into our
# app natively... this has to be genuinely our app", with the explicit
# constraint that this NOT be a port of WSJT-X, ft8_lib, or any other
# existing implementation. Original C++ built against the protocol's own
# published, public-domain specification (Franke/Somerville/Taylor QEX
# July/Aug 2020 paper + its own reference archive ft4_ft8_protocols.tgz,
# both explicitly placed in the public domain by the authors, separate
# from WSJT-X's own GPLv3 application source - see ft8_crc.hpp's own
# remarks for the full citation). Plain C++, no third-party DSP dependency
# - unlike hl2_freedv's codec2/RADE boundary, there is no external codec
# here to bridge to. Deliberately its own static library (not folded into
# an existing target) so it can become its own opt-in CPack component in
# the installer later, per the user's own request.
add_library(hl2_ft8 STATIC
    hl2/ft8/ft8_crc.cpp
    hl2/ft8/ft8_message.cpp
    hl2/ft8/ft8_ldpc.cpp
    hl2/ft8/ft8_symbols.cpp
    hl2/ft8/ft8_modulator.cpp
    hl2/ft8/ft8_rx.cpp
    hl2/ft8/ft8_qso.cpp
    hl2/ft8/ft8_fft.cpp
    hl2/ft8/ft4_symbols.cpp
    hl2/ft8/ft4_whitening.cpp
    hl2/ft8/ft4_modulator.cpp
    hl2/ft8/ft4_rx.cpp
    hl2/ft8/ft8_multi.cpp
)
# GCC and Clang guard every complex multiply and library call for cases this decoder never meets, which made it nearly three
# times slower on Linux than on Windows: on a busy FT8 band a slot took longer to decode than it lasts (measured 2026-12-29).
if(NOT MSVC)
    target_compile_options(hl2_ft8 PRIVATE -fno-math-errno -fcx-limited-range -fno-signed-zeros -fno-trapping-math)
endif()
target_include_directories(hl2_ft8 PUBLIC "${CMAKE_SOURCE_DIR}/include")

# WSPR (2026-10-02) - a genuinely separate protocol from FT8/FT4 (Joe
# Taylor's own earlier 2008 design, a different FEC family entirely -
# convolutional, not LDPC), so its own library rather than folded into
# hl2_ft8. Original C++ built against the protocol's own public-domain
# reference material (Andy Talbot G4JNT's "The WSPR Coding Process", June
# 2009, http://www.g4jnt.com/wspr_coding_process.pdf, written specifically
# to document K1JT's own WSPR.EXE encoding for other implementers) - not a
# port of WSJT-X or any other existing WSPR implementation's source.
# JTTY (2026-10-08) - the RTTY-style keyboard-to-keyboard mode added in WSJT-X 3.2. Our own C++ implementing the protocol
# published in WSJT-X 3.2.0-rc1's lib/jtty (GNU GPL v3, WSJT Development Group); credited in CREDITS.md. Uses hl2_ft8 for the
# 28-bit call-sign packing and its FFT.
add_library(hl2_jtty STATIC
    hl2/jtty/jtty_fec.cpp
    hl2/jtty/jtty_source.cpp
    hl2/jtty/jtty_modulator.cpp
    hl2/jtty/jtty_rx.cpp
)
target_include_directories(hl2_jtty PUBLIC "${CMAKE_SOURCE_DIR}/include")
target_link_libraries(hl2_jtty PUBLIC hl2_ft8)

add_library(hl2_wspr STATIC
    hl2/wspr/wspr_message.cpp
    hl2/wspr/wspr_fec.cpp
    hl2/wspr/wspr_symbols.cpp
    hl2/wspr/wspr_modulator.cpp
    hl2/wspr/wspr_hash.cpp
    hl2/wspr/wspr_fano.cpp
    hl2/wspr/wspr_osd.cpp
    hl2/wspr/wspr_decoder.cpp
    hl2/wspr/wspr_tx.cpp
    hl2/wspr/wspr_fft.cpp
    hl2/wspr/wspr_rx.cpp
)
target_include_directories(hl2_wspr PUBLIC "${CMAKE_SOURCE_DIR}/include")

# JT9 and JT65 (2026-11-01): the shared 72-bit message format and the codes of both modes. Plain C++, no Qt or WDSP dependency.
add_library(hl2_jt STATIC
    hl2/jt/jt_message.cpp
    hl2/jt/jt_codec.cpp
    hl2/jt/jt_modem.cpp
)
target_include_directories(hl2_jt PUBLIC "${CMAKE_SOURCE_DIR}/include")
target_include_directories(hl2_jt PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/hl2/jt")
target_link_libraries(hl2_jt PUBLIC hl2_ft8)


# Live translation / captions (2026-09-25) - see docs/research_live_translation.md. The recogniser core (utterance
# segmenter, caption pipeline, model catalogue) is plain C++ and always built; the Whisper speech recogniser itself
# (whisper.cpp, MIT, from vcpkg) is compiled in only when that package is available, otherwise the feature reports
# that this build lacks it.
add_library(hl2_translate STATIC
    hl2/translate/utterance_segmenter.cpp
    hl2/translate/speech_recognizer.cpp
    hl2/translate/live_translator.cpp
    hl2/translate/model_catalog.cpp
    hl2/translate/whisper_recognizer.cpp
    hl2/translate/speech_synthesizer.cpp
    hl2/translate/voice_catalog.cpp
    hl2/translate/speech_mixer.cpp
    hl2/translate/announcement.cpp
    hl2/translate/note_dictator.cpp
    hl2/translate/sherpa_recognizer.cpp
    hl2/translate/voice_commands.cpp
    hl2/translate/speech_speaker.cpp
    hl2/translate/text_translator.cpp
    hl2/translate/radio_glossary.cpp
    hl2/translate/transmit_translator.cpp
)
target_include_directories(hl2_translate PUBLIC "${CMAKE_SOURCE_DIR}/include")
target_link_libraries(hl2_translate PUBLIC hl2_freedv)
# Spoken translation: the natural-sounding voice (Kokoro) runs through sherpa-onnx (Apache-2.0) and ONNX Runtime (MIT), vendored
# prebuilt in third_party/sherpa-onnx-prebuilt (see its README). Without it the speech features report they are missing.
set(HL2_SHERPA_DIR "${CMAKE_SOURCE_DIR}/third_party/sherpa-onnx-prebuilt")
if(WIN32 AND EXISTS "${HL2_SHERPA_DIR}/lib/sherpa-onnx-c-api.lib")
    target_include_directories(hl2_translate PUBLIC "${HL2_SHERPA_DIR}/include")
    target_link_libraries(hl2_translate PUBLIC "${HL2_SHERPA_DIR}/lib/sherpa-onnx-c-api.lib")
    target_compile_definitions(hl2_translate PUBLIC HL2_HAVE_SHERPA=1)
    set(HL2_SHERPA_RUNTIME_DLLS
        "${HL2_SHERPA_DIR}/bin/sherpa-onnx-c-api.dll"
        "${HL2_SHERPA_DIR}/bin/onnxruntime.dll"
        "${HL2_SHERPA_DIR}/bin/onnxruntime_providers_shared.dll"
        CACHE INTERNAL "sherpa-onnx + ONNX Runtime DLLs - copy next to any exe linking hl2_translate")
    message(STATUS "Speech engine (sherpa-onnx, Kokoro voices): enabled")
elseif(NOT WIN32 AND EXISTS "${HL2_SHERPA_DIR}/linux/lib/libsherpa-onnx-c-api.so")
    target_include_directories(hl2_translate PUBLIC "${HL2_SHERPA_DIR}/include")
    target_link_libraries(hl2_translate PUBLIC "${HL2_SHERPA_DIR}/linux/lib/libsherpa-onnx-c-api.so")
    target_compile_definitions(hl2_translate PUBLIC HL2_HAVE_SHERPA=1)
    set(HL2_SHERPA_RUNTIME_LIBRARIES
        "${HL2_SHERPA_DIR}/linux/lib/libsherpa-onnx-c-api.so"
        "${HL2_SHERPA_DIR}/linux/lib/libonnxruntime.so"
        CACHE INTERNAL "sherpa-onnx + ONNX Runtime - copy next to the program")
    message(STATUS "Speech engine (sherpa-onnx, Kokoro voices): enabled")
else()
    message(STATUS "Speech engine (sherpa-onnx): not found - spoken translation will be unavailable in this build")
endif()

find_package(whisper CONFIG QUIET)
if(whisper_FOUND)
    target_link_libraries(hl2_translate PUBLIC whisper)
    target_compile_definitions(hl2_translate PUBLIC HL2_HAVE_WHISPER=1)
    message(STATUS "Whisper speech recogniser: enabled")
else()
    message(STATUS "Whisper speech recogniser: not found - live captions will be unavailable in this build")
endif()
# Text translation for the transmit side (English to the operator's chosen language): llama.cpp (MIT, vcpkg) running a
# TranslateGemma model that the user downloads on request.
# Ubuntu's libllama-dev keeps its CMake files and library in a folder of their own.
find_package(llama CONFIG QUIET HINTS /usr/lib/x86_64-linux-gnu/llama/cmake-private)
if(llama_FOUND)
    target_link_libraries(hl2_translate PUBLIC llama)
    target_compile_definitions(hl2_translate PUBLIC HL2_HAVE_LLAMA=1)
    message(STATUS "Translation engine (llama.cpp): enabled")
else()
    message(STATUS "Translation engine (llama.cpp): not found - transmit translation will be unavailable in this build")
endif()

# Runtime deps for hl2_freedv's codec2 boundary - each DLL (plus
# codec2's 2 mingw-w64 runtime DLLs) must sit next to any .exe that links hl2_freedv,
# the same way Qt's own DLLs are copied into app/hl2_gui/CMakeLists.txt's
# output dir. Exposed as a variable (not a copy step here) since this is a
# plain engine library with no notion of "the app's own output directory" -
# app/hl2_gui/CMakeLists.txt is what actually copies these, once it links
# hl2_freedv.
if(WIN32)
set(HL2_FREEDV_RUNTIME_DLLS
    "${CMAKE_SOURCE_DIR}/third_party/codec2-mingw-prebuilt/bin/libcodec2.dll"
    "${CMAKE_SOURCE_DIR}/third_party/codec2-mingw-prebuilt/bin/libgcc_s_seh-1.dll"
    "${CMAKE_SOURCE_DIR}/third_party/codec2-mingw-prebuilt/bin/libwinpthread-1.dll"
    CACHE INTERNAL "codec2's DLL + its mingw-w64 runtime deps - copy next to any exe linking hl2_freedv"
)
endif()

if(WIN32)
    add_library(hl2_audio STATIC
        hl2/audio/replay_buffer.cpp
        hl2/audio/wav_recorder.cpp
        hl2/audio/iq_wav.cpp
        hl2/audio/wasapi_player.cpp
        hl2/audio/wasapi_player_buffer.cpp
        hl2/audio/wasapi_capture.cpp
        hl2/audio/audio_devices.cpp
        hl2/audio/asio_device.cpp
        hl2/audio/peak_limiter.cpp
        hl2/audio/biquad.cpp
        hl2/audio/tx_deesser.cpp
        hl2/audio/tx_exciter.cpp
        hl2/audio/band_level_meter.cpp
        hl2/audio/filter_fit.cpp
        hl2/audio/rx_assist.cpp
        hl2/audio/rx_denoiser.cpp
        hl2/audio/deep_filter.cpp
        hl2/audio/tx_plate_reverb.cpp
        hl2/audio/tx_finishing_chain.cpp
        hl2/audio/tx_voice_stages.cpp
        hl2/audio/tx_mic_analysis.cpp
        hl2/audio/tx_mic_checks.cpp
        hl2/audio/tx_mic_explain.cpp
        hl2/audio/tx_noise_reducer.cpp
        hl2/audio/rx_eq_analysis.cpp
        hl2/cw/cw_decoder.cpp
        hl2/cw/cw_skimmer.cpp
        hl2/textmodes/rtty_decoder.cpp
        hl2/textmodes/psk31_decoder.cpp
        hl2/textmodes/text_modulators.cpp
        hl2/textmodes/sstv_modulator.cpp
        hl2/textmodes/sstv_decoder.cpp
        hl2/cw/morse_keyer.cpp
        hl2/antenna/wire_antenna.cpp
    )
    target_include_directories(hl2_audio PUBLIC "${CMAKE_SOURCE_DIR}/include")
    target_link_libraries(hl2_audio PRIVATE ole32)
    # tx_mic_analysis.cpp's own ComputeFullChainSuggestedTxSettings, 2026-09-27 -
    # drives a private, offline TxChannel to simulate the real TX chain in
    # order (see tx_mic_analysis.hpp's own remarks) - PRIVATE since only
    # that one .cpp needs it, hl2_audio's own public header never exposes
    # a WDSP type.
    target_link_libraries(hl2_audio PRIVATE hl2_wdsp)
    target_link_libraries(hl2_audio PRIVATE rnnoise libspecbleach)   # rx_denoiser.cpp: RNNoise (NR3) and libspecbleach (NR4) on the received audio
    # the mic capture converts the device rate with the same polyphase resampler FreeDV uses (only that object is pulled in)
    target_link_libraries(hl2_audio PRIVATE hl2_freedv)
    target_link_libraries(hl2_audio PRIVATE hl2_ft8)   # filter_fit.cpp uses its FFT

    # ASIO device support (2026-08-16, see asio_device.hpp's own remarks) -
    # PortAudio built with its "asio" vcpkg feature (pulls in Steinberg's
    # ASIO SDK automatically via the asiosdk port, see vcpkg.json). PRIVATE
    # is fine here - a find_package-created imported target from a sibling
    # directory scope isn't guaranteed visible elsewhere regardless of
    # PUBLIC/PRIVATE (see app/hl2_gui/CMakeLists.txt's own remarks on this,
    # already true of unofficial-sqlite3 there), so hl2_gui's own
    # CMakeLists calls find_package(portaudio) again itself for its
    # POST_BUILD DLL-copy step (portaudio.dll, SHARED IMPORTED - see
    # portaudioTargets.cmake), same pattern as its sqlite3 copy step.
    find_package(portaudio CONFIG REQUIRED)
    target_link_libraries(hl2_audio PRIVATE portaudio)
endif()

if(NOT WIN32)   # Linux: the signal processing, and sound through PortAudio
    add_library(hl2_audio STATIC
        hl2/audio/linux_audio.cpp
        hl2/audio/wasapi_player_buffer.cpp
        hl2/audio/replay_buffer.cpp
        hl2/audio/wav_recorder.cpp
        hl2/audio/iq_wav.cpp
        hl2/audio/peak_limiter.cpp
        hl2/audio/biquad.cpp
        hl2/audio/tx_deesser.cpp
        hl2/audio/tx_exciter.cpp
        hl2/audio/band_level_meter.cpp
        hl2/audio/filter_fit.cpp
        hl2/audio/rx_assist.cpp
        hl2/audio/rx_denoiser.cpp
        hl2/audio/deep_filter.cpp
        hl2/audio/tx_plate_reverb.cpp
        hl2/audio/tx_finishing_chain.cpp
        hl2/audio/tx_voice_stages.cpp
        hl2/audio/tx_mic_analysis.cpp
        hl2/audio/tx_mic_checks.cpp
        hl2/audio/tx_mic_explain.cpp
        hl2/audio/tx_noise_reducer.cpp
        hl2/audio/rx_eq_analysis.cpp
        hl2/cw/cw_decoder.cpp
        hl2/cw/cw_skimmer.cpp
        hl2/textmodes/rtty_decoder.cpp
        hl2/textmodes/psk31_decoder.cpp
        hl2/textmodes/text_modulators.cpp
        hl2/textmodes/sstv_modulator.cpp
        hl2/textmodes/sstv_decoder.cpp
        hl2/cw/morse_keyer.cpp
        hl2/antenna/wire_antenna.cpp
    )
    target_include_directories(hl2_audio PUBLIC "${CMAKE_SOURCE_DIR}/include")
    target_link_libraries(hl2_audio PRIVATE hl2_wdsp rnnoise libspecbleach hl2_freedv hl2_ft8 ${CMAKE_DL_LIBS})
    find_library(T1_PORTAUDIO_LIBRARY portaudio REQUIRED)
    target_link_libraries(hl2_audio PRIVATE ${T1_PORTAUDIO_LIBRARY})
    target_link_libraries(hl2_audio PUBLIC t1_rtprio)
    target_link_libraries(hl2_protocol PRIVATE t1_rtprio)
    target_link_libraries(hl2_protocol2 PRIVATE t1_rtprio)
endif()

# External hardware controllers (2026-08-03) - Antenna Switch (ESP32,
# WebSocket/JSON) and Amplifier (Juma PA100D, serial). See each header's
# own remarks for the real protocol details. Q_OBJECT classes
# (signals for state updates/connection changes), so this needs AUTOMOC
# like hl2_gui does - unlike hl2_protocol/hl2_wdsp/hl2_audio, which are
# plain C++ with no Qt dependency at all.
find_package(Qt6 REQUIRED COMPONENTS SerialPort WebSockets)

add_library(hl2_hardware STATIC
    hl2/hardware/antenna_band_mapper.cpp
    hl2/hardware/antenna_switch_message_parser.cpp
    hl2/hardware/antenna_switch_controller.cpp
    hl2/hardware/juma_line_parser.cpp
    hl2/hardware/juma_controller.cpp
    # Antenna rotator (2026-09-28) - Yaesu GS-232B over a plain serial
    # port, see rotator_controller.hpp's own remarks.
    hl2/hardware/rotator_line_parser.cpp
    hl2/hardware/rotator_protocol.cpp
    hl2/hardware/rotator_controller.cpp
    # KiwiSDR receivers over the network (receive only)
    hl2/rigs/rig_protocol.cpp
    hl2/kiwi/kiwi_protocol.cpp
    hl2/kiwi/kiwi_client.cpp
    ${CMAKE_SOURCE_DIR}/include/hl2/kiwi/kiwi_client.hpp
    # ATR-1000 automatic antenna tuner (2026-08-31) - see
    # atr1000_controller.hpp's own remarks for the real vendor
    # (ATR_Control.exe) WebSocket JSON API this talks to. Same
    # controller/message-parser split as the antenna switch above.
    hl2/hardware/atr1000_message_parser.cpp
    hl2/hardware/atr1000_controller.cpp
    # FreeDV Reporter client (2026-09-15) - a plain QWebSocket-based Q_OBJECT
    # controller, same shape as Atr1000Controller just above (see
    # freedv_reporter_client.hpp's own remarks for the real qso.freedv.org
    # protocol), just compiled into this target rather than a new one purely
    # to reuse its existing Qt6::WebSockets link + AUTOMOC setup - it isn't
    # actually hardware, hence living under include/hl2/freedv/ instead of
    # include/hl2/hardware/.
    hl2/freedv/freedv_reporter_client.cpp
    # Q_OBJECT headers listed explicitly as sources too - AUTOMOC's
    # header-discovery heuristic didn't pick these up automatically
    # (confirmed: mocs_compilation_Release.cpp came out empty, "No files
    # found that require moc") when the header lives in a separate
    # include/ tree from its .cpp, unlike hl2_gui's own Q_OBJECT classes
    # which sit next to their .cpp in the same directory. Listing the
    # header as a source file directly is the standard, documented fix.
    "${CMAKE_SOURCE_DIR}/include/hl2/hardware/antenna_switch_controller.hpp"
    "${CMAKE_SOURCE_DIR}/include/hl2/hardware/juma_controller.hpp"
    "${CMAKE_SOURCE_DIR}/include/hl2/hardware/rotator_controller.hpp"
    "${CMAKE_SOURCE_DIR}/include/hl2/hardware/atr1000_controller.hpp"
    "${CMAKE_SOURCE_DIR}/include/hl2/freedv/freedv_reporter_client.hpp"
)
set_target_properties(hl2_hardware PROPERTIES AUTOMOC ON)
target_include_directories(hl2_hardware PUBLIC "${CMAKE_SOURCE_DIR}/include")
target_link_libraries(hl2_hardware PUBLIC Qt6::SerialPort Qt6::WebSockets)

# TCI v2.0 server (2026-08-04) - this app's first server (not client)
# network role, real wire protocol confirmed directly against Thetis's own
# TCIServer.cs - see tci_server.hpp's own remarks. Q_OBJECT (signals for
# client-count/inbound retune requests), same AUTOMOC + explicit-header-
# listing treatment as hl2_hardware above (same gotcha: header lives in a
# separate include/ tree from its .cpp).
add_library(hl2_tci STATIC
    hl2/tci/tci_command.cpp
    hl2/tci/tci_mode_mapper.cpp
    hl2/tci/tci_server.cpp
    hl2/tci/tci_access_policy.cpp
    hl2/tci/tci_discovery.cpp
    hl2/tci/tci_iq_stream.cpp
    hl2/tci/tci_audio_stream.cpp
    hl2/tci/tci_phone_stream.cpp
    hl2/tci/tci_remote_tx_gate.cpp
    hl2/tci/tci_tx_audio.cpp
    hl2/tci/tci_remote_access.cpp
    hl2/tci/remote_hardware.cpp
    "${CMAKE_SOURCE_DIR}/include/hl2/tci/tci_server.hpp"
)
set_target_properties(hl2_tci PROPERTIES AUTOMOC ON)
target_include_directories(hl2_tci PUBLIC "${CMAKE_SOURCE_DIR}/include")
target_link_libraries(hl2_tci PUBLIC Qt6::WebSockets hl2_wdsp)
target_link_libraries(hl2_tci PRIVATE opus) # the phone app's compressed audio (tci_phone_stream.cpp)

# Kenwood TS-2000 style CAT parser (2026-09-21) - pure C++ (no Qt / serial port), so it is unit-tested without hardware;
# the serial ports and the MainWindow adapter live in app/hl2_gui. See kenwood_cat.hpp.
add_library(hl2_cat STATIC hl2/cat/kenwood_cat.cpp hl2/cat/rigctl.cpp hl2/cat/cat_tx_gate.cpp)
target_include_directories(hl2_cat PUBLIC "${CMAKE_SOURCE_DIR}/include")

# MIDI controller support (2026-08-28) - matches the breadth of Thetis's
# own "Midi2Cat" feature, confirmed against Thetis's real source rather
# than guessed - see midi_command.hpp's own top-of-file remarks.
# Deliberately independent of hl2_tci - an earlier same-day attempt to
# bridge real MIDI hardware through the TCI server didn't work, so this
# dispatches straight to MainWindow's own Touch* forwarders instead.
# Q_OBJECT (MidiController's own connection-state/command-triggered
# signals), same AUTOMOC + explicit-header-listing treatment as
# hl2_hardware/hl2_tci above.
find_package(RtMidi CONFIG REQUIRED)

add_library(hl2_midi STATIC
    hl2/midi/midi_command.cpp
    hl2/midi/midi_mapping.cpp
    hl2/midi/midi_controller.cpp
    hl2/midi/midi_import.cpp
    hl2/midi/midi_engine.cpp
    hl2/midi/thetis_commands.cpp
    "${CMAKE_SOURCE_DIR}/include/hl2/midi/midi_controller.hpp"
)
set_target_properties(hl2_midi PROPERTIES AUTOMOC ON)
target_include_directories(hl2_midi PUBLIC "${CMAKE_SOURCE_DIR}/include")
target_link_libraries(hl2_midi PUBLIC Qt6::Core PRIVATE RtMidi::rtmidi)

# Logbook Phase 1 (2026-08-13, the project plan) - QSO
# repository (plain C SQLite API, no ORM - see vcpkg.json's own sqlite3
# entry) + DXCC prefix lookup (pure static data). Deliberately plain
# C++23, no Qt dependency at all - same "core engine" tier as
# hl2_protocol/hl2_wdsp above, not GUI-coupled (LogbookWindow in
# app/hl2_gui links this like every other engine library).
find_package(unofficial-sqlite3 CONFIG REQUIRED)

add_library(hl2_logbook STATIC
    hl2/logbook/qso_repository.cpp
    hl2/logbook/dxcc_lookup.cpp
    hl2/logbook/geo_math.cpp
    hl2/logbook/heard_report.cpp
    hl2/logbook/callsign_finder.cpp
    hl2/logbook/map_projection.cpp
    hl2/logbook/world_outline.cpp
    hl2/logbook/adif.cpp
    hl2/logbook/cabrillo.cpp
    hl2/logbook/csv.cpp
)
target_include_directories(hl2_logbook PUBLIC "${CMAKE_SOURCE_DIR}/include")
target_link_libraries(hl2_logbook PUBLIC unofficial::sqlite3::sqlite3)
if(WIN32)
    # SHGetKnownFolderPath (DefaultLogbookDirectory) - resolves the real
    # %LOCALAPPDATA% root directly, deliberately not via Qt's
    # QStandardPaths (see qso_repository.hpp's own DefaultLogbookDirectory
    # remarks on why).
    target_link_libraries(hl2_logbook PRIVATE shell32 ole32)
endif()

# DX Cluster Phase 1 (2026-08-14, the project plan) - live telnet
# spot feed. Same
# "core engine, no Qt dependency" tier as hl2_protocol/hl2_logbook above -
# DxClusterPanel (app/hl2_gui) is the only GUI-coupled piece. Networking
# reuses this project's own established asio idiom (own io_context on a
# dedicated background thread per connection, same shape as
# RadioSession/MetisDiscovery) rather than adding Qt Network for one
# feature - see cluster_connection.hpp's own remarks.
add_library(hl2_dxcluster STATIC
    hl2/dxcluster/spot_parser.cpp
    hl2/dxcluster/cluster_connection.cpp
    hl2/dxcluster/cluster_manager.cpp
    hl2/dxcluster/spot_status.cpp
    hl2/swl/eibi.cpp
    hl2/swl/reminders.cpp
    hl2/swl/calendar_events.cpp
)
target_include_directories(hl2_dxcluster PUBLIC "${CMAKE_SOURCE_DIR}/include")
target_link_libraries(hl2_dxcluster PUBLIC hl2_logbook)
target_compile_definitions(hl2_dxcluster PUBLIC ASIO_STANDALONE ASIO_NO_DEPRECATED)
if(WIN32)
    target_compile_definitions(hl2_dxcluster PUBLIC _WIN32_WINNT=0x0A00)
endif()
target_link_libraries(hl2_dxcluster PUBLIC asio::asio)
if(WIN32)
    target_link_libraries(hl2_dxcluster PUBLIC ws2_32 wsock32 iphlpapi)
endif()

# Live streaming to RTMP servers such as YouTube Live (2026-10-28): FLV and AMF0 building blocks plus an RTMP publishing client over an
# abstract Transport. Plain C++; the Media Foundation encoders and the TLS socket live in the GUI.
add_library(hl2_stream STATIC
    hl2/stream/flv.cpp
    hl2/stream/rtmp.cpp
    hl2/stream/convert.cpp
)
target_include_directories(hl2_stream PUBLIC "${CMAKE_SOURCE_DIR}/include")

# RX-888 receive-only radio support (2026-10-28): USB request descriptions and the software tuner (DDC). Plain C++, SSE2.
add_library(hl2_rx888 STATIC
    hl2/rx888/ddc.cpp
    hl2/rx888/fx3_image.cpp
)
target_include_directories(hl2_rx888 PUBLIC "${CMAKE_SOURCE_DIR}/include")
if(WIN32)
    target_sources(hl2_rx888 PRIVATE hl2/rx888/receiver.cpp hl2/rx888/usb_device.cpp)
    target_link_libraries(hl2_rx888 PUBLIC winusb setupapi)
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(LIBUSB REQUIRED IMPORTED_TARGET libusb-1.0)
    target_sources(hl2_rx888 PRIVATE hl2/rx888/receiver.cpp hl2/rx888/linux_usb_device.cpp)
    target_link_libraries(hl2_rx888 PUBLIC PkgConfig::LIBUSB)
endif()

# RTL-SDR dongles (2026-12-22): rtlsdr.dll is loaded at run time, so nothing extra is linked.
add_library(hl2_rtlsdr STATIC hl2/rtlsdr/receiver.cpp)
target_include_directories(hl2_rtlsdr PUBLIC "${CMAKE_SOURCE_DIR}/include")
target_link_libraries(hl2_rtlsdr PUBLIC hl2_rx888 ${CMAKE_DL_LIBS})

# The side that starts and talks to the receiver helper programs (sdrplay_helper/, usb_helpers/).
add_library(hl2_helper STATIC hl2/helper/client.cpp hl2/helper/receivers.cpp)
target_include_directories(hl2_helper PUBLIC "${CMAKE_SOURCE_DIR}/include")
target_include_directories(hl2_helper PRIVATE "${CMAKE_SOURCE_DIR}/sdrplay_helper")   # protocol.hpp only

# SDRplay RSP receivers: the side that starts and talks to the separate helper program (sdrplay_helper/). No SDRplay code here.
add_library(hl2_sdrplay STATIC hl2/sdrplay/receiver.cpp)
target_include_directories(hl2_sdrplay PUBLIC "${CMAKE_SOURCE_DIR}/include")
target_link_libraries(hl2_sdrplay PUBLIC hl2_helper)

if(WIN32)
    set(DAB_FAAD_LIBRARY "${CMAKE_SOURCE_DIR}/build/vcpkg_dab/x64-windows/lib/faad.lib")
else()   # Linux: needs libfaad-dev and libfftw3-dev
    find_library(DAB_FAAD_LIBRARY faad)
    find_path(DAB_FAAD_INCLUDE neaacdec.h)
    find_library(DAB_FFTWF_LIBRARY fftw3f)
    find_path(DAB_FFTW_INCLUDE fftw3.h)
endif()
if(EXISTS "${CMAKE_SOURCE_DIR}/third_party/dab-cmdline/dab-api.h" AND EXISTS "${DAB_FAAD_LIBRARY}"
        AND (WIN32 OR (DAB_FAAD_INCLUDE AND DAB_FFTWF_LIBRARY AND DAB_FFTW_INCLUDE)))
    include(hl2/dab/dab_cmdline.cmake)
elseif(NOT WIN32)
    message(STATUS "DAB radio left out: install libfaad-dev and libfftw3-dev")
endif()

# DAB radio; without the decoder library above it builds as "not available".
add_library(hl2_dab STATIC hl2/dab/dab_receiver.cpp)
target_include_directories(hl2_dab PUBLIC "${CMAKE_SOURCE_DIR}/include")
if(TARGET dab_cmdline)
    target_link_libraries(hl2_dab PRIVATE dab_cmdline)
    target_compile_definitions(hl2_dab PRIVATE HL2_HAVE_DAB)
endif()

# DMR / D-STAR voice receive (2026-12-22).
if(EXISTS "${CMAKE_SOURCE_DIR}/third_party/dsd/include/dsd.h" AND EXISTS "${CMAKE_SOURCE_DIR}/third_party/mbelib/mbelib.h")
    include(hl2/dv/dv.cmake)
endif()
add_library(hl2_adsb STATIC hl2/adsb/decoder.cpp)
target_include_directories(hl2_adsb PUBLIC "${CMAKE_SOURCE_DIR}/include")
add_library(hl2_ais STATIC hl2/ais/decoder.cpp)
target_include_directories(hl2_ais PUBLIC "${CMAKE_SOURCE_DIR}/include")
# 433 MHz sensors.
if(EXISTS "${CMAKE_SOURCE_DIR}/third_party/rtl_433/include/r_device.h")
    include(hl2/sensors/sensors.cmake)
endif()
add_library(hl2_sensors STATIC hl2/sensors/decoder.cpp)
target_include_directories(hl2_sensors PUBLIC "${CMAKE_SOURCE_DIR}/include")
if(TARGET sensors_core)
    target_link_libraries(hl2_sensors PRIVATE sensors_core)
    target_compile_definitions(hl2_sensors PRIVATE HL2_HAVE_SENSORS)
endif()
# VDL Mode 2 (ported from dumpvdl2), with its Reed-Solomon decoder.
add_library(hl2_vdl2 STATIC hl2/vdl2/decoder.cpp
    ${CMAKE_SOURCE_DIR}/third_party/dumpvdl2/src/libfec/init_rs_char.c
    ${CMAKE_SOURCE_DIR}/third_party/dumpvdl2/src/libfec/decode_rs_char.c)
target_include_directories(hl2_vdl2 PUBLIC "${CMAKE_SOURCE_DIR}/include")
target_link_libraries(hl2_vdl2 PUBLIC hl2_rx888)
add_library(hl2_dv STATIC hl2/dv/voice_decoder.cpp)
target_include_directories(hl2_dv PUBLIC "${CMAKE_SOURCE_DIR}/include")
if(TARGET dv_core)
    target_link_libraries(hl2_dv PRIVATE dv_core)
    target_compile_definitions(hl2_dv PRIVATE HL2_HAVE_DV)
endif()
