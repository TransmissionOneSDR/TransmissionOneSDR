# t1-rtlsdr-helper and t1-rx888-helper (README.md). The receiver sources are compiled in directly so that, like the SDRplay helper,
# each is self-contained (static C++ runtime) in its own folder.
set(_src "${CMAKE_SOURCE_DIR}/src/hl2")

add_executable(t1_rtlsdr_helper rtlsdr_main.cpp server.cpp ${_src}/rtlsdr/receiver.cpp ${_src}/rx888/ddc.cpp)
set_target_properties(t1_rtlsdr_helper PROPERTIES OUTPUT_NAME "t1-rtlsdr-helper")

add_executable(t1_rx888_helper rx888_main.cpp server.cpp ${_src}/rx888/receiver.cpp ${_src}/rx888/usb_device.cpp ${_src}/rx888/fx3_image.cpp
    ${_src}/rx888/ddc.cpp)
set_target_properties(t1_rx888_helper PROPERTIES OUTPUT_NAME "t1-rx888-helper")
target_link_libraries(t1_rx888_helper PRIVATE winusb setupapi)

foreach(_helper t1_rtlsdr_helper t1_rx888_helper)
    target_include_directories(${_helper} PRIVATE "${CMAKE_SOURCE_DIR}/include" "${CMAKE_SOURCE_DIR}/sdrplay_helper")   # protocol.hpp
    set_target_properties(${_helper} PROPERTIES MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endforeach()
