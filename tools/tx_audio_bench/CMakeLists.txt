add_executable(tx_audio_bench main.cpp)
target_link_libraries(tx_audio_bench PRIVATE hl2_audio hl2_wdsp)

# Same shared wisdom cache directory as hl2_tests.exe (see that target's
# own comment in tests/CMakeLists.txt) - a prior test run or prior run of
# this tool makes every subsequent run instant instead of paying WDSP's
# real uncached-wisdom cost again.
target_compile_definitions(tx_audio_bench PRIVATE WDSP_WISDOM_DIR="${CMAKE_BINARY_DIR}/wdsp-wisdom/")

if(WDSP_RUNTIME_DLLS)
    add_custom_command(TARGET tx_audio_bench POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${WDSP_RUNTIME_DLLS} "$<TARGET_FILE_DIR:tx_audio_bench>"
        COMMENT "Copying wdsp's runtime DLL dependencies next to tx_audio_bench.exe")
endif()

# hl2_audio now links portaudio (ASIO support, see asio_device.hpp) which
# builds as a shared library on this triplet - same "must sit next to the
# exe" requirement as WDSP_RUNTIME_DLLS above, see app/hl2_gui/CMakeLists
# .txt's own portaudio copy step remarks for the full reasoning.
if(WIN32)
    find_package(portaudio CONFIG REQUIRED)
    add_custom_command(TARGET tx_audio_bench POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:portaudio> "$<TARGET_FILE_DIR:tx_audio_bench>"
        COMMENT "Copying portaudio's runtime DLL next to tx_audio_bench.exe")
endif()
