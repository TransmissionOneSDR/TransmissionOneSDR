; Runs inside the main install section (CPACK_NSIS_EXTRA_INSTALL_COMMANDS is a single !include of this file, because an
; embedded newline in a CPACK_NSIS_* string is turned into ';' by CPack - see the remarks in CMakeLists.txt).
;
; 1. Force fresh FFTW wisdom on every install (see CMakeLists.txt).
; 2. 2026-12-03 (user: remove the voice translation options from the installer): no speech, voice or translation model is offered any more;
;    they are downloaded from View > Audio and Voice > Live Translation. Models an earlier install left in the wrong folder are still moved.

RMDir /r '$APPDATA\Transmission One SDR\Transmission One SDR\wisdom'
; 2026-12-01: only one Loupedeck CT profile and map ship now (bin\loupedeck), so the other pair an earlier install left is removed.
Delete '$INSTDIR\docs\loupedeck\T1-CT-fresh.lp5'
Delete '$INSTDIR\docs\loupedeck\T1-CT-fresh-midi.m2c'
RMDir '$INSTDIR\docs\loupedeck'

; 1a. 2026-11-27 (user: a folder for the app's background pictures in the Windows Pictures folder, as standard). It is made empty; the
;     operator puts pictures in it, and the program's background picture chooser starts there. The path is read for the signed-in user,
;     so a Pictures folder moved elsewhere (OneDrive, another drive) is followed.
ReadRegStr $R9 HKCU 'Software\Microsoft\Windows\CurrentVersion\Explorer\Shell Folders' 'My Pictures'
StrCmp $R9 '' 0 hl2b_make
StrCpy $R9 '$PICTURES'
hl2b_make:
CreateDirectory '$R9\Transmission One SDR Backgrounds'

; 1b. 2026-11-27 (user: windows back to default on install, and custom HUDs replaced with the starting set, as a choice in the installer).
;     Asked only when there are saved settings to reset (a fresh install is at the defaults already, and writing anything first would stop
;     the program seeding its first-launch settings). The default answer is No, and a silent install changes nothing. On Yes a request is
;     left in the settings; the program carries it out at its next start, after saving a backup (app/hl2_gui/window_reset.hpp).
ClearErrors
EnumRegKey $R8 HKCU 'Software\Transmission One SDR\Transmission One SDR' 0
StrCmp $R8 '' hl2w_done
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\installer' 'resetWindowsAndHuds'
IfSilent hl2w_done
MessageBox MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2 "Reset the window layout and HUDs?$\r$\n$\r$\nYes: all windows go back to their default places and sizes, and your custom HUDs and meter groups are removed and replaced with the starting set.$\r$\n$\r$\nNo: keep your windows and HUDs as they are.$\r$\n$\r$\nYour callsign, radio and audio settings are kept either way. If you choose Yes, a backup of what is removed is saved when the program next starts." IDNO hl2w_done
WriteRegDWORD HKCU 'Software\Transmission One SDR\Transmission One SDR\installer' 'resetWindowsAndHuds' 1
hl2w_done:

; 1b2. 2026-12-14 (user: the recommended noise reduction settings set by new installers). Asked, like the question above, only when
; there are saved settings (a fresh install has them already). Yes is selected; a silent install changes nothing. The program carries
; it out at its next start, after saving a backup (app/hl2_gui/window_reset.hpp).
ClearErrors
EnumRegKey $R8 HKCU 'Software\Transmission One SDR\Transmission One SDR' 0
StrCmp $R8 '' hl2n_done
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\installer' 'resetNoiseReduction'
IfSilent hl2n_done
MessageBox MB_YESNO|MB_ICONQUESTION "Reset noise reduction to the recommended settings?$\r$\n$\r$\nYes: NR, NR2, NR3, DFN, NNR, noise blankers and SNB on RX1 and RX2 go back to their defaults, all off. A backup is saved when the program next starts.$\r$\n$\r$\nNo: keep your settings as they are.$\r$\n$\r$\nTransmit noise reduction is kept either way." IDNO hl2n_done
WriteRegDWORD HKCU 'Software\Transmission One SDR\Transmission One SDR\installer' 'resetNoiseReduction' 1
hl2n_done:

; 1d. 2026-11-30 (user: the Loupedeck CT as an installer option that installs ready to use). Yes leaves a request that the
; program carries out at its next start, as the signed-in user, and the Loupedeck software installs the dial screens and the
; profile itself (app/hl2_gui/loupedeck_setup.hpp). It is kept outside the program's own settings key, so a fresh install is
; still seen as fresh.
; 2026-12-02 (user: if No, do not install it and do not show it in the program). Yes also leaves bin/optional/loupedeck.flag, which
; makes the program show its Loupedeck CT items; No removes the CT files just copied. The default is No for someone who has not
; said Yes before and Yes for someone who has; a silent install keeps the earlier answer.
DeleteRegValue HKCU 'Software\Transmission One SDR Installer' 'loupedeckSetup'
ReadRegDWORD $R5 HKCU 'Software\Transmission One SDR Installer' 'loupedeckChosen'
IfSilent 0 hl2l_ask
StrCmp $R5 1 hl2l_keep hl2l_without
hl2l_ask:
StrCmp $R5 1 hl2l_ask_again
MessageBox MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2 "Set up a Loupedeck CT?$\r$\n$\r$\nYes: when Transmission One SDR first starts, it adds the CT's button and knob actions (including E for transmit), starts its TCI server each time for the dial screens, and asks the Loupedeck software to install the T1 dial screens and the CT profile. MIDI actions you already have for the CT are kept.$\r$\n$\r$\nThe Loupedeck software from Logitech (Logi Plugin Service 6.4 or newer) must be installed.$\r$\n$\r$\nNo: the Loupedeck CT files are not installed, and nothing about a Loupedeck is shown in the program." IDYES hl2l_with IDNO hl2l_without
hl2l_ask_again:
MessageBox MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON1 "Set up a Loupedeck CT?$\r$\n$\r$\nYes: when Transmission One SDR first starts, it adds the CT's button and knob actions (including E for transmit), starts its TCI server each time for the dial screens, and asks the Loupedeck software to install the T1 dial screens and the CT profile. MIDI actions you already have for the CT are kept.$\r$\n$\r$\nThe Loupedeck software from Logitech (Logi Plugin Service 6.4 or newer) must be installed.$\r$\n$\r$\nNo: the Loupedeck CT files are not installed, and nothing about a Loupedeck is shown in the program." IDYES hl2l_with IDNO hl2l_without
hl2l_with:
WriteRegDWORD HKCU 'Software\Transmission One SDR Installer' 'loupedeckSetup' 1
WriteRegDWORD HKCU 'Software\Transmission One SDR Installer' 'loupedeckChosen' 1
hl2l_keep:
CreateDirectory '$INSTDIR\bin\optional'
FileOpen $R5 '$INSTDIR\bin\optional\loupedeck.flag' w
FileWrite $R5 'loupedeck'
FileClose $R5
Goto hl2l_done
hl2l_without:
DeleteRegValue HKCU 'Software\Transmission One SDR Installer' 'loupedeckChosen'
Delete '$INSTDIR\bin\optional\loupedeck.flag'
RMDir /r '$INSTDIR\bin\loupedeck'
hl2l_done:

; 1c. 2026-11-27 (user: 2.7 kHz receive width as standard after every install, fresh or not, with no question). Without a saved value the
;     program uses 2.7 kHz, so the saved ones are removed.
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\rx' 'filterWidthHz'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\rx2' 'filterWidthHz'
; The width kept aside while a digital window is open would be put back over the reset one at the next start, so it goes too.
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\digitalRxSetup' 'savedWidth'

; 3.2026-10-12 (user: "the settings for the rx and tx eq and mic settings are installing ... need to be reset ... as if they have never been
;    run ... this must apply to all installers"): every install, fresh or over an older one, clears the saved receive and transmit
;    equaliser settings, the microphone gain/on-off and room-noise profile, the TX Mic Wizard results and saved TX profiles, and the voice
;    finishing settings, so they start at the program's own defaults (flat, off, 0 dB). Radio Options and everything else are left alone.
DeleteRegKey HKCU 'Software\Transmission One SDR\Transmission One SDR\rxeq'
DeleteRegKey HKCU 'Software\Transmission One SDR\Transmission One SDR\rxeq2'
DeleteRegKey HKCU 'Software\Transmission One SDR\Transmission One SDR\txeq'
DeleteRegKey HKCU 'Software\Transmission One SDR\Transmission One SDR\txstudio'
DeleteRegKey HKCU 'Software\Transmission One SDR\Transmission One SDR\txProfiles'
DeleteRegKey HKCU 'Software\Transmission One SDR\Transmission One SDR\txMicWizard'
DeleteRegKey HKCU 'Software\Transmission One SDR\Transmission One SDR\tx\noiseReduction'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\tx' 'micGainDb'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\tx' 'fmMicGainDb'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\tx' 'micEnabled'
; Also (2026-10-12, user: "yes reset those too"): the leveler, compressor, ALC, CFC and DEXP settings the Mic Wizard can change.
DeleteRegKey HKCU 'Software\Transmission One SDR\Transmission One SDR\cfc'
DeleteRegKey HKCU 'Software\Transmission One SDR\Transmission One SDR\dexp'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\tx' 'alcAttackMs'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\tx' 'alcDecayMs'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\tx' 'alcHangMs'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\tx' 'alcMaxGainDb'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\tx' 'compressorEnabled'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\tx' 'compressorGainDb'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\tx' 'levelerAttackMs'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\tx' 'levelerDecayMs'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\tx' 'levelerEnabled'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\tx' 'levelerHangMs'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\tx' 'levelerTop'
; Graphics (2026-10-12, user: "the graphics settings should all be reset to default"): every install clears everything saved under
; Settings > Display (renderer choice, 3D terrain, spectrum/waterfall colours and gradients, backgrounds, fps, low power mode, ...) and
; the custom gradient library. The Band Plan region lives in the same registry folder but belongs to Radio Options, so it is kept.
ClearErrors
ReadRegDWORD $R7 HKCU 'Software\Transmission One SDR\Transmission One SDR\gui' 'bandPlanRegion'
IfErrors hl2g_noband
DeleteRegKey HKCU 'Software\Transmission One SDR\Transmission One SDR\gui'
WriteRegDWORD HKCU 'Software\Transmission One SDR\Transmission One SDR\gui' 'bandPlanRegion' $R7
Goto hl2g_done
hl2g_noband:
DeleteRegKey HKCU 'Software\Transmission One SDR\Transmission One SDR\gui'
hl2g_done:
DeleteRegKey HKCU 'Software\Transmission One SDR\Transmission One SDR\customGradients'
; First-run set-up wizard (2026-10-13): every install shows it again on the first launch, since the graphics settings it chooses are reset above.
DeleteRegKey HKCU 'Software\Transmission One SDR\Transmission One SDR\firstRun'
; Auto AGC (user, 2026-10-12): back to its defaults - on, shift -3 dB, attack 2000 ms - for both receivers.
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\rx' 'autoAgcEnabled'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\rx' 'autoAgcShiftDb'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\rx' 'autoAgcAttackMs'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\rx2' 'autoAgcEnabled'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\rx2' 'autoAgcShiftDb'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\rx2' 'autoAgcAttackMs'
; CAT ports (all four: three serial ports and the TCP port) and the TCI access token go back to unset (user, 2026-10-12).
DeleteRegKey HKCU 'Software\Transmission One SDR\Transmission One SDR\cat'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\tci' 'accessToken'
; TCI server (user, 2026-10-12): the bind address and port go back to unset (0).
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\tci' 'bindHostPort'
; MIDI (user, 2026-10-12: no personal MIDI settings): the saved controller name and every control mapping.
DeleteRegKey HKCU 'Software\Transmission One SDR\Transmission One SDR\MidiMappings'
DeleteRegKey HKCU 'Software\Transmission One SDR\Transmission One SDR\midi'
DeleteRegKey HKCU 'Software\Transmission One SDR\Transmission One SDR\MidiSets'
; Windows that were open last time do not re-open on a fresh install (user, 2026-10-12: no window opens automatically on launch; RX1/RX2 excluded).
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\amplifierWindow' 'shown'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\antennaAnalyzerWindow' 'shown'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\antennaSwitchWindow' 'shown'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\atr1000Window' 'shown'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\cfcConfigWindow' 'shown'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\digitalDecodesWindow' 'shown'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\freeDvReporterWindow' 'shown'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\logbookWindow' 'shown'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\mapsWindow' 'shown'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\rotatorWindow' 'shown'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\rxEqWizardWindow' 'shown'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\rxMetersWindow' 'shown'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\rxSpotsWindow' 'shown'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\settingsWindow' 'shown'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\statsWindow' 'shown'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\touchConsoleWindow' 'shown'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\txMetersWindow' 'shown'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\txMicWizardWindow' 'shown'
DeleteRegValue HKCU 'Software\Transmission One SDR\Transmission One SDR\vfoFavoritesWindow' 'shown'

; The models belong in the signed-in user's own folder, where the program looks for them. The install runs for all users, which makes
; $LOCALAPPDATA mean C:\ProgramData, so until 2026-11-27 they landed there and the program did not find them (user: downloaded during
; the install, not shown as downloaded). $R6 is that old folder; the context goes back to "all" below, for the shortcuts that follow.
StrCpy $R6 '$LOCALAPPDATA\Transmission One SDR\Transmission One SDR\models'
SetShellVarContext current
StrCpy $R8 '$LOCALAPPDATA\Transmission One SDR\Transmission One SDR\models'

; Move across anything an earlier install left in the old folder, so it is not downloaded again (never over a copy the user already has).
StrCmp $R6 $R8 hl2m_moved
CreateDirectory '$R8\tts'
CreateDirectory '$R8\translation'
IfFileExists '$R8\ggml-small.bin' hl2m_move_large
IfFileExists '$R6\ggml-small.bin' 0 hl2m_move_large
Rename '$R6\ggml-small.bin' '$R8\ggml-small.bin'
hl2m_move_large:
IfFileExists '$R8\ggml-large-v3-turbo-q5_0.bin' hl2m_move_voice
IfFileExists '$R6\ggml-large-v3-turbo-q5_0.bin' 0 hl2m_move_voice
Rename '$R6\ggml-large-v3-turbo-q5_0.bin' '$R8\ggml-large-v3-turbo-q5_0.bin'
hl2m_move_voice:
IfFileExists '$R8\tts\kokoro-multi-lang-v1_0\model.onnx' hl2m_move_tx
IfFileExists '$R6\tts\kokoro-multi-lang-v1_0\model.onnx' 0 hl2m_move_tx
Rename '$R6\tts\kokoro-multi-lang-v1_0' '$R8\tts\kokoro-multi-lang-v1_0'
hl2m_move_tx:
IfFileExists '$R8\translation\translategemma-4b-it-Q4_K_M.gguf' hl2m_move_rights
IfFileExists '$R6\translation\translategemma-4b-it-Q4_K_M.gguf' 0 hl2m_move_rights
Rename '$R6\translation\translategemma-4b-it-Q4_K_M.gguf' '$R8\translation\translategemma-4b-it-Q4_K_M.gguf'
hl2m_move_rights:
; A moved file keeps the old folder's rights (others may only read it): give it the user folder's own, so the program can replace it.
nsExec::ExecToLog 'icacls.exe "$R8" /reset /T /C /Q'
Pop $R0
hl2m_moved:

SetShellVarContext all
