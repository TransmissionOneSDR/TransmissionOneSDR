; Runs inside the uninstall section (CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS is a single !include of this file, for the same
; reason as optional_models.nsh: a newline in a CPACK_NSIS_* string is turned into ';' by CPack).
;
; 1. Remove the shortcuts the installer made (the stock template only removes Uninstall.lnk).
; 2. Remove the program's saved settings: the program stores them under HKCU\Software\Transmission One SDR (organisation and
;    application name are both "Transmission One SDR"); the stock template only knows the old 68CT080 key.
; 3. Remove files the program wrote into its own folders while running, which the stock file list does not know about.
; 4. Ask whether to also delete the user's data (logbook, downloaded models, logs). Default is NO; a silent uninstall keeps it.

Delete '$DESKTOP\Transmission One SDR.lnk'
Delete '$SMPROGRAMS\Transmission One SDR\Transmission One SDR.lnk'
Delete '$SMPROGRAMS\Transmission One SDR\User Guide.lnk'
Delete '$SMPROGRAMS\Transmission One SDR\Feature Summary.lnk'
Delete '$SMPROGRAMS\Transmission One SDR\Loupedeck CT MIDI list.lnk'
Delete '$SMPROGRAMS\Transmission One SDR\Uninstall.lnk'
Delete '$INSTDIR\bin\optional\loupedeck.flag'
RMDir '$SMPROGRAMS\Transmission One SDR'

; Program folders: removed recursively only when the install folder is the program's own ("...\Transmission One SDR"), which the installer proposes.
; If the operator installed into a shared folder (for example D:\Tools) a recursive delete of "bin" or "docs" there could remove other things, so
; then only empty folders are removed (code review 2026-10-13).
StrCpy $R0 $INSTDIR 20 -20
StrCmp $R0 'Transmission One SDR' hl2u_own_folder
RMDir '$INSTDIR\bin'
RMDir '$INSTDIR\docs'
RMDir '$INSTDIR\phone'
Goto hl2u_folders_done
hl2u_own_folder:
RMDir /r '$INSTDIR\bin'
RMDir /r '$INSTDIR\docs'
RMDir /r '$INSTDIR\phone'
hl2u_folders_done:

; The saved settings (registry) and the data folders go together, and only when the operator agrees: choosing No keeps everything for a
; reinstall, as the question says, and a silent uninstall keeps it too (code review 2026-10-13: settings used to be deleted whatever the answer).
IfSilent hl2u_keep
MessageBox MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2 "Also delete your Transmission One SDR settings and data?$\r$\n$\r$\nThis removes your saved settings, your logbook, the downloaded translation and speech models (several GB) and the program's logs and saved lists.$\r$\n$\r$\nChoose No to keep them, for example if you plan to reinstall." IDNO hl2u_keep
DeleteRegKey HKCU 'Software\Transmission One SDR'
RMDir /r '$APPDATA\Transmission One SDR'
RMDir /r '$LOCALAPPDATA\Transmission One SDR'
hl2u_keep:

; The background pictures folder in Pictures (2026-11-27) is removed only while it is empty: pictures put there are the operator's own.
ReadRegStr $R9 HKCU 'Software\Microsoft\Windows\CurrentVersion\Explorer\Shell Folders' 'My Pictures'
StrCmp $R9 '' hl2u_pictures_done
RMDir '$R9\Transmission One SDR Backgrounds'
hl2u_pictures_done:
