# rade_text - FreeDV-GUI's LDPC-encoded "reliable text" codec, used for
# RADE's End-Of-Over (EOO) callsign frame in the SAME on-air wire format
# real FreeDV-GUI/Thetis-RADE stations transmit (NOT the same as radae_c's
# own built-in 7-bit-MSB rade_tx_set_eoo_callsign/rade_rx_get_eoo_callsign,
# which this project's own research found is a different, non-interoperable
# format - see this directory's own commit_pin.txt for the full wire-format
# writeup and provenance). Vendored source only; CMakeLists.txt here is
# new, not from upstream.

add_library(rade_text STATIC
    src/rade_text.c
    codec2/gp_interleaver.c
    codec2/ldpc_codes.c
    codec2/mpdecode_core.c
    codec2/phi0.c
    codec2/HRA_56_56.c
)

target_include_directories(rade_text
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/codec2
)

set_target_properties(rade_text PROPERTIES FOLDER "third_party")
