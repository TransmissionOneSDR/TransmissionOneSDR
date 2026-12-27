# Linux stand-in for the vcpkg package of the same name (Ubuntu's library has no CMake package).
if(NOT TARGET FFTW3::fftw3)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(T1_FFTW3 REQUIRED IMPORTED_TARGET GLOBAL fftw3 fftw3f)
    add_library(FFTW3::fftw3 INTERFACE IMPORTED GLOBAL)
    set_target_properties(FFTW3::fftw3 PROPERTIES INTERFACE_LINK_LIBRARIES "fftw3_threads;PkgConfig::T1_FFTW3")
endif()
set(FFTW3_FOUND TRUE)
