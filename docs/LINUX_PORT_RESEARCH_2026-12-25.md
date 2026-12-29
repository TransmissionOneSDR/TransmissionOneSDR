# Linux port: research update (25 December)

Research only. Nothing was changed for Linux, and nothing was built or run on Linux. Read with `LINUX_PORT_RESEARCH_2026-11-30.md`,
which still holds except where this says otherwise.

## Verdict (unchanged)
Feasible, but a large job rather than a recompile. Audio, media / streaming, window placement and the build are the main work.

## What changed since 30 November
- About 236,000 lines of our own C / C++ now (app 142,000; engine 37,000; headers 18,000; tests 38,000). It was 197,000.
- 33 source and header files include Windows headers, plus `usb_helpers/server.cpp` (it was 27, possibly counted differently).
- New since then: SDRplay / RTL-SDR / RX-888 helpers, DAB, digital voice, aircraft / ship / message / sensor decoders.

## The new receivers on Linux
| Part | On Linux | Work |
|---|---|---|
| SDRplay | SDRplay publishes a Linux API 3.15 installer (x64, ARM32, ARM64); they say they test on Ubuntu LTS only | Small: rebuild the helper |
| Helper programs | Started with `CreateProcessW` and `CreatePipe` (`src/hl2/helper/client.cpp`) | Small: rewrite that part for POSIX or QProcess |
| RTL-SDR / RX-888 | librtlsdr and libusb are the usual Linux routes | Small to medium |
| DAB, digital voice, decoders | Mostly ported from programs that already run on Linux (dab-cmdline, DSD, dumpvdl2, rtl_433) | Probably small; not tried |

## Other points checked
- **WDSP 2.11:** a downstream project reports that piHPSDR has carried 2.11 since 16 October (project reports, not checked in the code).
  That may give a ready Linux base for our engine. Our own additions would need carrying over.
- **Window placement on Wayland:** wayland-protocols 1.48 added session management, which lets a desktop restore a program's windows,
  and an experimental "zones" protocol. Qt and desktop support was not confirmed. This is restoring, not free placement, so running
  under X11 / XWayland (`QT_QPA_PLATFORM=xcb`) is still the practical plan.

## Recommended first step
Stage 1 from 30 November: build WDSP and the engine libraries with GCC on WSL2 on this PC and run the core tests. No radio needed,
and it answers most of the doubt. Receive, transmit and audio need a real Linux PC.

## Not known
Time needed, Raspberry Pi speed, licence checks for Linux packaging.

## Sources
- https://sdrplay.com/API/
- https://github.com/OK1BR/sdr-for-linux/issues/22
- https://www.phoronix.com/news/Wayland-Protocols-1.48
- https://discuss.kde.org/t/session-management-with-qt/47876
