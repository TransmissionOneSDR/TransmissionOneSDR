# Linux: the engine's tests. Not yet: the app's own logic and widgets, sound devices, and the RX-888.
find_package(Qt6 REQUIRED COMPONENTS Core Gui Network)
file(GLOB T1_LINUX_TESTS CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" "*.cpp" "*/*.cpp")
list(FILTER T1_LINUX_TESTS EXCLUDE REGEX "^(gui|widgets|rx888)/")
list(REMOVE_ITEM T1_LINUX_TESTS helper/fake_helper.cpp sdrplay/fake_helper.cpp)
list(REMOVE_ITEM T1_LINUX_TESTS audio/audio_devices_tests.cpp audio/pro_audio_thread_tests.cpp)

add_executable(hl2_tests ${T1_LINUX_TESTS} ../app/hl2_gui/eq_response.cpp)
set_target_properties(hl2_tests PROPERTIES AUTOMOC ON)
target_include_directories(hl2_tests PRIVATE "${CMAKE_SOURCE_DIR}/app/hl2_gui")
target_link_libraries(hl2_tests PRIVATE hl2_protocol hl2_flex trx_duo_protocol hl2_protocol2 hl2_wdsp hl2_hardware hl2_tci hl2_cat
    hl2_audio hl2_logbook hl2_dxcluster hl2_freedv hl2_translate hl2_ft8 hl2_jtty hl2_wspr hl2_jt hl2_stream hl2_rx888 hl2_rtlsdr hl2_helper hl2_sdrplay hl2_dab hl2_dv
    hl2_adsb hl2_ais hl2_vdl2 hl2_sensors hl2_rade hl2_midi Qt6::Core Qt6::Gui Qt6::Network Catch2::Catch2WithMain)
target_compile_definitions(hl2_tests PRIVATE WDSP_WISDOM_DIR="${CMAKE_BINARY_DIR}/wdsp-wisdom/")

# RTL-SDR and RX-888: a pretend helper for the program's side.
add_executable(t1_usb_fake_helper helper/fake_helper.cpp ${CMAKE_SOURCE_DIR}/usb_helpers/server.cpp)
target_include_directories(t1_usb_fake_helper PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/usb_helpers ${CMAKE_SOURCE_DIR}/sdrplay_helper)
find_package(Threads REQUIRED)
target_link_libraries(t1_usb_fake_helper PRIVATE Threads::Threads)
target_compile_definitions(hl2_tests PRIVATE HL2_FAKE_USB_HELPER="$<TARGET_FILE:t1_usb_fake_helper>")
add_dependencies(hl2_tests t1_usb_fake_helper)

# SDRplay: the helper's own code, and a pretend helper for the program's side.
if(TARGET t1_sdrplay_helper)
    add_executable(t1_sdrplay_fake_helper sdrplay/fake_helper.cpp ${CMAKE_SOURCE_DIR}/sdrplay_helper/server.cpp ${CMAKE_SOURCE_DIR}/sdrplay_helper/device.cpp)
    target_include_directories(t1_sdrplay_fake_helper PRIVATE ${CMAKE_SOURCE_DIR}/sdrplay_helper)
    target_include_directories(t1_sdrplay_fake_helper SYSTEM PRIVATE "${SDRPLAY_INCLUDE_DIR}")
    target_link_libraries(t1_sdrplay_fake_helper PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
    target_sources(hl2_tests PRIVATE ${CMAKE_SOURCE_DIR}/sdrplay_helper/device.cpp)
    target_include_directories(hl2_tests PRIVATE ${CMAKE_SOURCE_DIR}/sdrplay_helper)
    target_include_directories(hl2_tests SYSTEM PRIVATE "${SDRPLAY_INCLUDE_DIR}")
    target_compile_definitions(hl2_tests PRIVATE HL2_HAVE_SDRPLAY HL2_SDRPLAY_FAKE_HELPER="$<TARGET_FILE:t1_sdrplay_fake_helper>")
    add_dependencies(hl2_tests t1_sdrplay_fake_helper)
endif()

include(CTest)
include(Catch)
target_compile_definitions(hl2_tests PRIVATE HL2_DEEPFILTER_DLL=L"${CMAKE_SOURCE_DIR}/third_party/deepfilter/libdeep_filter_ladspa.so")
catch_discover_tests(hl2_tests TEST_SPEC "~[radio_session] ~[deepfilter]")
catch_discover_tests(hl2_tests TEST_SPEC "[radio_session],[deepfilter]" PROPERTIES RUN_SERIAL TRUE)
