cmake_minimum_required(VERSION 3.23)
project(TransmissionOneSDR VERSION 0.2.1 LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# /FS, 2026-09-07 - MSVC Debug builds were failing with C1041 ("cannot open
# program database ... if multiple CL.EXE write to the same .PDB file,
# please use /FS") across hl2_gui and other targets' own source files, not
# just the occasional file - forces cl.exe to serialize PDB writes via a
# mutex instead of racing.
if(MSVC)
    add_compile_options(/FS)
    # /bigobj: main_window.cpp is too big for the default object format (C1128) under Ninja.
    add_compile_options(/bigobj)
    # 2026-12-21: keep the folder this source tree sits in (and so the user name in it) out of the program files: the compiler
    # writes the full path of each source file into the program for assertions and log messages. /d1trimfile cuts that prefix off.
    file(TO_NATIVE_PATH "${CMAKE_SOURCE_DIR}" HL2_SOURCE_DIR_NATIVE)
    add_compile_options("/d1trimfile:${HL2_SOURCE_DIR_NATIVE}" "/d1trimfile:${CMAKE_SOURCE_DIR}")
    # ...and the path of the .pdb the linker would record.
    add_link_options(/PDBALTPATH:%_PDB%)
    # /MP, 2026-12-20 - compile the files of one target in parallel (one cl.exe per core). /FS above makes this
    # safe for the shared .pdb files.
    # Optional compiler cache (off by default): cmake -DHL2_USE_SCCACHE=ON. Helps clean rebuilds and branch switches.
    # Compiles that use a precompiled header (the hl2_gui target) are not cached by sccache, so it gains little
    # day to day; the build needs /Z7 instead of /Zi for it (Release flags here have neither).
    option(HL2_USE_SCCACHE "Use sccache as a compiler launcher" OFF)
    if(HL2_USE_SCCACHE)
        find_program(HL2_SCCACHE sccache)
        if(HL2_SCCACHE)
            set(CMAKE_C_COMPILER_LAUNCHER "${HL2_SCCACHE}")
            set(CMAKE_CXX_COMPILER_LAUNCHER "${HL2_SCCACHE}")
        endif()
    endif()
    # Not under Ninja: it already runs one cl.exe per core, so /MP would only oversubscribe.
    if(NOT CMAKE_GENERATOR MATCHES "Ninja")
        add_compile_options(/MP)
    endif()
endif()

# GUI phase started 2026-08-01 - qtbase added to vcpkg.json (built from
# source via vcpkg; qtbase's own default features already include
# Widgets, confirmed by reading vcpkg/ports/qtbase/vcpkg.json directly
# before starting, so no extra feature flags were needed). AUTOMOC is
# enabled per-target in app/hl2_gui/CMakeLists.txt only, deliberately NOT
# globally here - a global CMAKE_AUTOMOC ON made every other target
# (including the plain console tools with no Qt/moc involvement at all)
# emit a harmless but noisy "No valid Qt version found, AUTOMOC disabled"
# dev warning on every configure.

enable_testing()

# DMR voice may be covered by a patent until May 2028. Configure a public build with -DHL2_DMR_VOICE=OFF: its decoder is then
# not compiled at all. D-STAR stays.
option(HL2_DMR_VOICE "Include the DMR voice decoder" OFF)
if(NOT HL2_DMR_VOICE)
    add_compile_definitions(HL2_NO_DMR)
endif()

if(NOT WIN32)
    # Linux: the packages vcpkg supplies on Windows come from Ubuntu instead.
    list(PREPEND CMAKE_PREFIX_PATH "${CMAKE_SOURCE_DIR}/cmake/linux")
    # ...and WDSP's Windows calls come from a small stand-in (cmake/linux/compat).
    set(T1_COMPAT_DIR "${CMAKE_SOURCE_DIR}/cmake/linux/compat")
    find_package(Threads REQUIRED)
    add_library(t1_win_compat INTERFACE)
    target_include_directories(t1_win_compat INTERFACE "${T1_COMPAT_DIR}")
    target_compile_options(t1_win_compat INTERFACE "SHELL:-include ${T1_COMPAT_DIR}/t1_msvc_words.h")
    find_package(Qt6 REQUIRED COMPONENTS Core DBus)
    add_library(t1_rtprio STATIC src/hl2/audio/linux_thread_priority.cpp)
    target_include_directories(t1_rtprio PUBLIC "${CMAKE_SOURCE_DIR}/include")
    target_link_libraries(t1_rtprio PRIVATE Qt6::Core Qt6::DBus)
    target_link_libraries(t1_win_compat INTERFACE t1_rtprio Threads::Threads m)
endif()

add_subdirectory(third_party/wdsp)

# codec2 / FreeDV, 2026-09-03 - see third_party/README.md for provenance
# (pinned tag 1.3.0, commit 78bad410515690eac071865dd564f1cf1c44f8db).
# Options are pinned BEFORE add_subdirectory because codec2's own
# CMakeLists defaults BUILD_SHARED_LIBS to ON. EXCLUDE_FROM_ALL keeps
# codec2's demo/ executables (added unconditionally by its own top-level
# CMakeLists, not guarded by any option) and its install() rules out of
# this build - the `codec2` target itself still builds, pulled in by
# hl2_freedv's own target_link_libraries. Deliberately uses codec2's real
# upstream CMakeLists via add_subdirectory rather than this project's own
# usual hand-written-glob-a-static-lib pattern (see third_party/wdsp/
# CMakeLists.txt) - codec2/src mixes library sources with ~20 main()-
# bearing tool sources, and 8 of its library sources are generated at
# build time by a host tool (generate_codebook) from src/codebook/*.txt,
# both of which upstream's own CMakeLists already handles correctly.
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(UNITTEST OFF CACHE BOOL "" FORCE)
set(LPCNET OFF CACHE BOOL "" FORCE)
add_subdirectory(third_party/codec2 EXCLUDE_FROM_ALL)

# radae_c (official rade_c) and opus_dnn: RADE V1 and V2, built natively with MSVC. See
# third_party/README.md.
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
set(OPUS_DRED ON CACHE BOOL "" FORCE)
set(OPUS_OSCE ON CACHE BOOL "" FORCE)
set(OPUS_DEEP_PLC ON CACHE BOOL "" FORCE)
# SV1EIA's own Thetis-RADE build hand-picks source files into a raw MSVC
# .vcxproj rather than using Opus's own CMakeLists.txt, so it never
# exercises CMake's x86-intrinsics-detection code path - which is how a
# real gap surfaced: silk/x86/ is missing entirely from their vendored
# copy (confirmed: not a sparse-checkout mistake on this project's part,
# genuinely absent upstream). Disabling intrinsics sidesteps this - a
# correctness-first choice for this first build-feasibility milestone,
# revisit for performance once the basic build is proven.
set(OPUS_DISABLE_INTRINSICS ON CACHE BOOL "" FORCE)
# Opus's own CMakeLists does `if(OPUS_BUILD_TESTING OR BUILD_TESTING)` -
# BUILD_TESTING is a well-known CTest convention variable this project's
# own enable_testing() (line 27 above) has already turned ON, which was
# overriding OPUS_BUILD_TESTING=OFF just above and pulling in test_opus_*
# targets whose tests/ sources were never vendored (not needed - only the
# library itself is). A plain (non-cache) set() here shadows the cache
# value for this one add_subdirectory call without touching this
# project's own real ctest registration anywhere else.
set(BUILD_TESTING OFF)
add_subdirectory(third_party/opus_dnn EXCLUDE_FROM_ALL)   # still built (linked), but its headers and .lib stay out of the installer
add_subdirectory(third_party/radae_c)
# Opus's neural network maths uses plain C unless __SSE2__ is defined, which MSVC never does by itself (and the switch
# above leaves Opus's own detection off). Every 64-bit x86 processor has SSE2. With it RADE's voice synthesis needs about a
# tenth of the processor time (measured 2026-12-04, docs/OPTIMISATION_2026-12-04.md).
if(MSVC AND CMAKE_SIZEOF_VOID_P EQUAL 8 AND NOT CMAKE_GENERATOR_PLATFORM MATCHES "ARM")
  target_compile_definitions(opus PRIVATE __SSE2__)
  target_compile_definitions(radae_c PRIVATE __SSE2__)
endif()
add_subdirectory(third_party/r8brain)
add_subdirectory(third_party/freedv_text)
add_subdirectory(third_party/rnnoise)
add_subdirectory(third_party/libebur128)
add_subdirectory(third_party/webrtc_agc)
add_subdirectory(third_party/radae_micdsp)
# libspecbleach: the NR4 receive noise reduction (third_party/README.md). Built as a static library, without its installer
# rules or its AVX file (which it only uses with GCC). The variables are put back afterwards.
block()
  set(BUILD_SHARED_LIBS OFF)
  if(WIN32)
    set(ENABLE_AVX OFF)
  else()
    set(ENABLE_AVX ON)   # GCC builds of the library always refer to the AVX routine; it is only run where the processor has AVX
  endif()
  set(SPECBLEACH_INSTALL OFF)
  add_subdirectory(third_party/libspecbleach EXCLUDE_FROM_ALL)
endblock()
if(MSVC)
  target_compile_options(libspecbleach PRIVATE /experimental:c11atomics /w)
endif()

# The Visual C++ runtime, from Visual Studio's redistributable folder: copied next to the programs and put in the installer, so
# neither depends on what the PC they run on already has (2026-12-13: a new development PC was missing parts of it).
if(MSVC)
  set(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP TRUE)   # the install() rule is our own, with the app's component
  set(CMAKE_INSTALL_OPENMP_LIBRARIES TRUE)
  include(InstallRequiredSystemLibraries)
endif()

add_subdirectory(sdrplay_helper)
add_subdirectory(usb_helpers)
add_subdirectory(src)
add_subdirectory(tests)
if(NOT WIN32)
    option(T1_LINUX_APP "Linux: also build the app (being ported)" OFF)
    if(T1_LINUX_APP)
        add_subdirectory(app/hl2_gui)
        include(cmake/linux/package.cmake)
    endif()
    return()   # Linux: no tools yet
endif()
add_subdirectory(tools/radio_smoke_test)
add_subdirectory(tools/mic_capture_smoke_test)
add_subdirectory(tools/tx_audio_bench)
add_subdirectory(tools/register_capture_analyzer)
add_subdirectory(tools/radae_smoke_test)
add_subdirectory(app/hl2_gui)

# CPack Installer Configuration, 2026-08-15 (user: build installer with
# fresh wisdom files on first run). Creates Windows installer (NSIS).
# Wisdom files are NOT included; app regenerates on first run.

# 2026-09-25 (user: the app is called just "Transmission One SDR" - a brief switch to "Transmission One SDR Software"
# was reverted the same day): every user-visible name below - installer file name, wizard title, Programs and
# Features entry, install folder, Start Menu/Desktop shortcuts - uses the short name. It matches the INTERNAL settings
# identity (QSettings "Transmission One SDR"/"Transmission One SDR", %APPDATA%\Transmission One SDR\Transmission
# One SDR - org renamed off "68CT080" 2026-10-03, see main.cpp's own setOrganizationName remarks), which never changed.
set(CPACK_PACKAGE_NAME "Transmission One SDR")
# Rebranded 2026-09-22 (user: "we will be calling our app 'Transmission One SDR' by '68CT080'", later confirmed
# "everything now should be named Transmission One SDR going forward") - installer display name, install directory,
# and (see main.cpp's own setApplicationName/MigrateSettingsFromOldAppName remarks) the QSettings identity every
# persisted setting lives under, all renamed to match. The QSettings rename is the one with real user-visible risk
# (every existing CAT port/TX EQ/colour/radio-model choice lived under the OLD "NN-SDR-CPP23" identity) - handled by
# a one-time migration (MigrateSettingsFromOldAppName, main.cpp) that copies every key across the first time this
# renamed identity launches with nothing of its own yet, rather than silently starting empty. An install directory
# change (C:\NN-SDR -> C:\Transmission One SDR) does mean an EXISTING install at the old path is left in place, not
# updated in-place or removed - worth deleting C:\NN-SDR by hand once the new install is confirmed working.
set(CPACK_PACKAGE_INSTALL_DIRECTORY "Transmission One SDR")
set(CPACK_PACKAGE_VENDOR "68CT080")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_VERSION_MAJOR "${PROJECT_VERSION_MAJOR}")
set(CPACK_PACKAGE_VERSION_MINOR "${PROJECT_VERSION_MINOR}")
set(CPACK_PACKAGE_VERSION_PATCH "${PROJECT_VERSION_PATCH}")
set(CPACK_PACKAGE_DESCRIPTION "Transmission One SDR - software for the Hermes Lite 2 SDR transceiver")

# Windows installer settings (NSIS)
set(CPACK_GENERATOR NSIS)
set(CPACK_NSIS_INSTALL_ROOT "C:")
# icon.ico was referenced here but never actually added to the repo -
# NSIS hard-errors ("can't open file") if CPACK_NSIS_MUI_ICON points at a
# path that doesn't exist, aborting the whole package build. Only set it
# when the file is genuinely present so a missing icon degrades to NSIS's
# own default icon instead of blocking every installer build - add a real
# app/hl2_gui/icon.ico later to get a custom installer/shortcut icon.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/app/hl2_gui/icon.ico")
    # Transmission One SDR branding: installer/uninstaller icon, the welcome/finish side image (164x314) and the header
    # image (150x57) - generated from branding/Transmission One SDR.png. NSIS wants native backslash
    # paths (see the !include remarks below), doubled here for CPack's second CMake pass.
    file(TO_NATIVE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/app/hl2_gui/icon.ico" HL2_ICON_NATIVE)
    string(REPLACE "\\" "\\\\" HL2_ICON_NATIVE "${HL2_ICON_NATIVE}")
    set(CPACK_NSIS_MUI_ICON "${HL2_ICON_NATIVE}")
    set(CPACK_NSIS_MUI_UNIICON "${HL2_ICON_NATIVE}")
    # Icon shown for the program in Windows Settings > Apps (the installed exe carries the same embedded icon).
    set(CPACK_NSIS_INSTALLED_ICON_NAME "bin\\\\hl2_gui.exe") # doubled: CPack re-parses its own config (see the !include remarks below)
endif()
foreach(_art "installer_header.bmp:CPACK_PACKAGE_ICON" "installer_welcome.bmp:CPACK_NSIS_MUI_WELCOMEFINISHPAGE_BITMAP"
             "installer_welcome.bmp:CPACK_NSIS_MUI_UNWELCOMEFINISHPAGE_BITMAP")
    string(REPLACE ":" ";" _artParts "${_art}")
    list(GET _artParts 0 _artFile)
    list(GET _artParts 1 _artVar)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/installer/${_artFile}")
        file(TO_NATIVE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/installer/${_artFile}" _artNative)
        string(REPLACE "\\" "\\\\" _artNative "${_artNative}")
        set(${_artVar} "${_artNative}")
    endif()
endforeach()
# Setup wizard title / Programs-and-Features name, renamed 2026-09-24 (user: "everything now should be named
# Transmission One SDR") - these two were missed by the 2026-09-22 rename and still said "NN-SDR".
set(CPACK_NSIS_DISPLAY_NAME "Transmission One SDR")
set(CPACK_NSIS_PACKAGE_NAME "Transmission One SDR")

# Start Menu + Desktop shortcuts. 2026-08-29: found these were silently
# broken - CPack's NSIS template substitutes CPACK_NSIS_CREATE_ICONS_EXTRA
# as a single already-newline-joined STRING, but every way of building
# multi-line content for it from CMakeLists.txt collapses back to a
# single ';'-joined line (confirmed both for the original multi-arg
# set(x "${x}" "new") list-building AND for an embedded "\n" escape in
# one string argument - CPack's own cache round-trip converts an
# embedded newline to ';' before the NSIS template substitution ever
# runs, visible directly in the regenerated CPackConfig.cmake). NSIS
# treats ';' as a full-line comment, so only the first CreateShortCut
# ever actually ran - the Start Menu Uninstall link and the Desktop
# shortcut were both silently dead code. Fixed by moving the actual
# multi-line content into a static .nsh file (installer/extra_shortcuts.nsh,
# real newlines, never touched by any CMake variable) and only asking
# this one CPACK_NSIS_* variable to hold a single "!include" line - the
# corruption above only bites when a value needs an embedded newline of
# its own, which a plain !include never does.
#
# NSIS's own !include additionally rejects a forward-slash path outright
# ("could not find", confirmed via an isolated makensis.exe repro even
# fully quoted) - needs a real backslash-separated Windows path, hence
# file(TO_NATIVE_PATH ...) below. Left UNQUOTED deliberately: this path
# has no spaces, and embedding a literal '"' would risk the exact same
# CPack cache-round-trip quote corruption documented in main.cpp's
# SeedDefaultSettingsOnFirstLaunch remarks (the reg-import bug) - simplest
# to just not need a quote here at all.
file(TO_NATIVE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/installer/extra_shortcuts.nsh" HL2_EXTRA_SHORTCUTS_NSH)
# CPack re-parses its own generated CPackConfig.cmake as a second CMake
# script (same mechanism behind the reg-import quote bug) - a raw single
# backslash from TO_NATIVE_PATH survives THIS set() call untouched
# (${VAR} substitution doesn't re-run escape processing) but then trips
# that second pass's escape parser ("Invalid escape sequence \U" from
# "\Users" - CMake only recognizes \\ \" \$ \@ \^ \t \n \r \; \0).
# Doubling each backslash here makes the file CPack writes contain valid
# "\\" escapes, which its second pass correctly collapses back down to
# the single real backslash NSIS's !include actually needs - confirmed
# via a clean cpack run with no warnings and the right path in the final
# generated project.nsi.
string(REPLACE "\\" "\\\\" HL2_EXTRA_SHORTCUTS_NSH "${HL2_EXTRA_SHORTCUTS_NSH}")
set(CPACK_NSIS_CREATE_ICONS_EXTRA "!include ${HL2_EXTRA_SHORTCUTS_NSH}")

# Force fresh FFTW wisdom on every install, 2026-08-28 (user: "on any new
# install the wisdom files should always be re genarted") - the "ships no
# wisdom, app regenerates on first run" comment above only actually holds
# on a genuinely clean machine. main.cpp's own LoadOrCreateWisdom loads
# whatever it finds in %APPDATA%\<org name>\<app name>\wisdom\ (confirmed
# live: that's really where QStandardPaths::AppDataLocation resolves to,
# given this app's OrganizationName/ApplicationName) and only creates new
# wisdom when that's empty - so a REINSTALL/upgrade on a machine that's
# already run this app once would silently keep loading the old cache
# forever, never regenerating. Deleting it here, at install time, forces
# LoadOrCreateWisdom to rebuild fresh on the very next launch regardless
# of whether this is a first install or a reinstall. Deliberately kept single-line - extra_shortcuts.nsh's own
# header remarks document a real, confirmed CPack bug: an embedded newline in a CPACK_NSIS_* string variable gets
# collapsed into a literal ';' by CPack's own cache round-trip before NSIS ever sees it, and NSIS treats ';' as a
# full-line comment, silently dropping everything after the first line. A second RMDir for the pre-rename
# ("NN-SDR-CPP23") wisdom cache path isn't worth that fragility - an unused leftover folder under the old name has
# zero functional impact.
# The wisdom clean-up above and the other install-time steps live in installer/optional_models.nsh,
# pulled in by a single !include line (see extra_shortcuts.nsh's remarks on why newlines cannot go in this variable).
file(TO_NATIVE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/installer/optional_models.nsh" HL2_OPTIONAL_MODELS_NSH)
string(REPLACE "\\" "\\\\" HL2_OPTIONAL_MODELS_NSH "${HL2_OPTIONAL_MODELS_NSH}")
set(CPACK_NSIS_EXTRA_INSTALL_COMMANDS "!include ${HL2_OPTIONAL_MODELS_NSH}")

# Pre-install check (2026-10-13): refuses 32-bit Windows and Windows older than 10 version 1809 before any file is copied - see
# installer/preinstall_check.nsh (CPACK_NSIS_EXTRA_PREINSTALL_COMMANDS runs at the start of the main install section).
file(TO_NATIVE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/installer/preinstall_check.nsh" HL2_PREINSTALL_CHECK_NSH)
string(REPLACE "\\" "\\\\" HL2_PREINSTALL_CHECK_NSH "${HL2_PREINSTALL_CHECK_NSH}")
set(CPACK_NSIS_EXTRA_PREINSTALL_COMMANDS "!include ${HL2_PREINSTALL_CHECK_NSH}")

# Visual C++ runtime (2026-10-13, compatibility with other PCs): the program and the vcpkg libraries are built against the dynamic C++
# runtime (vcruntime140, msvcp140 ...), which a clean Windows install does not have until some other program installs it. Shipping the
# copies from the Visual Studio that built this program next to the exe makes the installer work on any PC. (The Universal CRT is part of
# Windows 10 and later, so it is not bundled.)
set(CMAKE_INSTALL_UCRT_LIBRARIES OFF)
set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION bin)
set(CMAKE_INSTALL_SYSTEM_RUNTIME_COMPONENT hl2_gui)
include(InstallRequiredSystemLibraries)

# Uninstall extras (shortcuts, saved settings, runtime files, optional data deletion prompt) - see installer/uninstall_extra.nsh.
file(TO_NATIVE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/installer/uninstall_extra.nsh" HL2_UNINSTALL_EXTRA_NSH)
string(REPLACE "\\" "\\\\" HL2_UNINSTALL_EXTRA_NSH "${HL2_UNINSTALL_EXTRA_NSH}")
set(CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS "!include ${HL2_UNINSTALL_EXTRA_NSH}")

# Seed default settings. 2026-10-06 (user, installer for another PC): installer/defaults.reg now holds ONLY the Settings > Radio
# Options values (hl2/*, oc/*, rx/guardRxOnTx), exported from the developer's live key. Everything else - including the TX Mic
# Wizard's saved "Auto ... kHz" profiles and the Watt Meter Trim - is left unset so a fresh install starts at the app's own
# defaults. Do not re-export the whole key over it.
# Seed default settings, 2026-08-28 (user: "can we have all the settings
# in the app used as default on the new install") - QSettings for this
# app lives entirely in HKCU\Software\Transmission One SDR\Transmission One SDR
# (org renamed 2026-09-22 from ...\NN-SDR-CPP23, then again 2026-10-03 off
# "68CT080" - see main.cpp's own MigrateSettingsFromOldAppName remarks;
# installer/defaults.reg's own internal key paths were rewritten to match
# both times, in place, not just this comment). This file is a plain
# `reg export` of this machine's own live key (Auto AGC Shift/Attack,
# NR2 config, MIDI mappings, DX Cluster server lists/callsigns, window
# geometry, COM ports - genuinely everything, not curated) taken 2026-08-29
# at the end of that session (re-taken from 2026-08-28's snapshot to also
# pick up the voice-finishing chain's own txstudio/* keys and the 500Hz tuning
# step). Re-generate it (`reg export
# "HKCU\Software\Transmission One SDR\Transmission One SDR" installer/defaults.reg /y`)
# before packaging a future installer if the live config changes again and
# should become the new baseline - this file is a point-in-time snapshot,
# not auto-regenerated by the build.
#
# 2026-09-25, before publishing: the committed file has had every personal /
# machine-specific value removed - COM ports, audio and virtual-audio device
# IDs, the ASIO driver name, callsigns, the MIDI device and controller
# mappings, the custom-gradient library, and window geometry/dock layout (the
# DX cluster server lists are public and kept). A fresh `reg export` will
# contain them again, so after re-exporting remove them before committing;
# main.cpp's SeedDefaultSettingsOnFirstLaunch also drops the same keys after
# importing, as a second safeguard.
#
# 2026-08-29: the actual import used to happen here, as a
# CPACK_NSIS_EXTRA_INSTALL_COMMANDS `reg.exe import` hook - moved into
# app/hl2_gui/main.cpp (SeedDefaultSettingsOnFirstLaunch) instead, after
# hitting two real, confirmed CPack/NSIS string-serialization bugs in a
# row trying to get that ExecWait line to survive CPack's own
# CMakeLists-cache -> project.nsi round trip intact. main.cpp now runs
# the import on the app's OWN first launch (only when no settings exist
# yet in the registry), which needs no NSIS scripting and no elevation.
# This file only needs to make sure defaults.reg ships next to the exe.
# Tailscale and remote-access settings never ship: packaging stops here if defaults.reg has any (2026-11-26).
install(CODE "set(HL2_DEFAULTS_REG [[${CMAKE_CURRENT_SOURCE_DIR}/installer/defaults.reg]])" COMPONENT hl2_gui)
install(SCRIPT "${CMAKE_CURRENT_SOURCE_DIR}/installer/check_no_remote_settings.cmake" COMPONENT hl2_gui)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/installer/defaults.reg" DESTINATION bin COMPONENT hl2_gui)
# Optional Loupedeck CT set-up (2026-11-30): the dial plugin, the CT profile and T1's MIDI actions for it. Used only when the
# installer's question is answered Yes - see app/hl2_gui/loupedeck_setup.hpp.
install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/installer/loupedeck/" DESTINATION bin/loupedeck COMPONENT hl2_gui)

# Install rules for hl2_gui executable
install(TARGETS hl2_gui
    RUNTIME DESTINATION bin
    COMPONENT hl2_gui
)

if(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS)
    install(FILES ${CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS} DESTINATION bin COMPONENT hl2_gui)
endif()

# Runtime DLL dependencies (Qt6, WDSP's fftw3, sqlite3, portaudio, and
# Qt's own transitive third-party DLLs - icu/harfbuzz/freetype/zlib/etc)
# plus Qt's "platforms" plugin subdirectory (qwindows.dll - REQUIRED just
# to open a window at all, Qt refuses to start without it) all live next
# to hl2_gui.exe in the build tree already (each copied there by that
# target's own POST_BUILD custom commands in app/hl2_gui/CMakeLists.txt,
# purely for local dev/test convenience) but were never actually captured
# by an install() rule - a real gap found 2026-08-16 while building this
# project's first real installer: the packaged .exe would have launched
# into an immediate "missing DLL"/blank-window failure on any machine
# that doesn't already happen to have this exact build tree. Copies the
# ENTIRE contents of hl2_gui.exe's own output directory (build artifacts
# excluded) rather than hand-listing each DLL - keeps this rule correct
# automatically as Qt/vcpkg dependencies change, instead of silently
# rotting the next time a new transitive DLL gets pulled in.
install(DIRECTORY "$<TARGET_FILE_DIR:hl2_gui>/"
    DESTINATION bin
    COMPONENT hl2_gui
    PATTERN "*.lib" EXCLUDE
    PATTERN "*.exp" EXCLUDE
    PATTERN "*.pdb" EXCLUDE
    PATTERN "*.log" EXCLUDE
    PATTERN "layout_dump.txt" EXCLUDE   # a debugging dump left in the build folder
    # Left in the dev build folder by builds of September 2026; nothing loads them any more (about 37 MB).
    PATTERN "df.dll" EXCLUDE
    PATTERN "librnnoise.dll" EXCLUDE
    PATTERN "DeepFilterNet3_onnx.tar.gz" EXCLUDE
    PATTERN "librade.dll" EXCLUDE   # the prebuilt RADE V1 library, replaced by the build from source on 2026-12-05
    PATTERN "CMakeFiles" EXCLUDE
    PATTERN "sdrplay" EXCLUDE   # the receiver helpers are their own optional components, below
    PATTERN "rtlsdr" EXCLUDE
    PATTERN "rx888" EXCLUDE
)

# The phone app (installer/phone) is NOT packaged (2026-12-10, user: it is not ready for public use). Do not add it back unless asked.

# The feature summary (PDF), installed next to the program (<install dir>/docs) and
# linked from the Start Menu.
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/docs/public/Transmission One SDR - Feature Summary.pdf"
    DESTINATION docs
    COMPONENT hl2_gui
)

# Licence texts of every bundled third-party component, installed next to the program (<install dir>/docs/licenses).
install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/licenses/"
    DESTINATION docs/licenses
    COMPONENT hl2_gui
)

# Component description for installer
set(CPACK_COMPONENT_HL2_GUI_DESCRIPTION "Transmission One SDR - software for the Hermes Lite 2 (GPU-accelerated)")
set(CPACK_COMPONENT_HL2_GUI_DISPLAY_NAME "Transmission One SDR")
set(CPACK_COMPONENT_HL2_GUI_REQUIRED ON)

# Optional hardware (2026-10-09): the amplifier, antenna switch and antenna tuner are offered as optional installer components, unticked by
# default, because not everyone has them. They are all in the one program; ticking one just leaves a marker file (bin/optional/<name>.flag)
# that the program reads to decide whether to show that device (see app/hl2_gui/optional_hardware.hpp). The always-installed
# bin/optional/installed.txt tells the program it came from this installer, so a plain build with no marker shows everything.
set(HL2_OPTIONAL_FLAG_DIR "${CMAKE_BINARY_DIR}/optional_flags")
file(MAKE_DIRECTORY "${HL2_OPTIONAL_FLAG_DIR}")
file(WRITE "${HL2_OPTIONAL_FLAG_DIR}/installed.txt" "Installed by the Transmission One SDR installer. The .flag files in this folder record which optional hardware was ticked.\n")
install(FILES "${HL2_OPTIONAL_FLAG_DIR}/installed.txt" DESTINATION bin/optional COMPONENT hl2_gui)
foreach(_dev "amplifier|Amplifier control (Juma PA100D)|Shows the Amplifier panel and settings, for a Juma PA100D amplifier. Leave unticked if you do not have one; you can turn it on later in Settings."
             "antennaSwitch|Antenna switch control|Shows the Antenna Switch panel and settings, for the DIY ESP32 antenna switch. Leave unticked if you do not have one; you can turn it on later in Settings."
             "antennaTuner|Antenna tuner control (ATR-1000)|Shows the ATR-1000 antenna tuner panel and settings. Leave unticked if you do not have one; you can turn it on later in Settings."
             "rotator|Antenna rotator control|Shows the Rotator panel and settings, for Yaesu GS-232, Hy-Gain DCU-1, Easycomm II or a rotator program on the network. Leave unticked if you do not have one; you can turn it on later in Settings.")
    string(REPLACE "|" ";" _parts "${_dev}")
    list(GET _parts 0 _name)
    list(GET _parts 1 _display)
    list(GET _parts 2 _desc)
    file(WRITE "${HL2_OPTIONAL_FLAG_DIR}/${_name}.flag" "${_name}\n")
    string(TOUPPER "opt_${_name}" _component_upper)
    install(FILES "${HL2_OPTIONAL_FLAG_DIR}/${_name}.flag" DESTINATION bin/optional COMPONENT opt_${_name})
    set(CPACK_COMPONENT_${_component_upper}_DISPLAY_NAME "${_display}")
    set(CPACK_COMPONENT_${_component_upper}_DESCRIPTION "${_desc}")
    set(CPACK_COMPONENT_${_component_upper}_DISABLED ON)
endforeach()

# Wisdo m files are NOT included in installer - app regenerates on first run
# This ensures fresh WDSP computation cache is created per user's hardware

# SDRplay support (2026-12-22): the separate helper program, offered as an optional component, unticked by default.
if(TARGET t1_sdrplay_helper)
    install(TARGETS t1_sdrplay_helper RUNTIME DESTINATION bin/sdrplay COMPONENT opt_sdrplay)
    install(FILES sdrplay_helper/LICENSE sdrplay_helper/README.md DESTINATION bin/sdrplay COMPONENT opt_sdrplay)
    set(CPACK_COMPONENT_OPT_SDRPLAY_DISPLAY_NAME "SDRplay support (RSP receivers)")
    set(CPACK_COMPONENT_OPT_SDRPLAY_DESCRIPTION "A separate helper program for SDRplay RSP receivers. Tick it if you have one. You also need SDRplay's Hardware API from sdrplay.com.")
    set(CPACK_COMPONENT_OPT_SDRPLAY_DISABLED ON)
endif()

# RTL-SDR and RX-888 support: the same arrangement, a helper program each, unticked by default.
install(TARGETS t1_rtlsdr_helper RUNTIME DESTINATION bin/rtlsdr COMPONENT opt_rtlsdr)
install(FILES usb_helpers/README.md DESTINATION bin/rtlsdr COMPONENT opt_rtlsdr)
set(CPACK_COMPONENT_OPT_RTLSDR_DISPLAY_NAME "RTL-SDR support")
set(CPACK_COMPONENT_OPT_RTLSDR_DESCRIPTION "A separate helper program for RTL-SDR dongles. Tick it if you have one. You also need the RTL-SDR Blog rtlsdr.dll, which is not included.")
set(CPACK_COMPONENT_OPT_RTLSDR_DISABLED ON)
install(TARGETS t1_rx888_helper RUNTIME DESTINATION bin/rx888 COMPONENT opt_rx888)
install(FILES usb_helpers/README.md DESTINATION bin/rx888 COMPONENT opt_rx888)
set(CPACK_COMPONENT_OPT_RX888_DISPLAY_NAME "RX-888 support")
set(CPACK_COMPONENT_OPT_RX888_DESCRIPTION "A separate helper program for the RX-888 receiver. Tick it if you have one. You also need its firmware file SDDC_FX3.img, which is not included.")
set(CPACK_COMPONENT_OPT_RX888_DISABLED ON)

# The installer's file name says which edition it is: the one with the SDR receivers (their helpers are in this tree) or without.
set(CPACK_PACKAGE_FILE_NAME "Transmission One SDR-${PROJECT_VERSION}-win64")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/sdrplay_helper")
    string(APPEND CPACK_PACKAGE_FILE_NAME "-with-receivers")
endif()
include(CPack)
