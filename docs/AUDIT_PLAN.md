# Whole-app audit plan (started 2026-11-08)

The app is about 150,000 lines (106,000 of them in app/hl2_gui), so the audit is done in chunks. Each chunk is reviewed, fixed, tested and
committed on its own, and its status is recorded here. That makes it safe to stop at any point (for example when the weekly usage limit is
close) and carry on later from the first chunk that is not DONE.

Stop rule: before each chunk, check the plan limits (get_usage). Stop and leave the remaining chunks PENDING if the weekly limit is above 80%
or the 5-hour limit is above 90%. Resume after the reset time shown by get_usage.

| # | Chunk | Why this order | Status |
|---|-------|----------------|--------|
| 0 | src/hl2/audio, protocol, wdsp (+ headers) | transmit and radio core | DONE 2026-11-08 (fa6e6994) |
| 1 | src/hl2/hardware, cat, tci, midi, antenna, cw | remote inputs and hardware that can key the radio or drive an amplifier | DONE 2026-11-08 (uncommitted; wire_antenna, cw_decoder/skimmer, midi_import tail only skimmed) |
| 2 | main_window.cpp: PTT/TUNE/two-tone/CW/safety paths, disconnect, TX threads | on-air safety | DONE 2026-11-08 (uncommitted; FT8/FT4/WSPR/JTTY key paths left to chunk 4) |
| 3 | src/hl2/stream, protocol2, rx888, rade, freedv | other radio and codec back ends | DONE 2026-11-08 |
| 4 | src/hl2/ft8, wspr, jt, jtty, textmodes, swl | decoders and digital transmit | DONE 2026-11-08 (message packers, modulators, SWL parsers read in full; the jt/jtty/wspr decoders only skimmed) |
| 5 | src/hl2/translate, logbook, dxcluster | network, files, databases | DONE 2026-11-08 (logbook repository, ADIF, cluster connection and parser, text translator read; speech recognisers, csv/cabrillo/world-map code only skimmed) |
| 6 | app/hl2_gui: spectrum/waterfall renderers, meters, HUD | display code and shutdown ordering | DONE 2026-11-11 (logic read in full; globe spot, mouse, buffer and shader code read; see "Audit pass 3" notes) |
| 7 | app/hl2_gui: settings window, remaining windows | UI logic | DONE 2026-11-11 (settings_window.cpp: every handler with file I/O, parsing or calibration read, plain Build*Tab control wiring swept only; custom meter dialogs, translation, designer, rx2 windows read; main_window.cpp: remote/TCI, loaders, spot/preset, audio set-up read, UI slot glue swept) |
| 8 | Final pass: build, full tests, installer, session notes | wrap-up | DONE 2026-11-08 (1330 tests pass; installer built from ea7d71e1 and copied to the Desktop) |
