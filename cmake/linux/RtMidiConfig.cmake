# Linux stand-in for the vcpkg package of the same name (Ubuntu's library has no CMake package).
if(NOT TARGET RtMidi::rtmidi)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(T1_RtMidi REQUIRED IMPORTED_TARGET GLOBAL rtmidi)
    add_library(RtMidi::rtmidi INTERFACE IMPORTED GLOBAL)
    set_target_properties(RtMidi::rtmidi PROPERTIES INTERFACE_LINK_LIBRARIES PkgConfig::T1_RtMidi)
endif()
set(RtMidi_FOUND TRUE)
