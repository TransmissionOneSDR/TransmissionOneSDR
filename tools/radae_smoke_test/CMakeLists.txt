add_executable(radae_smoke_test main.cpp)
target_link_libraries(radae_smoke_test PRIVATE radae_c opus r8brain rade_text radae_micdsp)
target_include_directories(radae_smoke_test PRIVATE
    ${CMAKE_SOURCE_DIR}/third_party/opus_dnn/dnn
    ${CMAKE_SOURCE_DIR}/third_party/opus_dnn/include
    ${CMAKE_SOURCE_DIR}/third_party/opus_dnn/celt
)
