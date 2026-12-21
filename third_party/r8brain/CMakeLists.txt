# r8brain-free-src (avaneev/r8brain-free-src, MIT) - high-quality sample
# rate converter radae_c's own reference integration (FreeDV-GUI, and
# Thetis-RADE mirroring it) uses on RADE's TX path for 48kHz<->16kHz
# mic-side and 8kHz->48kHz modem-side rate conversion. See this
# directory's own commit_pin.txt for full provenance.
#
# Mostly header-only (template-class C++ API, CDSPResampler24 etc.) - only
# the PFFFT FFT backend needs compiling, per commit_pin.txt's own
# documented build recipe (three .c files, PFFFT_STATIC_DEFINE).
# CMakeLists.txt here is NOT from upstream (commit_pin.txt notes this repo
# excludes it, using Thetis's own MSVC vcxproj instead) - written fresh,
# matching that documented recipe.

add_library(r8brain STATIC
    fft/pffft.c
    fft/pffft_common.c
    fft/pffft_double.c
)

target_include_directories(r8brain PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/fft
)

target_compile_definitions(r8brain PUBLIC PFFFT_STATIC_DEFINE)

set_target_properties(r8brain PROPERTIES FOLDER "third_party")
