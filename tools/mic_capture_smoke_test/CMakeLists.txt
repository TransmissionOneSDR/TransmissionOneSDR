add_executable(mic_capture_smoke_test main.cpp)
target_link_libraries(mic_capture_smoke_test PRIVATE hl2_audio)

# hl2_audio now links portaudio (ASIO support, see asio_device.hpp) which
# builds as a shared library on this triplet - see app/hl2_gui/CMakeLists
# .txt's own portaudio copy step remarks for the full reasoning.
if(WIN32)
    find_package(portaudio CONFIG REQUIRED)
    add_custom_command(TARGET mic_capture_smoke_test POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:portaudio> "$<TARGET_FILE_DIR:mic_capture_smoke_test>"
        COMMENT "Copying portaudio's runtime DLL next to mic_capture_smoke_test.exe")
endif()
