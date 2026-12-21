# WebRTC_AGC - the WebRTC project's standalone AGC/soft-limiter module,
# radae_micdsp's -1dBFS peak limiter stage (paired with libebur128's real
# loudness measurement for the AGC proper). Vendored 2026-10-04 from
# sv1eia/Thetis-RADE, Project Files/lib/WebRTC_AGC (main.c, a standalone
# demo entry point, deliberately excluded - matches the real file list
# from Thetis's own build/WebRTC_AGC.vcxproj, which compiles agc.c only).

add_library(webrtc_agc STATIC
    agc.c
)

target_include_directories(webrtc_agc PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_compile_definitions(webrtc_agc PRIVATE
    _CRT_SECURE_NO_WARNINGS
    _CRT_NONSTDC_NO_DEPRECATE
)

set_target_properties(webrtc_agc PROPERTIES FOLDER "third_party")
