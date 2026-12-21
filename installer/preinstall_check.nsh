; Runs at the very start of the main install section (CPACK_NSIS_EXTRA_PREINSTALL_COMMANDS is a single !include of this file, for the
; same reason as optional_models.nsh: an embedded newline in a CPACK_NSIS_* string is turned into ';' by CPack), before any file is copied,
; so a refusal here leaves nothing half-installed.
;
; 2026-10-13 (user: the app needs wide compatibility with other computers and Windows 11): stop with a plain explanation, instead of
; installing something that cannot start, when
;  - the PC is 32-bit Windows (the program is 64-bit only), or
;  - Windows is older than Windows 10 version 1809 (build 17763), the minimum the Qt 6 libraries the program is built on support.
; Windows 11 reports build numbers from 22000 up, so it always passes. A failed registry read is treated as "fine" rather than blocking.

ReadEnvStr $R1 PROCESSOR_ARCHITEW6432
StrCmp $R1 '' 0 hl2p_arch_known
ReadEnvStr $R1 PROCESSOR_ARCHITECTURE
hl2p_arch_known:
StrCmp $R1 'x86' 0 hl2p_arch_ok
IfSilent hl2p_abort
MessageBox MB_OK|MB_ICONSTOP "Transmission One SDR needs a 64-bit version of Windows (Windows 10 or Windows 11).$\r$\n$\r$\nThis PC is running 32-bit Windows, so the program cannot be installed here."
Goto hl2p_abort
hl2p_arch_ok:

ReadRegStr $R0 HKLM 'SOFTWARE\Microsoft\Windows NT\CurrentVersion' 'CurrentBuildNumber'
StrCmp $R0 '' hl2p_ok
IntCmp $R0 17763 hl2p_ok hl2p_old hl2p_ok
hl2p_old:
IfSilent hl2p_abort
MessageBox MB_OK|MB_ICONSTOP "Transmission One SDR needs Windows 10 (version 1809 or newer) or Windows 11.$\r$\n$\r$\nThis PC is running an older version of Windows (build $R0), so the program cannot be installed here. Please update Windows and run this installer again."
hl2p_abort:
Abort
hl2p_ok:
