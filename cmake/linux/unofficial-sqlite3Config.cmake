# Linux stand-in for the vcpkg package of the same name (Ubuntu's library has no CMake package).
if(NOT TARGET unofficial::sqlite3::sqlite3)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(T1_unofficial_sqlite3 REQUIRED IMPORTED_TARGET GLOBAL sqlite3)
    add_library(unofficial::sqlite3::sqlite3 INTERFACE IMPORTED GLOBAL)
    set_target_properties(unofficial::sqlite3::sqlite3 PROPERTIES INTERFACE_LINK_LIBRARIES PkgConfig::T1_unofficial_sqlite3)
endif()
set(unofficial-sqlite3_FOUND TRUE)
