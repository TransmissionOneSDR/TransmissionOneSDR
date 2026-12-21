# Performance audit, 14 December 2026 (at ef098782)

Scope: start-up to shutdown. Mostly code reading, plus the app's own logs and one snapshot of the running installed copy. No code was
changed. This PC's RAM was faulty at the time, so treat single odd readings with care.

**Afterwards, the same day:** findings 1 and 3 were fixed (1 MB receive buffer, reduced from 4 MB to limit audio delay after a pause; lost packets counted from the radio's packet numbers and
shown in Help > Why isn't it working? and the diagnostic report). Not yet tried with the radio. The text below describes the code as audited.

## What was measured, and what was not

| Item | Result | Source |
|---|---|---|
| Start-up, process start to audio output open | about 6 s | one start (21:07:05 to 21:07:11), `audio_open.log` |
| Memory of the running app | 1,140 MB private, 99 threads, 2,144 handles | one snapshot, main process only |
| Installed size | 572 MB | `C:\Transmission One SDR` |
| Windows default UDP receive buffer | 65,536 bytes | read on this PC |

**Not measured:** CPU, graphics load, frame rate, memory growth over time, shutdown time. The app was closed within 10 s of sampling
starting. (On 11 December the console view measured CPU 7.7 % and GPU 8.1 %.)

## Findings, most important first

### 1. The Hermes Lite 2 network socket keeps Windows' small default buffer
`src/hl2/protocol/radio_session.cpp` (constructor) sets only `reuse_address`. The Protocol 2 session asks for 4 MB
(`p2_session.cpp:55`). At 192 kHz (`main_window.cpp:10651`) the default 64 KB holds roughly 40 ms of packets with one receiver and
less with two. Any longer pause in reading loses received signal.

**Fix:** set `receive_buffer_size` to a few MB, as Protocol 2 does. One line, low risk.

### 2. All receive processing runs on the thread that reads the network
`StartReceiving` calls `ProcessReceivedSamples` directly (`main_window.cpp:7882`, `:12718`): spectrum feed, demodulation, limiter,
NR3 / DFN (`:12947`, `:13115`), extra slices and recorders. DFN was on in the settings read for this audit. A slow moment in any of
these delays the next packet read, which makes finding 1 matter more.

**Fix:** finding 1 first. Moving the processing to its own thread with a bounded queue is the larger, riskier change; do it only if
lost packets are then seen.

### 3. Lost radio packets are not counted
Nothing on the Protocol 1 receive side checks the packet sequence number, so losses cannot be seen, and findings 1 and 2 cannot be
confirmed or ruled out on air.

**Fix:** count gaps and show the count in the health check and the diagnostic report. Best done together with finding 1.

### 4. Audio and radio threads run at ordinary priority
No thread in `src` or `app` registers with the Windows multimedia scheduler or raises its priority (WASAPI render and capture, radio
I/O). A busy PC can delay them like any other program.

**Fix:** register the WASAPI threads and the radio I/O thread as "Pro Audio" (`AvSetMmThreadCharacteristics`). Needs a listening and
transmit test.

### 5. Some starts had heavy audio dropouts; the cause is not established
`audio_open.log`, first 60 s of each start: most starts end with 1 to 6 underruns. Much higher: 13 December 16:45 (254), 17:43
(816), 18:07 (226) and 14 December 21:07 (1,487, from about 30 s after opening, with no transmit logged then). The first three are
older than the DFN change, so DFN does not explain them. A disconnect or device change could also produce these figures.

The log stops after 60 s (`wasapi_player.cpp`, `statLogs < 12`), so later dropouts are not recorded at all.

**Fix:** keep a running underrun count for the whole session and log it when it rises.

### 6. Memory use is high and unexplained
1.1 GB private memory in the main process, not counting the web engine's own processes. One snapshot cannot say what holds it or
whether it grows. **Next:** sample over an hour of normal use.

### 7. The spectrum timer wakes 250 times a second
`main_window.cpp:749`: 4 ms precise timer whatever the frame rate. The saved setting here is 30 frames a second. Tying the interval
to the frame rate (at most half a frame period) would keep 120 / 144 Hz as it is. Gain not measured; probably small.

### 8. The shutdown safety net probably never fires (reliability, from reading only)
`closeEvent` calls `qApp->quit()` and then arms a 3 s `QTimer::singleShot` to force the process to end (`main_window.cpp:953-961`).
After `quit()` the event loop stops, so that timer is unlikely to run: a hang while closing would not be cut short.

**Fix:** use a detached thread for the deadline. Test by closing with the radio connected.

## Looked at and found reasonable

- Waterfall: ring buffer, one row drawn per frame, palette cached.
- Noise floor estimates use `nth_element`, not a full sort.
- No registry reads found in the receive chain or the two repeating timers' own code.
- WDSP wisdom and filters are cached between runs; `audio_open.log` is size limited.
- Start-up builds every window part at once, including all Settings pages. Deferring this would be a large change for a start that is
  already about 6 s, so it is not recommended.
- Install size is mostly the web engine, DFN and speech libraries (see `OPTIMISATION_2026-12-04.md`, section 3).

## Suggested order

1. Findings 1 and 3 together (small, and show whether anything is being lost).
2. Finding 5's logging.
3. Finding 4.
4. A measured hour on the radio (CPU, graphics, memory, lost packets, underruns) before deciding on findings 2, 6 and 7.
