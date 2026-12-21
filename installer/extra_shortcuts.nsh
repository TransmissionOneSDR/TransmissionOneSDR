; Static NSIS include, 2026-08-29 - deliberately NOT built via a
; CMakeLists.txt string variable (CPACK_NSIS_CREATE_ICONS_EXTRA). CPack's
; own cache round-trip collapses any embedded newline in that variable
; into a literal ';' before the NSIS template substitution ever runs
; (confirmed directly against the regenerated CPackConfig.cmake), and
; NSIS treats ';' as a full-line comment - so every line after the first
; silently vanished no matter how the CMake side tried to join them
; (multi-arg set(), embedded \n escape - both collapse to the same
; broken ';'-joined single line). A real static file with real newlines,
; spliced in via a single-line "!include" from CMakeLists.txt, has none
; of that layer to corrupt.
; 2026-08-29, found via a real elevated install: CreateShortCut does NOT
; create a missing destination folder on its own (unlike the MUI-driven
; $SMPROGRAMS\$STARTMENU_FOLDER shortcuts, which get an explicit
; CreateDirectory earlier in project.nsi) - the Start Menu program folder
; silently never existed, so the app shortcut (this section's real point)
; silently never landed even though $DESKTOP (which always already
; exists) worked fine below.
;
; Folder and shortcut names follow CMakeLists.txt's own
; CPACK_NSIS_DISPLAY_NAME/CPACK_PACKAGE_INSTALL_DIRECTORY. The target exe
; itself is still hl2_gui.exe.
;
; 2026-09-22 (user: "everything now should be named Transmission One SDR
; going forward") - same rename applied here; still hl2_gui.exe underneath.
; 2026-09-25 (user: the app is called just "Transmission One SDR" - a brief switch to a longer "...Software" name was
; reverted the same day) - folder and shortcut names use the short name.
CreateDirectory '$SMPROGRAMS\Transmission One SDR'
CreateShortCut '$SMPROGRAMS\Transmission One SDR\Transmission One SDR.lnk' '$INSTDIR\bin\hl2_gui.exe'
CreateShortCut '$SMPROGRAMS\Transmission One SDR\Uninstall.lnk' '$INSTDIR\Uninstall.exe'
CreateShortCut '$DESKTOP\Transmission One SDR.lnk' '$INSTDIR\bin\hl2_gui.exe'
; The User Guide and Overview were withdrawn on 2026-11-27 to be written again: copies left by an older install are removed.
Delete '$SMPROGRAMS\Transmission One SDR\User Guide.lnk'
Delete '$INSTDIR\docs\Transmission One SDR - User Guide.pdf'
Delete '$INSTDIR\docs\Transmission One SDR - Overview.pdf'
CreateShortCut '$SMPROGRAMS\Transmission One SDR\Feature Summary.lnk' '$INSTDIR\docs\Transmission One SDR - Feature Summary.pdf'
; 2026-12-01: the Loupedeck CT MIDI list no longer ships: the shortcut and copy left by an older install are removed.
Delete '$SMPROGRAMS\Transmission One SDR\Loupedeck CT MIDI list.lnk'
Delete '$INSTDIR\docs\Transmission One SDR - Loupedeck CT fresh start MIDI list.pdf'
