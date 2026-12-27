# t1-sdrplay-helper (MIT, README.md): the only part built against SDRplay's headers. It takes nothing from the rest of this tree, and
# is self-contained (static C++ runtime). Not built without SDRplay's installed API, or with -DHL2_SDRPLAY=OFF.
option(HL2_SDRPLAY "Build the SDRplay helper program, when SDRplay's API is installed" ON)
if(NOT HL2_SDRPLAY)
    return()
endif()
if(WIN32)
    find_path(SDRPLAY_INCLUDE_DIR sdrplay_api.h PATHS "$ENV{ProgramW6432}/SDRplay/API/inc" "$ENV{ProgramFiles}/SDRplay/API/inc" NO_DEFAULT_PATH)
else()
    find_path(SDRPLAY_INCLUDE_DIR sdrplay_api.h HINTS "$ENV{HOME}/sdrplay-inc")   # SDRplay's Linux installer puts them in /usr/local/include
endif()
if(NOT SDRPLAY_INCLUDE_DIR)
    return()
endif()

add_executable(t1_sdrplay_helper main.cpp server.cpp device.cpp)
target_include_directories(t1_sdrplay_helper SYSTEM PRIVATE "${SDRPLAY_INCLUDE_DIR}")
set_target_properties(t1_sdrplay_helper PROPERTIES
    OUTPUT_NAME "t1-sdrplay-helper"
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
if(NOT WIN32)
    find_package(Threads REQUIRED)
    target_link_libraries(t1_sdrplay_helper PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
endif()
