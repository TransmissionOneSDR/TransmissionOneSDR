# WDSP - vendored TAPR/OpenHPSDR C DSP engine (see ../README.md for
# provenance). Compiled as a static library directly into this project,
# not linked as a prebuilt DLL - avoids any interop/marshaling
# boundary, and keeps the whole build self-contained
# (no separate wdsp.dll build step/script to run first).
#
# WDSP's own headers mark every exported function `__declspec(dllexport)`
# (see comm.h's PORT macro) unconditionally - harmless when compiled into
# a static library consumed by an executable, so nothing needs patching.

file(GLOB WDSP_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Source/*.c")

add_library(wdsp STATIC ${WDSP_SOURCES})

target_include_directories(wdsp PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Source")

# WDSP is plain C, not C++ - CMake picks the compiler by file extension
# automatically, but pin the C standard explicitly rather than relying on
# the compiler's default.
set_target_properties(wdsp PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)

find_package(FFTW3 CONFIG QUIET)
if(FFTW3_FOUND)
    target_link_libraries(wdsp PUBLIC FFTW3::fftw3)
else()
    # Fall back to the vendored prebuilt Windows binaries (see
    # ../fftw/README note in ../README.md) if vcpkg's fftw3 port isn't
    # installed - keeps `cmake --build` working even before `vcpkg
    # install` has been run for this optional dependency.
    set(FFTW_VENDORED_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../fftw/win64")
    target_include_directories(wdsp PUBLIC "${FFTW_VENDORED_DIR}")
    target_link_libraries(wdsp PUBLIC "${FFTW_VENDORED_DIR}/libfftw3-3.lib")

    # REAL bug found live: copying libfftw3-3.dll next to THIS target's own
    # build output (a static .lib has no meaningful runtime directory) does
    # nothing for the actual EXECUTABLE that ends up needing it at process
    # launch (STATUS_DLL_NOT_FOUND, 0xc0000135, the first time an
    # executable linking wdsp actually ran). Exposed as a variable instead -
    # every consuming executable target (tests/, and the eventual app)
    # copies it next to ITSELF in its own CMakeLists.txt.
    set(WDSP_RUNTIME_DLLS "${FFTW_VENDORED_DIR}/libfftw3-3.dll" CACHE INTERNAL
        "DLLs that must sit next to any executable linking (transitively) against wdsp")
endif()

if(NOT WIN32)
    target_link_libraries(wdsp PUBLIC t1_win_compat)
endif()
if(WIN32)
    target_link_libraries(wdsp PUBLIC avrt)
endif()
