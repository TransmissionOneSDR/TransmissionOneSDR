# Linux installer: an Ubuntu .deb of the app. Build it with:  cd <build folder> && cpack
# Everything goes in /opt/transmission-one-sdr, laid out as the program looks for it (resources beside it, docs one up).
# Only the "t1" component is packed: the third-party libraries' own install rules are linked in already and are left out.

set(_t1 opt/transmission-one-sdr)
set(_res "${CMAKE_SOURCE_DIR}/app/hl2_gui/resources")

install(TARGETS hl2_gui RUNTIME DESTINATION ${_t1}/bin COMPONENT t1)
install(FILES "${_res}/world_terrain.png" "${_res}/world_night_lights.png" "${_res}/world_terrain_bump.png" "${_res}/places.tsv"
    DESTINATION ${_t1}/bin/resources COMPONENT t1)
if(HL2_ENABLE_LIVE_MAP)
    install(FILES "${_res}/live_map.html" "${_res}/rotator_map.html" DESTINATION ${_t1}/bin/resources COMPONENT t1)
endif()
if(EXISTS "${CMAKE_SOURCE_DIR}/third_party/deepfilter/libdeep_filter_ladspa.so")
    install(FILES "${CMAKE_SOURCE_DIR}/third_party/deepfilter/libdeep_filter_ladspa.so" DESTINATION ${_t1}/bin COMPONENT t1)
endif()
if(HL2_SHERPA_RUNTIME_LIBRARIES)
    install(FILES ${HL2_SHERPA_RUNTIME_LIBRARIES} DESTINATION ${_t1}/bin COMPONENT t1)
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS_PRIVATE_DIRS "${CMAKE_SOURCE_DIR}/third_party/sherpa-onnx-prebuilt/linux/lib")
endif()
install(TARGETS t1_rtlsdr_helper RUNTIME DESTINATION ${_t1}/bin/rtlsdr COMPONENT t1)
# RX-888: beta, untested. The rule lets the signed-in user open the receiver without root.
if(TARGET t1_rx888_helper)
    install(TARGETS t1_rx888_helper RUNTIME DESTINATION ${_t1}/bin/rx888 COMPONENT t1)
    install(FILES "${CMAKE_SOURCE_DIR}/installer/linux/70-t1-rx888.rules" DESTINATION usr/lib/udev/rules.d COMPONENT t1)
endif()
if(TARGET t1_sdrplay_helper)
    install(TARGETS t1_sdrplay_helper RUNTIME DESTINATION ${_t1}/bin/sdrplay COMPONENT t1)
endif()
# The Hermes Lite 2 radio defaults for a first start (the same file the Windows installer ships).
install(FILES "${CMAKE_SOURCE_DIR}/installer/defaults.reg" DESTINATION ${_t1}/bin COMPONENT t1)
install(FILES "${CMAKE_SOURCE_DIR}/app/hl2_gui/icon.ico" DESTINATION ${_t1} COMPONENT t1)
install(FILES "${CMAKE_SOURCE_DIR}/docs/public/Transmission One SDR - Feature Summary.pdf" DESTINATION ${_t1}/docs COMPONENT t1)
install(FILES "${CMAKE_SOURCE_DIR}/LICENSE" "${CMAKE_SOURCE_DIR}/CREDITS.md" DESTINATION ${_t1}/docs COMPONENT t1)
install(DIRECTORY "${CMAKE_SOURCE_DIR}/licenses/" DESTINATION ${_t1}/docs/licenses COMPONENT t1)
install(FILES "${CMAKE_SOURCE_DIR}/installer/linux/transmission-one-sdr.desktop" DESTINATION usr/share/applications COMPONENT t1)

set(CPACK_GENERATOR DEB)
set(CPACK_PACKAGE_NAME "transmission-one-sdr")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Transmission One SDR - software for the Hermes Lite 2")
set(CPACK_PACKAGE_CONTACT "68CT080 <68CT080@users.noreply.github.com>")
set(CPACK_PACKAGING_INSTALL_PREFIX "/")
set(CPACK_DEB_COMPONENT_INSTALL ON)
set(CPACK_COMPONENTS_ALL t1)
set(CPACK_DEBIAN_T1_PACKAGE_NAME "transmission-one-sdr")
set(CPACK_DEBIAN_T1_FILE_NAME "transmission-one-sdr_${PROJECT_VERSION}_amd64.deb")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_T1_PACKAGE_RECOMMENDS "librtlsdr0, libggml0-backend-vulkan")   # RTL-SDR, and speech on the graphics card: optional
set(CPACK_DEBIAN_PACKAGE_SECTION hamradio)
set(CPACK_STRIP_FILES ON)
include(CPack)
