add_executable(radio_smoke_test main.cpp)
target_link_libraries(radio_smoke_test PRIVATE hl2_protocol hl2_wdsp hl2_audio)

if(WDSP_RUNTIME_DLLS)
    add_custom_command(TARGET radio_smoke_test POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${WDSP_RUNTIME_DLLS} "$<TARGET_FILE_DIR:radio_smoke_test>"
        COMMENT "Copying wdsp's runtime DLL dependencies next to radio_smoke_test.exe")
endif()

# hl2_audio now links portaudio (ASIO support, see asio_device.hpp) which
# builds as a shared library on this triplet - see app/hl2_gui/CMakeLists
# .txt's own portaudio copy step remarks for the full reasoning.
if(WIN32)
    find_package(portaudio CONFIG REQUIRED)
    add_custom_command(TARGET radio_smoke_test POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:portaudio> "$<TARGET_FILE_DIR:radio_smoke_test>"
        COMMENT "Copying portaudio's runtime DLL next to radio_smoke_test.exe")
endif()
