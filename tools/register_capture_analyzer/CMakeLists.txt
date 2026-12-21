add_executable(register_capture_analyzer main.cpp)
# No project libraries needed - standalone byte-level packet decoder, no
# WDSP/DSP involvement (unlike thetis_capture_analyzer's FFT-based analysis).
