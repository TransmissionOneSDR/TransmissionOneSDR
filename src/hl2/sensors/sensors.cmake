# 433 MHz sensors (2026-12-22): rtl_433's detectors and device decoders (third_party/rtl_433, GPL-2.0-or-later) built as a static
# library. Its web server (mongoose, GPL-2.0 only) and its inputs and outputs are not built.
set(RTL433 "${CMAKE_SOURCE_DIR}/third_party/rtl_433")
file(GLOB SENSOR_DEVICE_SOURCES CONFIGURE_DEPENDS ${RTL433}/src/devices/*.c)
list(FILTER SENSOR_DEVICE_SOURCES EXCLUDE REGEX "/(newkaku|prologue|oregon_scientific_sl109h|flex)\\.c$")
add_library(sensors_core STATIC hl2/sensors/sensors_core.c
    ${RTL433}/src/abuf.c ${RTL433}/src/aes.c ${RTL433}/src/baseband.c ${RTL433}/src/bit_util.c ${RTL433}/src/bitbuffer.c
    ${RTL433}/src/data.c ${RTL433}/src/decoder_util.c ${RTL433}/src/list.c ${RTL433}/src/logger.c ${RTL433}/src/pulse_data.c
    ${RTL433}/src/pulse_detect.c ${RTL433}/src/pulse_detect_fsk.c ${RTL433}/src/pulse_slicer.c ${RTL433}/src/r_util.c
    ${RTL433}/src/lorawan.c ${RTL433}/src/rfraw.c ${RTL433}/src/optparse.c
    ${SENSOR_DEVICE_SOURCES})
target_include_directories(sensors_core
    PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/hl2/sensors"
    PRIVATE "${RTL433}/include")
target_compile_definitions(sensors_core PRIVATE _USE_MATH_DEFINES _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE $<$<C_COMPILER_ID:MSVC>:strcasecmp=_stricmp> $<$<C_COMPILER_ID:MSVC>:strncasecmp=_strnicmp>)
target_compile_options(sensors_core PRIVATE $<IF:$<C_COMPILER_ID:MSVC>,/w,-w>)   # mostly not our code
