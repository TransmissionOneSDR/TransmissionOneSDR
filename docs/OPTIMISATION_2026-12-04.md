# Optimisation check, 4 December 2026 (at 35bea543)

Scope: build settings, installer contents, the neural audio code, and the main repeating timers. The app was not launched (it connects
to the radio), so screen drawing, start-up time and memory were not measured. Drawing speed was last worked on 2026-11-06
(`SESSION_NOTES_2026-10-27.md`). Nothing in the program was changed.

## 1. RADE V2 voice synthesis runs without vector instructions (measured)

The root `CMakeLists.txt` sets `OPUS_DISABLE_INTRINSICS ON` ("revisit for performance once the basic build is proven"). On MSVC x64
this also leaves `__SSE2__` undefined, so `opus_dnn/dnn/vec.h` uses the plain C maths.

Offline benchmark (30 s of speech, Ryzen 7 5800X, two runs, throwaway build in a scratch folder), share of one core:

| Part | Now | with `__SSE2__` (any 64-bit PC) | with `/arch:AVX2` |
|---|---|---|---|
| Voice synthesis (FARGAN, V2 receive) | 14.3 % | 1.45 % | 0.46 % |
| V2 receive modem and decoder | 1.41 % | 1.10 % | 1.00 % |
| V2 transmit encoder | 0.88 % | 0.68 % | 0.60 % |
| Decode error against what was sent | 0.0310 | 0.0308 | 0.0308 |

Recommended: define `__SSE2__` for the `opus` and `radae_c` targets. AVX2 would stop the program on processors without it.
Needs after the change: full tests and a listen on a V2 signal. V1 uses `librade.dll` for its modem and was not measured.

## 2. Files shipped that nothing uses (about 37 MB unpacked)

`df.dll` (15.6 MB), `librnnoise.dll` (14.2 MB) and `DeepFilterNet3_onnx.tar.gz` (7.6 MB), all dated 16 September, are old files in
the dev build folder. No source or build file mentions them, no packaged library links to the DLLs, and their names do not appear in
`hl2_gui.exe`. The install rule copies the whole build folder, so they ship. Fix: exclude them in the `install(DIRECTORY ...)` rule.

## 3. Web engine extras (about 55 MB unpacked)

`resources/qtwebengine_devtools_resources.pak` (11.2 MB): no use of the developer tools found. `translations/qtwebengine_locales`
(43.8 MB, 53 languages): keeping English only would save nearly all of it, but web pages' built-in menus and error pages would be
English. Check the maps and YouTube chat after either change.

## 4. Smaller, not measured

- `OnSpectrumTimerTick` reads `QSettings` (the registry) for the noise floor sensitivity on every new spectrum frame, per receiver
  (`main_window.cpp` about lines 22050, 22129, 22298, 22328). Read once and cache. Small gain, low risk.
- The spectrum timer wakes every 4 ms (250 times a second) while connected, whatever the chosen frame rate. It was set that way
  for smoothness at 120 / 144 Hz; tying it to the frame rate risks that.
- Whole-program optimisation (`/GL`, `/LTCG`) is off. Gain unknown; needs a measured trial.

## 5. Larger, a decision first

- RADE V1 could be built from the official code like V2, dropping `librade.dll` (21.5 MB). Needs on-air testing.
- The web engine as a whole is about half the unpacked install (library 198 MB plus resources). Removing it means losing the web
  maps and chat window.

## Done later on 4 December

- Section 1 (RADE speed): left as it is, at the user's request.
- Section 2: the three unused files are excluded in the install rule (checked with a trial install to a scratch folder; they stay in
  the dev build folder).
- Section 4, settings reads: the noise floor sensitivity is now looked up at most once a second when its control does not exist.
- Not changed: section 3 (web engine extras), the spectrum timer, whole-program optimisation, section 5.

Also fixed the same day, not an optimisation: PureSignal "Save correction..." warned that nothing was written although the file
arrived. The app judged the save once, after 1.5 s. It now watches for up to a minute until the file ends with its checksum line and
reads back. The writer itself takes 15 ms in the test; the user's two files showed 11-12 s between created and last written, and why
the app is slower (or whether that was a second save) was not established.

## 5 December

At the user's request: section 1 (RADE speed) is now on, and section 5's first item is done (RADE V1 is built from the official
code, `librade.dll` removed). Figures are in `SESSION_NOTES_2026-12-05.md`. V1 not yet tried on air.
