# radae_micdsp - Thetis-RADE's own RADE TX mic-conditioning chain glue
# (RNNoise -> ITU-R BS.1770 AGC -> 3-band biquad EQ), the one piece of the
# real TX pipeline documented in project memory's
# project_hl2_cpp23_rade_real_architecture_20261004.md that wasn't yet
# vendored. Self-contained (own static state, clean C API, verified via
# grep before vendoring: zero references to any other Thetis global).
# Vendored 2026-10-04 from sv1eia/Thetis-RADE, Project Files/Source/
# ChannelMaster/radae_micdsp.c - this file has no upstream CMakeLists of
# its own (it's Thetis's own glue code, not a separate open-source
# project), written fresh.

add_library(radae_micdsp STATIC
    radae_micdsp.c
)

target_include_directories(radae_micdsp PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(radae_micdsp PUBLIC rnnoise libebur128 webrtc_agc)

set_target_properties(radae_micdsp PROPERTIES FOLDER "third_party")
if(NOT WIN32)
    target_link_libraries(radae_micdsp PRIVATE t1_win_compat)
endif()
