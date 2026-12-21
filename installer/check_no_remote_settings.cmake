# Run while the installer is packaged (install(SCRIPT) in the top CMakeLists.txt): stops the packaging if installer/defaults.reg holds
# anything about Tailscale or remote access (user, 2026-11-26: "make sure no tailscale settings carry over to new installers"). Each
# operator sets remote access up on their own PC; it is off until then. By hand:
#   cmake -DHL2_DEFAULTS_REG=installer/defaults.reg -P installer/check_no_remote_settings.cmake
if(NOT HL2_DEFAULTS_REG OR NOT EXISTS "${HL2_DEFAULTS_REG}")
    message(FATAL_ERROR "Remote-settings check: defaults file not found: '${HL2_DEFAULTS_REG}'")
endif()
file(READ "${HL2_DEFAULTS_REG}" _text)
string(TOLOWER "${_text}" _text)
# A UTF-16 export would read as unsearchable text and slip past every pattern below, so it is refused.
if(NOT _text MATCHES "windows registry editor")
    message(FATAL_ERROR "Remote-settings check: ${HL2_DEFAULTS_REG} is not readable as plain text (save it as UTF-8)")
endif()
set(_forbidden
    "tailscale"
    "ts[.]net"
    "token"
    "remote"
    "[\\\\]tci"                                                             # the TCI server's settings section
    "\"tci"
    "100[.](6[4-9]|[7-9][0-9]|1[01][0-9]|12[0-7])[.][0-9]+[.][0-9]+")       # a Tailscale address
foreach(_pattern IN LISTS _forbidden)
    if(_text MATCHES "${_pattern}")
        message(FATAL_ERROR "Remote-settings check: ${HL2_DEFAULTS_REG} contains '${CMAKE_MATCH_0}'. "
                            "Tailscale and remote-access settings must not ship in the installer.")
    endif()
endforeach()
message(STATUS "Remote-settings check passed: no Tailscale or remote-access settings in the installer defaults")
