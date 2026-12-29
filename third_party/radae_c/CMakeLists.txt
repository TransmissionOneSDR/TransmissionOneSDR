# radae_c - David Rowe's RADE (Radio Autoencoder), official C implementation.
# From https://github.com/freedv/rade_c, commit aae32b90a8f24188bd64f94b04a4e13e54cc7383 (16 December 2026); see
# third_party/README.md for the local changes. This CMakeLists.txt is this project's own (upstream's builds with
# gcc / clang / MinGW and fetches its own Opus). The program uses it for RADE V1 and V2.

add_library(radae_c STATIC
    src/rade_api.c
    src/rade_enc.c
    src/rade_dec.c
    src/rade_enc_data.c
    src/rade_dec_data.c
    src/rade_dsp.c
    src/rade_ofdm.c
    src/rade_bpf.c
    src/rade_acq.c
    src/rade_tx.c
    src/rade_rx.c
    src/rade_enc_v2.c
    src/rade_dec_v2.c
    src/rade_sync.c
    src/rade_enc_v2_data.c
    src/rade_dec_v2_data.c
    src/rade_sync_data.c
    src/rade_v2_ofdm.c
    src/rade_tx_v2.c
    src/rade_rx_v2.c
)

target_include_directories(radae_c
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}   # our config.h
        ${CMAKE_SOURCE_DIR}/third_party/opus_dnn
        ${CMAKE_SOURCE_DIR}/third_party/opus_dnn/include
        ${CMAKE_SOURCE_DIR}/third_party/opus_dnn/dnn
        ${CMAKE_SOURCE_DIR}/third_party/opus_dnn/celt
        ${CMAKE_SOURCE_DIR}/third_party/opus_dnn/silk
        ${CMAKE_SOURCE_DIR}/third_party/opus_dnn/silk/float
)

# PUBLIC: whoever includes rade_api.h must see the static (no dllimport) form.
target_compile_definitions(radae_c
    PUBLIC RADE_STATIC
    PRIVATE _CRT_SECURE_NO_WARNINGS _USE_MATH_DEFINES
)
set_target_properties(radae_c PROPERTIES C_STANDARD 11 FOLDER "third_party")

target_link_libraries(radae_c PRIVATE opus)
