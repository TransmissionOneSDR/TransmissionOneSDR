# Transmission One SDR: manual outline (draft, 2026-12-09)

Audience: people who are new to SDR software. Plain words first, the exact menu path every time ("View > Slices"), then what to expect.
Built from the real View menu (`app/hl2_gui/view_menu_layout.cpp`) and the Settings tabs, so every name below is what is on screen.

Status key: **text** = can be written now, **wait** = the area is still changing, **shots** = screenshots needed (the app is only opened for them after asking).

Left out on purpose: Remote Radio (its settings tab is hidden until its work is finished).

## Part 1: Getting started
1. What this program is, and what you need (a Hercules/HL2 radio, a PC, headphones). **text**
2. Installing, first start and the set-up wizard. **text**, shots
3. Finding and connecting to the radio (search, connect, what the status bar says). **text**, shots
4. The main window: spectrum, waterfall, the two receivers, the VFO. **text**, shots
5. Tuning, modes, filters, bands. **text**, shots
6. Your first contact, step by step (receive, then transmit into a dummy load). **text**, shots

## Part 2: Receiving
7. Noise reduction, noise blanker, notch, AGC and squelch (with the Auto modes). **text**
8. The RX meters and the RX2 receiver. **text**, shots
9. Slices, VFO Favorites, Shortwave station list, Beacon Monitor. **wait**: looks still changing

## Part 3: Transmitting
10. TX meters, power and SWR, the TX profile list. **text**
11. TX Mic Wizard and TX processing (compressor, EQ, CFC, de-esser, reverb). **text**, shots (see the separate Wizards Guide in `docs/public`)
12. PureSignal (what it does, setting it up, the HUD). **wait**: HUD new today
13. Amplifier, antenna switch, ATR-1000, rotator, antenna analyzer and designer. **text**

## Part 4: Digital modes
14. FT8 and FT4 (Digital Decodes, replying, the logbook). **text** after the FT8 field test
15. JT9/JT65, WSPR, CW and the CW Skimmer, RTTY/PSK, SSTV, FreeDV. **text**

## Part 5: Logs, spots and the map
16. Logbook, QSL cards, TX Log, Reminders and Events. **text**
17. DX Spots, PSK Reporter map, Where I'm Heard, Propagation map. **text**

## Part 6: Make it yours
18. Windows and HUDs: right-click menus, "Change to a HUD", Hide All HUDs. **text**
19. Looks: what the Look menu is, the hover previews, Settings > Extras > Window looks (All Classic / All Modern). **wait** until the looks settle, shots
20. Live Translation and the Live Captions window and HUD. **wait**: window new today
21. Custom Meters, text size, colours, layouts, Touch Console, Tuning Dial, Loupedeck. **wait**

## Part 7: Streaming and extras
22. Go Live, OBS microphone, YouTube Chat, Camera. **text**
23. TCI server, CAT, MIDI, the phone app. **text**

## Appendices
A. Glossary for newcomers (SDR, IQ, waterfall, AGC, SWR, ALC, SNR, dBc). **text**
B. Every right-click menu. **wait**
C. Troubleshooting (no audio, no decodes, clock sync, no connection). **text**
D. Safety: transmitting, dummy load, SWR, amplifier. **text**

## Suggested order of work
Write parts 1, 3 (TX meters), 5 and the appendices first: they are stable. Leave parts marked **wait** until the next round of changes is finished, then take all screenshots in one session.
