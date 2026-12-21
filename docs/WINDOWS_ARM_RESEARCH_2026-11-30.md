# Windows on ARM: research (30 November)

Research only. Nothing was built or run for ARM, and no ARM PC was used. "PC ARM" is taken to mean Windows 11 on Arm
(Snapdragon PCs). Linux on ARM (for example Raspberry Pi) is a different job: the Linux research plus the ARM items below.

## Verdict
Much easier than Linux. T1's Windows code (sound, video, windows, DPAPI) can stay.
1. **Try the x64 app under Windows' emulation (Prism) first.** No porting. Reports say Prism also emulates AVX / AVX2 on
   Windows 11 24H2 and later. Whether T1's audio, spectrum and PureSignal keep up under emulation is NOT known.
2. **A native ARM64 build** looks like a medium job, mostly bundled libraries and two source files.

## What needs changing for a native build

| Item | Now | For ARM64 | Size |
|---|---|---|---|
| `src/hl2/stream/convert.cpp`, `src/hl2/rx888/ddc.cpp` | include x86 SSE2 (`emmintrin.h`) with no guard | NEON, plain C++, or the sse2neon header | Small to medium |
| FFTW | vendored x64 binaries (`third_party/fftw/win64`) | vcpkg FFTW (WDSP's CMake already prefers it) | Small |
| FreeDV (codec2) | MinGW-built x64 DLL | an ARM64 build with an ARM64 MinGW / llvm-mingw tool chain | Medium: the least certain item |
| RADE V1 prebuilt | x64 | use the native `radae_c` source where possible | Small to medium, not tried |
| sherpa-onnx (speech) | x64 binaries | ARM64 builds are reported (docs, NuGet); the exact download was not confirmed | Small |
| OpenSSL DLL names | `libssl-3-x64.dll` written into CMake | name by architecture | Small |
| Qt | x64 | Qt 6.12 lists ARM64 with MSVC 2022 | Small, but see WebEngine |
| Qt WebEngine / WebView | used where built in (for example maps) | **listed as missing on Windows on ARM**. The build already has a switch to leave out the live map (`HL2_ENABLE_LIVE_MAP=OFF`); not tried | Small to check |
| whisper.cpp, llama.cpp (Vulkan) | x64 | vcpkg ARM64 builds and the PC's Vulkan driver: not checked | Unknown |
| Opus, RNNoise, r8brain, libebur128, WebRTC AGC, WDSP | contain or mention x86 code | probably have ordinary or ARM paths; only a compile will tell. T1 already turns Opus intrinsics off | Unknown |
| Other vcpkg libraries (PortAudio, RtMidi, SQLite, Asio) | x64-windows | arm64-windows: not checked | Unknown |
| Installer | x64 | an ARM64 installer | Small |

Not a full list: it comes from searching for x86 headers, "x64" in the build files and bundled binaries. A first ARM64 compile
would find the rest. ARM64 can be cross-compiled on this PC with Visual Studio's ARM64 tools, but testing needs a real ARM PC.

## Outside T1
- **The radio:** the Hermes-Lite 2 uses the network, so it needs no radio driver. RX888 is USB and would need a working ARM64
  USB driver (not checked).
- **ASIO:** reports say x64 ASIO drivers do not work on ARM; the interface maker needs an ARM64 driver. Focusrite, RME and Audient
  are reported to have them; check the exact model (T1 users with a MOTU: check MOTU). ASIO4ALL 2.22 is reported to add ARM64.
  WASAPI does not need any of this.
- **Virtual audio cable:** VB-Audio lists an ARM64 VB-CABLE driver.
- **Serial adapters, MIDI devices, rotator and amplifier interfaces:** each needs an ARM64 driver if Windows has none built in.

## Suggested order
1. Run the current x64 build on an ARM PC: receive first, then transmit into a dummy load. Note CPU use and audio drop-outs.
2. Only if that is not good enough: cross-compile the DSP and engine libraries and run the core tests on the ARM PC.
3. Then the app, FreeDV / speech extras, and the installer. Keep one source tree for x64 and ARM64.

## Sources
- https://doc.qt.io/qt-6/windows.html
- https://www.neowin.net/news/prism-update-unlocks-avx-avx2-support-for-windows-on-arm/
- https://www.sweetwater.com/sweetcare/articles/windows-on-arm-compatibility-guide/
- https://asio4all.org/version-2-22/
- https://devblogs.microsoft.com/windows-music-dev/making-music-on-windows/
- https://vb-audio.com/Cable/
- https://k2-fsa.github.io/sherpa/onnx/install/windows/download-pre-compiled.html
- https://www.nuget.org/packages/org.k2fsa.sherpa.onnx.runtime.win-arm64/
