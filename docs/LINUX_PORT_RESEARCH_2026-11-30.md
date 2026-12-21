# Linux port: research (30 November)

Research only. Nothing was changed for Linux, and nothing was built or run on Linux.

## Verdict
A port looks feasible. Most of T1 is Qt and standard C++. The real work is audio, video / streaming, how windows are placed, and
the build. It is a large job, not a recompile. I have not tried it, so treat sizes as estimates.

## What the code shows
- About 197,000 lines (app 117,600; engine 33,100; headers 15,900; tests 30,400).
- 27 source files include Windows headers. Several have no `_WIN32` guard at all, including `main.cpp` and `main_window.cpp`.
  A header count does not find every Windows dependency; a first Linux compile would find the rest.

| Area | What T1 uses now | Linux replacement | Size |
|---|---|---|---|
| DSP (WDSP 2.11) | Windows threads, locks, semaphores, MMCSS | piHPSDR's Linux port of WDSP (see below) | Medium |
| Sound devices | WASAPI (`wasapi_capture/player`, device list) | PortAudio, or PipeWire direct | Large |
| ASIO | PortAudio ASIO | None needed: PipeWire / JACK | Medium |
| Virtual audio cables, VAC | Windows cable drivers | PipeWire virtual devices | Medium |
| MP3, recording, streaming, camera, video background | Media Foundation | FFmpeg, LAME, Qt Multimedia | Large |
| OBS mic / app window capture | Win32 calls | PipeWire screen capture portal, or leave out | Medium |
| Saved secrets | DPAPI (`CryptProtectData`) | libsecret / KWallet | Small |
| RX888 USB | SetupAPI | libusb | Small to medium |
| Network discovery | Winsock, `GetAdaptersAddresses` (some guards exist) | POSIX sockets, `getifaddrs` | Small |
| Graphics | D3D11 / D3D12 choices, GPU detection | QRhi on Vulkan or OpenGL | Small to medium |
| Title bar tint, system info, sounds | DWM, `PlaySoundW`, DXGI | Leave out or use Qt | Small |
| FreeDV (codec2) | A MinGW-built DLL, as MSVC cannot build it | Should build directly with GCC | Small |
| RADE | Native source (`radae_c`) | Should build with GCC; not tried | Small |
| Speech (sherpa-onnx) | Windows binaries | Linux x64 builds are published | Small |
| Build | MSVC flags, DLL copy steps, vendored Windows FFTW | GCC 13+ or Clang, system / vcpkg libraries | Medium |
| Installer | Windows installer | AppImage, Flatpak or .deb | Medium |

Qt, SQLite, Asio (networking), RtMidi, Qt serial port, Qt WebSockets, Catch2, whisper.cpp and llama.cpp are cross-platform
libraries. Whether T1 builds against them on Linux has not been tried.

## The DSP engine
- Upstream TAPR WDSP is described as Windows only. T1's copy uses about 1,000 calls to enter / leave Windows locks, plus threads,
  semaphores, events and interlocked operations.
- A downstream project (OK1BR/sdr-for-linux, issue 22) reports that piHPSDR's own `wdsp/` folder moved to 2.11 on 16 October and
  that its NNR model sources are about 57 MB of C. I have NOT checked piHPSDR's code myself.
- T1 has local additions to WDSP (for example `SetTXAFMEmphRun`). They would need carrying over. `jimahlstrom/wdsp` is another
  Linux port; its version is not stated.
- The proof that the port is right: T1's WDSP tests measure real audio and transmit I/Q, so they should pass on Linux too.

## The biggest risk specific to T1: window placement
Wayland, the default desktop display system on many current Linux systems, does not let a program choose where its top-level windows
go. T1 depends on that: the main bar at the bottom of the screen, floating receivers, HUDs, and remembered positions.
The practical answer is to run T1 under X11 / XWayland (`QT_QPA_PLATFORM=xcb`). See-through, click-through and always-on-top HUDs
would need testing on each desktop.

## Suggested stages
1. **Prove the engine** (no radio needed): build WDSP and the engine libraries with GCC and run the core tests. WSL2 on this PC
   would do. This answers most of the doubt for the least work.
2. **Receive**: the app opens, finds the radio, shows the spectrum, plays audio. Needs a real Linux PC; I would not rely on WSL2
   for radio discovery or low-delay audio.
3. **Transmit**: microphone, PTT, CW, VOX, safety timers, PureSignal. All on a dummy load, with every safety rule retested.
4. **Station extras**: digital modes with virtual audio, CAT / TCI, serial devices, MIDI, rotator.
5. **Media and packaging**: recording, streaming, camera, installer.

Keep one source tree with platform files behind a common interface, so the Windows app keeps building and does not drift.

## Alternatives, if the aim is only to use the radio on Linux
deskHPSDR, piHPSDR, LinHPSDR and Quisk already run on Linux and are reported to work with the Hermes-Lite 2 (mostly from user
forum posts). They do not have T1's features.

## Not looked into
Hardware needed, time in days or weeks, Raspberry Pi / ARM speed, macOS, and licence checks for each library as packaged for
Linux (WDSP is GPL).

## Sources
- https://github.com/OK1BR/sdr-for-linux/issues/22
- https://github.com/jimahlstrom/wdsp
- https://github.com/TAPR/OpenHPSDR-wdsp
- https://github.com/g0orx/wdsp
- https://github.com/dl1bz/deskhpsdr
- https://invent.kde.org/plasma/plasma-workspace/-/merge_requests/1879
- https://bugs.kde.org/show_bug.cgi?id=498027
- https://bugreports-test.qt.io/browse/QTBUG-110119
- https://github.com/k2-fsa/sherpa-onnx/releases
- https://groups.google.com/g/hermes-lite/c/LBaCCgdc7vk
