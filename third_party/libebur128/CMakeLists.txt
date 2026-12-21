# libebur128 (jiixyj/libebur128) - real ITU-R BS.1770 K-weighted loudness
# measurement, radae_micdsp's AGC stage (matches FreeDV-GUI's own -23 LUFS
# default). Vendored 2026-10-04 from sv1eia/Thetis-RADE, Project Files/
# lib/libebur128. CMakeLists.txt here is new, matching the real file
# list/defines from Thetis's own build/libebur128.vcxproj.

add_library(libebur128 STATIC
    ebur128/ebur128.c
)

target_include_directories(libebur128
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/ebur128
    PRIVATE
        # <sys/queue.h> (STAILQ_* macros, BSD, no MSVC equivalent) - SV1EIA's
        # own vendored copy DOES already include upstream's own bundled
        # portable replacement, just one level deeper than the initial
        # include path reached (ebur128/queue/sys/queue.h, not
        # ebur128/sys/queue.h) - this is that same file, not a re-fetch.
        ${CMAKE_CURRENT_SOURCE_DIR}/ebur128/queue
)

target_compile_definitions(libebur128 PRIVATE
    _USE_MATH_DEFINES
    _CRT_SECURE_NO_WARNINGS
    _CRT_NONSTDC_NO_DEPRECATE
)

set_target_properties(libebur128 PROPERTIES FOLDER "third_party")
