<p align="center"><img src="branding/Transmission%20One%20SDR.png" alt="Transmission One SDR - world class HF radio software for everyone, by 68CT080" width="480"></p>

# Transmission One SDR

**Free, open-source Windows software for the [Hermes Lite 2](https://hermeslite.com) SDR transceiver** - two receivers with spectrum, waterfall and
3D terrain displays, a full transmit chain, digital modes, live language translation, a DX cluster, logbook and maps. Native C++23 and Qt 6, with the
[WDSP](https://github.com/TAPR/OpenHPSDR-wdsp) DSP engine built straight into the program. Started 2026-08-01 and used daily with the hardware.

<p align="center"><img src="docs/public/img/rx1_window.png" alt="Receiver 1: spectrum and waterfall on 40 metres, with band and mode buttons, AGC, noise reduction and filter controls" width="900"></p>

## Features

- **Two receivers** (RX1 / RX2), each with its own spectrum, waterfall and 3D terrain display, colours and gradients, band-plan ruler, DX spots on the spectrum and HUD overlays: meters, band and mode buttons, graphic equalisers and live lists (Digital Decodes, VFO Favorites, DX spots), with your own rows and columns, Ctrl+drag to rearrange, and Lock / Link so HUDs stay together.
- **DSP**: noise reduction (NR, NR2, spectral, neural NNR), noise blankers, notch filters, AGC, graphic EQ, PureSignal, 20 kHz receive and transmit widths.
- **Transmit chain**: microphone EQ, leveler, compressor, CFC, DEXP, SWR protection, voice keyer, roger beep, CW keyer and decoder, a transmit log.
- **Setup wizards**: a TX microphone wizard and an RX equaliser "room correction" wizard measure and suggest settings; nothing changes until you approve it.
- **Digital modes**: FT8, FT4, WSPR (including WSPR-15), JT9, JT65, JTTY, FreeDV and RADE; **RTTY, PSK31 to PSK500 and QPSK31** with live typing and macros; **SSTV** in 13 modes (Martin, Scottie, Robot, PD) with a band selector, band scan, sideband that follows the band and a picture HUD; a CW decoder and multi-signal CW skimmer; PSK Reporter and WSPRnet reporting. The RTTY, PSK and SSTV decoders can listen to RX1 or RX2 and set that receiver up for the mode by themselves.
- **Live translation**: captions that translate a foreign-language station into English text or a natural spoken voice, all processed on your own PC, with callsigns picked out of the captions (including phonetic ones) with country and beam heading.
- **Where am I heard?** and a **beacon monitor** (NCDXF/IARU schedule with an automatic listener) for a quick picture of who hears you and which bands are open.
- **Station tools**: multi-slice (extra receivers on RX1's spectrum), reminders and events with scheduled recordings, QSL card viewer, ClusterDX upload, DX cluster with map and globe, logbook with contest mode and ADIF / Cabrillo, band conditions on the propagation map, antenna analyser and designer, station presets, Instant Replay of the last minutes of receive audio, spoken frequency and signal announcements.
- **Control and remote**: TCI server, CAT (Kenwood and Hamlib rigctl), I/Q recording and playback, Go Live to YouTube, MIDI controllers, a touch console, hold-to-talk dictation, voice control and screen-reader support for operators who cannot see the screen; an Android companion app is in development.

## Supported radios

| Radio | Status |
|---|---|
| Hermes Lite 2 | Fully supported (receive and transmit). Used daily. |
| Apache Labs ANAN (Protocol 2: 7000/8000DLE, G2 ...) and TRX Duo | **Experimental, receive only** (Settings > Radio Options > Radio type). Written from the published openHPSDR Protocol 2 specification and tested against a simulated radio only - reports from real hardware are welcome. |
| Apache Labs ANAN (Protocol 1: ANAN-10/10E/100/100B/100D/200D) | **Experimental, receive only** (Settings > Radio Options > Radio type, also recognised automatically). Only the receiver registers are sent - no transmit, PA or drive - and it has been tested against a simulated radio only. Alex filter switching is not driven yet. |

## Download and install

Each release has two installers. Pick the one that matches your hardware:

| Installer | For |
|---|---|
| `...-win64.exe` | A Hermes Lite 2 (or ANAN). No SDR receiver support. |
| `...-win64-with-receivers.exe` | The same, plus SDRplay, RTL-SDR and RX-888 receivers. Tick the ones you have while installing; SDRplay also needs its Hardware API from sdrplay.com. RTL-SDR and RX-888 are **experimental** (not tried on real hardware). |

The two install to the same place, so installing one replaces the other. The source of the receiver edition is on the `with-receivers` branch.

Windows 10 (version 1809 or later) or Windows 11, 64-bit. Get the installer from the repository's **Releases** page and run it, connect the radio to the same network as the PC, and start the program - it finds the radio by itself.

**New to the program?** Start with the [User Guide](docs/public/Transmission%20One%20SDR%20-%20User%20Guide.pdf) or the two-page [Overview](docs/public/Transmission%20One%20SDR%20-%20Overview.pdf). The [TX and RX wizards guide](docs/public/Transmission%20One%20SDR%20-%20TX%20and%20RX%20Wizards%20Guide.pdf) explains the setup wizards. The [Feature Summary](docs/public/Transmission%20One%20SDR%20-%20Feature%20Summary.pdf) lists everything the program does. A project website source is in `site/` (see `docs/PROMOTION_CHECKLIST.md`).

## Screenshots

<p><img src="docs/public/img/translation_window.png" alt="Live translation window" width="360"> <img src="docs/public/img/settings_tx.png" alt="Transmit settings" width="420"></p>

See `docs/architecture.md` for the build order, GUI framework decision, and current status.

## License

Copyright (C) 2026 68CT080. Transmission One SDR is free software: you can redistribute it and/or modify it under
the terms of the **GNU General Public License as published by the Free Software Foundation, either version 3 of the
License, or (at your option) any later version**. It is distributed in the hope that it will be useful, but WITHOUT
ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See
[LICENSE](LICENSE) for the full text.

## Credits

This program is built on WDSP (Warren Pratt, NR0V, and the TAPR OpenHPSDR project), FFTW, codec2/FreeDV, Qt and
others, and was developed with the openHPSDR Thetis and Lyra-SDR-cpp projects as references. See
[CREDITS.md](CREDITS.md) for the full list and what each was used for.

## Building

Windows 10/11, x64. Prerequisites: Visual Studio 2022 (Desktop C++ workload), CMake 3.23+, Git.

The dependencies (Qt 6 including WebEngine, PortAudio with ASIO, RtMidi, SQLite, whisper.cpp with Vulkan, llama.cpp, Catch2,
asio) come from [vcpkg](https://github.com/microsoft/vcpkg) in manifest mode (`vcpkg.json`). The presets expect a vcpkg
checkout in a `vcpkg/` folder inside the source tree (git-ignored):

```
git clone https://github.com/microsoft/vcpkg vcpkg
vcpkg\bootstrap-vcpkg.bat
cmake --preset default
cmake --build --preset release
ctest --preset debug
```

The first configure builds every dependency and takes a long time (Qt WebEngine alone is over an hour). Qt WebEngine
also needs a short build path: if it fails with "Buildtree path is too long", install the packages once with a short
buildtrees root, for example:

```
vcpkg\vcpkg.exe install --x-manifest-root=. --x-install-root=build/vcpkg_installed --x-buildtrees-root=C:/vb --triplet x64-windows
```

Optional runtime models for Live Translation (speech recognition, voice, translation) are not built or bundled; the program
downloads them on request (see the User Guide, chapter 12). `sherpa-onnx` is used from prebuilt libraries in
`third_party/sherpa-onnx-prebuilt/`.

After changing code, rebuild before running the program again - the executable does not rebuild itself:

```
cmake --build build --config Release --target hl2_gui
```

The installer is made with CPack from the build folder: `cpack -C Release`.

## Layout

- `include/hl2/`, `src/hl2/` - the app's own C++23 source, organized by
  module (protocol/, dsp/, audio/, app/ as they're added).
- `third_party/wdsp/` - vendored TAPR/OpenHPSDR WDSP 2.10 C source (the
  real DSP engine - compiled directly into this project, not reimplemented
  or linked as a separate DLL). See `third_party/README.md` for provenance.
- `third_party/fftw/` - vendored prebuilt FFTW Windows binaries (WDSP's
  only external dependency).
- `tests/` - Catch2 unit tests.
