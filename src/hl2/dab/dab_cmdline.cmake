# DAB / DAB+ radio (2026-12-22): the dab-cmdline decoder library (third_party/dab-cmdline, GPL-2.0-or-later, J. van Katwijk) built
# as a static library. Needs faad2, installed separately:  vcpkg install faad2:x64-windows --classic --x-install-root=build/vcpkg_dab --overlay-triplets=cmake/triplets
set(DABCMD "${CMAKE_SOURCE_DIR}/third_party/dab-cmdline")
set(DABLIB "${DABCMD}/library")
set(DAB_FAAD "${CMAKE_SOURCE_DIR}/build/vcpkg_dab/x64-windows")
set(DAB_SOURCES
    ${DABCMD}/devices/device-handler.cpp
    ${DABLIB}/dab-api.cpp
    ${DABLIB}/src/dab-processor.cpp
    ${DABLIB}/src/time-converter.cpp
    ${DABLIB}/src/ofdm/ensemble.cpp
    ${DABLIB}/src/ofdm/phasereference.cpp
    ${DABLIB}/src/ofdm/phasetable.cpp
    ${DABLIB}/src/ofdm/freq-interleaver.cpp
    ${DABLIB}/src/ofdm/ofdm-decoder.cpp
    ${DABLIB}/src/ofdm/sample-reader.cpp
    ${DABLIB}/src/ofdm/timesyncer.cpp
    ${DABLIB}/src/ofdm/fic-handler.cpp
    ${DABLIB}/src/ofdm/fib-config.cpp
    ${DABLIB}/src/ofdm/fib-decoder.cpp
    ${DABLIB}/src/ofdm/tii-detector.cpp
    ${DABLIB}/src/backend/firecode-checker.cpp
    ${DABLIB}/src/backend/backend-base.cpp
    ${DABLIB}/src/backend/galois.cpp
    ${DABLIB}/src/backend/reed-solomon.cpp
    ${DABLIB}/src/backend/msc-handler.cpp
    ${DABLIB}/src/backend/virtual-backend.cpp
    ${DABLIB}/src/backend/audio-backend.cpp
    ${DABLIB}/src/backend/data-backend.cpp
    ${DABLIB}/src/backend/audio/mp4processor.cpp
    ${DABLIB}/src/backend/audio/mp2processor.cpp
    ${DABLIB}/src/backend/data/virtual-datahandler.cpp
    ${DABLIB}/src/backend/data/tdc-datahandler.cpp
    ${DABLIB}/src/backend/data/pad-handler.cpp
    ${DABLIB}/src/backend/data/data-processor.cpp
    ${DABLIB}/src/backend/data/mot/mot-handler.cpp
    ${DABLIB}/src/backend/data/mot/mot-dir.cpp
    ${DABLIB}/src/backend/data/mot/mot-object.cpp
    ${DABLIB}/src/support/band-handler.cpp
    ${DABLIB}/src/support/charsets.cpp
    ${DABLIB}/src/support/protection.cpp
    ${DABLIB}/src/support/protTables.cpp
    ${DABLIB}/src/support/eep-protection.cpp
    ${DABLIB}/src/support/uep-protection.cpp
    ${DABLIB}/src/support/fft-handler.cpp
    ${DABLIB}/src/support/dab-params.cpp
    ${DABLIB}/src/support/tii_table.cpp
    ${DABLIB}/src/support/viterbi-spiral/viterbi-spiral.cpp
    ${DABLIB}/src/support/viterbi-spiral/spiral-sse.c)
if(WIN32)
    set(DAB_FFTW "${CMAKE_SOURCE_DIR}/third_party/fftw/win64")
    add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/fftw3f.lib"
        COMMAND "${CMAKE_AR}" /nologo "/def:${DAB_FFTW}/libfftw3f-3.def" /machine:x64 "/out:${CMAKE_CURRENT_BINARY_DIR}/fftw3f.lib"
        DEPENDS "${DAB_FFTW}/libfftw3f-3.def" VERBATIM)
    add_custom_target(dab_fftw_import DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/fftw3f.lib")
endif()
find_package(ZLIB REQUIRED)
add_library(dab_cmdline STATIC ${DAB_SOURCES})
target_include_directories(dab_cmdline
    PUBLIC "${DABCMD}" "${DABLIB}/includes" "${DABLIB}" "${DABLIB}/includes/support"
    PRIVATE "${DABLIB}/includes/ofdm" "${DABLIB}/includes/backend" "${DABLIB}/includes/backend/audio" "${DABLIB}/includes/backend/data"
        "${DABLIB}/includes/backend/data/mot" "${DABLIB}/includes/backend/data/journaline" "${DABLIB}/includes/support/viterbi-spiral"
        "${DABLIB}/src/support/viterbi-spiral")
target_compile_definitions(dab_cmdline PUBLIC DAB_API_STATIC=1 _USE_MATH_DEFINES NOMINMAX PRIVATE SSE_AVAILABLE DEBUG_ENABLED=0)
target_compile_options(dab_cmdline PRIVATE $<IF:$<C_COMPILER_ID:MSVC>,/w,-w>)   # not our code
if(WIN32)
    add_dependencies(dab_cmdline dab_fftw_import)
    target_include_directories(dab_cmdline PRIVATE "${DAB_FFTW}" "${DAB_FAAD}/include")
    target_link_libraries(dab_cmdline PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/fftw3f.lib" "${DAB_FAAD}/lib/faad.lib" ZLIB::ZLIB)
else()
    find_package(Threads REQUIRED)
    target_include_directories(dab_cmdline PRIVATE "${DAB_FFTW_INCLUDE}" "${DAB_FAAD_INCLUDE}")
    target_link_libraries(dab_cmdline PUBLIC "${DAB_FFTWF_LIBRARY}" "${DAB_FAAD_LIBRARY}" ZLIB::ZLIB Threads::Threads)
endif()
