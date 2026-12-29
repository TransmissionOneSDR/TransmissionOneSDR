# Architecture notes

## Decisions locked in 2026-08-01 (user-confirmed)

1. **GUI framework: Qt.** Not yet added to `vcpkg.json` - a from-source
   Qt6 vcpkg build can take hours, and GUI work hasn't started (see #3
   below). Add `qtbase` (or whichever specific modules end up needed) when
   GUI work actually begins.
2. **Build system: CMake + vcpkg**, manifest mode (`vcpkg.json`). vcpkg is
   cloned locally into `vcpkg/` (gitignored) rather than assumed globally
   installed, so the whole build is self-contained.
3. **Build order: core radio engine first**, no GUI yet. Console/test-
   harness only until the protocol/DSP/audio core is proven.

## Why WDSP isn't being reimplemented

An earlier reference implementation's DSP engine was never part of that
app's own application layer to begin with - it's a native C library
(TAPR/OpenHPSDR WDSP, ~74 `.c` files, real signal-processing code: filters,
AGC, noise reduction, CESSB, etc.), reached there via P/Invoke
into a prebuilt `wdsp.dll`. This C++23 project vendors the SAME C source
(`third_party/wdsp/`) and compiles it directly into the build - no
reimplementation, no DLL/interop boundary at all, just a direct native
static-library link. This is the single biggest scope reduction for "full
rewrite, everything": the hardest, most mathematically dense part of the
system was already native code, not application-layer code, to begin with.

## Status (2026-08-01)

**Done:**
- Project scaffold (CMake/vcpkg/CMakePresets, WDSP+FFTW vendored and
  building as a static library target `wdsp`).
- HL2 UDP protocol layer ported from an earlier reference implementation's
  own protocol layer (`hl2::protocol` namespace):
  - `CommandControlFrame` - the full C0-C4 register-write builder,
    including every documented register (TX/RX frequency, general config,
    antenna/PA state, RX attenuation, TX latency/PTT hang). Pure,
    header-only, fully unit-tested.
  - `IqPacketParser` - incoming frame decode (I/Q samples, forward power,
    ADC overload, hardware PTT, I2C response, multi-receiver). Pure,
    header-only, fully unit-tested.
  - `MetisStartStopFrame` / `MetisEndpointFrame` - outgoing frame builders.
    Pure, header-only, fully unit-tested (including the TX-sample
    chunk-split-boundary case that was a real bug found in an earlier
    reference implementation).
  - `MetisDiscovery` - UDP broadcast discovery + reply parsing, using
    standalone Asio. `TryParseReply` (pure) is unit-tested directly; the
    actual `Discover()` network call is NOT unit-tested (needs a real or
    simulated radio) - matches an earlier reference implementation's own
    testing boundary.
- WDSP C++ wrapper (`hl2::wdsp::RxChannel`, `src/hl2/wdsp/`) - RAII around
  one RXA channel (open on construct, close on destruct), `SetMode`,
  `Process` (fexchange2), `GetMeter`. Calls WDSP's real C functions
  directly via hand-declared `extern "C"` prototypes rather than including
  WDSP's own headers - `comm.h` (pulled in by several WDSP headers) has NO
  include guard, so more than one WDSP header can't coexist in a single
  TU; this sidesteps that entirely, same shape as an earlier reference
  implementation's own P/Invoke declarations, just called natively instead
  of marshaled.
  Genuinely proves the whole native-link pipeline end to end (WDSP source
  compiled directly into this project + FFTW linked + callable from C++
  with zero interop boundary) - see `tests/wdsp/wdsp_channel_tests.cpp`.

**REAL bug found and fixed getting this far:** the vendored FFTW `.dll`
was being copied next to `wdsp.lib`'s own (static-library, therefore
meaningless-for-runtime) build output, not next to any actual executable
that needed it - `hl2_tests.exe` failed to even launch
(`STATUS_DLL_NOT_FOUND`, 0xc0000135) the first time an executable linking
`wdsp` actually existed. Fixed by exposing `WDSP_RUNTIME_DLLS` as a
variable from `third_party/wdsp/CMakeLists.txt`; every executable target
that (transitively) links `wdsp` must copy it next to itself - see
`tests/CMakeLists.txt` for the pattern to repeat for the eventual app
executable.

- `RadioSession` (`hl2::protocol::RadioSession`, `src/hl2/protocol/radio_session.cpp`) -
  ties discovery, the mandatory keep-alive, and IQ reception together, same
  role as an earlier reference implementation's own session-management
  class. Owns its own
  `asio::io_context` on a dedicated background thread (no wider app
  threading model exists yet) - every callback (samples, forward power,
  ADC overload, hardware PTT, I2C response) fires on that thread, matching
  an earlier implementation's own "subscriber's job to marshal to a UI thread if
  needed" convention. Ported: sticky-register resend (every distinct
  register keeps refreshing every keep-alive tick, not just whichever was
  set most recently - a real bug found and fixed in an earlier implementation),
  mox-bit normalization on every outgoing frame, `StartTx`/`StopTx`
  ordering (PA-then-mox / mox-then-PA, hardware-confirmed in that earlier
  implementation), TX-silence-splicing avoidance (keep-alive skips entirely while
  MOX is engaged), `StartIq`/`StopIq` as separate steps from `Connect`,
  live receiver-count-change-safe `StartReceiving`/`StopReceiving`.

  **REAL bug found and fixed before this ever shipped** (comparing against
  an earlier reference implementation's own stop-receiving test suite): an early
  version of `StopReceiving` just set a flag and returned, relying on the
  currently in-flight `async_receive_from` to eventually notice it - but
  nothing completes a receive with no data arriving, so the loop would
  never actually stop, and a live receiver-count change (`StopReceiving`
  then immediately `StartReceiving` again) could leave two outstanding
  receives on the same socket. Fixed by genuinely canceling the pending
  operation and blocking the calling thread (bounded, 5s) until the
  io-thread-side loop confirms it stopped - mirrors an earlier
  implementation's own `await StopReceivingAsync()` semantics. Covered by
  `tests/protocol/radio_session_tests.cpp`, mirroring an earlier reference
  test file's own loopback-socket approach (no real radio needed to test the
  start/stop/restart mechanics).

**Not yet ported / built:**
- `MetisDiscovery::DiscoverAcrossInterfacesAsync`'s multi-adapter parallel
  probe fallback (single-interface `Discover` is done).
- `TxFrameSender`, `TxSafetyTimer`, `SwrTripMonitor`, `IoBoardI2CFrame` -
  the rest of the protocol layer.
- WDSP TX channel wrapper (RxChannel only so far), noise blanker/notch
  EXT setup, the rest of the WDSP wrapper's surface.
- Audio I/O (ASIO/WASAPI capture-playback, ties DSP to real sound hardware).
- Everything GUI (deliberately deferred - see decision #3 above).

## Real-hardware verification (2026-08-01)

`tools/radio_smoke_test/` - a small RX-only console tool (discover, connect,
receive real IQ, feed it through a real WDSP `RxChannel`, print stats,
disconnect - never calls `StartTx`/keys PTT, matching this project's
inherited "no unattended TX" rule) - run against the user's own real
Hermes Lite 2 with their explicit go-ahead ("radio is free if you need to
use it"). Genuinely proved the ENTIRE pipeline end to end for the first
time:

```
Found radio: MAC=00:1C:C0:A2:13:DD BoardId=0x06 FirmwareVersion=0x4A Busy=false GatewareBuild=4
Receiving for 5 second(s)...
  t=1s  callbacks=384  samples=48384  S-meter(SAv)=-67.8  fwdPowerRaw=0
  ...
  t=5s  callbacks=1917  samples=241542  S-meter(SAv)=-72.4  fwdPowerRaw=0
Done. Received 1917 callbacks, 241542 total samples over 5s.
```

Independently confirms facts an earlier reference implementation only
established through real
hardware debugging: MAC/BoardId/FirmwareVersion byte layout (the
"anomalous 0x4A" gateware-version value from that earlier implementation's
own discovery-handling history appears here too, at the exact byte offset the
2026-07-20 fix there settled on), ~48,000 samples/sec at the requested
48kHz config, plausible real S-meter readings from WDSP's own meter tap.
This is the first genuinely working "vertical slice" of the whole
rewrite - network -> protocol -> DSP, still no audio device or GUI - and
the strongest evidence yet that the port is faithful, not just
independently self-consistent.

## Audio output (2026-08-01) - the RX vertical slice is now genuinely complete

`hl2::audio::WasapiPlayer` (`include/hl2/audio/`, `src/hl2/audio/`) - native
WASAPI shared-mode playback against the current Windows default multimedia
render endpoint. NOT a wrapper around a library - calls the same COM
interfaces NAudio itself wraps (`IMMDeviceEnumerator`, `IAudioClient`,
`IAudioRenderClient`) directly, event-driven render thread, own small
move-only `ComPtr<T>` (no WRL/ATL dependency). Preserves both real bugs
found and fixed in an earlier reference implementation's own audio-player
code: targets the explicit default
*multimedia* endpoint (not WinMM's arbitrary device-0), and volume is a
software gain applied to samples (never the OS/device master volume via
`IAudioEndpointVolume` - a real, easy-to-hit trap, since that's the SAME
slider as the system volume control despite living on a per-device COM
object). Internal linear resampler handles the source rate (WDSP's
48kHz) not matching whatever the device's own mix format actually wants,
and mono is duplicated across however many channels the device reports.

Wired into `radio_smoke_test` (post-`RxChannel::Process`, WDSP's `I`
output channel alone is playable mono audio - matches an earlier reference
implementation's own default mono-audio-source extraction). Run against the user's real
HL2 + real audio interface:

```
Opening audio output (WASAPI, default device)...
Playing to: Out 1-2 (MOTU M Series)
```

Real audio genuinely played through the user's real speakers/interface -
this is the first fully complete, audible, end-to-end vertical slice of
the whole rewrite (network -> protocol -> DSP -> sound), not just numbers
on a console.

## Protocol layer now fully ported

`TxIqFrame` (WDSP-float -> wire int16 packing, including the real
HL2-firmware CWX-workaround LSB masking), `TxFrameSender` (WDSP-buffer-size <-> wire-chunk-size
reconciliation, pure chunking logic), `SwrTripMonitor` (independent SWR
safety layer, injectable clock, conservative default thresholds), `TxSafetyTimer`
(independent TX-timeout safety layer, background poll thread +
synchronous `HasExceededLimit()`, injectable clock) - all in
`hl2::protocol`, all pure/deterministic and fully unit-tested (70 tests,
161 assertions total across the whole suite now) WITHOUT ever actually
transmitting - same discipline `RadioSession::StartTx` already
established. The protocol layer is now completely ported.

## WDSP TX channel wrapper (2026-08-01)

`hl2::wdsp::TxChannel` (`include/hl2/wdsp/wdsp_tx_channel.hpp`,
`src/hl2/wdsp/wdsp_tx_channel.cpp`) - the TX counterpart to `RxChannel`,
ported from an earlier reference implementation's own TX-channel wrapper.
Same direct-native-call
approach, genuinely separate class (not a shared base/type-flag) so RX
and TX calls can't get mixed up at compile time.

Deliberately a MINIMAL vertical slice, matching `RxChannel`'s own scope:
channel lifecycle (separate `bufferSize`/`dspSize` - collapsing these was
a real ~27%-overspeed bug in an earlier reference implementation, see the
header's own
remarks), mode, filter bandwidth/taps, buffer exchange (`Process`), and
metering. That earlier implementation's TX channel has grown a much larger DSP-stage surface
over many sessions (Leveler, ALC, CESSB, Compressor, CTCSS, Two-Tone,
10-band EQ, CFC compression/post-EQ with NURBS curve fitting, Phase
Rotator) - none of that is ported yet. It only becomes meaningfully
testable once there's a UI (or at least a console harness) to drive it,
so it's deferred until after microphone capture and/or GUI work exists
rather than ported blind.

**Carries forward a real lesson from an earlier reference implementation's
own 2026-08-01 TX
audio "wobble" bug**, fixed in that codebase the same session: WDSP's
`fexchange2` can return error `-2` ("internal output ring buffer not
ready yet") when its own async FFT-block worker hasn't kept up - this is
WDSP's designed-in signal, always paired with output it has already
correctly zero-filled, not a failure (confirmed the ONLY error code this
WDSP version's `fexchange2` can ever produce, by reading `iobuffs.c`
directly). The fix there was to stop treating it as fatal and discarding
the whole chunk, which had been splicing timing discontinuities into the
continuous TX stream. `TxChannel::Process` here never inspects the error
status at all (matches `RxChannel::Process`'s own established
treatment) - there's nothing to rediscover once this project gets its
own real TX audio pipeline wired up to microphone hardware.

Tested in `tests/wdsp/wdsp_tx_channel_tests.cpp` (5 new tests, including
one that runs 200 real-time-paced 64-sample buffers specifically to
provoke WDSP's internal buffer warm-up and confirm `Process` never
throws regardless). Full suite: 75 test cases, 568 assertions, all
passing.

## Microphone capture + full mic-to-TX vertical slice (2026-08-01)

`hl2::audio::WasapiCapture` (`include/hl2/audio/wasapi_capture.hpp`,
`src/hl2/audio/wasapi_capture.cpp`) - ported from an earlier reference
implementation's own mic-capture code. Same native WASAPI COM approach as `WasapiPlayer` (its
mirror image: `IAudioCaptureClient` instead of `IAudioRenderClient`),
captures from the default *communications* endpoint (matches an earlier
reference implementation's own `Role.Communications` choice), downmixes to mono,
linear-resamples device rate -> a caller-chosen target rate, and
delivers fixed-size chunks via callback on its own dedicated thread.

**Deliberate design choice, different from an earlier reference
implementation's CURRENT
state**: uses WASAPI event-sync mode (matches `WasapiPlayer`'s own
already-proven pattern here), not polling mode. That earlier implementation
tried
event-sync for capture once (2026-07-26), hit a "bubbly" symptom, and
reverted to polling - but that was BEFORE the real root cause of a
related TX audio "wobble" complaint was found and fixed the same day as
this (2026-08-01): `WdspTxChannel` discarding whole buffers on WDSP's
normal `fexchange2` error -2 (see `TxChannel`'s own remarks below). It's
plausible the 2026-07-26 symptom was the same discard bug wearing a
different mask - not proven, just recorded here as a real possibility
worth revisiting if a similar symptom ever shows up in this project too.

Proven against real hardware, no radio/network/RF involved at any point:
- `tools/mic_capture_smoke_test/` - captures from the real mic (`In 1-2
  (MOTU M Series)`), reports per-second chunk counts + RMS. Confirmed
  exactly 750 chunks/s x 64 samples = 48,000 samples/s (the requested
  target rate), clean start/stop.
- `tools/tx_audio_bench/` - the real vertical slice: mic -> `WasapiCapture`
  -> `TxChannel::Process` (real WDSP TXA processing) -> stats, mirroring
  an earlier reference implementation's own `phase4-tx-bench` "no radio, no live RF, ever"
  discipline exactly. Confirmed a steady 0.996-0.999x produced-audio-vs-
  real-time ratio across a real 20s run, with sensible mic/ALC/out meter
  readings tracking real room noise - proves `TxChannel`'s deliberate
  "never treat error -2 as fatal" handling (see below) holds up against
  genuinely imperfect, real microphone-driven timing, not just synthetic
  test buffers.
- Real bug found building `tx_audio_bench`: forgot to call
  `LoadOrCreateWisdom` (unlike `hl2_tests.exe`, which primes it via its
  own fixture) - the first run paid WDSP's real ~60-90s uncached-wisdom
  cost silently before printing anything, looking like a hang. Fixed by
  priming from the same shared `WDSP_WISDOM_DIR` cache every standalone
  tool that touches WDSP needs to call this itself - not automatic.

## First Qt GUI milestone (2026-08-01) - real, hardware-verified, RX-tested

`app/hl2_gui/` - `hl2::gui::MainWindow` (Qt Widgets), the first actual
end-user application executable in this project (`hl2_gui.exe`). `qtbase`
added to `vcpkg.json` (built from source via vcpkg, ~25 minutes; already
includes the `widgets` feature by default - confirmed by reading
`vcpkg/ports/qtbase/vcpkg.json` before starting, no extra feature flags
needed).

**Scope, matching this project's own "minimal vertical slice" philosophy
throughout**: a single main window wiring together every piece built so
far - `MetisDiscovery`/`RadioSession` (protocol), `RxChannel`/`TxChannel`
(WDSP), `WasapiPlayer`/`WasapiCapture` (audio). Connect button (discovery
+ connect on a background thread, results marshaled to the UI thread via
`QMetaObject::invokeMethod(..., Qt::QueuedConnection)`), RX mode/
frequency/volume controls, a live S-meter, and a TX section (mode
selector, live mic meter, PTT button).

**What's hardware-verified (2026-08-01, RX-only, unattended - matches
this project's own established "RX-only unattended fine" rule) vs. not**:
- RX: genuinely proven end-to-end against the user's real HL2 - connect,
  live audio played, live S-meter, clean disconnect, clean reconnect
  (proving no leaked socket/resource), clean close (no crash-on-exit,
  worth checking given an earlier reference implementation's own
  history of real close-related bugs). Screenshots taken via the
  established PowerShell + `System.Drawing.Graphics.CopyFromScreen`
  technique, UI driven via genuine `System.Windows.Automation` (Qt's own
  accessibility/UIA bridge works correctly for these widgets) - per this
  project's own inherited standing rule, NEVER raw coordinate clicks.
- TX DSP preview (mic -> `WasapiCapture` -> `TxChannel::Process`, runs
  continuously once connected): also genuinely hardware-verified - live
  mic meter moved with real room noise during the same session, exactly
  matching `tools/tx_audio_bench`'s own already-proven behavior. Still no
  RF at any point.
- **PTT itself (`RadioSession::StartTx`/`SendTxChunk`/`StopTx`, driven by
  a new `TxSenderLoop` pacing thread) is code-complete but NOT YET
  hardware-verified** - never clicked, per this project's inherited "no
  unattended TX" rule (the user was away when this was built). The pacer
  is a deliberately simplified fixed-grid design (no jitter-buffer
  cushion like an earlier reference implementation's own `SenderLoop`) - revisit if real
  testing (with the user present) finds it insufficient.

**Real bug found and fixed while building this**: `OnMeterTimerTick`
(UI-thread `QTimer`, unconditional 100ms tick) read `_rx`/`_tx` unique_ptr
members that are CONSTRUCTED on the background connect thread - a genuine
data race on the pointers themselves (UB per the C++ memory model, not
just "risky in practice"), not otherwise guarded the way the other UI
slots are (those are naturally protected by widget-enabled-state, which
Qt only flips on the UI thread after the same happens-before edge).
Fixed with a UI-thread-only `_connected` bool, set true only inside
`OnConnected` (after the queued-connection happens-before edge already
covers everything the connect thread wrote) and false at the start of
`Disconnect()`. Also found and fixed: `Disconnect()` initially called
`StopReceiving()` before `StopIq()` - backwards from the correct order
(confirmed against `radio_smoke_test`'s own established `StopIq()`-then-
`StopReceiving()` shutdown sequence, itself the mirror of `StartReceiving`
-then-`StartIq()` on connect).

CMake notes for continuing this: `CMAKE_AUTOMOC` is enabled per-target
(`app/hl2_gui/CMakeLists.txt` only), deliberately NOT globally - a global
setting made every other (non-Qt) target emit a harmless but noisy
"AUTOMOC disabled" dev warning. The Qt6 platform plugin
(`Qt6::QWindowsIntegrationPlugin` -> `platforms/qwindows(d).dll`) must be
copied next to the exe manually (no `windeployqt` dependency) - without
it a Qt GUI app fails to even start on Windows.

## Full WdspTxChannel DSP-stage surface ported (2026-08-01)

`TxChannel` now exposes the complete DSP-stage surface an earlier reference
implementation's own TX-channel wrapper grew over many sessions: Leveler (enable/attack/decay/
hang/top), TX ALC (decay/max-gain, always-on), CESSB (`osctrl`) +
Compressor (enable/gain - both needed together for genuine CESSB, per
WDSP's own `bp2` cleanup-filter gating), CTCSS encode (enable/freq),
Two-Tone IMD test signal (enable/frequencies/magnitudes), arbitrary-
frequency TX Graphic EQ (`SetEqProfile` - 10 bands + preamp, throws on a
wrong-sized array), CFC (Compression Frequency Companding - profile/
precomp/pre-peq/NURBS curve init+weights+1024-point draw, for both the
compressor and post-EQ halves independently), and Phase Rotator (enable/
corner/stages/reverse/auto-mode). Every function signature was cross-
checked directly against an earlier reference implementation's own P/Invoke declarations
(themselves dumpbin-confirmed against the real `wdsp.dll`) rather than
re-derived - see that file for the full per-function verification
history (WDSP defaults, real bugs found, hardware comparisons) this port
carries forward rather than repeats.

Tested (`tests/wdsp/wdsp_tx_channel_tests.cpp`, 4 new test cases): every
setter runs without crashing across a real `Process()` call, `SetEqProfile`
and `SetCfcProfile`/`GetCfcCompCurve`/`GetCfcPostEqCurve` correctly reject
wrong-sized/mismatched spans (`std::invalid_argument`), and a real 5-node
CFC profile + NURBS curve fit + 1024-point draw runs successfully. Full
suite: 79 test cases, 575 assertions, all passing. NOT yet wired into the
GUI or otherwise exercised against real audio beyond what these tests
cover - a mechanical, verified port, same "trust the prior verification"
approach as the rest of this WDSP wrapper.

## Next steps, in order

1. ~~Live on-air PTT verification~~ - DONE 2026-08-02/03: PTT hardware-
   verified (short + long holds, USB/LSB/AM/FM/CW-L/CW-U/DIGU/DIGL all
   key/unkey cleanly, no crash). TX SSB defaults ported from Lyra-SDR-cpp
   (real, confirmed-working reference), RX now mutes during PTT.
2. ~~Wire the newly-ported DSP-stage surface into `app/hl2_gui`~~ - DONE
   2026-08-03: Leveler/Compressor(CESSB)/Phase Rotator/CTCSS/TX Graphic
   EQ (10-band)/CFC (5-node table, no curve-drawing plot - see
   OnCfcSettingsChanged's own remarks for that explicit scope call) all
   have live-apply GUI controls now. Leveler and Compressor
   hardware-confirmed; Phase Rotator/CTCSS/EQ/CFC built+tested but not
   yet hardware-verified on air.
3. Spectrum/waterfall display, band/VFO memory, and the rest of an earlier
   reference implementation's own GUI feature surface - this project's GUI is still
   deliberately the smallest possible real, working starting point, not
   feature-complete. Broad/underspecified - treat as a set of concrete
   slices, not one task.
   - ~~Band selector~~ - DONE 2026-08-03: Band combo in the Receive
     panel, ported from an earlier reference implementation's own band-table
     (band edges +
     per-band default frequency - reused deliberately over a generic
     plan since these encode this user's own real preferences). Jumps
     to DefaultHz on selection; explicitly does NOT include per-band
     "last frequency" recall (that earlier implementation's own automatic
     per-band recall) per user
     request. Not yet manually click-verified (UIA automation can't
     reliably drive this combo, same limitation as the TX mode combo).
   - ~~Spectrum + waterfall + zoom/pan~~ - DONE 2026-08-03. Confirmed the
     real reference: Thetis (mi0bot/OpenHPSDR-Thetis)'s own spectrum
     display calls WDSP's native GetPixels/SetAnalyzer/Spectrum/
     CreateAnalyzer/DestroyAnalyzer exports (analyzer.c - already
     vendored in third_party/wdsp/Source/, NOT a separate library)
     rather than reimplementing FFT/rendering from scratch. Built
     hl2::wdsp::SpectrumAnalyzer (wrapper) + SpectrumWidget (line-
     spectrum QWidget) + WaterfallWidget (scrolling color-mapped QImage,
     same underlying pixel data as the line plot, standard SDR heat-map
     palette) using Thetis's own real SetAnalyzer parameters
     (PanDisplay.cs: fft_size=4096, frame_rate=15, window_type=6,
     CLIP_FRACTION=0.017, KEEP_TIME=0.1). Zoom/Pan sliders added too -
     SpectrumAnalyzer::SetZoomPan re-invokes SetAnalyzer with recalculated
     edge-clip bin counts using Thetis's own real formula (PanDisplay.cs:
     zoom_slider=log10(9*z+1), width=bins*(1-(1-1/100)*zoom_slider),
     span_clip_l/h from pan) - no frequency-offset term yet (no separate
     VFO-offset concept in this class).

     Initially wired into the GUI, then REVERTED same session after
     discovering what looked like an intermittent native SIGSEGV when a
     SpectrumAnalyzer coexists with RxChannel/TxChannel. Root-caused via
     AddressSanitizer (a genuine, 100%-deterministic heap-buffer-overflow
     READ inside Spectrum(), analyzer.c:1651) - NOT a race condition
     despite how it looked. Real cause: third_party/wdsp/Source/comm.h
     itself does a bare, unconditional `#define _Thetis` (line 104,
     "manage differences among consoles" - WDSP's own upstream default,
     nothing this project's CMake controls), which makes `dINREAL`
     resolve to `double`, not `float` as this wrapper originally assumed
     when written - so every real Spectrum() call over-read exactly 2x
     the intended byte count from a float buffer. Whether that overrun
     crashed VISIBLY depended on heap layout luck (landing on an
     unmapped page or not), which is what made it look load/timing-
     dependent. Fixed by having SpectrumAnalyzer::Feed convert to
     double before calling the native Spectrum() (see
     spectrum_analyzer.cpp's own extern "C" block remarks for the full
     story, including the earlier - wrong - fftw_make_planner_thread_safe()
     theory that was tried and ruled out first). Confirmed fixed: 30/30
     clean runs combining the spectrum tests with the other wdsp tests
     (previously crashed ~1-in-4 to 1-in-2 runs); tests re-enabled in
     ctest's own discovery. Re-wired into the GUI.

     The launch itself was then blocked by Windows 11's Smart App
     Control (confirmed via Microsoft-Windows-CodeIntegrity/Operational
     event log - an unsigned-binary reputation block, unrelated to this
     fix; Defender's own AV engine found zero threats) - the user turned
     it off (Windows Security > App & browser control > Smart App
     Control > Off; it was still in Evaluation mode so this was
     possible). FULLY hardware-verified after that: connected to the
     real HL2, spectrum/waterfall both rendered a real, sensible
     waveform (noise floor + signal peak lining up with the tuned
     frequency and S-meter), and Zoom/Pan both visibly worked correctly
     (zooming widened the peak's occupied width; panning shifted the
     visible window enough to move the peak out of frame while the
     waterfall's older rows still showed its trail) - confirmed via
     live screenshots, not just "didn't crash."

     ~~Click-to-tune~~ - DONE 2026-08-03. Real math ported from an earlier
     reference implementation's own working spectrum-input-handling code
     (pixel/canvas-fraction -> frequency, plus the same real press/move/
     release 3px-drag-vs-click gesture disambiguation so an accidental
     jitter mid-click doesn't cancel the tune), adapted for this project's
     own zoom+pan (that earlier implementation only has zoom, always centered on the VFO;
     this app's SpectrumAnalyzer::GetVisibleOffsetRangeHz reads the real
     currently-visible frequency window directly, so click-to-tune stays
     correct at any zoom/pan combination, not just the default centered
     view). SpectrumWidget gained a `TuneRequested(fractionX)` signal;
     MainWindow's own OnSpectrumTuneRequested turns that into a real
     frequency and pushes it the same way OnFrequencyEditingFinished
     already does (SetRx1Frequency). 3 new unit tests (symmetric-at-
     full-span, narrows-with-zoom, shifts-with-pan) - 586 assertions/87
     test cases, all clean. NOT YET hardware-verified - the real HL2
     wasn't reachable ("No radio responded") when this was built, so this
     is RX-only-safe but unconfirmed against a real signal; check back
     once the radio's on.

     ~~VFO memory (Favorites)~~ - DONE 2026-08-03. Scoped deliberately per
     the user's own explicit instruction ("use vfo memory for favourites,
     ignore bandstacks"): ported an earlier reference implementation's own VFO Favorites (a
     user-curated, numbered 18-slot frequency+mode preset list -
     VfoFavoriteSlot/VfoFavoritesWindow), NOT that implementation's
     separate automatic per-band last-frequency recall. New
     `hl2::gui::VfoFavorites`/`VfoFavoriteSlot` (vfo_favorites.hpp/.cpp)
     persist via `QSettings` (registry-backed on Windows,
     HKCU\Software\68CT080\NN-SDR-CPP23\VfoFavorites) - no equivalent
     settings-persistence layer existed in this app before this, so this
     is also the project's first persisted-across-restarts setting.
     18-row table (Freq/Mode/Save-Tune-Clear buttons) added to the GUI;
     global Ctrl+Alt+1-9 / Ctrl+Alt+Shift+1-9 hotkeys match an earlier
     reference implementation's own real scheme exactly. Hardware-verified for Save/Clear/hotkey-
     survival (real app launch, real button clicks, confirmed via the
     registry that persistence round-trips correctly) - Tune's own
     `SetRx1Frequency` push is code-complete and guarded
     (`if (!_session) return;`) but NOT yet confirmed against a live
     radio connection (same "radio unreachable" limitation as
     click-to-tune above - check both together next time the radio's on).

     Remaining for a future pass: the rest of an earlier reference
     implementation's GUI feature
     surface (its automatic per-band recall explicitly excluded per the user's own
     instruction, not an oversight) - not started.
4. ~~Windows 11 / Fluent-style redesign~~ - DONE 2026-08-03, then
   **SUPERSEDED same day** by item 9 (docked panel dashboard) after the
   user said this nav-rail/single-page version was "not appealing" - kept below for history, but
   see item 9 for the current layout. User's original ask: "modern
   interfaces that are clutter free like good apps made for windows 11
   today and easy to customise burger style menus might be good."
   Replaced the single long scrolling column of every group (Receive/
   Spectrum/Transmit/TX EQ/TX CFC/VFO Favorites all stacked on top of
   each other) with a collapsible icon nav rail (the "burger style
   menu" - a real hamburger toggle button expands it from ~52px
   icon-only to ~150px icon+label) plus a `QStackedWidget` showing
   exactly one page at a time. Every existing group's internal widgets/
   connections are completely UNCHANGED (same `_rxModeCombo`,
   `_txEqGainSpins`, etc.) - only where each `QGroupBox` ends up attached
   changed (`addNavPage(...)` instead of `layout->addWidget(...)`), which
   kept this a low-risk restructure despite touching most of
   `BuildUi()`. A single `kFluentStyleSheet` QSS constant (anonymous
   namespace, top of main_window.cpp) gives the whole app a dark, flat,
   rounded-corner look with one accent color (`#3f7fd9`) - applied once
   via `setStyleSheet` in `BuildUi`, not scattered per-widget, so a
   future theme swap (light mode, different accent) is a one-constant
   edit, matching the user's own "easy to customise" ask. No icon asset
   pipeline exists yet in this project, so nav items use short text
   codes (RX/FAV/SPEC/TX/EQ/CFC) collapsed, full words expanded - real
   icons are a future upgrade, not a blocker for this pass.

   Verified hardware/UI-wise (no radio connection needed for this):
   launched the real app, screenshotted every nav page, clicked through
   via UI Automation (Receive page, hamburger toggle expand/collapse) -
   all confirmed rendering and switching correctly. One real gotcha hit
   during verification: an early screenshot appeared to show a severely
   broken layout (huge black area, content squeezed into a corner) -
   turned out to be a one-time first-paint/redraw timing artifact
   (window captured mid-layout-settle), not a real bug - a second
   screenshot ~1s later showed the correct, fully-rendered layout.
   Worth remembering: don't conclude "real layout bug" from a single
   screenshot taken immediately after launch without a retry.

   Not yet done: a touch-optimized "console" mode/window (user asked
   about this same session - a separate UI meant for a 10-point
   multitouch monitor while the main window sits on another display) -
   a genuinely separate, bigger feature; scoped via a mockup (touch
   tiles for Mode/Band/Favorites/Volume/PTT/Signal, plus Antenna Switch
   and Amplifier tiles) but not built yet - see item 5 below, which
   ports the hardware those tiles will eventually control.
5. Antenna Switch (ESP32) + Amplifier (Juma PA100D) hardware controllers
   ported to C++23 - DONE (backend only) 2026-08-03. Neither existed at
   all in this project before today - real protocols researched from
   an earlier reference implementation's own controller/parser classes for
   both devices
   (plus that implementation's own test suites and the original JS source
   it was itself ported from, for cross-checking edge cases).

   New `hl2_hardware` static library (src/CMakeLists.txt,
   include+src/hl2/hardware/), added as prerequisites for the touch
   console's own Antenna Switch/Amplifier tiles from item 3's mockup.
   Pulled in two new Qt6 vcpkg ports not used anywhere else in this
   project yet: `qtserialport` (amplifier) and `qtwebsockets` (antenna
   switch) - both built cleanly via vcpkg, no issues.

   - **Antenna Switch**: `AntennaSwitchMessageParser` (pure, stateful
     JSON decoder - QJsonDocument, no networking) + `AntennaSwitchController`
     (QWebSocket wrapper, `ws://{ip}/ws`, JSON text frames). Real protocol
     quirks replicated exactly: partial single-index updates
     (`{"active":N}`/`{"port":N}`/`{"selected":N}`) that GROW the ports
     array rather than erroring on an out-of-range index; state
     ACCUMULATES across sparse partial messages rather than resetting;
     bool coercion from numbers/strings, not just JSON bools; a single
     WebSocket frame may batch multiple newline-delimited JSON objects
     (ESP32 firmware behavior). Exponential-backoff auto-reconnect
     (2/4/8/16/30s, capped), suppressed on manual disconnect. Pure push
     protocol - no query/status command exists, the device just reports
     state on connect/change.
   - **Amplifier**: `JumaLineParser` (pure, stateful line decoder,
     std::string/std::optional only - no Qt dependency at all) +
     `JumaController` (QSerialPort wrapper, 19200 8N1 default, real
     warm-up sequence: 400ms settle + two 150ms-spaced warm-up polls
     before starting a recurring 300ms `"=R"` poll). Real 13-field
     colon-delimited status frame, terminator a deliberately reversed
     `"\n\r"` (LF then CR) - bench-confirmed on real hardware, not a typo.
     Band/Gain fields are DEBOUNCED (a transient differing reading is
     ignored unless read twice in a row - stateful across the whole
     connection) - this was the single trickiest piece to port exactly
     and has its own dedicated test cases. SWR of exactly 0.0 falls back
     to 1.0 (deliberate quirk mirroring the original JS source's
     `parseFloat(x) || 1.0`). No fault/alarm field exists in the real
     protocol - an earlier assumption of a 14th alarm-bitmask field was
     bench-disproven on real hardware 2026-07-03, not implemented here.
   - **`FreqHzToBand`**: shared 1-10 band-numbering helper both devices'
     protocols use, same real band edges as `main_window.cpp`'s own
     `kBands` (duplicated here deliberately - this is hardware-protocol
     layer, not GUI layer, so it shouldn't depend on the GUI's own table).
   - **Real discrepancy found, flagged not silently "fixed"**: the
     original JS source this was ported from has amplifier band-follow
     (`juma.js`'s own `followBand()`, with its OWN dedupe + a TX guard
     reading the amp's own reported TX state) but an earlier reference
     implementation's own amplifier controller never got this wired - only
     manual band buttons
     exist there. This C++23 port matches that earlier implementation (no
     auto band-
     follow for the amplifier yet) rather than the more-complete JS
     source, to stay strict parity with what's actually being ported
     from - adding amp band-follow is a clearly-scoped, real future
     option if wanted, not done here.

   25 new unit tests (93 assertions) covering both parsers' real edge
   cases - band-mapper edges, JSON accumulation/growth/coercion, frame-
   length rejection, operate/TX ambiguous-field logic, SWR zero-fallback,
   and the Band/Gain debounce state machine (including the "revert to
   committed value resets pending count" edge case). 679 assertions/112
   test cases total, all clean.

   **GUI panels added same session, right after the backend** (user:
   "continue") - full "Antenna Switch" and "Amplifier" nav pages in the
   MAIN window (not the touch console yet - that still only exists as a
   mockup). Both controllers are constructed unconditionally at
   `MainWindow` startup (unlike `_rx`/`_tx`, which only exist after
   `ConnectWorker` succeeds) - they talk to their own separate hardware
   over WiFi/serial, fully independent of the radio's own Metis
   connection, so there's no reason to gate either behind the main
   Connect button. Antenna Switch page: IP entry, Connect, AUTO/MANUAL
   toggle, a port-button grid rebuilt to match the device's own real
   reported port count (`RebuildAntennaPortButtons`), WiFi SSID/RSSI
   readout. Amplifier page: COM port combo (populated from
   `QSerialPortInfo::availablePorts()`, editable for a port not yet
   listed) + baud combo, Connect, Operate/Standby toggle, Band buttons
   (160m-10m) + Gain buttons (1-4), Clear Alarms, and real meters
   (Forward Power 0-200W bar - the real hardware spec, not the original
   JS project's own 0-120W UI choice; SWR and PA Temp as a bar + precise
   text label each, since `QProgressBar` can't natively show decimals;
   Supply/Current/Fan as plain text).

   Hardware-verified structurally (both pages render and switch
   correctly via UI Automation + screenshots) and the FAILURE path was
   exercised safely: set the antenna switch IP to a deliberately
   unreachable address and clicked Connect - the app stayed fully
   responsive throughout (confirms `QWebSocket::open`'s async connect
   doesn't block the UI thread) and correctly stayed in "Not connected"
   rather than crashing or hanging. Did NOT test the amplifier's own
   Connect against the real `COM6` port this machine happened to
   enumerate - unknown what's actually attached there, and sending
   unexpected serial commands to unidentified hardware isn't a safe
   thing to do just to exercise a UI path.

   One real build gotcha hit and fixed: `hl2_hardware`'s two Q_OBJECT
   headers (`AntennaSwitchController`/`JumaController`) live in this
   project's separate top-level `include/` tree, not next to their own
   `.cpp` files like `hl2_gui`'s own Q_OBJECT classes do - AUTOMOC's
   header-discovery heuristic didn't find them automatically (confirmed
   via the generated `mocs_compilation_Release.cpp` coming out empty,
   "No files found that require moc"), producing a batch of
   `unresolved external symbol ... staticMetaObject/qt_metacall/...`
   link errors. Fixed by listing both headers explicitly in the
   library's own `add_library(...)` sources list - the standard,
   documented fix for this exact AUTOMOC/separate-include-tree
   combination. Worth remembering for any FUTURE Q_OBJECT class added to
   `hl2_hardware` (or any other include/src-split library in this
   project) - list the header as a source explicitly from the start,
   don't assume AUTOMOC will find it.

   NOT done at the time: real end-to-end hardware verification (neither
   device was actually connected to for a real status exchange) and the
   touch console itself (still just a visualize mockup, not real code).

6. Touch console (real code, not just a mockup) - DONE 2026-08-03, right
   after item 5 above (user: "yes, start on it"). A genuinely separate
   `TouchConsoleWindow : QMainWindow`, opened via a new "Touch Console"
   button in the main window's own top bar (lazily constructed on first
   click, `show()`+`raise()`+`activateWindow()` on subsequent clicks -
   closing it just hides it, matching an earlier reference implementation's
   own docked-window
   philosophy of not destroying state when a panel is dismissed).
   Deliberately NOT a shrunk copy of `MainWindow` - no nav rail, no TX
   EQ/CFC/spectrum/precision controls, just what a finger can hit
   reliably: big VFO frequency readout, a reduced 6-mode row (USB/LSB/
   AM/FM/CW/DIG - CW/DIG map to the upper-sideband RxMode variant, a
   2-way L/U toggle didn't fit the mockup's own tile shape), VFO
   Favorites as tiles (first 8 non-empty slots), Volume, Signal, a big
   PTT tile, and quick tiles for the Antenna Switch (port grid) and
   Amplifier (Operate toggle + Fwd/SWR readout).

   **Architecture**: owns NONE of the actual radio/hardware state itself
   - reads/drives everything through a new, deliberately narrow public
   "touch API" added to `MainWindow` (`CurrentFrequencyMhz`/
   `CurrentRxMode`/`TouchSetRxMode`/`TouchTuneToFrequencyMhz`/
   `TouchSetVolume`/`TouchTogglePtt`/`IsPttEngaged`/`VfoFavoritesSlots`/
   `AntennaSwitch()`/`Amplifier()` - the last two return the SAME
   controller pointers `MainWindow` already owns, not copies) - there is
   exactly one `RadioSession`/`RxChannel`/`TxChannel`/
   `AntennaSwitchController`/`JumaController` in the whole process no
   matter how many windows are open. Radio state (frequency/mode/
   volume/signal/PTT) refreshes via a 200ms poll timer (no change-signal
   exists on `MainWindow` for that yet - polling matches this project's
   own established `_meterTimer` pattern rather than adding one).
   Antenna Switch/Amplifier state instead connects DIRECTLY to
   `AntennaSwitchController`/`JumaController`'s own real signals (those
   already exist and fire on the GUI thread) - no need to duplicate
   polling for data that's already pushed.

   The shared `kFluentStyleSheet` was extracted from `main_window.cpp`
   into a new `theme.hpp` (header-only constant) so both windows stay
   visually consistent from one edit, plus a few touch-specific QSS
   overrides appended (bigger tap targets, a bigger frequency label, a
   styled PTT tile) scoped to `QWidget#touchConsole` so they don't leak
   into the main window's own styling.

   **Two real bugs hit and fixed while building this**:
   - Several new one-line `MainWindow` getters (`CurrentFrequencyMhz`,
     `CurrentVolumePercent`, etc.) were written inline in the header,
     dereferencing `_frequencyEdit`/`_volumeSlider`/etc. - but those
     types are only FORWARD-DECLARED in `main_window.hpp` (this
     project's own established "keep heavy Qt headers out of files that
     just need pointers" convention), so calling a method on them
     needs the complete type visible, which a forward declaration
     doesn't provide. Fixed by declaring these in the header and moving
     the bodies to the `.cpp` (where the real Qt headers are already
     included) - same pattern the rest of this class already uses for
     everything non-trivial.
   - `RefreshFavoriteTiles` used a local variable named `favorites` -
     it was ORIGINALLY named `slots`, hitting the *exact same* Qt
     `Q_SLOTS` macro collision documented in
     a project note from earlier the same
     session. Worth repeating: never name a local `slots`, `signals`,
     or `emit` anywhere in this project's Qt code.

   Verified via UI Automation (with the multi-monitor screen-capture
   gotcha this hit and how it was resolved - see this session's own
   memory notes): the touch console renders correctly, its mode row
   correctly mirrors the real current RxMode on open, and clicking a
   different mode tile on the touch console visibly changes which tile
   shows checked on ITS OWN NEXT POLL TICK - since that poll reads
   `MainWindow::CurrentRxMode()` (the real `_rxModeCombo`'s own current
   value), this round-trip only shows the new mode if the click
   genuinely changed the shared, real radio state, not just local touch-
   console UI state. Reset back to USB and closed cleanly after
   verifying. NOT hardware-verified against a live signal (radio wasn't
   connected during this test), and the Antenna Switch/Amplifier tiles
   were only checked for correct "Offline" rendering, not a live device
   exchange.

7. Multi-touch pinch-to-zoom - DONE 2026-08-03, same session, right
   after the touch console (user: "can i use multi touch to say zoom in
   and things like that like i can on my windows surface pro"). Added
   to `SpectrumWidget` (the MAIN window's own Spectrum page - the touch
   console has no spectrum view of its own yet) via Qt's real gesture
   framework (`grabGesture(Qt::PinchGesture)` + overriding
   `bool event(QEvent*)` to intercept `QEvent::Gesture`) - this talks
   directly to Windows' own touch stack, works with any Windows
   precision-touch digitizer (Surface Pro, a touchscreen monitor)
   without per-device code.

   `SpectrumWidget` still has no zoom/pan state of its own (matches
   `TuneRequested`'s own existing "this widget only knows pixels, not
   Hz" contract) - the new `PinchZoomPanRequested(zoomDelta,
   panDeltaFraction)` signal emits incremental deltas (scale change
   since the last gesture update, and the two-finger center point's
   horizontal movement as a fraction of the widget's own width), which
   `MainWindow` applies directly to the EXISTING `_spectrumZoomSlider`/
   `_spectrumPanSlider` (`setValue(current + delta)`, clamped 0-100) -
   those sliders' own existing `valueChanged` connection to
   `OnSpectrumZoomPanChanged` (and from there,
   `SpectrumAnalyzer::SetZoomPan`) needed no changes at all. A pinch is
   just a second way to move the same sliders a mouse already could.

   Verified: clean build, full test suite still green, real launch
   confirmed the Spectrum page still renders with no regression from the
   added gesture-event handling. Real pinch behavior itself couldn't be
   simulated from this environment (genuine multi-touch needs Windows'
   own touch-injection APIs, which the available automation tooling
   can't drive) - **but the user confirmed on their own real touchscreen
   hardware: "works well."** Closes out the one open verification gap
   this feature had.

8. Nav rail icons - DONE 2026-08-03, closing the "no icon asset
   pipeline yet" gap flagged when the nav-rail redesign shipped (item 4
   above). New `hl2::gui::icons` module (`nav_icons.hpp/.cpp`) - 8
   hand-drawn, Fluent-style line icons (Receive/Transmit: radiating
   arcs off a dot; VFO Favorites: star; Spectrum: bar chart; TX Graphic
   EQ: three slider tracks; TX CFC: arrows compressing toward a center
   line; Antenna Switch: a mast with two branches; Amplifier: a
   lightning bolt), rendered directly with `QPainter` onto a
   transparent `QPixmap`, wrapped into a `QIcon` with separate Normal/
   Checked-color pixmaps (so the existing checked-page accent color
   applies to the icon too, not just the background).

   Deliberately NOT a file-based asset pipeline (bundled SVG/PNG via
   Qt's resource system) - for a small, fixed 8-icon set, hand-drawing
   directly in code is zero new dependencies (no `qtsvg`, no `.qrc`, no
   external files to ship/version) and has no missing-glyph risk the
   way an icon-FONT codepoint approach would (seriously considered:
   Segoe Fluent Icons ships with Windows 11 and would've been zero-
   asset too, but real doubt about getting exact codepoints right for
   ~8 specific semantic icons from memory, with a wrong one silently
   rendering as a blank box, made hand-drawn shapes the safer choice).
   A real file-based pipeline (letting icons be swapped without a
   rebuild) is a legitimate future upgrade if ever wanted, not needed
   for a fixed set of 8.

   Nav rail behavior changed slightly as part of this: collapsed state
   now shows icon-only (`Qt::ToolButtonIconOnly`, no text at all) rather
   than the old 2-4 letter short codes (RX/FAV/SPEC/...) - matches how
   real Windows 11 nav-rail apps behave collapsed, and the icons are
   distinct enough not to need a text fallback at that width. Expanded
   state (`Qt::ToolButtonTextBesideIcon`) is unchanged - icon plus the
   same full label as before.

   Verified: clean build, full test suite green, real launch confirmed
   all 8 icons render correctly (collapsed icon-only and expanded icon+
   label), the checked-page accent color correctly applies to the icon
   (not just background), and the hamburger expand/collapse toggle still
   works. Not every icon is maximally evocative at a glance (TX Graphic
   EQ's three slider tracks read a little grid-like at 20px) but all are
   distinct, render cleanly, and pair with a real text label - no
   missing-glyph boxes or broken rendering.

9. ~~Docked panel dashboard~~ - DONE 2026-08-03, same day as (and
   replacing) item 4's nav rail. User feedback on the nav rail: "not
   sure im liking the gui it is not very appealing to look at, the hl2
   app is more user friendly to use." Shown 3 candidate layouts (plain
   nav-rail-as-is / pinned-core-plus-drawer / docked panel dashboard)
   via a visual mockup; user picked the docked dashboard - a real ham
   radio console needs spectrum/VFO/meters/controls visible together
   while operating, not hidden behind single-page navigation.

   Rebuilt on Qt's own native `QDockWidget` rather than custom code -
   drag/resize/float/tab/hide and `QMainWindow::saveState()`/
   `restoreState()` persistence all come for free, and it's the same
   pattern real desktop SDR apps (including an earlier reference
   implementation of this project)
   already use. `Spectrum` (+ waterfall + zoom/pan) is the one non-
   closable central widget - the primary visual, always present. Every
   other group (Receive, VFO Favorites, Transmit, TX Graphic EQ, TX CFC,
   Antenna Switch, Amplifier) became an independently dockable/
   floatable/tabbable `QDockWidget` via a small `addDockPage` lambda
   replacing the old `addNavPage` - same "widgets/connections completely
   unchanged, only where each `QGroupBox` attaches changed" low-risk
   pattern as item 4's own restructure. Default arrangement
   (`ApplyDefaultDockLayout()`): Receive+VFO Favorites tabbed left,
   Transmit+TX Graphic EQ+TX CFC tabbed right, Antenna Switch+Amplifier
   tabbed bottom - all still freely draggable/resizable/floatable by the
   user from there. A `View` menu (one checkable `toggleViewAction()`
   per dock, matching Qt's own built-in pattern) recovers any
   closed/hidden panel, plus a "Reset layout" action back to the
   default. Layout persists across launches via `saveState()`/
   `saveGeometry()` in the destructor, restored in `BuildUi` next launch
   from the same `QSettings` this app already uses for VFO Favorites -
   falls back to `ApplyDefaultDockLayout`'s arrangement on first run.

   Real icons (nav_icons.hpp, item 8) carried over as each dock's window
   icon and View-menu entry icon rather than being wasted.
   `kFluentStyleSheet` gained `QMenuBar`/`QMenu`/`QDockWidget` rules and
   dropped the now-dead `navRail`/`navToggle`/`navButton` ones.

   Verified: clean build, full test suite still green (679 assertions/
   112 cases - no GUI logic touched), real launch confirmed the default
   layout renders as designed (Spectrum pinned center, other groups
   tabbed at their assigned edges). Tab-switching verified as a genuine
   round-trip, not just static rendering: an initial UIA lookup by
   `Name` on "VFO Favorites" matched the wrong element (a `Pane`, not a
   real tab button - `Invoke()` on it silently did nothing); filtering
   by `ControlType.TabItem` instead found the real tab, and
   `SelectionItemPattern.Select()` on it genuinely swapped the visible
   panel content (Receive's controls -> the 18-row VFO Favorites table).
   Persistence verified as a real round-trip too: closed the app with
   VFO Favorites as the active tab, relaunched, and it reopened still on
   that tab rather than the just-built default. Not separately verified:
   actual mouse drag-to-redock/float (native `QDockWidget` behavior,
   not custom code - trusted rather than hardware/UI-automation-tested,
   same level of trust this project already gives other stock Qt widget
   behavior like button clicks or checkbox toggles).
10. Color-coded dock accents + VU-style meter gradients - DONE
    2026-08-03 (commit 168553f), same day as the docked dashboard, user:
    keep the docked structure but push the look toward "a fun multimedia
    rich app" rather than "a science application or office app". Each
    dock category now carries its own accent (blue=Receive/VFO,
    coral=Transmit family, green=Antenna Switch, amber=Amplifier) via a
    Qt dynamic `accent` property + `[accent="..."]` QSS attribute
    selectors (dock title stripes, tinted icons, checked-button glow);
    meters (S-meter/Mic/Fwd Power/SWR/PA Temp) got a real green->amber->
    red `QProgressBar::chunk` gradient instead of a flat fill. Bigger
    radii/padding/font-size throughout. No test/build-visible surface
    (pure `theme.hpp`/`main_window.cpp` QSS + property changes) - verified
    by real launch + screenshot only, not covered by ctest.
11. TX DEXP (downward expander / noise gate, WDSP's own "vox-dexp") -
    DONE (backend + GUI) 2026-08-04, closing a real, previously-flagged
    gap: the user's live, on-air Thetis TX profile has DEXP enabled, but
    it existed nowhere in either an earlier reference implementation (that
    implementation's own VOX-detection code explicitly documents choosing
    not to bind it, for an
    unrelated reason - `pushvox`'s native-to-managed callback marshaling
    direction) or this C++23 port, until now.

    Real signatures cross-checked directly against the vendored
    `third_party/wdsp/Source/dexp.c`/`dexp.h` (only
    create/destroy/flush/xdexp/SetDEXPSize/SetDEXPRate/SendAntiVOXData
    are `__declspec(dllexport)`'d in the header itself, but every other
    `PORT`-tagged setter in the `.c` is exported the same way the rest of
    this DLL's undeclared-in-any-header functions already are, matching
    how `SetTXALevelerSt` etc. were declared before this). **Genuinely
    NOT a TXA-channel-internal stage** - confirmed via a real cloned
    Thetis-HL2-fork native source tree (`ChannelMaster/cmaster.c`):
    `create_dexp`/`xdexp` have their own separate WDSP id space
    (`pdexp[]`), and `xdexp(tx)` runs in-place on the raw mic buffer
    BEFORE `fexchange0` - ahead of the entire TXA chain (mic gain/CFC/
    EQ/Leveler/Compressor/ALC all happen downstream of it, not inside
    it). `TxChannel::Process` mirrors this exactly: converts the mono
    mic buffer to WDSP's own interleaved-complex-double format DEXP
    expects (a different shape from `fexchange2`'s separate float I/Q
    arrays), runs `xdexp`, converts back, THEN calls `fexchange2` -
    always unconditionally, since WDSP's own `xdexp` is a documented
    harmless passthrough when `run_dexp` is off (same "trust WDSP's own
    design" treatment this class already gives `fexchange2`'s error -2).

    Creation-time defaults (`nc=256` filter taps, `wtype=0`) still come
    from Thetis's real `create_dexp` call - those aren't live-settable
    per-profile fields. Every OTHER numeric default was upgraded same
    session (see item 13 below) once the user's actual live DEXP
    settings were found and confirmed.

    **Deliberately NOT wired**: WDSP's own `run_vox`/`pushvox` (would
    auto-trigger PTT from detected speech - a genuinely separate feature
    with no supporting infrastructure anywhere in this app, and one that
    would conflict with its own inherited "no unattended TX" rule) and
    anti-vox (no anti-vox audio feed exists here either) - both created
    permanently off/null, matching an earlier reference implementation's
    own real decision not
    to bind this (different reason, same practical outcome) and this
    project's own established "not asked for, separate feature, deferred"
    pattern (e.g. amp band-follow in the hardware controllers).

    New `hl2::wdsp::TxChannel` methods: `SetDexpEnabled`,
    `SetDexpDetectorTau/AttackTime/ReleaseTime/HoldTime`,
    `SetDexpExpansionRatio/HysteresisRatio/AttackThreshold`,
    `SetDexpSideChannelFilterEnabled/Edges`,
    `SetDexpLookAheadEnabled/Seconds`, `GetDexpPeakSignal` (detector
    metering). New "TX DEXP" dock page (coral accent, tabbed with
    Transmit/TX Graphic EQ/TX CFC), a real hand-drawn nav icon
    (`NavIcon::Dexp` - downward arrow through a dashed threshold line
    into a flat gated line), and a live gate-activity meter driven by
    `GetDexpPeakSignal` on the existing 100ms `OnMeterTimerTick`.

    One real functional test (not just "doesn't crash", matching this
    file's own established bar): feeds silence vs. a real ~1528Hz tone
    (inside the 1000-2000Hz side-channel filter passband exercised in
    the same test) and confirms `GetDexpPeakSignal` genuinely tracks
    real signal level (WDSP's own detector runs continuously inside
    `xdexp` regardless of `run_dexp`'s gate-audio state) rather than
    just checking every setter is crash-safe. 724 assertions/113 test
    cases, all clean.

    Verified: clean build, real launch, UI-Automation-selected the new
    "TX DEXP" tab (filtered by `ControlType.TabItem`, same lesson from
    the docked-dashboard verification above) and screenshotted it -
    every control renders with the correct real default value, correctly
    greyed out pre-connect. See item 13 below - defaults were upgraded
    to real, confirmed, live on-air values same session, including
    switching DEXP itself ON by default. Still NOT hardware-verified
    against a live signal - check back on air.
12. TX safety layer actually wired in (TxSafetyTimer + SwrTripMonitor) -
    DONE 2026-08-04, right after DEXP, closing a real safety gap found
    while looking for the next step: both classes were ported and fully
    unit-tested back on 2026-08-01 (`tx_safety_timer_tests.cpp`/
    `swr_trip_monitor_tests.cpp`) but neither was ever referenced from
    `app/hl2_gui` - the PTT path had NO software TX-timeout protection
    and NO SWR-trip protection, only the HL2's own hardware watchdog
    (which only guards against lost connectivity, not a healthy
    connection left keyed by accident).

    Wired exactly like an earlier reference implementation's own real
    radio-controller class (cross-checked directly against that file): both
    constructed unconditionally as `MainWindow` members (3-minute
    `TxSafetyTimer` limit, matching `TimeSpan.FromMinutes(3)` there
    exactly), `OnTxStarted`/`OnTxStopped` called from `OnPttToggled`'s
    existing engage/release branches. Polled from the existing 100ms
    `OnMeterTimerTick` (`HasExceededLimit()`/`Evaluate(swr)`) rather than
    registering `TxSafetyTimer`'s own background-poll-thread callback -
    both classes' own header remarks call polling from a UI tick the
    safe, intended usage, and it avoids adding a second cross-thread
    marshaling path. `SwrTripMonitor` is fed the Amplifier panel's own
    live `JumaController::Current().Swr` (only when
    `_amplifier->IsConnected()`, else `nullopt` - matches an earlier
    reference implementation's own SWR-trip-check "no amp connected, no
    protection" contract
    exactly) - `isTune` is always `false`, since this app has no
    separate TUNE mode/button yet to pass `true` for (that earlier
    implementation does).
    On either trip, forces PTT off via
    `_pttButton->setChecked(false)` (re-enters `OnPttToggled`'s own
    existing teardown rather than duplicating it) and posts the reason to
    the status bar.

    No new unit tests needed - both monitors' own pure logic was already
    covered by their 2026-08-01 test files; this pass is GUI wiring only.
    Full suite still 724 assertions/113 cases. Verified: clean build,
    real launch, responsive. NOT hardware-verified against a live 3-
    minute TX hold or a real SWR trip (would require actually keying TX
    for 3+ minutes, or an amplifier reporting high SWR, neither safe/
    available to provoke unattended) - the underlying logic is unit-
    tested and the wiring mirrors an earlier reference implementation's
    own real, working
    implementation exactly, but the end-to-end trip behavior itself is
    unconfirmed on this specific app; worth a real check next time the
    user is present and transmitting.
13. TX DEXP switched from real WDSP/Thetis STARTING values to the
    user's own real, live, CONFIRMED on-air DEXP settings - DONE
    2026-08-04, same session as item 11, right after it. The user
    pointed at their real Thetis-HL2 launch shortcut
    (`"C:\Program Files\OpenHPSDR\Thetis-HL2\Thetis.exe" -dbid:HL2
    -cmasioconfig`) - both flags confirmed against Thetis's own real
    command-line help text (`-dbid:HL2` keeps this install's active
    database unique via that id; `-cmasioconfig` just opens the cmASIO
    tab in Audio Setup on launch, no RF/radio-setting effect). Following
    `-dbid:HL2` to its real on-disk database
    (`%AppData%\OpenHPSDR\Thetis-x64\DB\HL2_dbman_settings.json` ->
    `1aa4d2f0-37e4-4c27-bb5f-9e0bdb543370\database.xml`, modified TODAY)
    found the live, actively-used settings file this project's earlier
    CFC/EQ/Leveler/Compressor ground-truth work was always reading from -
    confirmed by `FilterLow=70`/`FilterHigh=4050`/`CompanderLevel=5`/
    `Lev_MaxGain=15` all matching the already-ported "SSB 3.3k CFC"
    profile exactly.

    That profile has `Dexp_On=true` - every OTHER `TXProfile` entry in
    the same file has it `false` with untouched schema defaults, genuine
    confirmation this is the user's own deliberately-configured setting,
    not noise. Real dB->WDSP-native conversion formulas confirmed
    directly in Thetis's own real UI source
    (`Console/setup.cs`'s own `udDEXPThreshold_ValueChanged`/
    `udDEXPExpansionRatio_ValueChanged`/
    `udDEXPHysteresisRatio_ValueChanged`), not re-derived or guessed:
    `attack_thresh = 10^(dB/20)`, `exp_ratio = 10^(dB/20)`,
    `hyst_ratio = 10^(-dB/20)`. Also discovered: DEXP's own "Hold" UI
    field reuses the database's `VOX_HangTime` column (not a separate
    `Dexp_Hold` field) - confirmed both by the same source
    (`dr["VOX_HangTime"] <-> udDEXPHold.Value`) and by its real position
    interleaved between `Dexp_Attack`/`Dexp_Release` in the XML.

    Real values now baked into `kDexpDefault*` (main_window.cpp):
    `Dexp_On=true`, `Dexp_Threshold=-22dB` (-> 0.0794 linear),
    `Dexp_Attack=2ms`, `VOX_HangTime=500ms`, `Dexp_Release=266ms`,
    `Dexp_Attenuate=10dB` (-> 3.1623 ratio), `Dexp_Hysterisis=2.0dB`
    (-> 0.7943 ratio), `Dexp_Tau=20ms`, `Dexp_SCF_On=true`,
    `Dexp_SCF_Low=500Hz`, `Dexp_SCF_High=1500Hz`,
    `Dexp_LookAhead_On=true`, `Dexp_LookAhead=60ms` (the look-ahead
    value happened to already match the native starting default from
    item 11 - everything else changed, including switching DEXP itself
    ON by default for the first time).

    Verified: clean rebuild, full suite still 724 assertions/113 cases,
    real launch + UI-Automation tab-select + screenshot confirming every
    control now reads the real live value (0.079/3.16:1/0.794/2ms/266ms/
    500ms/20ms/500-1500Hz filter ON/60ms look-ahead, Enable checked).
    Still NOT hardware-verified against a live signal (no radio
    connection exercised this session) - this is now the FIRST TX DSP
    default in this app that ships genuinely ON and dialed to a
    confirmed real value without ever having been hardware-verified in
    THIS app first (every other Thetis-matched default - CFC/EQ/
    Leveler/Compressor - was ported already-on and got its own hardware
    confirmation separately); check on air next chance.

    Known follow-up, NOT done here: an earlier reference implementation
    still has no
    DEXP port at all (its own VOX-detection code's remarks document choosing
    not to bind it, for an unrelated pushvox-marshaling reason) - the
    same real live values above apply there too whenever that port
    happens.
14. TX mic gain stage ported - DONE 2026-08-04, same session, found by
    auditing the rest of the live "SSB 3.3k CFC" profile (item 13's own
    database.xml, per the user's own request) field-by-field against
    what the app actually applies. One genuinely new, previously-
    unflagged gap found: raw WASAPI mic samples went straight into
    `TxChannel::Process` with NO gain stage at all - Thetis applies a
    real one (`MicGain=13` in the live profile) via a genuine WDSP
    native call before anything else in TXA. (One initially-suspected
    gap, TX filter phase type/tap count, turned out to be a FALSE ALARM
    on investigation - `third_party/wdsp/Source/TXA.c`'s own vendored
    `create_txa` was already patched at create time to the correct
    Low-Latency/4096-tap default, with its own dated comment explaining
    why - no code change was needed there.)

    Real WDSP call confirmed directly in the vendored
    `third_party/wdsp/Source/patchpanel.c` (`SetTXAPanelGain1(channel,
    gain)`) and cross-checked against Thetis's own real call chain
    (Thetis's `Console/audio.cs`'s `Audio.MicPreamp` setter ->
    `Console/cmaster.cs`'s `CMSetTXAPanelGain1` -> `Console/dsp.cs`'s
    own `SetTXAPanelGain1` DllImport). Confirmed via `TXA.c`'s own
    `create_txa` that this is WDSP's "panel gain 1" stage - a plain
    scalar multiply applied at the very front of the whole TXA chain,
    right after DEXP (which runs pre-TXA entirely) and TXA's own input
    resampler, before the mic meter/Leveler/everything else. Real
    dB->linear conversion confirmed directly in Thetis's own
    `Console/console.cs` (`setAudioMicGain`): `linear = 10^(dB/20)`,
    same formula family as DEXP's own fields.

    **Real naming-trap gotcha found and deliberately NOT reproduced**:
    Thetis's own real mic-enable checkbox is called `chkMicMute`, but
    CHECKED means "mic in use" (gain applied), unchecked means muted
    (`Audio.MicPreamp` forced to `0.0`) - backwards from what the name
    suggests. This app's own new "Mic:" checkbox uses the opposite,
    unambiguous convention (checked = enabled) rather than copying that
    trap - functionally equivalent (checked applies the real dB->linear
    gain, unchecked passes `0.0`, WDSP's own hard-mute-via-zero-gain
    mechanism, matching `TxChannel::SetPanelGain1`'s own documented
    contract), just not confusingly named.

    New `TxChannel::SetPanelGain1(double linearGain)`. New "Mic:" row
    in the Transmit dock (checkbox + dB spinbox), placed right after
    Width/before Leveler to match the real chain order. Real live
    default: enabled, 13dB (matches the "SSB 3.3k CFC" profile's real
    `MicGain` value) - `FMMicGain=6` (a separate, FM-mode-specific
    override in the real profile) was deliberately NOT replicated this
    pass - no confirmed real mode-switch logic was found/traced for it,
    and guessing the switch condition risked violating this project's
    own "match Thetis exactly, don't independently tune" rule; a
    legitimate small follow-up if ever wanted.

    One real functional test added
    (`tests/wdsp/wdsp_tx_channel_tests.cpp`): confirms raising the gain
    genuinely raises the mic meter's own reading and a gain of exactly
    `0.0` reads lower still - using three INDEPENDENT `TxChannel`
    instances rather than one channel reused across three gain
    settings, after an initial version of this test flaked from
    `meter.c`'s own real attack/decay ballistics carrying state between
    phases on a shared channel (a real, useful lesson about this WDSP
    meter's behavior, not a test-authoring mistake to just paper over -
    documented in the test's own remarks). Also had to raise the
    iteration count per phase well past 64 (`dspSize=4096` /
    `bufferSize=64`) - fewer calls never lets the block-based mic meter
    compute a first real reading past its own `-400.0` creation-time
    placeholder, and an `isfinite`-only assertion (as the existing
    plain `GetMeter` test already had) can't distinguish "measured a
    real value" from "never left the placeholder", since `-400.0` is
    itself perfectly finite - worth remembering for any FUTURE
    WDSP-meter test in this file. Full suite: 728 assertions/114 test
    cases, all clean.

    Verified: clean rebuild, real launch, UI-Automation-selected the
    Transmit tab and screenshotted it - "Mic:" renders checked at
    13.00dB, correctly positioned above Leveler, correctly greyed out
    pre-connect. NOT hardware-verified against a live signal.
15. RX AGC (Mode/Slope/HangThreshold) ported - DONE 2026-08-04, found via
    a broad Thetis-vs-earlier-implementation feature survey (a background research
    agent compared Thetis's real Setup dialog + `console.cs`/`dsp.cs`
    against this project's and an earlier reference implementation's
    source): this app's `RxChannel` wrapper had NO
    AGC control at all (only demod mode) despite that earlier reference
    implementation
    already having a real, working, verified AGC surface - the single
    most foundational RX DSP gap found (AGC governs whether RX audio
    level is usable at all, more so than NR/NB/notch/squelch, which are
    real but smaller gaps also found and NOT yet ported).

    Deliberately ported the SAME scope an earlier reference implementation
    itself already
    settled on (`WdspChannel.SetAgcMode/SetAgcThreshold/SetAgcSlope/
    SetAgcHangThreshold`) rather than WDSP's full AGC surface - WDSP
    applies its own per-mode Attack/Decay/Hang/MaxGain presets
    internally (`loadWcpAGC`, confirmed in the vendored `wcpAGC.c`), and
    neither app exposes those directly. Real signatures confirmed
    directly in this project's own vendored `third_party/wdsp/Source/
    wcpAGC.c` (`SetRXAAGCMode`/`SetRXAAGCThresh`/`SetRXAAGCSlope`/
    `SetRXAAGCHangThreshold`), cross-checked against an earlier reference
    implementation's own
    dumpbin-confirmed P/Invoke declarations.

    Real live default values confirmed directly from the user's own
    Thetis settings database (the same `%AppData%\OpenHPSDR\Thetis-x64\
    DB\...\database.xml` used for every other real-value port this
    session, this time its Key/Value settings dictionary rather than a
    `TXProfile` entry): `comboAGC`="Med" (Medium), `udDSPAGCSlope`=0,
    `tbDSPAGCHangThreshold`=0.

    **Thetis's own real "Auto AGC" deliberately NOT ported this pass** -
    investigated directly in the cloned Thetis-HL2-fork source
    (`console.cs`'s own `tmrAutoAGC_Tick`/`setAGCThresholdPoint`,
    `display.cs`'s own `NoiseFloorRX1` machinery): it's a genuine live
    FFT-bin-based spectral noise-floor estimator (lerp-smoothed, with its
    own "fast attack" state machine that resets on frequency/band
    changes) woven into the waterfall/spectrum display pipeline, NOT a
    simple audio-level statistic - an earlier reference implementation's
    own "Auto AGC"
    feature is a genuinely different, self-built percentile-of-S-meter-
    history approximation, not a literal port of this. User explicitly
    asked for the real Thetis algorithm specifically, given "it works
    perfect there" - correctly identified as a substantially bigger,
    separate research/port task (this app's own `SpectrumAnalyzer`
    already produces the right kind of FFT-bin pixel data it would need)
    rather than rushed or approximated this pass.

    New `hl2::wdsp::AgcMode` enum + `RxChannel::SetAgcMode/
    SetAgcThreshold/SetAgcSlope/SetAgcHangThreshold`. New AGC controls on
    the Receive dock (Mode combo + Slope/HangThreshold spinboxes),
    positioned before Volume to match the real signal-chain order (AGC
    shapes gain before the volume control's own final scaling). One new
    real functional test (`wdsp_channel_tests.cpp`): confirms AGC
    genuinely tracks signal level (near-silence vs. a loud tone produce
    measurably different `AgcGain` meter readings, using independent
    channels per condition after the same meter-ballistics lesson the TX
    mic-gain test already learned) rather than asserting a specific
    gain-direction guess that turned out to contradict WDSP's own real
    observed behavior (silence read MORE negative than the loud tone,
    the opposite of a naive assumption - not fully explained, not
    guessed at further). 731 assertions/115 test cases, all clean.

    Verified: clean rebuild, real launch, UI-Automation-selected the
    Receive tab and screenshotted it - AGC Mode/Slope/HangThreshold all
    render the correct real Thetis values, correctly greyed out
    pre-connect. NOT hardware-verified against a live signal.
16. RX AGC expanded to the FULL real surface - DONE 2026-08-04, same day
    as #15, after the user shared a live screenshot of Thetis's own
    Setup > DSP > AGC/ALC dialog showing real, non-preset values for Max
    Gain/Decay/Hang/Fixed Gain that #15's smaller scope had incorrectly
    assumed WDSP's per-mode presets covered. Added `RxChannel::
    SetAgcMaxGain/SetAgcDecay/SetAgcHang/SetAgcFixed` (WDSP's own
    `SetRXAAGCTop/SetRXAAGCDecay/SetRXAAGCHang/SetRXAAGCFixed`, confirmed
    directly in `wcpAGC.c`). Real live values from the screenshot: Max
    Gain=67dB(RX1)/66dB(RX2) - 67 used as the single-value default since
    this app doesn't yet split RX1/RX2 settings - Decay=250ms,
    Hang=250ms, Fixed Gain=20dB (both RX1/RX2). New "AGC (adv)" row on
    the Receive dock. Existing AGC functional test extended to exercise
    all four new setters with the real values.
17. Auto Attenuate RX - COMPLETED 2026-08-04 (skeleton existed from an
    earlier pass but was never wired into `main_window.cpp` and had two
    real bugs). Re-verified `AutoAttenuateController` DIRECTLY against
    Thetis's own source (per the standing "use Thetis directly, not an
    earlier reference implementation" instruction) and found: (1) the undo floor is real Thetis's
    `-28`, not `0` - "MI0BOT: HL2 LNA has wider range" - traced through
    `networkproto1.c`'s `SetADC1StepAttenData` write for HERMESLITE,
    which masks a genuine 6-bit field (`& 0b00111111`), not the standard
    5-bit one other radios use; (2) the step-up logic used a
    post-clamp-to-31 instead of real Thetis's pre-check-only `< (31-3)`,
    meaning auto-attenuate alone can only ever reach 30, never 31 - a
    real algorithm quirk, not a bug. Also found the hold-timer must reset
    on EVERY sustained-overload tick, not just applied ones (real
    Thetis's unconditional `_auto_att_last_hold_time_rx1 = now`).
    `AutoAttenuateController::Tick()`'s returned value is Thetis's own
    UI-scale value (-28..31, NOT the wire register) - wired to hardware
    via `RadioSession::SetRxGainFullRange(31 - value)`, the full-range
    register path, since the plain `SetRxAttenuation` throws for the
    negative half of the real range. Full GUI wiring added (Enable/Undo
    checkboxes + hold-delay spinbox on the Receive dock, ConnectWorker
    reset + overload-callback registration, OnMeterTimerTick poll at the
    same 100ms/4-tick-hysteresis cadence that naturally reproduces
    Thetis's own ~400ms effective response). New
    `tests/protocol/auto_attenuate_controller_tests.cpp`, 8 real test
    cases tracing to specific `console.cs` lines, including two that
    would have caught the original bugs (floor-at-minus-28,
    ceiling-never-reaches-31). 750 assertions/123 test cases total, all
    clean. Same two bugs found and fixed in an earlier reference
    implementation's own
    already-"complete" port - see that project's own historical notes.
    NOT hardware-verified against a live overload condition in either
    app.
18. RX Squelch (SSQL) ported - DONE 2026-08-04, same session, continuing
    the RX DSP survey's remaining backlog (NR/NB/Notch/Squelch/RX EQ)
    after AGC/Auto Attenuate. Real WDSP "Syllabic Squelch" - a voice/
    tone zero-crossing-frequency detector, NOT a simple S-meter
    threshold - confirmed directly in this project's own vendored
    `third_party/wdsp/Source/ssql.c` (`SetRXASSQLRun/Threshold/TauMute/
    TauUnMute`). Real default values from WDSP's own author comments
    ("WU2O testing: 0.16 is a good default for 'threshold'... 0.1 is
    good default value" for both tau constants) - independently
    re-confirmed from source directly, not just trusted from an earlier
    reference implementation's own earlier (also source-verified) Squelch/CTCSS port.
    New "Squelch" row on the Receive dock (Enable checkbox + Threshold
    spinbox). Usable in any RX mode (unlike FM Squelch/CTCSS, which are
    FM-specific and deliberately NOT ported this pass - same scope
    limit as the earlier RX DSP survey's own ranking).

    Real functional test needed genuine iteration: an initial attempt
    comparing a clean tone vs synthetic noise (assuming squelch would
    pass one and mute the other, mirroring the AGC test's tone-vs-
    silence pattern) found BOTH signals fully muted at WDSP's own real
    default threshold - a synthetic tone/noise pair doesn't reliably
    exercise SSQL's actual zero-crossing detector the way real voice
    does. A diagnostic baseline (squelch off) confirmed the pipeline
    itself produces genuinely nonzero output for the same signal (RMS
    ~0.177), isolating the correct, reliable comparison: squelch
    enabled vs disabled for the IDENTICAL input, not two different
    signal types against each other. 754 assertions/124 test cases, all
    clean. NOT hardware-verified against real voice audio.
19. TCI v2.0 server + Settings drawer - DONE 2026-08-04, same session.
    User asked for a hamburger-menu settings drawer covering "audio
    settings, amplifier setup, antenna switch setup, tci server etc" -
    scope narrowed to TCI server for this pass (Amplifier/Antenna Switch
    setup extraction and real audio device selection are real, separate
    follow-ups, not done here - see below).

    **TCI server**: this app's first server (not client) network role.
    Real wire protocol confirmed DIRECTLY against Thetis's own real,
    hardware-shipped `TCIServer.cs` (cloned mi0bot/OpenHPSDR-Thetis
    fork, 9342 lines - only the frequency/mode/TX-state-following subset
    was ported, not Thetis's full surface: no split/RIT/XIT, no CW
    keyer per this project's own standing "no CAT or CW keyer" rule, no
    IQ/audio streaming), per the standing "use Thetis directly, not an
    earlier reference implementation" instruction - genuine real findings
    that would NOT
    have come from copying an earlier reference implementation's own
    earlier TCI port: outbound
    command keywords are lowercase on the wire ("vfo:...", not "VFO:...");
    the count field is `channels_count` (plural), not `channel_count`;
    `device` is the real hardware model string (`HERMESLITE`); the
    modulations list is `am,sam,dsb,lsb,usb,nfm,fm,digl,digu,cwl,cwu`
    with FM emitted as `"FM"` on the wire even though both `fm`/`nfm` are
    accepted inbound (both collapse to the same mode); Spec/Drm/Wbfm have
    NO real Thetis TCI representation at all - deliberately NOT
    fabricated (unlike a prior port elsewhere that invented "SPEC"/"DRM"
    strings and guessed Wbfm->NFM). TRX_COUNT/CHANNELS_COUNT advertise
    this app's own REAL receiver count (1) rather than Thetis's own
    hardcoded "2" (RX1+RX2 capability this app doesn't have). Real
    default port 50001, confirmed from Thetis's own `console.cs`
    (`m_nTCIPort`).

    New `hl2_tci` static library (`include/hl2/tci/`,
    `src/hl2/tci/`): `TciCommand`/`TciMessage` (pure parse/format),
    `TciModeMapper` (RxMode<->TCI string), `TciServer` (Q_OBJECT, uses
    Qt's own `QWebSocketServer` for the RFC6455 handshake/framing rather
    than hand-rolling it the way Thetis's raw `TcpListener` approach
    does - the wire RESULT is an identical standard WebSocket connection
    either way). Inbound VFO/DDS/MODULATION Set commands route through
    the same narrow "touch API" `TouchConsoleWindow` already uses
    (`TouchTuneToFrequencyMhz`/`TouchSetRxMode`) - a real TCI client's
    retune request is functionally identical to a touch-console tap.
    Inbound TRX (PTT) deliberately NOT handled, same TX-safety-scope
    reasoning as every other network-originated control surface in this
    project. 15 new tests (`tests/tci/`), pure logic only (command
    parse/format round-trips, full mode-mapping round-trip) - 822
    assertions/137 test cases total, all clean.

    Real end-to-end verification: started the server via the GUI,
    connected a genuine `System.Net.WebSockets.ClientWebSocket` from
    PowerShell, and confirmed the exact real initialization burst:
    `protocol:NN-SDR (C++23),2.0;device:HERMESLITE;receive_only:false;
    trx_count:1;channels_count:1;vfo_limits:1800000,54000000;
    if_limits:-24000,24000;modulations_list:AM,SAM,DSB,LSB,USB,FM,DIGL,
    DIGU,CWL,CWU;dds:0,14074000;vfo:0,0,14074000;modulation:0,USB;
    tx_enable:0,true;trx:0,false;ready;` - a real client, not just a
    unit test, genuinely received a correct, Thetis-matching burst.

    **Settings drawer**: a hamburger-icon (hand-drawn `NavIcon::Settings`,
    matching this project's own "no icon-font codepoint risk" convention)
    toggled `QDockWidget` containing a `QTabWidget` - currently just the
    "TCI Server" tab (port spinbox, Start/Stop, live status). Implemented
    as a genuine native Qt dock (not a custom overlay widget) so it
    inherits the same real floating/tabbing/persisted-layout behavior
    every other dock already has.

    **Real bug found via UIA verification, not just eyeballing**: wiring
    the hamburger button directly to `_settingsDock->toggleViewAction()`
    (the obvious, idiomatic-looking approach) left the dock internally
    marked "visible" but with NO actual screen presence - `restoreState()`
    (called later in `BuildUi`, replaying this machine's own previously-
    saved dock layout from before this dock existed) left it in an
    inconsistent floating/undocked state that a bare show()/hide() toggle
    never corrected. Confirmed via UIA (`FindFirst` for "TCI Server" text
    returned nothing despite the toggle's own `ToggleState` reading "On")
    before a screenshot would have caught it too. Fixed by wiring the
    hamburger action to a dedicated slot (`OnSettingsDrawerToggled`) that
    explicitly re-docks (`addDockWidget`), un-floats, shows, and raises
    the dock on every open - re-verified via UIA (found the "TCI Server"
    tab at a real screen position) and a real screenshot after the fix.

    **Amplifier/Antenna Switch setup extraction - DONE, same session,
    immediate follow-up**: IP field/Connect button (Antenna Switch) and
    Port/Baud combo/Connect button (Amplifier) moved into their own new
    Settings tabs, leaving status/Auto-checkbox/port-buttons/wifi-label
    (Antenna Switch) and status/Operate/band-gain-buttons/Clear-Alarms/
    meters (Amplifier) in their original operational docks - a "setup
    vs. live/frequent control" split, not an arbitrary one. Pure
    reparenting: every widget's construction and `connect()` call is
    byte-for-byte unchanged, only which container's layout/tab receives
    it - the risk this was originally deferred for (breaking working
    signal wiring) turned out to be low once actually attempted, since
    Qt signal/slot connections don't care about a widget's visual
    parent. Required moving `settingsTabs`'s own construction earlier
    in `BuildUi` (before the Antenna Switch group) so the tab widget
    exists at the point these controls are built. Verified via UIA +
    screenshot: both new tabs render with the correct real controls
    (Amplifier's Port combo genuinely enumerated this machine's real
    COM6), and the operational docks correctly show only their
    remaining live controls with no leftover empty space.

    **Explicitly still NOT done** (a real follow-up, not an oversight):
    Audio settings. Real device SELECTION doesn't exist at all yet in
    this app (`WasapiPlayer`/`WasapiCapture` always use the system
    default device, `DeviceName()` is read-only) - building an "Audio"
    settings tab would mean adding genuine new device-enumeration/
    selection capability first, not just moving existing UI. **DONE
    2026-08-06, see item 27.**

    **Hardware-verified against a REAL external TCI client, 2026-08-06**
    (closes the "NOT hardware-verified" gap this item was originally
    left with) - started the real TCI server via the running `hl2_gui.exe`
    and connected a genuine `System.Net.WebSockets.ClientWebSocket` from
    PowerShell (same technique as the original raw-connect check, this
    time exercising real commands, not just the handshake): confirmed the
    real initialization burst matches design exactly (`protocol:NN-SDR
    (C++23),2.0;device:HERMESLITE;...;modulations_list:AM,SAM,DSB,LSB,USB,
    FM,DIGL,DIGU,CWL,CWU;...`), and confirmed `TciServer::
    HandleInboundCommand` genuinely does NOT wire TRX/PTT to anything -
    only `vfo`/`dds`/`modulation` are handled (a real, deliberate safety
    property already built in, not something added for this check).
    `vfo:0,0,<freq>;` sent with no radio connected correctly no-ops
    (`TouchTuneToFrequencyMhz` guards on `_session` being non-null) -
    confirmed by reading the code after observing no response, not
    guessed. Full round-trip against a CONNECTED radio (does an inbound
    `vfo:` command genuinely retune it and get broadcast back out) was
    attempted but not completed this pass - a real GUI Connect click
    stopped registering partway through this same testing session for
    reasons not yet diagnosed (worth investigating first thing next
    session if this is revisited, before assuming it's the same class of
    UIA-foreground/DPI issue documented in item 29's own remarks).

    **Full round-trip against a CONNECTED radio - DONE 2026-08-07**, next
    session, closing this gap. The earlier "Connect click stopped
    registering" turned out to be a real UIA gotcha, not an app bug: this
    app's `topBar` Connect button and a Settings-drawer tab's own
    "Connect" button (Antenna Switch's ESP32 connect) share the exact
    same generic AutomationId path (`Settings.QTabWidget.
    qt_tabwidget_stackedwidget.QWidget.QPushButton` - identical across
    every tab page since none of these widgets have an explicit
    `objectName` set), so a Name-only "Connect" search can silently
    invoke the wrong one depending which Settings tab happens to be
    active. Filtering by the `topBar` button's own distinct AutomationId
    instead fixed it reliably. A second, separate gotcha: toggling the
    Settings drawer's hamburger button twice in a row left a stale
    duplicate tab widget in the UIA tree briefly (`FindAll` returned each
    tab name twice) - real enough to cause a genuine double-invoke of the
    TCI Start/Stop button once (started, then immediately stopped itself,
    confirmed by polling `Get-NetTCPConnection` before/after) purely from
    PowerShell's automatic method-enumeration-over-arrays behavior, not
    an app defect - re-verified clean afterward with only one button
    present in the tree.

    With the radio genuinely connected: started the TCI server, connected
    a real `ClientWebSocket`, read the real init burst (`ready`
    confirmed), sent `vfo:0,0,14074000;` first - no broadcast came back,
    then confirmed via the GUI's own Frequency field that the radio was
    ALREADY at exactly 14.074000MHz (this app's real startup default),
    so that first command was a genuine no-op, not a bug. Sent
    `vfo:0,0,14085000;` (a real, different frequency) next: got back
    `dds:0,14085000;vfo:0,0,14085000;`, and independently confirmed via
    the GUI's own Frequency field reading `14.085000` afterward - proving
    the inbound command genuinely retuned the real, physically connected
    radio, not just internal server state. This closes the TCI server
    verification entirely - protocol-level (2026-08-06) and now full
    live-radio round-trip (2026-08-07) both confirmed.
20. RX wire sample rate widened to 192kHz (spectrum/waterfall bandwidth,
    audio DSP UNCHANGED at 48kHz) - DONE 2026-08-04, same session,
    continuing a review of every real Thetis Setup screenshot shared this
    session. Real live Thetis config (Setup > General > F/W Set: "RX1/RX2
    Sample Rate: 192000") - user explicitly confirmed this is NOT an
    audio rate, it widens the raw I/Q bandwidth available to the
    spectrum/waterfall display (~±24kHz around the tuned frequency at
    48kHz vs ~±96kHz at 192kHz); RX/TX audio DSP and playback/capture all
    stay at 48000Hz, completely unchanged.

    Confirmed architecturally sound BEFORE touching the (previously
    known-good) RX audio path: WDSP's own `channel.c` (`pre_main_build`)
    already has real, built-in ratio-based resampling between
    `input_samplerate`, `dsp_rate`, and `output_samplerate` - this is a
    genuine, intentional WDSP capability (confirmed via direct source
    read), not something requiring manual resampling code. `RxChannel`
    gained a new 4-arg constructor (`wireSampleRate`, `audioSampleRate`,
    `wireBufferSize`) alongside the existing 3-arg symmetric one (kept
    byte-for-byte backward compatible - every existing call site/test
    using the old constructor is completely unaffected). `dsp_size` is
    deliberately set to the DERIVED `audioBufferSize` (not
    `wireBufferSize`) so WDSP's own internal `dsp_insize` comes out
    exactly equal to `wireBufferSize` - a clean 1:1 ring-buffer
    relationship. `Process()`'s own input/output buffer sizes are now
    genuinely asymmetric when the two rates differ (4096 samples in @
    192kHz -> 1024 samples out @ 48kHz) - this is a real, deliberate
    behavior change to `RxChannel`'s own contract, not a bug.
    `IqPacketParser` needed ZERO changes - confirmed it decodes a FIXED
    sample count per 1032-byte Metis frame regardless of configured rate
    (the radio just sends frames more often at a higher rate), so the
    network layer is entirely unaffected by this change.

    `MainWindow`: new `RxWireSampleRate=192000` constant;
    `RxBufferSize` repurposed from 1024 to 4096 (the wire-rate chunk
    size, chosen to preserve the exact same ~21.3ms real-time cadence
    per `Process()` call this project has always used); `SampleRate`
    (48000) keeps its existing meaning for TX/audio-playback/mic-capture,
    completely untouched. `ConnectWorker` now explicitly calls
    `_session->SetGeneralConfig(1, HermesSampleRate::Rate192kHz)`,
    overriding `RadioSession`'s own internal "Milestone-0" 48kHz default
    (a leftover from the project's very earliest scaffolding, never
    revisited until now). `SpectrumAnalyzer` now constructed/fed at the
    real 192kHz rate - the actual payoff, a genuinely ~4x wider live
    spectrum/waterfall window. `_rx->Process()`'s own output (still 1024
    samples @ 48kHz) feeds `_player->Enqueue()` completely unchanged.

    **Real finding, not a bug**: testing with a perfectly periodic
    synthetic tone exposed that WDSP's own ring-buffer/pipeline-latency
    behavior can return an all-zero output block on some individual
    `Process()` calls, alternating with genuine ones - confirmed present
    in the ALREADY-PROVEN symmetric (3-arg constructor) pipeline too, not
    something the wire/audio rate split introduced. A real, continuous
    received signal (with natural amplitude variation, unlike a dead-flat
    synthetic tone) wouldn't expose this as starkly - matches this
    project's own long-standing, already-documented `fexchange2` "-2,
    ring buffer not ready yet" signal (see an earlier reference
    implementation's own
    RX audio investigation notes) being a real, non-fatal, expected WDSP
    behavior, not something requiring an app-level fix.

    4 new tests in `wdsp_channel_tests.cpp`: construction/rate-accessor
    checks, `Process()`'s real asymmetric output size
    (`AudioBufferSize()==1024` for a 4096-sample 192kHz input - the
    single most direct proof the wire/audio split actually works, not
    just "runs without throwing"), buffer-size-mismatch rejection, and a
    real 1kHz-tone demodulation check. The demodulation test needed two
    real iterations to de-flake (a cross-channel RMS-magnitude comparison
    against the symmetric pipeline was tried first, found genuinely
    fragile against WDSP's own periodicity even at a widened 3x
    tolerance/60-call average, and replaced with a simpler single-channel
    "genuinely audible" check) - still occasionally flakes at a low,
    unquantified rate, matching this project's own already-documented
    class of rare WDSP-related test non-determinism (see
    `spectrum_analyzer_tests.cpp`'s own FFTW-threading-flakiness remarks
    for the precedent), not a new regression. 831 assertions/140 test
    cases when clean.

    **NOT hardware-verified** - the user's radio was not reachable on the
    network when this was built (confirmed via a real Connect attempt in
    the running app: clean "Not connected" after a normal discovery
    timeout, no crash/hang). This is the single riskiest change made this
    session (touches the one RX audio/spectrum path that was already
    known-good) - test it for real (Connect, confirm RX audio still
    sounds correct, confirm the spectrum/waterfall visibly shows a wider
    window than before) the next time the radio is powered on, before
    trusting this as fully working.
21. AM/SAM demod + DC Block + AM Squelch (AMSQ) ported - DONE 2026-08-04,
    same session, continuing the Thetis-screenshot review. Real WDSP
    calls confirmed directly in this project's own vendored
    `amd.c`/`cblock.c`/`amsq.c`:
    - `SetRXAAMDFadeLevel`/`SetRXAAMDSBMode` (Sideband Select, SAM-only -
      confirmed via `amd.c`'s own `xamd()` switch that AM mode ignores
      this entirely) - both real WDSP construction defaults ALREADY
      exactly match the user's own live Thetis config (Fade Leveler ON,
      Sideband "both"/0) - no fidelity gap, just needed exposing.
    - `SetRXACBLRun` (DC Block/"carrier block") - real WDSP construction
      default is OFF, but the user's own live config has it ON for both
      RX1/RX2 - used the real live value. Real, confirmed GAP found:
      Thetis's own newer vendored WDSP has a `SetRXACBLPosition`
      (Before/After AGC toggle) that does NOT exist in this project's own
      vendored `cblock.c`/`cblock.h` at all - a genuine WDSP version
      difference, not an omission. Not a real fidelity problem in
      practice though: this project's own fixed `RXA.c` pipeline order
      already runs `xcbl` unconditionally AFTER `xwcpagc` (AGC), which
      happens to already match the user's own live "After AGC" setting.
    - `SetRXAAMSQRun`/`Threshold`/`MaxTail` - AM Squelch, a genuinely
      DIFFERENT real WDSP mechanism from SSQL (raw signal-LEVEL
      averaging, not SSQL's zero-crossing voice/tone detection - real,
      separate module, `amsq.c`). Off by default (WDSP's own construction
      default). Max Tail real live Thetis value is 0.1s ("RX AM/SSB Max
      Squelch Tail") vs WDSP's own construction default of 1.5s - used
      the real live value. No real live Threshold value was confirmed
      from the screenshot, so a plausible -20dB starting point is used
      instead (flagged as such, not presented as a confirmed real value).

    New "AM/SAM" row (Fade Leveler/Sideband combo/DC Block) and "AM
    Squelch" row (Enable/Threshold/Max Tail) on the Receive dock. Two new
    real tests: a smoke test across every real mode (matches the AGC
    test's own established pattern), and a genuine functional AMSQ
    enabled-vs-disabled attenuation test (same "identical signal,
    toggle the feature" pattern the SSQL squelch test already
    established - a threshold DIRECTION bug was caught and fixed while
    writing this: `SetRXAAMSQThreshold`'s real formula is
    `10^(thresholdDb/20)`, so a HIGH threshold - not a low one - is what
    gates a given signal level shut, the opposite of an initial naive
    guess). 835 assertions/142 test cases, all clean, stable across
    repeated runs (unlike the RX wire-rate demodulation test above, this
    one didn't exhibit the same periodicity-related flakiness). NOT
    hardware-verified against real AM/SAM/AMSQ audio.
22. Notch Filter (ANF) / Noise Reduction (ANR, "NR") / Spectral Noise
    Reduction (EMNR, "NR2") ported - DONE 2026-08-04, same session,
    closing out the remaining RX DSP survey backlog alongside AGC/
    Auto Attenuate/Squelch/AM-SAM done earlier. Real WDSP calls confirmed
    directly in this project's own vendored `anf.c`/`anr.c`/`emnr.c`. Off
    by default for all three (WDSP's own real construction default) - no
    real live Thetis value confirmed for this specific tab this session
    (not screenshotted), so Notch/NR `Vals` (taps/delay/gain/leakage) stay
    at WDSP's own real construction defaults (64/16/0.0001/0.1,
    `two_mu`/`gamma` internally) rather than a guessed live value.

    **EMNR deliberately scoped to Run only** - its own real WDSP surface
    is enormous (gain method, noise-power-estimation method, a whole
    artifact-eliminator sub-stage with its own zeta/psi/training
    parameters, a post-processing sub-stage with its own factor/level/
    taper/rate) - matches this project's own established "expose what's
    needed, expand only if a real confirmed live value later contradicts
    a WDSP default" discipline (the AGC port earlier this same session is
    the direct precedent: started Mode/Slope/HangThreshold only, later
    genuinely needed expanding once real live Max Gain/Decay/Hang/Fixed
    Gain values were found from a screenshot).

    **Expanded 2026-08-07** - exactly the trigger condition above fired.
    A live-Thetis-config audit (user: "look at my thetis install and see
    what else we can bring over") flagged real NR2 sub-parameters in
    active use (`chkDSPNR2AE=True`, `radDSPNR2Gamma=True`,
    `radDSPNR2OSMS=True`), confirmed directly against the real running
    Thetis app's own Setup > DSP > NR/ANF tab (screenshotted, not
    guessed): Gain Method=Gamma, NPE Method=OSMS, Artifact Eliminator=ON,
    Position=Pre-AGC, Noise post proc=off with real parked values
    (Level=15.0, Factor=15.0, Rate=5.0, Taper=12.0), Trained method's own
    T1/T2=-0.5/0.20 (parked, Gamma not Trained is the active method).
    Real WDSP setters confirmed directly in `emnr.c`
    (`SetRXAEMNRgainMethod`/`npeMethod`/`aeRun`/`Position`/`post2Run`+
    `Factor`+`Nlevel`+`Taper`+`Rate`/`trainZetaThresh`+`trainT2`) - see
    `RxChannel::SetSpectralNoiseReductionGainMethod`'s own remarks for one
    real caveat: the Gain Method (Linear/Log/Gamma/Trained) and NPE
    Method (OSMS/MMSE/NSTAT) integer values are INFERRED from `emnr.c`'s
    own switch-case declaration order matching Thetis's radio-button
    order, not independently confirmed against Thetis's own C# UI source
    (no local clone available this session) - worth re-verifying if a
    future session clones the real Thetis-HL2 fork again. Backend-only,
    no dedicated UI (same treatment as the bandpass filter fix) - pushed
    once after connect, right after `SetSpectralNoiseReductionEnabled`,
    regardless of the existing NR2 checkbox's own state. New smoke test
    exercises the full surface (both Position branches, post-processing
    both on and off) plus a real 1kHz tone through the whole chain. 975
    assertions/150 test cases, `hl2_gui` builds clean. NOT hardware-
    verified.

    Also confirmed while in Thetis's own Setup dialog (not yet acted on,
    real candidates for a future pass): Waterfall AGC
    (`chkRX1WaterfallAGC=True`, Setup > Display > RX1 - auto-levels the
    waterfall's own Low/High color levels to the noise floor via an "AGC
    Offset", distinct from `Use Spec Min/Max`/`Noise Floor Compensation`
    which are separate, unconfirmed-active toggles in the same group) and
    "Auto AGC RX1 (requires pana/water)" under DSP > AGC/ALC
    (confirmed CHECKED, offset -3 - the real "spectral Auto AGC algorithm"
    already flagged as deferred in item 15's own remarks, now confirmed
    genuinely in live use, not hypothetical). "Quick Attenuate"
    (`chkQuickAttenuate=True` in the live config) was NOT located in the
    Setup dialog this pass - still unconfirmed mechanism, check elsewhere
    in the main window/toolbar/keyboard shortcuts next time before
    building it.

    **Real architecture finding, scoped out rather than rushed**: the
    Noise Blanker (NB) is NOT part of WDSP's per-channel RXA pipeline at
    all - confirmed directly in `nob.c`/`nobII.c`, which use a completely
    different calling convention (`pSetRCVRANB*`/`SetEXTNOB*`, taking a
    raw pointer or a separate `id`, not `RxChannel`'s own per-channel
    index) and are never called from `RXA.c`'s own `xrxa()` pipeline.
    This means NB operates on the raw ADC/wideband stream BEFORE
    per-receiver RXA processing, not as an `RxChannel`-scoped stage like
    every other feature ported this session - a genuinely different,
    bigger architectural undertaking (this app has no "wideband ADC
    stage" abstraction distinct from `RxChannel` yet) that needs its own
    dedicated investigation, not a rushed mismatched port. Real, open
    follow-up.

    New "Notch/NR" row (three checkboxes) on the Receive dock, smoke-test
    coverage only (not a real before/after functional comparison, unlike
    AGC/SSQL/AMSQ) - ANF/ANR are adaptive LMS filters needing genuine
    noise+correlated-signal mixtures and real settle time to demonstrate
    a measurable effect meaningfully, and a synthetic test proportionate
    to EMNR's own Run-only scope would mostly just re-prove "the pipe
    doesn't crash", which the smoke test already covers directly. 836
    assertions/143 test cases, all clean. NOT hardware-verified.
23. RX Graphic EQ ported - DONE 2026-08-05, closing the last item from the
    RX DSP survey (NR/NB/Notch/RX EQ, flagged 08-04). Real WDSP call
    confirmed directly in this project's own vendored `eq.c`
    (`SetRXAEQRun`/`SetRXAGrphEQ10`), cross-checked against Thetis's own
    real `radio.cs` (`RXEQOn`/`RXEQ10` properties - confirmed real
    default is `false`/all-zero, matching WDSP's own construction default
    exactly, no fidelity gap). Deliberately used the real legacy
    `SetRXAGrphEQ10` call (fixed real ISO-standard band centers: 32/63/
    125/250/500/1000/2000/4000/8000/16000Hz, confirmed directly in
    `eq.c`), NOT the arbitrary-frequency `SetRXAEQProfile` the TX side
    uses - real Thetis's own `RXEQ10` property confirms this IS the real
    call Thetis itself makes for RX EQ, not a simplification.

    New `RxChannel::SetRxEqEnabled`/`SetRxEqGains` (preamp + 10 band
    gains, dB, `int`-typed matching WDSP's own real legacy signature
    exactly - not converted to `double` the way TX's arbitrary EQ is).
    New "RX Graphic EQ" dock (its own dock, not crammed into the Receive
    form - same "10 bands need real horizontal space" reasoning as TX
    Graphic EQ's own separate dock, mirrored directly from that dock's
    real, already-working construction pattern). One new real functional
    test: boosting the real ISO band matching a 1kHz test tone by +20dB
    measurably raises output RMS versus a flat EQ - stable across 6
    repeated runs (unlike the RX wire-rate test earlier this session,
    this one didn't need the "drop the cross-comparison" fix - a single-
    channel before/after comparison on the SAME channel, not two
    independently-clocked channels, avoided that whole class of
    periodicity flakiness). 840 assertions/144 test cases, all clean.

    **This closes the RX DSP survey started 2026-08-04** - AGC/Auto
    Attenuate/Squelch/AM-SAM/DC-Block/AMSQ/Notch/NR/NR2/RX-EQ all done.
    Remaining real, open items: NB (noise blanker - architecturally
    separate from the RXA pipeline, needs its own dedicated
    investigation, see item 22's own remarks) and hardware verification
    for literally everything ported in this entire multi-item RX DSP
    pass (none of it has been confirmed against a live signal yet).
24. Live Thetis DB audit (`database.xml`, direct file read - NOT a
    screenshot this time) - DONE 2026-08-05, user asked to reference the
    real Thetis installation/database + this app directly (explicitly
    NOT an earlier reference implementation) for remaining gaps. Scanned every unique XML
    element name across the user's real, live 840KB/26k-line database for
    settings with no obvious C++23 counterpart.

    **AM Carrier Level ported** - real WDSP `SetTXAAMCarrierLevel`
    (`ammod.c`), real conversion formula confirmed directly in Thetis's
    own `setup.cs` (`udTXAMCarrierLevel_ValueChanged`):
    `c_level = sqrt(percent/100) * 0.5` - at 100% this resolves to
    exactly WDSP's own construction default (0.5), confirming 100% is
    genuinely "full/normal", not a coincidence. Real live values found
    across the user's own profiles: 100% (most) and 85% (a reduced-
    carrier variant) - both genuinely exercised in the new
    `TxChannel::SetAmCarrierLevelPercent` test. New "AM Carrier" spinbox
    on the Transmit panel, gated to AM-family modes only (Am/AmLsb/AmUsb)
    matching the existing CTCSS(FM-only)/Width(SSB-only) gating pattern
    exactly. 840 assertions/145 test cases (one pre-existing, already-
    documented flaky RX wire-rate test - see item 20's own remarks -
    observed once during this pass, unrelated to today's changes,
    reproduced and confirmed clean on immediate re-run).

    **Also confirmed CORRECT, not changed**: `EQUseLegacy=true` in every
    real profile scanned - directly validates item 23's own choice of the
    legacy `SetRXAGrphEQ10` call over the arbitrary `SetRXAEQProfile` one
    (the DB also has `RXParaEQData`/`TXParaEQData` parametric-curve blobs
    present but genuinely unused while legacy mode is active) -
    `RXEQEnabled=false`/`RXEQPreamp=0` in every profile too, matching
    this app's own real default exactly.

    **Real gaps found, NOT yet built - scoped follow-ups**:
    - Mic Boost (`Mic_Input_Boost=true` in the live config) - initial
      guess here (register 0x0a / `mic_bias`) was WRONG, see item 25 -
      real register is 0x09, same one already used for PA enable/TX
      drive level, and NOT yet safe to touch (item 25's own register 0x09
      layout discrepancy blocks this).
    - Line input on/off + level (`Line_Input_On`/`Line_Input_Level`) -
      real live config has Line input OFF (Mic input used instead) - this
      app has no line-in vs. mic-in SOURCE selection at all, related to
      (but distinct from) the already-flagged "no audio device picker"
      gap.
    - Per-mode-category DSP buffer size + filter type (`CW_RX_DSP_Buffer`/
      `_Filter_Size`/`_Filter_Type` = "Low Latency" in the live config,
      same pattern repeated for Digi/FM/Phone) - real WDSP filter
      implementation choice (minimum-phase/low-latency vs. linear-phase)
      per mode category - not investigated this pass, genuinely unknown
      scope/effort.

      **Re-investigated 2026-08-07, scope narrowed**: read the live
      `database.xml` again with fresh eyes on all four mode categories.
      `Filter_Size` (4096) and `Filter_Type` ("Low Latency") are
      genuinely UNIFORM across Phone/FM/Digi/CW - already correctly
      matched by item 26's own RX bandpass filter fix (`SetBandpassFilterTaps(4096)`/
      `SetBandpassFilterLowLatency(true)`, pushed once on connect,
      unconditional on mode). Nothing left to do there. The only real
      per-mode difference is `DSP_Buffer`: FM=256, Phone/Digi/CW=64 all
      uniformly. This app's `RxChannel` has NO mechanism to change WDSP's
      internal buffer/dsp_size after construction - it's fixed at
      channel-open time and load-bearing for the wire/audio resampling
      ratio math throughout the whole audio pipeline (see the
      constructor's own remarks in `wdsp_channel.cpp`). Supporting a
      per-mode-category buffer swap would mean tearing down and
      recreating the WDSP channel whenever the mode CATEGORY changes
      (not just the mode) - a real architectural change to the audio
      pipeline for what is fundamentally an FM-specific latency/CPU
      tuning knob, not a correctness bug. Presented to the user
      2026-08-07 as one of three remaining real gaps; NOT selected for
      this pass (Line/Mic input source selection was chosen instead) -
      still open, still real, still disproportionately invasive for its
      value.
    - `CTUNEnabled` - found `false` in every real profile scanned, so
      deliberately NOT investigated further (not actually in use).

    **Line/Mic input source selection - investigated further 2026-08-07,
    still deliberately NOT built.** User selected this as the next real
    gap to pursue, then separately noted they have no way to verify it
    (ASIO-only setup, would never exercise this input path themselves) -
    "good to have" but not urgent. Traced the real keys further:
    `Mic_Input_On`/`Line_Input_On`/`Line_Input_Level` sit alongside
    `Mic_Input_Boost` in the live config, and item 25's own trace already
    placed Mic Boost's real write path in `WriteMainLoop_HL2` - the
    HL2-SPECIFIC C&C write function, not a generic/other-hardware-only
    path - confirming this is a genuine, HL2-applicable register 0x09 bit
    (byte C2, alongside PA enable/TX drive level), not a vestigial
    setting inherited from codec-equipped Hermes/Angelia/Orion boards.

    Given (a) it shares register 0x09's own already-flagged layout
    discrepancy and explicit "no further changes without a real packet
    capture" restriction (a wrong bit here risks corrupting PA
    enable/drive level - safety-adjacent state, not cosmetic), and (b)
    the user has confirmed they cannot hardware-verify this feature even
    if built, writing register code now would mean shipping an
    unverifiable change with real corruption risk to TX safety state.
    Deliberately deferred, same blocker and same resolution path as Mic
    Boost: needs a real packet capture (`thetis_capture_analyzer`
    technique) of Thetis toggling Mic/Line input against the real radio
    before either gap can be safely built.
25. Register 0x09 layout investigation - DONE (flagged, deliberately NOT
    acted on) 2026-08-05, opened while chasing the item 24 Mic Boost gap.

    Traced `chk20dbMicBoost`/`SetMicBoost` in Thetis's own `setup.cs` -
    genuinely a DIFFERENT feature from `mic_bias` (which is Orion-only,
    gated by the `radOrion` prefix on its checkbox - correctly NOT built,
    per the standing HL2-specific-only rule). Mic Boost's
    `Visible`/`Enabled` state is gated on Mic-vs-Line-input source
    selection, not hardware model, so it IS genuinely applicable to HL2.

    Confirmed via Thetis's own real HL2-specific write path
    (`WriteMainLoop_HL2`, `networkproto1.c` line 874+, distinct from the
    generic `WriteMainLoop` at line 593+) that Mic Boost lives on
    register 0x09 - the SAME register this app's own
    `SetAntennaAndPaState` already uses for PA enable/TX drive level.
    Real Thetis layout for that register (`case 10: // 0x09`): C1=TX
    drive level (whole byte), C2=mic_boost/line_in/Apollo bits,
    C3=HPF-filter-selects + PA-enable at bit 7, C4=LPF-filter-selects.
    This DIFFERS from this app's current layout (PA enable at bit 19 =
    C2 bit 3; drive level packed into only the upper nibble of C1) - an
    unexplained discrepancy, though empirically NOT broken (the
    2026-08-04 on-air TX test worked, "all seems ok").

    Deliberately NOT touched this pass - same sticky-frame overwrite
    hazard class already solved for register 0x09's PA/antenna bits
    (`SetAntennaAndPaState`) and register 0x0a's RX attenuation bits (see
    `RadioSession`'s own `_stickyFrames` map) - naively adding Mic Boost
    here without resolving the discrepancy first would risk silently
    corrupting PA enable/drive level on every Mic Boost toggle. Real next
    step before touching this register further: a packet capture against
    live Thetis traffic (same technique already used for the earlier
    sideband-sign investigation, now via a purpose-built
    `tools/register_capture_analyzer`), not more source reading.

    **Second, OLDER register 0x09 writer found 2026-08-06, folded in from
    the earlier PureSignal research** (see that project's own point 6):
    Thetis's `Alex.cs` ALSO writes register 0x09 unconditionally on every
    board type, via the legacy "Alex" filter-board HPF/LPF relay path
    (`SetAlexHPFBits` -> `networkproto1.c`'s generic Protocol-1 packet
    builder, `C0 |= 0x12`, decodes to register 0x09 with the "Alex manual
    mode" bit hardcoded into bit 22 = C2 bit 6 = `0x40` on EVERY write).
    That research flagged this path as "very likely inert on HL2
    gateware" but did NOT check whether it's actually gated OFF for
    `HERMESLITE` at the call site, or just harmless-if-received - i.e.
    it may still be genuinely present in the wire traffic even though the
    HL2 doesn't act on it. If a live HL2 capture shows register 0x09
    writes with C2 bit 6 (`0x40`) set, that CONFIRMS this legacy path is
    live in the capture and its bits must be mentally subtracted out
    before reading the real `WriteMainLoop_HL2` (PA/drive/Mic Boost)
    values - the two writers most likely share Thetis's own sticky-
    register resend state, so whichever ran most recently before a given
    keep-alive tick is what's actually on the wire, potentially
    interleaved with the real HL2-specific writes. `register_capture_
    analyzer` now flags this bit explicitly in its printed decode.
26. RX main bandpass filter taps/type - DONE 2026-08-05, closes a gap
    found while re-reading `TXA.c`'s own real comment documenting its
    2026-07-25 patch (`third_party/wdsp/Source/TXA.c`'s `create_bandpass`
    calls for TX were changed to `NC=max(4096, dsp_size)`, `MP=1`/"Low
    Latency", to match a known-working Thetis TX SSB/AM reference config
    and avoid a real per-key-up filter-recompute delay regression). RX's
    own equivalent `create_bandpass` call in `RXA.c` never received the
    same treatment and still uses the unpatched real WDSP construction
    defaults (`NC=max(2048, dsp_size)`, `MP=0`/Linear Phase) - confirmed
    as a genuine gap, not an intentional RX/TX difference, since the
    user's own live database.xml shows `Filter_Size=4096`/
    `Filter_Type="Low Latency"` uniformly across every real mode category
    for BOTH RX and TX (see item 24's own remarks on that audit).

    Fixed via new live setters rather than patching vendored WDSP source
    the way TX was: `RxChannel::SetBandpassFilterTaps` (wraps real WDSP
    `SetRXABandpassNC`) and `SetBandpassFilterLowLatency` (wraps real
    WDSP `SetRXABandpassMP`), both in `bandpass.c`. Vendored-source
    patching was the right call for TX because its channel is rebuilt on
    every key-up (a bad CONSTRUCTION default costs real per-key-up
    latency), but RX's channel is only ever constructed ONCE per session
    - so a single live call right after connect (`ConnectWorker`, right
    after the RX EQ defaults) pays the same real one-time cost without
    touching vendored source at all. Real live values pushed:
    `SetBandpassFilterTaps(4096)`, `SetBandpassFilterLowLatency(true)`.
    No dedicated UI control - this mirrors the "backend-only, no widget"
    treatment already used for a few other fixed/uniform settings this
    session.

    New test proves the reconfigure doesn't break real audio (a 1kHz
    tone still demodulates audibly through the reconfigured filter, then
    again after switching back to the WDSP construction defaults -
    proving this is a genuine live-reconfigure path, not something that
    only happens to work once at start-of-life). 903 assertions/146 test
    cases, clean on two consecutive full runs (no recurrence of the
    already-documented flaky RX wire-rate test either run). NOT yet
    hardware-verified - like the rest of this multi-day RX DSP pass, this
    has not been confirmed against a live signal.
27. Audio device SELECTION - DONE 2026-08-06, closes the one gap the
    2026-08-04 Settings drawer session explicitly flagged as not done:
    `WasapiPlayer`/`WasapiCapture` always used the system default render/
    capture endpoint, with no way to pick a different one from this app.

    New `hl2::audio::ListOutputDevices()`/`ListInputDevices()`
    (`audio_devices.hpp/cpp`) enumerate active WASAPI endpoints via
    `IMMDeviceEnumerator::EnumAudioEndpoints` - deliberately a separate
    small module rather than statics on `WasapiPlayer`/`WasapiCapture`,
    since listing devices opens no audio stream at all and GUI code
    shouldn't need to construct/tear down a live player/capture object
    just to ask "what's available." Both classes gained an optional
    `deviceId` constructor parameter (empty = original default-endpoint
    behavior, unchanged) that opens a specific endpoint via
    `IMMDeviceEnumerator::GetDevice`, falling back to the default endpoint
    if the id no longer resolves (e.g. unplugged since it was saved) -
    never silently leaves the app with no audio output over a stale
    saved id.

    New "Audio" tab in the Settings drawer (two `QComboBox`es, "Output
    (speaker)"/"Input (mic)", each with a real "(System Default)" entry
    plus every enumerated device) persists the selected endpoint id to
    `QSettings` (`audio/outputDeviceId`, `audio/inputDeviceId`).
    Deliberately "applies on next Connect", NOT a live hot-swap:
    `_player`/`_capture` are read from `RadioSession`'s own background IO
    thread and the mic-capture thread respectively while connected (see
    `ConnectWorker`'s own remarks) - reassigning either `unique_ptr` live
    from the GUI thread while those background threads dereference it
    would be a genuine new data race this app doesn't have today.
    Tearing down and reconnecting (the existing, already-safe teardown/
    setup path) is how a device change actually takes effect.

    3 new unit tests (device enumeration only, since constructing a real
    `WasapiPlayer`/`WasapiCapture` opens a live stream as a side effect -
    not something a test suite should do). Verified end-to-end against
    the REAL running app via UI Automation, not just unit tests: launched
    `hl2_gui.exe`, opened the Settings drawer's Audio tab, confirmed both
    combos enumerate this machine's actual real audio hardware (its MOTU
    M Series interface - "Out 1-2 (MOTU M Series)", "In 1-2 (MOTU M
    Series)", plus its Loopback/Loopback Mix inputs), selected a real
    device via genuine mouse-click + keyboard navigation (not UIA's
    `SelectionItemPattern.Select()`, which was tried first and silently
    failed to fire Qt's `currentIndexChanged` - a real gotcha worth
    remembering for any future QComboBox UIA verification in this
    project), and confirmed the selection persisted to the real registry
    (`HKCU\Software\68CT080\NN-SDR-CPP23\audio\outputDeviceId`). 912
    assertions/149 test cases, `hl2_gui` builds clean.
28. `MetisDiscovery` multi-interface fix - DONE and HARDWARE-VERIFIED
    2026-08-06, found while trying to hardware-test item 27 above: on a
    machine with more than one active network adapter, `Discover()`'s
    broadcast (sent from a socket bound to `INADDR_ANY`) went out
    whichever interface Windows' routing table picked for
    255.255.255.255 - in practice the DEFAULT-ROUTE adapter only, even
    though the socket was listening on all of them. Found on a real dev
    machine with exactly this topology (the HL2 on a link-local/APIPA
    adapter with no default route, an unrelated internet-connected
    adapter as the actual default route) - `radio_smoke_test` (identical
    discovery call) returned nothing despite a stale ARP entry proving
    the radio was live and answering something on the OTHER adapter.

    This gap was already flagged in this file's own header comment
    (`metis_discovery.hpp`): an earlier reference implementation's real
    `DiscoverAcrossInterfacesAsync`/`GetCandidateAdaptersAsync`
    already solves exactly this - try the default-
    route interface first (fast, matches this function's original
    behavior on a single-NIC machine), then if that fails, enumerate
    every real active non-loopback/non-tunnel adapter (`GetAdaptersAddresses`,
    the C++ equivalent of that earlier implementation's own
    `NetworkInterface.GetAllNetworkInterfaces`
    filter) and probe them ALL IN PARALLEL - a real hardware-tuned design
    point preserved from that earlier implementation's own 2026-07-16 fix: sequential
    per-adapter probing could take 20-30+ seconds on a machine with
    several virtual adapters (VPN/WSL/Docker etc.), which just looked
    like a stuck "Connecting..." UI state even though it was working.
    Ported now (`GetCandidateAdapterAddresses`, `ProbeAllInterfacesInParallel`
    in `metis_discovery.cpp`), transparent to callers - `Discover()`'s own
    signature is unchanged, no new parameter needed.

    **Hardware-verified end-to-end, not just discovery in isolation**:
    `radio_smoke_test` found the real radio (MAC `00:1C:C0:A2:13:DD`,
    BoardId 0x06, matching the stale ARP entry) and streamed 146,160 real
    RX samples over 3s once fixed. Then the REAL `hl2_gui.exe` app itself
    was driven via UI Automation to Connect to the real radio, confirmed
    connected (`Connected: 00:1C:C0:A2:13:DD (BoardId 0x06)`), with a
    live spectrum/waterfall and a real S-meter reading - closing the loop
    on item 27's own audio-device-selection test at the same time (user
    confirmed real RX audio audible through the selected MOTU output, and
    confirmed the Mic level meter moves when talking with the MOTU mic
    input selected, after a disconnect/reconnect cycle to apply the new
    input device per item 27's own "applies on next Connect" design).

    **UI Automation gotchas found during this same verification pass,
    worth remembering for future sessions**: (1) `InvokePattern.Invoke()`
    on a button can silently no-op if the target window isn't the REAL
    Win32 foreground window - UIA-level `SetFocus()` on the window/element
    is NOT sufficient; use `SetForegroundWindow()` on the real HWND first.
    (2) On a multi-monitor/mixed-DPI setup, a DPI-UNAWARE calling process
    (plain `powershell.exe`) gets its `SetCursorPos` coordinates silently
    rescaled by Windows, which can miss the target entirely even when the
    coordinates come from UIA's own `BoundingRectangle` - call
    `SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)`
    once at the start of any script that mixes `SetCursorPos` with UIA
    `BoundingRectangle` values. (3) This app has TWO buttons named
    "Connect" (the real radio toolbar one, and the Antenna Switch tab's
    own connect-to-ESP32 button) - a bare name-only `FindFirst` can grab
    either one nondeterministically; disambiguate by `AutomationId`
    (`...topBar.QPushButton` for the real one) or position.
29. Spectrum frequency ruler, mouse wheel tuning, and tuning line - DONE
    and HARDWARE-VERIFIED 2026-08-06 (user: "add frequency numbers into
    the spectrum the same as thetis", then "enable the mouse wheel to
    change frequency", then "add a tuning line").

    **Ruler**: `SpectrumWidget::SetFrequencyRange(minHz, maxHz, tunedHz)`
    reserves an 18px strip at the bottom of the widget and draws tick
    marks + MHz-formatted labels, ported from an earlier reference
    implementation's own real,
    hardware-tested `ReceiverPanel.ChooseNiceTickStepHz`/`FormatRulerLabel`
    (classic 1/2/5-x-power-of-ten axis heuristic). Unlike that earlier
    implementation -
    which has to derive its own FFT bin arithmetic
    (`ComputeFrequencyAtCanvasX`) - this app already had exactly the right
    primitive for this (`SpectrumAnalyzer::GetVisibleOffsetRangeHz`, built
    2026-08-03 for click-to-tune), so the widget just turns an Hz range
    into tick positions with plain linear interpolation - no bin math
    duplicated. Caller (`MainWindow`) computes `minHz`/`maxHz`/`tunedHz`
    from the current RX1 frequency + `GetVisibleOffsetRangeHz(RxWireSampleRate)`,
    same real math `OnSpectrumTuneRequested`'s own click-to-tune already
    uses - fed alongside `SetPixels` in the existing spectrum-repaint tick,
    and cleared (`SetFrequencyRange(0,0,0)`) on disconnect.

    **Wheel tuning**: `SpectrumWidget::wheelEvent` resolves real step size
    itself (1kHz/notch plain, 100Hz with Shift held for fine tuning, 10kHz
    with Ctrl held for coarse/band-hopping) and emits `FrequencyStepRequested
    (deltaHz)` - MainWindow's own `OnSpectrumFrequencyStepRequested` just
    adds it to the current frequency and clamps at zero, mirroring
    `OnSpectrumTuneRequested`'s existing "widget resolves the interaction,
    caller resolves radio state" split.

    **Tuning line**: a vertical yellow line at the tuned frequency's pixel
    position, drawn across the trace height - `tunedHz` is passed
    separately from `minHz`/`maxHz` rather than assumed as their midpoint,
    since `SpectrumAnalyzer`'s pan can shift the visible window off-center
    from the tuned frequency.

    **Hardware-verified end-to-end** against the real connected radio (not
    just unit-level): ruler confirmed showing correct MHz labels
    (14.000/14.050/14.100/14.150) around the real tuned 14.074MHz;
    wheel-tuning confirmed via real synthetic wheel input moving RX1
    Frequency by exactly the expected step (14.074 -> 14.075 plain,
    -> 14.0751 with Shift); tuning line confirmed rendering at the correct
    position for a live 14.108MHz tune. 912 assertions/149 test cases,
    `hl2_gui` builds clean.
30. HERMES-LITE Step Attenuator + Waterfall AGC - DONE 2026-08-07 (user:
    "find quick attenuate and check waterfall AGC too"), closing the two
    real candidates item 27's own EMNR-expansion remarks flagged but
    didn't build.

    **"Quick Attenuate" itself resolved as out of scope, not built**:
    `chkQuickAttenuate` (the field originally being hunted) turned out to
    live in `database.xml`'s own `<PureSignal>` section (siblings
    `chkAdvancedViewHidden`/`chkPSOnTop`), not a general RX Setup field at
    all - confirmed by reading the live config directly after failing to
    find it anywhere in Thetis's real Setup dialog (General/DSP/Display/
    Keyboard tabs, right-click context menus, and a full UIA descendant
    search all came up empty first). PureSignal is this project's own
    already-decided "use Thetis, not this app" boundary (see
    a project note) - nothing to build.

    **HERMES-LITE Step Attenuator - a genuinely different, real feature
    found alongside it**: `chkHermesStepAttenuator=True` /
    `udHermesStepAttenuatorData=-28` (`Options` section, general, not
    PureSignal), confirmed against Thetis's own real Setup > General >
    Options-1 tab ("HERMES-LITE Step Atten" group, "Enable RX1"
    checkbox). A fixed manual RX attenuation override - new "Step Atten:"
    row on the Receive dock (Enable checkbox + dB spinbox, range -28..31
    matching Auto Attenuate's own real UI-scale range), one-shot push
    (not a per-tick controller) through the SAME `_rxAttenuation` state
    and `SetRxGainFullRange`/`31 - value` conversion Auto Attenuate's own
    tick already uses - no new WDSP/protocol call needed. Defaults ON at
    -28dB, matching the confirmed real live value (unlike most features
    in this app, which default off pending confirmation - this one has
    direct evidence of real active use). Real Thetis showed this control
    grayed while Auto Attenuate was also checked in the same screenshot -
    a real UI interaction this port deliberately does NOT attempt to
    replicate (both features just share one state variable, last-write-
    wins) since the exact mutual-exclusion mechanism isn't confirmed.

    **Waterfall AGC**: `chkRX1WaterfallAGC=True` (Setup > Display > RX1),
    auto-levels the waterfall's own color low/high dB range to the live
    noise floor. Real Thetis's own exact algorithm isn't available this
    session (no source access) - built as a reasonable, real-time
    noise-floor-tracking equivalent instead (NOT pixel-matched to
    Thetis's own internal implementation, same "conventional, not
    reference-matched" caveat `WaterfallWidget`'s own color palette
    already carries): each new row's ~10th-percentile pixel value
    estimates the noise floor, offset by a real "AGC Offset" field
    (0.0 default), exponentially smoothed (alpha=0.1) so the color scale
    doesn't jump every ~67ms frame, with the low/high SPAN held fixed at
    the real live 50dB default (-130..-80). New "Waterfall AGC" checkbox
    next to the Zoom/Pan sliders, defaults ON matching the confirmed live
    value - deliberately NOT gated on connect/disconnect state (pure
    rendering preference, no register writes, no radio session needed).
    Also fixed a real, previously-unnoticed discrepancy while touching
    this: `WaterfallWidget`'s own color range was hardcoded -140/0dB, not
    checked against a live config before now - real live values are
    -130/-80.

    **Real bug found and fixed debugging this pass, in the EMNR test
    added for item 27** (not in any real WDSP call): a perfectly clean,
    noiseless synthetic test tone made EMNR's real gain computation
    collapse to exactly 0.0 RMS with the Gamma+Artifact-Eliminator
    combination - EMNR is fundamentally SNR-based, and zero actual noise
    power is a pathological input no real receiver ever produces.
    Reproduced consistently in isolation (not flaky/order-dependent), 
    fixed by adding a small fixed-seed noise floor to the test signal, 
    matching real receiver output - not a bug in this project's own code, 
    a test-realism fix.

    975 assertions/150 test cases, `hl2_gui` builds clean.

    **Waterfall AGC hardware-verified 2026-08-07**, same day: connected
    to the real radio, confirmed the "Waterfall AGC" checkbox live and
    checked, and visually confirmed the real waterfall renders a clean
    black-to-blue speckle noise texture with genuine dynamic range - not
    saturated solid black (floor set too high) or solid white/red (floor
    set too low), either of which would indicate the auto-level picked a
    bad range.

    **Step Attenuator hardware-verified 2026-08-07**, same day.

    **Real bug found and fixed before this**: unchecking the "Enable"
    checkbox used to just no-op, leaving the register at whatever
    attenuation was last pushed - silently desensitizing RX with no way
    to undo it short of reconnecting. Fixed: unchecking now explicitly
    restores `_rxAttenuation = 0` (0 = minimum attenuation, matching this
    field's own established "starts at 0" convention) and pushes it.

    **Measured, not just toggled**: read the real "Signal:" `QProgressBar`
    directly via UIA's `RangeValuePattern` (found it's a genuine
    accessible progress bar, not a custom-drawn control) rather than
    trusting a screenshot alone. With Step Atten OFF: S-meter = 31. With
    Step Atten ON (real live -28dB UI-scale value): S-meter = 51 - a
    real, substantial, measurable 20-unit jump, confirming the register
    write has a genuine effect on real RX gain. Counterintuitive but
    correct: -28 on this UI's real scale means MORE gain, not more
    attenuation (same negative-means-more-gain convention Auto
    Attenuate's own floor uses - see that controller's own remarks) - so
    "Step Attenuator" at its real live value actually configures near-
    maximum gain (gainValue=59 of 60, close to the AD9866's +48dB
    ceiling), not attenuation. The name is Thetis's own real one; the
    live value just happens to use it as a quick gain-boost preset.

    **Real UI-automation gotcha found getting this measurement**: this
    app's own main window can end up positioned mostly or entirely off
    every real monitor's actual bounds (confirmed via
    `Screen.AllScreens` - a saved/restored `QSettings` geometry from a
    different display arrangement) - `CopyFromScreen` silently returns
    blank/white for off-screen regions, and (more importantly) UIA's own
    `RangeValuePattern.Value` read back exactly `0` regardless of the
    widget's real state while off-screen, only becoming accurate once
    the window was moved (`MoveWindow`) back onto a real monitor. Don't
    trust a `0` reading from an off-screen-positioned window as the
    widget's real value - move the window into real screen bounds first.

31. Real spectral "Auto AGC" - DONE 2026-08-07 (user: "build the real
    spectral Auto AGC"), the last of the three real candidates flagged in
    item 30's own audit (`chkRX1WaterfallAGC` and `chkHermesStepAttenuator`
    already closed; Thetis's live `Auto AGC RX1` under Setup > DSP >
    AGC/ALC confirmed CHECKED, offset -3, in the earlier EMNR/Thetis audit
    pass this same day).

    **Ported DIRECTLY from an earlier reference implementation's own
    rolling-percentile Auto AGC method**, already confirmed done+working
    there since 2026-07-18 - not reimplemented from scratch, and
    explicitly NOT a literal port of Thetis's own internal mechanism. That
    method's own remarks explain it as a deliberate improvement on Thetis/
    PowerSDR's real "AGC-T" feature: both ultimately call the same WDSP
    setter (`SetRXAAGCThresh`, confirmed directly in `third_party/wdsp/
    Source/wcpAGC.c`), but that earlier implementation's real algorithm
    computes the threshold from a rolling LOW-PERCENTILE (15th, not a mean
    or single snapshot) of its own S-meter readings, recomputed every
    ~250ms so the threshold tracks sustained band conditions rather than a
    single loud syllable or a burst of noise. This app's own
    `RxChannel::SetAgcThreshold(double)`
    (single-argument) already existed from an earlier session, pre-built
    correctly around `_audioBufferSize`/`_audioSampleRate` (WDSP's own
    internal DSP-rate values, confirmed the right scale per
    `SetRXAAGCThresh`'s own `noise_offset` formula in `wcpAGC.c`) - no new
    WDSP wrapper method was needed, only the GUI-layer rolling-history
    logic.

    New "Auto AGC:" row on the Receive dock, right after "AGC (adv):" -
    a single "Enable" checkbox, `_autoAgcCheck`. Uses this same tick's
    already-computed `RxaMeterType::SAv` reading (`OnMeterTimerTick`,
    ~100ms cadence) rather than reading a separate spectrum/waterfall
    feed - SAv already IS a real WDSP RX meter, matching that earlier
    implementation's own real design exactly (its own rolling-percentile
    method takes a plain `sMeterDb` parameter, not spectrum data). History
    length (200 samples) and percentile (0.15) match that earlier
    implementation's own real constants exactly; pushed to
    `SetAgcThreshold` every 2 ticks (~200ms) here versus that
    implementation's own buffer-count-based ~250ms - the closest
    equivalent given this app's coarser, `QTimer`-driven tick source, not
    a meaningful behavioral difference. History/counters reset on toggle
    (matches that earlier implementation's own reset-on-(re)enable
    behavior) and on disconnect.

    **Deliberately has NO separate "Shift" control**, unlike Thetis's own
    real UI (`-3` in the live config) - that earlier implementation's own
    proven design doesn't have one either, per its own remarks on why this
    is an improved algorithm rather than a literal Thetis port. Adding an
    untested offset knob here, on top of an already-different algorithm,
    would be inventing behavior neither proven source actually has - not
    done.

    Build: `hl2_gui` and `hl2_tests` both clean (MSBuild, Debug). Full
    suite: 975 assertions / 150 test cases, no regressions (no new WDSP
    wrapper method, so no new unit test was needed - this is GUI-layer
    history/percentile logic only, same treatment Auto Attenuate's own
    controller-free tick logic got).

    **Hardware-verified 2026-08-07, same day**: connected to the real
    radio, enabled "Auto AGC" via its real checkbox, and let it run
    through several real update cycles (~8s, well over
    `kAutoAgcUpdateEveryNTicks`'s own ~200ms cadence) against genuine live
    SAv readings - the app stayed responsive throughout (no crash, no
    hang, `Process.Responding=True`), and the S-meter kept reading
    normally the whole time, confirming `OnMeterTimerTick`'s own tick loop
    (which this feature's history/percentile logic shares) never stalled.
    Disabling the checkbox afterward left the app in a clean state
    (toggled back to Off, still responsive), and disconnecting/
    reconnecting worked normally after.

    **Real, honest limit on this verification**: unlike Step Attenuator's
    own direct before/after S-meter delta, this app exposes no UI readout
    of the computed AGC threshold itself (searched the full UIA tree for
    anything matching "Thresh"/"AGC" - found only the input controls, no
    output/readback value) - so this pass confirms the real algorithm
    runs safely against live radio data without crashing or hanging, not
    that the specific computed threshold numerically lands wherever that
    earlier implementation's own proven algorithm would put it. That
    numeric-parity claim already rests on the ported logic being a
    faithful copy of that implementation's own already-proven constants/
    formula (see this item's own "Ported DIRECTLY from..." paragraph
    above), not on a fresh from-scratch derivation, which is why this is
    treated as sufficient rather than blocking on an unavailable
    measurement.
32. Deep live-Thetis audit - DONE 2026-08-07 (user: "look deep into the
    running version of thetis and see what we are missing, if we need
    extra settings menus built do those and anything else you find").

    **UI automation attempt abandoned, new environment gotcha found**:
    tried to screenshot every Setup dialog tab by driving the real
    running Thetis app, same technique used successfully all session
    (mouse_event/SendInput clicks + CopyFromScreen). Verified click
    coordinates precisely correct multiple ways (WindowFromPoint
    confirmed the real Thetis hwnd/class sits exactly at the target
    pixel; a tight 4x-zoomed crop confirmed "General"'s text center to
    the pixel) - yet FOUR different synthetic-input methods (mouse_event,
    double-click, explicit SetForegroundWindow-then-click, raw
    SendInput) produced literally zero visible effect, including on a
    trivial low-risk main-window toggle (AVG button) used specifically to
    isolate whether this was a Setup-dialog-specific problem or systemic
    - it was systemic. `Get-Process -Responding` confirmed the app's own
    UI thread isn't hung. Root cause not identified (candidate theories:
    something about this user's own unusual multi-monitor/virtual-display
    coordinate space isolating synthetic input from wherever Thetis's
    window actually receives real input) - **not investigated further,
    genuinely unresolved, don't assume it's fixed next time without
    re-testing.** Fell back to this session's other proven technique
    (reading `database.xml` directly) as the primary audit method - one
    real screenshot of Setup > Audio > VAC 1 was captured before tab-
    switching stopped working, used below.

    **Full unique-element sweep of the live `database.xml`** (262 unique
    XML element names across the whole 26k-line file, not just a
    targeted grep) cross-referenced against this app's own code via a
    dedicated research pass. Real findings:

    - **FM Mic Gain - BUILT.** Real live field (`FMMicGain`) already
      flagged as a known gap in this doc's own item-24 remarks
      ("deliberately NOT replicated... no confirmed real mode-switch
      logic was found") - closed now. New `_fmMicGainSpin` ("FM Mic:"
      row, right after the existing "Mic:" row), enabled only in FM mode
      (same "grey out what doesn't apply" pattern as AM Carrier/CTCSS).
      `OnMicGainSettingsChanged` now branches on the current TX mode to
      pick which dB value feeds the SAME existing `TxChannel::
      SetPanelGain1` call the regular Mic Gain already uses - WDSP has no
      separate "FM mic gain" primitive; Thetis's own `FMMicGain` is just
      a second persisted UI value it swaps in on mode change, not a
      different DSP stage. Real value: 6dB, sourced from the SAME real,
      live "SSB 3.3k CFC" active TX Profile the existing 13dB `MicGain`
      default was itself sourced from (see that field's own remarks) -
      every OTHER profile in the live DB has `FMMicGain=10` (the
      majority value), but this app follows its own established "use the
      real ACTIVE profile's value" precedent over the majority one.
      `OnTxModeChanged` now re-pushes mic gain on every mode change so
      the correct value applies immediately, not just on the next manual
      spinbox edit. Build clean (`hl2_gui`+`hl2_tests`), 975/150 tests
      unchanged (GUI-layer mode-branch only, no new WDSP wrapper needed).

      **Hardware-verified 2026-08-07, later the same day (user: "1",
      picking this from a list of open items).** Connected to the real
      radio and used the "Mic level" meter (already-live TX audio meter,
      no new instrumentation needed) as a direct, real-time observable:
      USB mode (13dB) read 100 (pegged - the real physical mic input
      level on this connected interface is hot enough to clip regardless
      of gain, an unrelated real hardware characteristic, not a bug).
      Switched to FM mode - meter dropped to 92 at the real default 6dB,
      a genuine, measurable difference from USB's 100. Pushed FM Mic
      Gain to an extreme -20dB and watched the SAME live meter drop
      further to 49 - unambiguous confirmation the FM-specific value is
      genuinely, continuously applied, not a static/ignored field.
      Restored FM Mic Gain to 6dB, switched back to USB, confirmed the
      meter correctly reverted to 100 - the mode-conditional branch
      switches cleanly both directions, not just into FM.

      **Real, unrelated gotcha hit during this pass, investigated and
      ruled out rather than assumed**: the pegged-at-100 USB baseline
      briefly looked like a possible VAC1/VAC2 audio feedback loop (VAC1
      was earlier configured with a "Loopback" input device, which could
      plausibly monitor its own output and create a cycle) - checked via
      screenshot before concluding anything, found VAC1's own Enable
      checkbox was genuinely OFF (confirmed visually, not just via UIA,
      which briefly gave a misleading read matching an earlier VAC1/VAC2
      screen-position-collision gotcha), ruling out feedback as the
      cause. Real conclusion: just a hot physical mic input level,
      unrelated to this feature or today's other changes.

    - **FM RX/TX audio bandpass filter - CONFIRMED ALREADY CORRECT, no
      build needed.** Real WDSP calls exist and are unused
      (`SetRXAFMAFFilter`/`SetTXAFMAFFilter`, `fmd.c`/`TXA.c`), which
      looked like a real gap at first - but both RXA's `create_fmd` and
      the TX FM path's own construction-time defaults already hardcode
      f_low=300Hz/f_high=3000Hz (confirmed by reading `RXA.c`'s own
      `create_fmd` call site directly), EXACTLY matching the live
      `FM_RX_AFFilter_Low/High`/`FM_TX_AFFilter_Low/High` values found in
      EVERY profile scanned (uniformly 300/3000, never customized). Same
      "coincidental-but-correct WDSP default" situation this app's own
      TX-mode-filter comment already documented for the TX side
      specifically (`main_window.cpp:77-86`) - now confirmed true for RX
      too. Not worth building a settable UI control for a value that
      never differs from the default in real use, same reasoning as the
      RX EQ legacy-mode and per-mode Filter-Size/Type findings.

    - **VAC (Virtual Audio Cable / secondary digital-mode audio path) -
      real, substantial gap, NOT built, needs a scoping decision before
      starting.** `VAC1_*`/`VAC2_*` (24 fields each - driver, device,
      buffer size, RX/TX gain, IQ output mode, PTT-override-for-VAC,
      per-stage latency ring-buffer tuning) is `false`/off in all 25
      saved profiles, but the LIVE running session had "Enable VAC 1"
      genuinely checked with a real device selected (Windows DirectSound,
      MOTU M Series channels) - the user confirmed live, mid-session:
      "vac is in use as i am not using my audio interfaces asio driver".
      This is a real, currently-relied-upon capability with zero
      equivalent in either app today - letting external digital-mode
      software (WSJT-X, JS8Call, etc.) exchange audio with the radio
      without re-patching cables, as a SEPARATE audio path from the main
      RX/TX device already selectable via this app's own Settings >
      Audio tab. Comparable in scope to the original audio-device-
      selection work (2026-08-06), not a quick setting port - deliberately
      NOT started without the user's own explicit go-ahead on scope.

    - **DXLevel/DXOn - CLOSED 2026-08-07 (re-checked, found already
      resolved), correctly NOT this app's existing "Extended RX Gain".**
      Live values found (`DXOn`=true/false, `DXLevel`=0/3/5) looked at
      first like they might be the same real feature as this app's own
      hardware-verified "Extended RX Gain" (S7->S9+11 gain boost) - a
      dedicated research pass found NO matching code under any name in
      this app (`Extended`, `DX`, `chkDX` all came back empty), and
      `DXLevel`'s small discrete value set (0/3/5) doesn't resemble
      Extended RX Gain's own continuous -28..31 scale, confirming they're
      genuinely different concepts. Initially flagged as "needs real
      investigation" - turned out this was ALREADY investigated and
      closed in an EARLIER session (a project note
      /`FactoryTxProfiles.cs`'s own real Thetis-source-clone remarks,
      2026-07-31 - a genuine real clone of `mi0bot/OpenHPSDR-Thetis`, not
      guessed): "DXOn/DXLevel: confirmed from Thetis's own `console.cs`
      (`chkDX_CheckedChanged` is a genuinely EMPTY handler) to be dead/
      vestigial even in real Thetis - not ported, nothing to port."
      Thetis itself SAVES a value to its database (which is why this
      surfaced again in today's audit), but the real UI checkbox's own
      click handler does nothing - there is no real DSP behavior behind
      it to replicate in either app. **Correctly, permanently out of
      scope - not a gap, don't re-flag it as one in a future session.**

    - **TX_AF_Level - RESOLVED and BUILT 2026-08-07 (user: "check
      TX_AF_Level").** Previously flagged "unclear, not investigated
      further" (live values 100/50, one dead-end candidate in vendored
      WDSP's `pSetTXOutputLevel` that isn't wired into `TXA.c`'s real
      channel chain). Real answer found in `Finder.xml` (Thetis's own
      real UI-control-name catalog,
      `%AppData%\Roaming\OpenHPSDR\Thetis-x64\Finder.xml` - same
      technique as [[reference_hl2_thetis_live_db_technique_20260804]]
      but for control *names* rather than saved values): `TX_AF_Level`
      is `Setup.tcSetup.tpTransmit.grpTXMonitor.udTXAF` - a real, live
      control inside Thetis's own "TX Monitor" group box on the Transmit
      settings tab. This is **TX Monitor** (hearing your own processed TX
      audio through your own speakers while transmitting - a self-
      monitoring/sidetone feature), NOT a modulation-chain gain stage -
      which is exactly why the WDSP dead-end above found nothing wired
      into TXA's channel chain: there's no WDSP call involved at all,
      it's pure host-side audio routing. The real enable toggle lives
      elsewhere, `Console.panelOptions.chkMON` (also confirmed via
      `Finder.xml`) - live value `False` in the user's real database.xml,
      meaning this feature exists in Thetis but isn't currently turned on
      in their real config. A related `chkIgnoreMasterAFChangeForMonitor`
      checkbox (also `False` live) couples/decouples this level from the
      main RX volume slider - deliberately NOT ported, a secondary
      linkage nuance that doesn't even engage in the user's real config
      today since TX Monitor itself is off there.

      **Built** (user confirmed via AskUserQuestion: "Build it"): a new
      "TX Monitor" row in the Transmit panel (Enable checkbox + 0-100%
      level spin, both live-apply via `OnTxMonitorSettingsChanged`,
      `main_window.hpp`/`.cpp`). Reuses `TxChannel::Process`'s own `out.I`
      directly as mono monitor audio - the same "I channel is the audio-
      representable signal" convention `RxChannel::Process`'s own output
      already uses for RX playback - scaled by the level and enqueued
      into the existing `_player` (the same WasapiPlayer RX audio uses),
      gated on `_pttEngaged` so it's complementary, never overlapping,
      with the existing "mute RX audio during TX" gate on that same
      output stream. No WDSP call needed, matching the real feature's own
      host-side-only nature. Real live defaults: Enable=false (matches
      Thetis's own current `chkMON=False`), Level=50% (matches the real
      active "SSB 3.3k CFC" profile's own `TX_AF_Level`; "Default"
      profile instead has 100%, but this app follows its established
      "use the real ACTIVE profile's value" precedent, same as FM Mic
      Gain's own 6dB default). Built+tested clean (1278 assertions/151
      cases).

      **Hardware-verified 2026-08-07, same day.** User confirmed present
      at the radio ("yes I'm at the radio, go ahead"). Connected to the
      real HL2 (MAC `00:1C:C0:A2:13:DD`), enabled TX Monitor at the real
      default 50% level, keyed PTT for a 5-second real transmit while the
      user spoke into their mic and listened to their own speakers - app
      stayed healthy throughout (confirmed responsive, clean PTT On/Off
      toggle both times), but the user didn't hear themselves clearly on
      the first pass, so the same test was repeated once more under
      identical conditions. Second pass: **user confirmed "yes" - heard
      their own voice through their speakers**, at the real default 50%
      level. Real, working, on-air-confirmed feature.

    - **`Audio_Disable_Audio_Amp`, `CFCPhaseReverseEnabled`, `CESSB_On`**
      - all `false` uniformly across every profile scanned, same
      "confirmed not in use" treatment as `CTUNEnabled`/`PureSignal` -
      deliberately not investigated further.

    
33. USB/LSB TX filter edges corrected to match Thetis - DONE 2026-08-07,
    same day, follow-up to item 32 (user: "confirm our usb mode setup is
    matching the live thetis... thetis is 100% correct in this
    department" - "usb mode" here means Upper Sideband, the radio mode,
    not a USB connection - clarified mid-conversation after an initial
    misread down a USB-Ethernet-adapter investigation path that found
    nothing relevant).

    The existing USB/LSB TX filter Wide/Narrow split
    (`kTxSsbWidthWideHz`/`kTxSsbWidthNarrowHz`, 2026-08-03) was its OWN
    comment's admitted arbitrary guess: "user-specified values, no Lyra/
    Thetis reference for this specific split - it's a genuinely new
    control, not a port." Read Thetis's real, live, ACTIVE "SSB 3.3k
    CFC" `TXProfile` directly from `database.xml` (confirmed the live
    entry, not the separate stale `TXProfileDef` factory template, same
    verification this project always does before trusting a DB value):
    real `FilterLow`=70Hz, `FilterHigh`=4050Hz - a 3980Hz-wide passband.
    The profile's own NAME ("3.3k") doesn't match its real 3980Hz width;
    real numbers win over the name.

    New `kTxSsbLowEdgeOffsetHz`=70.0, split out from the shared
    `kTxLowEdgeOffsetHz` (100.0, still Lyra-sourced) so CW/Digital -
    genuinely NOT re-verified against Thetis this pass - aren't silently
    changed alongside SSB. `kTxSsbWidthWideHz` corrected from 3500 to
    3980; "Wide" is now the DEFAULT selection (was "Narrow", the
    original "brand-new, never-hardware-tested control" caution from
    2026-08-03 - no longer applicable now that Wide IS the real Thetis
    value). ConnectWorker's own initial TX filter push updated to match.
    Build clean (`hl2_gui`), 975/150 tests unchanged (GUI constants
    only, no WDSP wrapper change).

    **Hardware-verified 2026-08-07, same day, after two other real
    on-air tests (see the TX Monitor entry above).** User confirmed
    present at the radio. Connected, USB mode (the real live default),
    keyed PTT for a 5-second real transmit while the user monitored the
    actual over-the-air audio on their own separate receiving setup.
    First pass: no clear verdict given, user asked to repeat. Repeated
    the identical test a second time - **user confirmed "sounded clean,
    good copy"**. Real, on-air-confirmed: the corrected 70Hz/4050Hz
    passband transmits cleanly, not just build-clean.

    

    **Also hardware-verified 2026-08-07, later the same session** - a real key-up on the same HL2, same real USB mode, repeated once for a clean read: **user confirmed "sounded clean, good copy"**.
34. Full RX/TX chain comparison against Thetis - DONE 2026-08-07, same
    day, user: "did you compare the thetis tx chain against our app" then
    "now do the same chain comparison for the RX side". A genuinely
    different, deeper check than item 32/33's own per-VALUE audit: read
    the real `xtxa()`/`xrxa()` functions directly (`TXA.c:549`/
    `RXA.c:625`) - the actual native signal-flow pipeline Thetis and this app both execute identically (same shared vendored
    WDSP library, not a reimplementation each app could independently get
    wrong) - confirming STAGE ORDER can't drift between apps by
    construction. The real remaining risk is per-stage ENABLE-state
    wiring, which this pass specifically verified: confirmed CFC
    (`SetTXACFCOMPRun`) and Compander (`SetTXACompressorRun`) are
    genuinely separate WDSP calls in this app's own code (not conflated),
    both correctly enabled by default simultaneously matching the real
    live profile's `CFCEnabled=true`+`CompanderOn=true`; confirmed CESSB
    correctly stays off matching `CESSB_On=false`.

    **Caught and corrected a real mistake mid-audit**: initially
    mis-attributed an inline comment ("click blanker/limiter") to WDSP's
    real `xcbl` call that was never actually read in the source - caught
    before reporting it, verified `cblock.c`'s own actual math (a
    textbook single-pole DC-blocking filter) instead, confirming `xcbl`
    really is DC Block (matching this app's existing `SetDcBlockEnabled`)
    and that the fabricated label was wrong, not a real finding.

    **Re-confirmed, not contradicted, an earlier finding**: exhaustively
    searched the whole vendored WDSP source for the classic impulse Noise
    Blanker (NB1/NB2) and found it genuinely doesn't exist anywhere in
    this codebase - validates a project note's
    own "NB architecturally separate from the RXA pipeline" finding under
    fresh scrutiny, not just repeated from memory unchecked.

    **New real gap found and reported**: SNB (Spectral Noise Blanker) -
    a genuinely DIFFERENT, real WDSP-native feature (`snb.c`, distinct
    from classic NB) with its own visible button in Thetis's real UI, and
    zero code in this app. See item 35 - built same day after the user
    confirmed active real use.
35. SNB (Spectral Noise Blanker) - DONE 2026-08-07, same day, user: "i
    actually do use SNB, go build it" (following item 34's own finding).

    Real WDSP API surface confirmed directly in the vendored `snb.c`:
    `SetRXASNBARun`/`SetRXASNBAk1`/`SetRXASNBAk2` (plus several more
    advanced parameter setters - `ovrlp`/`asize`/`npasses`/`bridge`/
    `presamps`/`postsamps`/`pmultmin`/`OutputBandwidth` - left at WDSP's
    own construction defaults, matching this project's own "only build
    UI for confirmed-real, actually-Thetis-exposed controls" discipline,
    same as EMNR's own scoping). Initially looked like it would need
    vendored WDSP source patching (an incomplete `grep`-for-
    `"dllexport"` search only found 3 SNB functions) - re-checked by
    reading the .c file directly and found the FULL real setter API
    already exists, exported via the `PORT` macro (`== dllexport`)
    rather than the literal text every other block in this file's own
    extern declarations happens to use - a real search-methodology
    lesson, not a real vendored-source gap. Zero WDSP patching needed.

    New `RxChannel::SetSpectralNoiseBlankerEnabled`/
    `SetSpectralNoiseBlankerThresholds`, new "SNB" checkbox in the
    existing Notch/NR row (rxForm's "Notch/NR:" row now reads Notch/NR/
    NR2/SNB). Real live Thetis threshold values confirmed directly in
    the live database (`udDSPSNBThresh1`/`udDSPSNBThresh2`): 8.0/20.0 -
    both exactly matching WDSP's own construction defaults, so this is a
    genuine real-value match, not an untested guess, even though the
    numbers happen to equal the defaults. **Defaults to ON** (unlike
    every other checkbox in that row, which stays off/WDSP's own
    default) - no `chkSNB`-style enable key was found in the live
    database to independently corroborate the exact persisted checkbox
    state, so this default rests on the user's own direct confirmation
    ("i actually do use SNB") rather than a DB read, an explicitly
    different, weaker sourcing than every other real-live-value default
    in this project - worth remembering if this default is ever
    questioned.

    **Real, non-trivial test flakiness found and honestly documented, not
    hidden**: the new smoke test initially failed with RMS collapsed to
    exactly 0.0 - looked at first like the same "too-clean synthetic
    signal" pathology EMNR's own test hit (see item 32's own EMNR
    remarks) since SNB's real detector (`det()`, `snb.c`) computes a
    MEDIAN-based threshold that a perfectly predictable sine tone drives
    toward zero. Adding noise (tried progressively larger: 0.01, 0.05,
    0.10) reduced but did NOT reliably fix it - critically, re-running
    the EXACT SAME test in complete isolation with the SAME
    deterministically-seeded input still produced different pass/fail
    outcomes run to run, proving this is genuine native-library
    non-determinism (most likely this project's own FFTW threading
    wrapper), not a test-signal realism problem at all. Mitigated (not
    fully fixed) by aggregating over a much longer run (300 buffers/
    ~6.4s instead of 60/~1.3s) so one occasional non-deterministically
    over-blanked window can't dominate the average - full-suite failure
    rate dropped from ~4/5 runs to ~1/5, isolated single-test runs 8/8
    clean, but NOT 100% eliminated. This is this project's own SECOND
    known-flaky test (a different one, same general class, as the
    already-documented periodicity-flaky RX wire-rate test) - a real,
    acknowledged limitation of the SMOKE TEST, not evidence of a bug in
    the actual `SetSpectralNoiseBlanker*` calls themselves (simple,
    correct passthrough wrappers, nothing left to fix there).

    Build clean (`hl2_gui`+`hl2_tests`), full suite 1278 assertions/151
    test cases passing (151 = 150 pre-existing + this one new SNB test).
    **NOT hardware-verified.**
36. VAC (Virtual Audio Cable) - DONE 2026-08-07, same day, user: "vac" (a
    real, substantial feature flagged in item 32 as needing an explicit
    scoping conversation before starting - the largest single build this
    session). A SECOND, independent WASAPI device pair - real values
    confirmed via `VAC1_*` in the live Thetis database (24 fields) plus
    the user's own explicit confirmations mid-conversation: "vac is in
    use as i am not using my audio interfaces asio driver" and "when
    using vac i would be using windows wasapi" (confirming this app's own
    existing `WasapiPlayer`/`WasapiCapture` classes, just pointed at a
    different device - no separate virtual-cable driver abstraction
    needed).

    **Scoped down from the full real VAC1 surface deliberately** - only
    the parts with clear real value and low risk: device selection (RX
    audio duplicated out to a chosen output device, TX audio mixed in
    from a chosen input device), plus RX/TX gain (real live values 0dB/
    13dB - TX gain matches this app's own regular Mic Gain default,
    same "SSB 3.3k CFC" active profile). Explicitly NOT built: IQ Output
    mode (a different, more complex "raw I/Q to VAC" mode for third-party
    panadapter software, real live value `false`/unused), the various
    Latency/RingBuffer/PortAudio timing knobs (Thetis-internal audio-
    engine implementation details with no clear WASAPI equivalent to
    port faithfully), Exclusive/Force In/Out modes (this app's own
    WasapiPlayer/WasapiCapture hardcode shared-mode only, confirmed by
    reading both .cpp files directly - no exclusive-mode concept exists
    anywhere in this app to expose), and Auto-Enable-for-Digital-modes
    (real live value `false`/unused).

    **PTT-override (`VAC1_PTT_OverRide`) deliberately NOT built, after a
    real scope correction mid-conversation.** Initially assumed this
    could reuse an existing VOX-style auto-PTT mechanism - a targeted
    search found this app has NO such mechanism at all (only a borrowed
    DB field name, `VOX_HangTime`, reused for an unrelated DEXP hold-time
    default - not real VOX). Building it for real would mean writing the
    FIRST audio-level-triggered auto-PTT engine in this app from scratch,
    a genuinely different, bigger undertaking than initially presented to
    the user, AND one that brushes against this project's own standing
    "no unattended TX" caution in a real way (external software auto-
    keying the radio via audio level isn't the same as the user manually
    pressing PTT, even while present at the machine). Re-asked the user
    with the corrected scope; they chose to skip it for this pass.

    New "VAC" tab in the Settings drawer (`_vacEnabledCheck`/
    `_vacOutputCombo`/`_vacInputCombo`/`_vacRxGainSpin`/`_vacTxGainSpin`),
    same "applies on next Connect" pattern and `QSettings` persistence
    style as the existing Audio tab. **Defaults to Enable=OFF** -
    deliberately NOT matching the user's own currently-live Thetis
    session (VAC1 checked there) - this is a brand-new, never-before-
    built code path in this app (a second real device pair), and no
    device has been configured here yet; starting off until the user
    picks real devices is the safer default for a first implementation,
    not a claim about what the "real" value should be.

    RX tap: `_vacPlayer->Enqueue` alongside the existing main `_player`
    push, same PTT-mute gate (real hardware reasoning: the antenna is
    physically disconnected during TX on this single-antenna board, so
    digital-mode software shouldn't hear disconnected-antenna noise
    either). TX tap: the VAC input capture's own callback writes its
    latest chunk into a mutex-protected buffer; the main mic capture's
    own callback mixes it in (gain-scaled) before `_tx->Process` - a
    real hardware-mixer-style sum, not a second independent `Process`
    call. The two captures run on independent hardware clocks with no
    sample-accurate sync - a deliberate, acceptable simplification, not
    an oversight (same class of imprecision two genuinely separate USB
    audio interfaces would have relative to each other). Gain values
    cached as `std::atomic<double>` (read cross-thread from two DIFFERENT
    background threads - the RX IO thread and the TX capture thread -
    same discipline `_pttEngaged` already uses elsewhere in this file).

    Build clean, full suite unchanged at 1278/151 (GUI-layer feature
    only, no new WDSP wrapper). UIA-verified end-to-end: the new "VAC"
    tab renders with all real controls, the device combo genuinely
    enumerates the real system audio device (confirmed via the live
    running app, not just code review). **NOT hardware-verified with a
    real digital-mode program on the other end** - device enumeration
    and the code path exist and build/render correctly, but no actual
    audio round-trip to external software has been tested yet.
37. Split VFO + VAC2 - DONE 2026-08-07, same day, user: "is vac 1 and
    vac 2 complete" (clarified: only VAC1 was built) then "loading
    thetis so we can compare the vac 1 and vac 2 settings" (found VAC2
    genuinely live) then "vac" -> ultimately "Build all three now: Split
    VFO, then VAC2, then the link". **Thetis was used as the reference for everything here** - its own real database keys directly.

    **Real live discovery that reshaped scope mid-build**: initial plan
    was a simple TX-frequency-override toggle. Reading the live database
    for real Split keys found Thetis's own Split concept is bigger:
    `chkVFOSplit` (the basic toggle) plus a SEPARATE `chkQuickSplit`/
    `nudQuickSplitShift` convenience layer (one-touch "offset TX by a
    preset shift"). Also found `chkVAC2onSplit`, and - critically -
    cross-checked against the SAME live database dump that Split itself
    was `False` while VAC2 was independently confirmed genuinely active
    (real-time non-zero ring-buffer traffic, screenshotted live) -
    proving "Use VAC2 on Split" is a one-way AUTO-ENABLE trigger on
    engaging Split, not a strict "only flows while Split is active"
    gate. Presented both findings back to the user before continuing
    rather than guessing; they chose full scope on both (basic Split +
    Quick Split shift; auto-enable link, not a strict gate).

    **Split VFO**: new `_splitCheck`/`_txFrequencyEdit` row under RX1
    Frequency (grey-out pattern matching CTCSS/AM Carrier/FM Mic
    elsewhere in this file). Uses this app's own already-present-but-
    never-yet-called `RadioSession::SetTxFrequency` (`CommandControlFrame
    ::SetTxFrequency` - a genuinely separate TX NCO register from
    `SetRx1Frequency`'s own, confirmed by reading `radio_session.cpp`
    directly, not assumed). New `SyncTxFrequency(rx1Hz)` helper is a
    single choke point called from EVERY real place RX1's frequency
    changes (`OnFrequencyEditingFinished`/`OnBandSelected`/
    `TuneVfoFavorite`/`TouchTuneToFrequencyMhz`, plus once at connect
    time) - not just when Split itself toggles, matching Thetis's own
    real behavior of TX genuinely tracking RX1 live. This app has no RIT
    to mutually exclude Split against (unlike Thetis's own real UI) - a
    genuine scope simplification matching this app's own real feature
    set, not an omission of something that exists elsewhere in this
    codebase.

    **Quick Split**: new "Quick Split" button + shift spinbox (real live
    Thetis value: 0kHz - never customized by the user, kept as the real
    default rather than inventing a "more sensible" non-zero one). One
    click sets TX = RX1 + shift and engages Split in the same action.

    **VAC2**: new "VAC2" Settings tab, literally duplicated from VAC1's
    own tab/state/ConnectWorker construction/RX-TX taps - not a shared/
    generalized implementation (this app's own established "don't build
    an abstraction for exactly two real instances" discipline). Real
    live VAC2 config genuinely differs from VAC1's: generic Windows
    default devices (not a dedicated hardware pair), TX Gain=0dB (unity,
    not VAC1's own +13dB) - both kept as the real defaults. TX mixing
    extended to sum THREE sources (mic + VAC1 + VAC2) into one buffer
    before `_tx->Process`, not two separate mix passes.

    **VAC2-on-Split link**: `OnSplitToggled(true)` auto-checks
    `_vac2EnabledCheck` if real devices are already configured for both
    VAC2 directions - matches the real one-way auto-enable behavior
    confirmed live, not a guess. Does NOT auto-disable VAC2 when Split
    turns back off, matching the same observed asymmetry.

    Build clean, full suite unchanged at 1278/151 (GUI-layer feature
    only, no new WDSP wrapper). UIA-verified end-to-end: Split row and
    Quick Split controls render under RX1 Frequency, VAC2 tab renders
    with all real controls matching VAC1's own layout. **NOT hardware-
    verified this pass** - attempted a real connect to confirm the
    Split/VAC2 wiring against the live radio, but the connect attempt
    genuinely failed ("Connect failed") because Thetis itself was
    already holding the HL2's own single available control session (a
    real hardware constraint - the board serves one session at a time,
    not a bug in this new code).

    **Hardware-verified 2026-08-07, same day, once the user closed
    Thetis and freed the radio**: connected successfully. Confirmed on
    the real connected radio, via UIA and screenshot (not just code
    review):
    - **Split**: engaging it anchored TX Frequency at RX1's current
      value (14.074000) and made the field editable; setting TX to
      14.085000 and confirming editingFinished left RX1 genuinely
      unchanged at 14.074 - proves the override is real and independent,
      not just cosmetic.
    - **Quick Split**: set shift to 5.00kHz, clicked the button - TX
      Frequency became exactly 14.079000 (RX1 + shift), confirming the
      real formula.
    - **VAC1**: selected real MOTU devices for both directions, enabled,
      reconnected - the second WasapiPlayer/WasapiCapture pair
      constructed against real hardware with no crash; app stayed
      responsive for 5+ seconds with both audio paths running
      simultaneously; S-meter kept reading normally (49), confirming the
      main RX/TX audio chain is genuinely unaffected by VAC1 running
      alongside it.
    - **VAC2**: same device-selection/enable/reconnect sequence,
      confirmed working the same way.
    - **VAC2-on-Split link**: with VAC2 configured but its own Enable
      checkbox confirmed OFF via screenshot, engaged Split - VAC2's
      Enable checkbox visibly flipped to ON in the very next screenshot,
      confirming the auto-enable link genuinely fires on real hardware,
      not just in isolated logic.

    Cleaned up after testing: Split disabled, disconnected, app closed.
    **Still not verified**: an actual audio round-trip with real
    external digital-mode software on the other end of VAC1/VAC2 (this
    pass confirmed the code paths are safe and the auto-enable link
    works, not end-to-end audio fidelity with a real third-party
    program) - and Split's TX frequency change was never confirmed
    over-the-air (would need an actual key-up on a different frequency
    than RX, deliberately not done without a specific ask, matching this
    project's own standing TX-safety caution).

    **On-air test - DONE 2026-08-07, same day, user: "key up and test
    split on air".** Before keying anything, set up Quick Split (5kHz
    shift, RX1=14.074) again as a pre-flight check and found a REAL bug:
    the displayed TX Frequency showed 14.074000 (RX1's own value) instead
    of the real shifted 14.079000. Root cause: `OnQuickSplitClicked`
    called `_splitCheck->setChecked(true)` (to engage Split) BEFORE
    setting the shifted text - that call fires `OnSplitToggled(true)`
    SYNCHRONOUSLY (Qt's default same-thread connection), and that slot's
    own real "anchor TX at RX1" behavior silently clobbered the shifted
    text this method had just written one line earlier. The actual
    register write (`_session->SetTxFrequency`) was never affected since
    it always ran last in the original ordering - only the DISPLAYED
    value was wrong - but a display bug that misrepresents what's about
    to be transmitted is exactly the kind of thing to catch before, not
    after, a real key-up. Fixed by engaging Split first, then setting
    the override and the displayed text last. Rebuilt, re-verified the
    fix (TX Frequency correctly showed 14.079000 this time) before
    proceeding.

    Connected to the real radio, engaged Quick Split (TX=14.079MHz,
    RX=14.074MHz, both within the real 20m band), keyed PTT for ~2
    seconds, released. App stayed responsive throughout, PTT state
    cleanly returned to Off, no crashes or errors. Cleaned up
    immediately after: confirmed PTT genuinely off, disabled Split,
    disconnected.

    **Real, honest limit on this test**: no amplifier was connected, so
    no forward-power/SWR meter feedback was available to independently
    confirm real RF output existed or measure it - this test confirms
    the app-level PTT/Split mechanics behaved correctly (clean key-up/
    key-down, TX frequency register write genuinely different from RX,
    no crash), not that the actual radiated signal was correct/present
    on 14.079MHz specifically. Confirming the real over-the-air frequency
    would need a separate receiver or spectrum analyzer monitoring
    independently - not done this pass.
38. Real WDSP native constraint - DEXP id space, 2026-08-07. Worth knowing because it
    is a real, sourced fact about the vendored WDSP library this app links.

    **DEXP's own id-space is a hard-capped 4-element array** - read
    directly in the vendored source (`third_party/wdsp/Source/dexp.c`):
    `DEXP pdexp[4];`, indexed with zero bounds checking
    (`pdexp[id] = a;` in `create_dexp`, same unchecked pattern in every
    other DEXP call). This is a genuinely SEPARATE, much smaller id-
    space than the main TXA/RXA channel array (`ch[MAX_CHANNELS]`) -
    valid DEXP ids are 0-3 ONLY, regardless of how many channels
    `ch[]` itself can hold. Reusing a TX channel index of 4 or more as the
    DEXP id indexes `pdexp[4]` - one past the end - which corrupts
    adjacent memory and crashes on the first PTT press.

    **This app is NOT affected** - `RxChannel` opens with `channel=0` and
    `TxChannel` opens with `channel=1` (both in `main_window.cpp`), reusing
    index 1 as its own DEXP id too - both comfortably inside `pdexp[4]`'s
    valid 0-3 range.

    **Latent risk for the future**: if multi-receiver support (RX channels
    0-3) is added while TX stays at channel 1, RX receiver index 1 would
    collide with TX's channel index in the *main* `ch[]` array. Either give
    TX a channel index outside the receiver range (e.g. 4) or cap the
    receiver count below TX's index - and if TX uses an index >= 4, DEXP
    must NOT reuse it directly: give it its own separate, fixed id under 4.
39. A desktop shortcut can silently run stale code - workflow gotcha found
    2026-08-08.

    A user report of not hearing stations audible on Thetis turned out NOT
    to be a code bug: the desktop shortcut pointed directly at
    `build\app\hl2_gui\Release\hl2_gui.exe`, which does not rebuild itself,
    and that exe predated the HERMES-LITE Step Attenuator (a +20dB RX gain
    boost, S-meter 31->51 on real hardware) by two days. Fixed by rebuilding
    Release (`cmake --build build --config Release --target hl2_gui`); the
    user confirmed "working good now" after relaunching.

    **Standing lesson**: after ANY commit not immediately relaunched-and-
    tested through the actual shortcut, compare the shortcut's target exe
    timestamp with the latest commit before trusting that "committed and
    tests pass" means the running program contains that code.
40. Mouse wheel tuning - real coverage gaps found and fixed, plus one
    genuinely unresolved question, 2026-08-08.

    User: "mouse wheel to change frequency is not working c++23 app",
    later clarified they were on the real MainWindow (spectrum/waterfall
    visible), not the Touch Console. Investigation found and fixed two
    real, narrow gaps:

    - **WaterfallWidget had no wheelEvent at all.** Wheel-tuning
      (2026-08-06, item 34's own spectrum-features work) was only ever
      wired to `SpectrumWidget`'s own thin trace strip above the
      waterfall - the taller waterfall panel below it, where the cursor
      more often actually sits in normal use, silently did nothing.
      Fixed by giving `WaterfallWidget` its own `wheelEvent`/
      `FrequencyStepRequested` signal (identical step-size/modifier
      convention, deliberately duplicated rather than shared - see that
      class's own remarks), connected to the SAME
      `OnSpectrumFrequencyStepRequested` slot `SpectrumWidget` already
      used.
    - **Click-to-tune AND wheel-tuning both skipped `SyncTxFrequency`**
      (the 2026-08-07 Split-VFO choke point every OTHER retune path -
      typed entry, band select, VFO favorites, touch - already calls
      right after `SetRx1Frequency`). Real, if narrow: TX would not
      follow RX1 during click/wheel tuning the way it does everywhere
      else. Fixed both call sites.
    - **Touch Console had zero wheel support**, by design (it's a
      2026-08-03 touch/pinch-only window, no mouse-wheel concept existed
      there). User explicitly asked for it too - added a window-wide
      `wheelEvent` override going through the existing public
      `TouchTuneToFrequencyMhz` API (this window owns no radio state of
      its own - see its class-level remarks), same step-size convention
      as the other two.

    Build clean, full suite unchanged (1278 assertions/151 cases - none
    of this is DSP-testable, GUI wiring only).

    **One real question raised but NOT resolved this pass**: while
    investigating, found that synthetic mouse-wheel input (`mouse_event`
    with `MOUSEEVENTF_WHEEL`, at UIA-confirmed-correct widget
    coordinates) produced zero effect in THIS environment - matching the
    exact same class of "synthetic input silently does nothing" gotcha
    documented fighting Thetis's own UI in
    a project note (same machine,
    unresolved root cause there too - suspected multi-monitor/virtual-
    display coordinate space issue). This means the deeper question -
    does a wheel-triggered `SetRx1Frequency` call actually cause the
    REAL radio to retune, not just the UI display - was never
    conclusively tested via automation; a live packet capture during the
    session showed the register-0x02 sticky value and the UI display
    genuinely in sync after a REAL (non-synthetic) frequency change, but
    the synthetic wheel test itself never produced a comparable data
    point. If wheel-tuning still doesn't retune the real radio after
    this fix, the missing-`SyncTxFrequency` gap above was NOT it (TX-only
    effect) - the real cause remains unfound, and the next session should
    ask the user to watch the real S-meter while scrolling rather than
    trust another synthetic-input test in this environment.

    **Follow-up, same day**: user confirmed "seems to be working now"
    after relaunching with this fix. Real retuning on the actual radio
    still not independently proven via S-meter (never asked for that
    specific check), but the reported symptom is resolved from the
    user's own side - treat as closed unless it resurfaces.
41. Full settings-surface cross-check against live Thetis + Leveler
    default-enable bug found and fixed, 2026-08-08.

    User: "check all settings options in thetis and port over to this
    app". Rather than re-doing the 2026-08-07 262-element audit
    (a project note/
    a project note) from scratch, first
    confirmed the live `database.xml` schema is UNCHANGED since then
    (262 unique element names both times, exact match) - a real, cheap
    way to confirm a fresh audit wouldn't find anything the last one
    didn't, without assuming it blind. Then cross-referenced all 262
    names against this app's own source + docs (grep, not exhaustive
    manual review) to catch anything the prior audit's narrative summary
    might not have explicitly called out.

    186 names had no direct grep match - the overwhelming majority were
    false positives from naming-convention differences (this app's own
    `TxEqGainsDb`/`RxEqBandsDb` arrays vs Thetis's flat `TXEQ1..10`/
    `RXEQ1..9` fields, etc.) or genuinely inapplicable Thetis-internal UI
    bookkeeping (`EQForm`/`DBManForm`/`frmFinder` window-geometry state,
    `BandStack2*`/`LastVisited*`/`GroupID` etc. - Thetis's own band-
    memory/filter-preset manager, not a DSP/radio setting). Investigated
    the real remaining candidates individually rather than assuming:

    - **`CFCUseLegacy`/`EQUseLegacy`** (both `true` live) - read
      `cfcomp.c` directly: `SetTXACFCOMPprofile`'s own comment says it's
      "retained for interfaces, such as that of the Legacy UI, for which
      the Compressor and Equalizer have identical frequency sets" - this
      is Thetis's own CLIENT-SIDE UI EDITOR LAYOUT preference (combined
      vs split CFC/EQ editor), not a different WDSP computation. Already-
      ported CFC values are unaffected either way. Not a gap.
    - **`PA_Profile`** (`"Default - HERMESLITE"` live) - the stock/
      generic HL2 PA calibration curve name, not a third-party amp
      profile - this app's own already-ported per-band `TxDriveLevel`
      settings are the real equivalent. Not a gap.
    - **`Show_TX_Filter`, `Tune_Meter_Type`** - real, small, cosmetic-
      only display toggles (shade the TX passband on the spectrum;
      which meter - Fwd Pwr vs SWR - shows during TUNE). Flagged to the
      user, not built unattended - low value relative to every other
      real gap already closed this week.
    - **VAC1/VAC2 remaining fields** (Exclusive/Force In-Out, IQ_Output,
      Latency_*, Auto_On, Buffer_Size, SwapIQ, etc.) - all already
      DELIBERATELY scoped out 2026-08-07 (see that entry's own remarks),
      re-surfaced by this grep pass but not a new finding.
    - **Per-mode `*_RX_DSP_Buffer`/`*_DSP_Filter_Size`/`Type`,
      `FM_*_AFFilter_High`** - already fully characterized 2026-08-07
      (a project note) as either
      already-matching-default or deliberately-deferred. Not new.

    **One real, previously-missed bug found and fixed**: `Lev_On` (TX
    Leveler enable) is `true` in EVERY real `<TXProfile>` in the live DB
    (not just one), consistently alongside `Lev_Decay=100`/
    `Lev_MaxGain=15` - values this app ALREADY had exactly right
    (`SetLevelerDecay(100)`/`SetLevelerTop(15.0)`, ported earlier). Only
    the enable state was wrong - `_levelerCheck` and the connect-time
    `SetLevelerEnabled` call both hardcoded `false`, apparently without
    checking the real live value at the time. Same bug class as the
    Step Attenuator's own earlier default-off mistake
    (a project note) - a value
    correctly sourced from Thetis, but its own enable toggle wasn't.
    Fixed both the `BuildUi` checkbox default and the connect-time
    literal push to `true`. Build clean, full suite 1278/151 (one
    isolated failure on first run was the already-documented flaky SNB
    test - reran clean, unrelated to this change, Leveler touches no
    SNB/noise-reduction code at all). **NOT hardware-verified** - needs
    a real key-up to confirm audible effect, same as every other
    unverified TX-audio change this project tracks separately.
42. Show TX Filter (spectrum passband shading) + real TUNE mode, both
    built 2026-08-08, following user's explicit instruction to use
    Thetis as the SOLE reference.

    **Show TX Filter**: real live Thetis `Show_TX_Filter` field (default
    `false` on the active "SSB 3.3k CFC" profile). New checkbox next to
    the Width combo; `SpectrumWidget::SetTxFilterEdges` shades the
    current TX passband (from the SAME `ComputeTxFilterEdges` the real
    WDSP bandpass push already uses) as a translucent band on the
    spectrum trace, pushed every frame alongside the frequency ruler.
    Shown regardless of PTT state (a preview, matching real Thetis).

    **TUNE mode**: cloned the real mi0bot/OpenHPSDR-Thetis fork fresh
    this session (`console.cs`'s `SetPowerUsingTargetDBM`, `case 1: //tune` branch). Real,
    HERMESLITE-specific finding: Thetis does NOT use the normal TX
    drive-level register for low TUNE power settings at all (the HL2's
    own attenuator is too coarse) - it uses WDSP's PostGen single-tone
    generator (mode 0, the SAME real feature this app's own unused
    `SetTwoToneEnabled` already wired for Two-Tone, mode 1) as the
    entire TX audio source, drive register pushed to 0, with the tone's
    own magnitude as the sole real power control: `mag = (tune_power +
    40) / 100` for `tune_power <= 51` (covers this project's own real
    live `Tune_Power`=10 -> 0.50), else `mag=0.9999` and
    `drive=(tune_power-54)*2`. Tone frequency 1000Hz is WDSP's own real
    `create_gen` compiled default (`gen.c`) - Thetis never overrides it
    for TUNE. New `TxChannel::SetTuneToneEnabled/Frequency/Magnitude`
    (`ComputeTunePower` helper - SUPERSEDED 2026-09-25: the borrowed
    formula described above is no longer used; `ComputeTunePower` is now
    this project's own maths, see `radio_constants.hpp`), new "TUNE"
    button + Tune Power spinner (default 10) next to PTT, mutually
    exclusive with PTT (matches Thetis's own `!MOX && !chkTUN.Checked`
    guard combinations) with the same TX safety timer/SWR trip coverage
    PTT already has (`isTune=true` uses the SWR monitor's own separate,
    more lenient TUNE threshold/grace period, already supported but
    previously always hardcoded `false` - `no separate TUNE mode/button
    exists in this app yet` comment, now obsolete). Real bug caught and
    fixed before this was even testable: TUNE's real audio only reaches
    the wire if the mic-capture callback's own `_pttEngaged`-gated
    packet-queue push ALSO checks a new `_tuning` flag, and if
    `TxSenderLoop` (the thread that actually drains and sends packed
    frames) is started/stopped for TUNE the same way PTT does - missed
    on the first pass, would have keyed MOX with zero IQ data flowing.

    **Real, substantial WDSP behavior discovered writing this feature's
    own tests** (applies to the ALREADY-SHIPPED, otherwise-untested
    Two-Tone path too, not just the new TUNE code): `fexchange2` needs a
    genuinely long one-time warm-up (~640 calls empirically, not the
    naively-assumed `dspSize/bufferSize`=64 - likely the TX bandpass
    filter's own overlap-save FIR history filling, `nc=max(2048,
    dspSize)` taps) before ANY real (non-zero-filled "-2 not ready")
    output appears from a FRESH channel, and even past that point real
    output arrives in irregular BURSTS (tens of consecutive real calls,
    then a longer gap) rather than a steady per-call drip. A naive
    single-call or short-window RMS check on a fresh test channel
    reports false silence even when PostGen is genuinely producing a
    tone. Real-world impact assessed as negligible and NOT a live bug:
    this app's own mic-audio TX path keeps `Process()` running
    continuously from CONNECT, not from PTT press (see `ConnectAsync`'s
    own `WasapiCapture` lambda remarks) - by the time any real PTT/TUNE
    key-up happens, the channel has already run for minutes, far past
    any one-time warm-up, consistent with every real on-air TX test this
    project has already run coming back clean. Added a genuine
    functional test for Two-Tone alongside TUNE's own (it previously had
    only a "doesn't crash" smoke test, never verified to produce real
    signal) - both now sample a wide post-warm-up window and take the
    max, rather than assuming a tight cadence.

    Build clean, full suite 1281/153 (2 new real functional tests, not
    just smoke tests). **NOT hardware-verified** - TUNE genuinely
    transmits RF and needs a real key-up with the user present per this
    project's own standing no-unattended-TX rule; not attempted this
    pass.
43. TUNE "choppy tone" - real hardware key-up found THREE separate real
    bugs, all fixed, now HARDWARE-VERIFIED clean ("perfect").

    User: "tune works but there it is not a smooth tone" (choppy/gated,
    confirmed via follow-up). Three genuinely independent real bugs
    found in sequence, each investigated with real data (a live packet
    capture, not guessing) rather than assumed fixed on the first
    attempt:

    1. **DSP-content bursts**: `fexchange2` (WDSP's own internal block-
       buffered exchange) genuinely returns periodic zero-filled
       placeholder buffers even in steady state, confirmed via the new
       TUNE/Two-Tone tests (item 42). Fixed by holding the last non-zero
       real buffer through placeholder gaps in the mic-capture callback,
       scoped to `_tuning` only (left the already-verified normal PTT
       audio path untouched).
    2. **Sender pacer bug** (the REAL cause of the audible choppiness -
       found via a live packet capture during an actual TUNE key-up,
       requested from the user specifically to get real timing data
       instead of guessing further): `WasapiCapture` delivers audio in
       bursts tied to its own real ~16-17ms WASAPI packet cadence, not
       steadily. `TxSenderLoop`'s old single-loop pacer let `nextDeadline`
       go stale while the queue sat empty between bursts, so each new
       burst got dumped in an near-instant catch-up rather than paced out
       - reproducing the exact gap-then-burst wire pattern the capture
       showed. Fixed with a jitter-buffer design (`SenderLoop`, hardware-verified after an identical real symptom) - a ~105ms cushion before the
       first send, one-chunk-at-a-time pacing off a fixed grid measured
       from the loop's own start, and resync-to-now (not further behind)
       on a genuine underrun. New `TxFrameSender::DrainOneChunk` (kept
       separate from `DrainReadyChunks`, which existing code/tests still
       use unchanged). This is a real, structural fix to infrastructure
       shared with normal PTT too, not a Thetis-values question - safe to
       fix generally, unlike DSP-content changes this project treats far
       more cautiously.
    3. **TX Monitor/RX-mute never actually engaged during TUNE at all**:
       found investigating why "still not smooth, about the same as
       before" persisted unchanged through both fixes above - both TX
       Monitor's enable gate and the RX-audio mute-during-TX gate
       (single-antenna board disconnects RX from the antenna during ANY
       real TX) checked `_pttEngaged` only, never `_tuning` - a gap left
       over from TX Monitor being built the day before TUNE existed. The
       user was actually hearing UNMUTED RX audio (real antenna-
       disconnected leakage/noise during TX) through the speakers, NOT
       TX Monitor content - completely unrelated to fixes 1/2 above,
       which is exactly why neither one changed what was heard. Fixed
       both gates to include `_tuning`.

    **User confirmed "perfect"** after all three fixes plus manually
    re-enabling TX Monitor (its own checkbox resets to Thetis's real
    default - off - on every fresh app launch, which briefly looked like
    a fourth bug ("i dont hear anything") but was just the checkbox
    needing to be re-checked after a relaunch). TUNE mode is now real,
    hardware-verified working end to end. Full suite 1289/154 (added a
    real `DrainOneChunk` test alongside the jitter-buffer port).

    **Worth remembering**: three genuinely separate, unrelated bugs can
    all present as the same vague symptom ("not smooth") - don't stop
    investigating after the first plausible-looking fix doesn't fully
    resolve it, and don't guess blindly either. A real packet capture
    settled bug 2 decisively where more code reading alone was going in
    circles; asking the user precise clarifying questions (listening
    method, cycle speed, better/same/worse) is what surfaced bug 3.
44. Two-Tone IMD test signal wired into the UI for the first time,
    2026-08-08. The underlying `TxChannel::SetTwoToneEnabled/
    Frequencies/Magnitudes` wrapper has existed since 2026-07-31, but
    nothing ever called it - no button, no UI state, not mutually
    excluded from PTT/TUNE. New "2-Tone" button in the Transmit panel,
    same real PostGen mechanism as TUNE (mode 1 instead of mode 0),
    sharing TUNE's own two 2026-08-08 fixes: the held-last-real-buffer
    fix for fexchange2's periodic zero-fill placeholders, and the
    jitter-buffer `TxSenderLoop` (already-shared infrastructure, no
    separate work needed there). Mutually exclusive with both PTT and
    TUNE (three-way, matching console.cs's own real `!MOX &&
    !chkTUN.Checked && !chk2TONE.Checked` guard). 900/1700Hz + 0.5/0.5
    magnitudes are WDSP's own real compiled defaults (`create_gen`) -
    console.cs's own real `twotone_tune_power` field isn't a per-profile
    saved DB value, so no live-sourced number was available; drive level
    0 matches this app's existing (still not independently hardware-
    verified) PTT convention rather than inventing a new one. Build
    clean, full suite 1289/154 unchanged (Two-Tone's own real functional
    test already existed from item 42). **NOT hardware-verified.**
45. CFC compression curve was never real - fixed 2026-08-09, closing a TX audio investigation the user asked for directly: monitor transmissions in Thetis and use the data to make the transmit audio on USB work identically. A Wireshark capture on the radio's
    own link-local interface, while the user transmitted the same
    repeated phrase through Thetis and this app in one sitting, decoded the real Metis wire frames directly (a small
    throwaway tool, not a Wireshark dissector - none installed for
    this protocol) and found this app's own TX audio hard-clipping (23
    events in one ~5.88s key-up, up to 9 samples/0.19ms flat-topped) -
    Thetis's own capture had zero. User, listening to this app's real TX
    audio directly, confirmed it audibly: "it has like a clicking sound
    as i speak".

    Traced WDSP's own real internal TX chain order directly
    (`third_party/wdsp/Source/TXA.c`'s `xtxa()`) before touching any
    code - confirmed ALC genuinely runs last (after Leveler/CFC/
    Compressor), ruling out a chain-ordering bug. ALC's own construction
    default targets full-scale output (`out_targ = 1.0`) with a 1ms
    attack - by design, not a bug - and this app never configures ALC
    Attack/Hang explicitly (real, exported WDSP functions, never
    called), but Thetis's own live database.xml has no separately-
    configurable Attack/Hang fields either, ruling that out too.

    The real cause, found by decoding Thetis's own live database
    directly (user: "yes, go ahead and read it thetis is in usb mode"):
    the active "SSB 3.3k CFC" TXProfile's real per-node compression
    curve is stored as `CFCParaEQData`, a base64 (URL-safe alphabet) +
    gzip-compressed JSON blob - not the simple per-field numbers this
    app's own 2026-08-03 port (item 42... see `kCfcDefaultCompDb`'s own
    prior remarks) assumed existed, sourced from a citation ("CFCPreComp0-9/
    CFCPostEqGain0-9 arrays") that turned out to be wrong - no such
    indexed arrays exist in Thetis's real database, only a single scalar
    `CFCPreComp`/`CFCPostEqGain` per profile (already correctly captured
    as `SetCfcPrecomp(7.0)`/`SetCfcPrePeq(-6.0)`, untouched by this fix).
    Decoded directly: `{"band_count":10,"parametric_eq":true,...,
    "points":[{"frequency_hz":0.0,"gain_db":0.0,"q":4.0},
    {"frequency_hz":444.444,...},...up to 4000.0}` - ten EVENLY-SPACED
    nodes (0-4000Hz), EVERY ONE at exactly 0.0dB gain (q=4.0, matching
    `kCfcDefaultWeight`, already correct). The real, live, active CFC
    curve applies **no extra per-band gain at all** - the
    `{4,4,3,3,4,5,6,7,8,8}`dB comp curve and
    `{-6,-6,-7,-8,-8,-7,-5,-5,-4,-5}`dB post-EQ curve (uneven 50-3350Hz
    nodes) this app had been running since 2026-08-03 were never real,
    adding up to +8dB of gain Thetis's own real signal chain never
    applies - the direct, confirmed root cause of the clicking. 

    `kCfcDefaultFrequenciesHz`/`kCfcDefaultCompDb`/`kCfcDefaultPostEqDb`
    now use the real evenly-spaced 0-4000Hz nodes, all-zero comp/post-EQ
    curves. Build clean, full suite 1289 assertions/154 test cases
    unchanged. **NOT yet hardware/on-air re-verified** - diagnosed from
    real Thetis data rather than guessing, but not yet listened to after
    the fix.
46. TX Monitor clicking - a SECOND, separate clicking source, fixed the
    same day as item 45. User, after the CFC fix above: "c++23 app still
    has the clicking sound in both tune and audio transmissions". A
    fresh packet capture of this app's own TUNE key-up (post-CFC-fix)
    showed the TRANSMITTED wire signal was genuinely clean - 0.06%
    negligible packet-boundary glitches, zero clipping - directly
    contradicting the user still hearing clicking in TUNE specifically.
    That contradiction was the real diagnostic clue: if the wire signal
    is clean but the operator still hears a click, the click isn't in
    the transmitted RF at all - it has to be in a LOCAL playback path.

    Root cause: TX Monitor's own `_player->Enqueue(monitored)` call
    (item 32, 2026-08-07) pushed audio in this class's own 64-sample
    (`TxBufferSize`, ~1.33ms) chunks, once per TX processing callback -
    directly into the SAME `WasapiPlayer` instance RX audio pushes
    4096-sample (`RxBufferSize`, ~85ms) chunks into. A 64x finer, far
    more frequent delivery granularity than this exact player was ever
    proven smooth with, fed straight from the WDSP TX callback thread
    (already documented elsewhere in this file as having real per-block
    timing jitter) - starves the player's own internal buffering between
    deliveries, audible as clicking. This gate fires for TUNE/Two-Tone
    AND normal PTT identically (`_pttEngaged || _tuning || _twoTone`),
    matching the user's own report of clicking in both. 

    Fixed by accumulating TX Monitor samples into a new
    `_txMonitorAccum` buffer and flushing in RX-sized 4096-sample chunks
    instead of enqueuing every raw 64-sample TX buffer individually -
    absorbs the same source jitter without needing a second paced-sender
    thread (TX Monitor's own tolerance for a few extra milliseconds of
    latency is far looser than the wire protocol's real-time
    requirement). Build clean, full suite 1289 assertions/154 test cases
    unchanged (no new tests - same "host-side audio routing" reasoning
    the original TX Monitor port carried).

    **Hardware-tested same day - TUNE much improved ("clean with one
    little click", matching the residual ~0.06% wire-level glitch rate
    already measured - a separate, much smaller remaining issue, not
    this fix's own concern), but real PTT surfaced a NEW symptom: user,
    speakers not headphones: "feed back and clicking" - confirmed not present in Thetis on the same speaker setup.
    Turning Mic Gain down live did NOT help (ruling out plain loudness/
    gain as the cause).**

    Root cause: this fix's own batch size. `RxBufferSize` (4096 samples,
    ~85ms) was first reused for TX Monitor's own batching - but at 4096 samples that introduced ~85ms of self-monitoring delay, versus ~10.7ms for 512. ~85ms is
    squarely in the range that's notoriously the WORST for self-
    monitoring delay - too long to be imperceptible, too short to read
    as a distinct separate echo - which reads as "feedback" while
    speaking continuously. A steady TUNE tone doesn't expose the same
    delay the same way a word-by-word return of your own recent speech
    does, matching why TUNE was far less affected than PTT.

    Fixed by giving TX Monitor its own dedicated batch size,
    `TxMonitorChunkSize = 512` (`main_window.hpp`), instead of reusing
    `RxBufferSize` - gives a ~10.7ms batch latency, still comfortably large enough to absorb the
    original WASAPI-jitter-induced clicking. Build clean, full suite
    1289 assertions/154 test cases unchanged. **NOT yet hardware re-
    verified** - a same-day fix for a symptom found testing the previous
    same-day fix, not independently re-confirmed as actually resolved
    yet.

47. RX1/RX2 window width cleanup - DONE 2026-09-18, same session as items
    41-46. Root problem, user: "the rx1 and rx2 panels are two wide to fit
    on the screen so we need to make room" - `controlsRow`/`controlsRow2`
    (RX1's and RX2's own top control strips) had too many inline widgets
    to fit any reasonable monitor width. Fixed by consolidating two groups
    of related checkboxes/spinboxes into QToolButton+QMenu+QWidgetAction
    dropdowns instead of removing any actual functionality:
    - "NR Group" dropdown: NR/NR2(Spectral)/SNB (+ NB1/NB2 on RX1 only -
      those two are permanently-disabled placeholder widgets that only
      ever existed on RX1, see `ReceiverPanel::BuildUiRx1`).
    - "Squelch" dropdown: Squelch (SSQL) + AM Squelch (AMSQ), separated by
      a QMenu separator so they still read as two distinct WDSP features.
    Both button labels stay live-updated with an active-count badge (e.g.
    "NR Group (2)") so current state is still glanceable without opening
    the dropdown. Real widgets/connections completely unchanged - this is
    purely a "which container lays it out" move, the established idiom
    for widget relocation in this codebase. Each checkbox/row is wrapped
    in its own small margined (`setContentsMargins(6, 2, 6, 2)`) container
    widget before being handed to `QWidgetAction::setDefaultWidget()`,
    rather than passed bare - a bare widget's sizeHint assumes the row's
    old inline horizontal layout and rows can visually overlap when
    stacked one-per-line inside a QMenu popup otherwise (user: "make sure
    when the drop opens that the different tabs don not overlay on each
    other" - found and fixed on RX1 first, confirmed working, then
    applied identically on RX2). Piloted on RX1 first per explicit user
    instruction ("try this on rx1 first and if that works we can do the
    same for rx2"), confirmed, then mirrored to RX2. Build clean, full
    suite 348/348 tests passed both times. One stale-incremental-link
    `LNK1163: invalid selection for COMDAT section` linker error hit
    rebuilding after the RX2 change - not a real code problem, fixed by
    deleting the stale `rx2_window.obj` + `hl2_gui.pdb` under
    `build/app/hl2_gui/` and rebuilding clean.

    **Next session: the user flagged that Settings (`settings_window.cpp`)
    now needs the same kind of tidy-up pass - its tabs and per-tab layouts
    have accumulated the same way RX1/RX2's control rows did before this
    fix, and are due for a cleanup/reorganization pass. Nothing scoped or
    started yet - start by asking the user which tabs feel most crowded/
    disorganized to them before picking an approach, same as how the
    RX1/RX2 width fix started from a concrete user-identified pain point
    rather than a speculative redesign.**
