# rnnoise - xiph/rnnoise, the standalone library (distinct from opus_dnn's
# own internal RNN-derived DRED/OSCE code) - radae_micdsp's real mic-side
# noise reduction stage. Vendored 2026-10-04 from sv1eia/Thetis-RADE,
# Project Files/lib/rnnoise. CMakeLists.txt here is new (not from upstream),
# matching the real file list/defines from Thetis's own build/rnnoise.vcxproj.
#
# src/rnnoise_data.c (the baked NN weights, ~75MB) is NOT committed to
# ANY git repo (upstream's own .gitignore excludes it - fetched at build
# time from media.xiph.org, keyed to this directory's own model_version
# file) - downloaded separately via the real documented URL pattern from
# xiph/rnnoise's own download_model.sh:
#   https://media.xiph.org/rnnoise/models/rnnoise_data-<model_version>.tar.gz

add_library(rnnoise STATIC
    src/denoise.c
    src/rnn.c
    src/pitch.c
    src/kiss_fft.c
    src/celt_lpc.c
    src/nnet.c
    src/nnet_default.c
    src/parse_lpcnet_weights.c
    src/rnnoise_tables.c
    src/rnnoise_data.c
)

target_include_directories(rnnoise
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_compile_definitions(rnnoise PRIVATE
    DISABLE_DOT_PROD
    DISABLE_FLOAT_API
    _CRT_SECURE_NO_WARNINGS
    _CRT_NONSTDC_NO_DEPRECATE
)

set_target_properties(rnnoise PROPERTIES FOLDER "third_party")
