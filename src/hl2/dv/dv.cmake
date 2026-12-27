# DMR and D-STAR voice, receive only (2026-12-22): dsd (ISC) and mbelib (ISC), built from
# third_party with small stand-ins for the Unix headers. mbelib's authors warn that its voice codec may be covered by patents.
set(DSD "${CMAKE_SOURCE_DIR}/third_party/dsd")
set(MBE "${CMAKE_SOURCE_DIR}/third_party/mbelib")
add_library(dv_core STATIC
    hl2/dv/dsd_glue.c
    ${DSD}/src/dsd_symbol.c ${DSD}/src/dsd_dibit.c ${DSD}/src/dsd_frame_sync.c ${DSD}/src/dsd_frame.c ${DSD}/src/dsd_filters.c
    ${DSD}/src/dsd_mbe.c ${DSD}/src/dsd_upsample.c ${DSD}/src/dstar.c ${DSD}/src/p25p1_heuristics.c
    ${MBE}/mbelib.c ${MBE}/ecc.c ${MBE}/ambe3600x2400.c ${MBE}/imbe7200x4400.c ${MBE}/imbe7100x4400.c)
if(HL2_DMR_VOICE)
    target_sources(dv_core PRIVATE ${DSD}/src/dmr_voice.c ${DSD}/src/dmr_data.c ${MBE}/ambe3600x2450.c)
endif()
target_include_directories(dv_core
    PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/hl2/dv"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/hl2/dv/shim" "${DSD}/include" "${MBE}")
target_compile_options(dv_core PRIVATE $<IF:$<C_COMPILER_ID:MSVC>,/w;/FIquiet.h,-w;-includequiet.h>)   # not our code
