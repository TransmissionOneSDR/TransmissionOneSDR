# Vendored third-party code

## wdsp/ - TAPR/OpenHPSDR WDSP, version 2.11

The actual DSP engine (filters, AGC, noise reduction, CESSB, etc.) - real C
source, not something this project reimplements. Vendored (copied, not a git
submodule) from `wdsp 2.11/Source` of upstream:

  https://github.com/TAPR/OpenHPSDR-wdsp.git (master, e69de50, 2026-10-15)

Copied as a plain directory rather than re-added as a submodule so this
project has zero network dependency on the upstream WDSP repo to build.
License: GPL (see `wdsp/LICENSE.txt`). Reference manual: `wdsp/WDSP_Guide__Rev_2_1_0.pdf`.

Updated 2.10 -> 2.11 on 2026-10-19 the same way (base = upstream 2.10, ours = this copy, theirs = upstream 2.11; only emph.c needed a real merge, it merged without conflicts). 2.11 adds the CW noise-reduction models (nnr_model_2/3, nnrbypass) and fixes in fmd.c, emph.c, emnr.c, nnet.c; hosts must call SetChannelState(ch, 0, 1) before CloseChannel, which RxChannel/TxChannel now do in their destructors.

Updated 2.00 -> 2.10 on 2026-09-24 by a 3-way merge (base = upstream 2.00,
ours = this vendored copy, theirs = upstream 2.10) so the local header/API
patches below survived. 2.10 adds the neural-network noise reduction (NNR:
nnr.c/nnet.c/nnio.c plus the two embedded 'Standard'/'Premium' model files,
plain C, no external runtime dependency) and drops FDnoiseIQ.c/.h and
fastmath.h (nothing in this project used them).

Local patches carried on top of upstream (re-check on the next update):

- `impulse_cache.c`: lookup, add and save hold the critical section for the whole list walk (2026-12-08, when the filter cache was
  switched on). Upstream only guards the on/off flag, and this app builds filters on several threads.
- `wbfm.c` `SetRXAWBFMdmph`: the choice now reaches the two de-emphasis filters (2026-12-08). Upstream only stores it.
- `eer.c` `xeer`: phase-only output of a silent sample is 0 (2026-12-08). Upstream divides zero by zero.
- `nurbs_spline.c` `read_spline`: a point count above 65536 is refused (2026-11-28). A damaged PureSignal correction file otherwise
  reaches `ns_malloc`, which calls `exit()`.
  - TXA.c: TX bandpass bp0/bp1/bp2 default to 4096 taps, minimum phase
  - emph.c: `SetTXAFMEmphRun` (upstream 2.10 has its own `SetTXAFMPreEmphRun`)
  - bandpass.h, fmd.h, fmsq.h, iir.h: declarations for functions that are
    implemented and exported upstream but never declared in their headers

- `emnr.c`/`.h`, `nnr.c`/`.h`, `wcpAGC.c`/`.h`, `RXA.c`, `wdsp.h`: NR2 and NNR behind the AGC take the AGC's gain out of what they
  see (2026-12-17, ours). The AGC records the gain it put on each sample; `SetRXAEMNRagcTrack` and `SetRXANNRagcTrack` turn it off.

- `iobuffs.c`: `dexchange` copies the block's input before releasing a blocking (`bfo`) caller (2026-12-17, ours). Released
  first, the caller could overwrite the input ring during the copy: a rare click. Transmit always uses `bfo`.

- `analyzer.c`: `DestroyAnalyzer` waits for FFT work still running before it frees memory (2026-12-26, ours). Upstream only
  waits in `SetAnalyzer`.

If WDSP ever needs updating again, re-copy `Source/` from a newer
`OpenHPSDR-wdsp` checkout and re-apply the patches above.

## fftw/ - FFTW 3.3.5 prebuilt Windows binaries

WDSP's only external dependency (FFT planning/execution). Vendored
(prebuilt `.lib`/`.dll` + headers), built via
`lib /machine:x64 /def:libfftw3-3.def` against the official FFTW Windows
binary release. License: GPL (see `fftw/LICENSE-COPYING.txt`).

## codec2/ - codec2/FreeDV 1.3.0 source (vendored, MSVC cannot build it directly)

Source only, see `codec2/`'s own provenance note at the top of this
directory listing (tag 1.3.0, commit `78bad410515690eac071865dd564f1cf1c44f8db`; DLL rebuilt 2026-12-16 with MSYS2 GCC 16.2).
codec2 is C99 and uses `complex.h`/`_Complex` throughout (nlp.c, lpc.c,
quantise.c, and others) - **MSVC's C compiler does not support this in any
conformance mode** (confirmed 2026-09-03: a `/std:c11` attempt made the
error count go up, not down). This is NOT something patchable in codec2's
source without rewriting its core DSP math by hand across many files - a
correctness risk not worth taking for a vocoder.

## codec2-mingw-prebuilt/ - the actual solution: MinGW-built DLL + MSVC import lib

Solved 2026-09-04 by splitting the toolchain, the same pattern this
project already uses for `fftw/` above (and the same pattern FFmpeg and
many other C libraries use to ship GCC-built Windows binaries that MSVC
apps link against): build codec2 with a real C99 compiler (GCC via
MSYS2/mingw-w64, which has zero issues with `complex.h`) as a **DLL**,
then generate an MSVC-compatible **import library** from its exports with
MSVC's own `lib.exe /def:... /machine:x64` - exactly like `fftw/`'s own
`lib /machine:x64 /def:libfftw3-3.def` step. A DLL boundary sidesteps
every static-link runtime-mismatch risk between MinGW's CRT and MSVC's
UCRT; only a clean C function-call ABI crosses the boundary.

Contents:
- `bin/libcodec2.dll` + `bin/libgcc_s_seh-1.dll` + `bin/libwinpthread-1.dll` -
  the codec2 DLL and its two mingw-w64 runtime dependencies. All three MUST
  ship next to any consuming .exe (same as the Qt DLLs already copied into
  `build/app/hl2_gui/Release/`).
- `lib/codec2.lib` - the MSVC-consumable import library. `lib/codec2.def`
  is the export list it was generated from (all 568 symbols codec2 exports,
  not just the public `freedv_api.h` surface - simpler than filtering, and
  harmless since only what's actually called gets referenced).
- `comp.h`, `codec2.h`, `codec2_fifo.h`, `freedv_api.h` - the public headers
  a consumer needs (`freedv_api.h` transitively needs `comp.h`).

**Verified working end-to-end** (2026-09-04): an MSVC-compiled test
program linked against `lib/codec2.lib`, calling `freedv_open(FREEDV_MODE_1600)`
with `bin/*.dll` alongside it, correctly returned `modemRate=8000
speechRate=8000` and `freedv_close` didn't crash.

**To regenerate** (only needed if codec2 is ever re-vendored/updated):
1. Install MSYS2 (`winget install -e --id MSYS2.MSYS2`), then install the
   toolchain: `pacman -S mingw-w64-x86_64-gcc mingw-w64-x86_64-cmake mingw-w64-x86_64-make`.
2. **Put `C:\msys64\mingw64\bin` on PATH before invoking any of it** - GCC's
   actual compiler backend, `cc1.exe` (buried in
   `mingw64/lib/gcc/x86_64-w64-mingw32/<ver>/`), fails with
   `STATUS_DLL_NOT_FOUND` (exit code -1073741515) without this, and
   `gcc.exe --version` deceptively still works since it's just a driver -
   the failure only shows up on an actual compile.
3. Configure+build codec2 in a **separate** build directory (never the
   main `build/` - that's a live MSVC build tree) with the MinGW
   toolchain: `cmake -G "MinGW Makefiles" -DCMAKE_C_COMPILER=C:/msys64/mingw64/bin/gcc.exe
   -DCMAKE_MAKE_PROGRAM=C:/msys64/mingw64/bin/mingw32-make.exe
   -DBUILD_SHARED_LIBS=ON -DUNITTEST=OFF -DLPCNET=OFF ../third_party/codec2`,
   then `mingw32-make codec2`.
4. Extract the export list: `objdump -p src/libcodec2.dll` (with
   mingw64/bin on PATH), grep the named-export lines out of the "Ordinal
   Table" section (not the earlier RVA-only "Export Address Table"
   section), write a `.def` file (`LIBRARY libcodec2.dll` / `EXPORTS` /
   one name per line).
5. Generate the import lib with MSVC's own `lib.exe` (found under
   `VC\Tools\MSVC\<ver>\bin\Hostx64\x64\lib.exe`):
   `lib.exe /def:codec2.def /out:codec2.lib /machine:x64`.
6. Copy the DLL + its 2 mingw runtime DLLs + the new `codec2.lib`/`.def`
   into `codec2-mingw-prebuilt/`, re-verify with a throwaway MSVC test
   program before replacing the committed copy.

## radae_c/ + opus_dnn/ + r8brain/ + freedv_text/ - RADE V1+V2, native MSVC build

### radae_c/ replaced on 2026-12-04 by the official rade_c (this supersedes the radae_c text further down)

- Source: https://github.com/freedv/rade_c, commit `aae32b90a8f24188bd64f94b04a4e13e54cc7383` (16 December 2026; updated from `79e3374f` on 17 December), the library
  files of `src/` only, plus `LICENSE`. `CMakeLists.txt` and `NOTICE` here are this project's own. The earlier SV1EIA copy is
  in git history.
- Used for **RADE V1** (`hl2_freedv`, `rade_codec.cpp`) and **RADE V2** (`hl2_rade`). V1 used a prebuilt MinGW `librade.dll`
  until 5 December 2026.
- Local change 1, `src/rade_api.h`: a `RADE_STATIC` branch with an empty `RADE_EXPORT` (MSVC rejects upstream's placement).
- Local change 2, `opus_dnn/dnn/nnet.c`: `MAX_CONV_INPUTS_ALL 2048` (upstream's `opus-nnet.c.diff`).
- `config.h` here is this project's own, empty: upstream's sources include it and our Opus copy has none. So
  `opus_select_arch()` gives 0 (no run-time processor detection); Opus's maths still uses SSE2 through `__SSE2__`.
- `rade_speech.c` / `.h` (new upstream) are not copied: T1 uses Opus's vocoder itself.
- When updating: copy the new library files and re-apply changes 1 and 2.

Vendored 2026-10-03 from `sv1eia/Thetis-RADE` (Christos Nikolaou/SV1EIA,
GPL-2 overall / BSD-2-Clause for radae_c itself - see each directory's own
LICENSE), a fork of `ramdor/Thetis` (archived 2026-04-02) that adds a full
RADE V1+V2 digital-voice integration and HL2 support. Pulled via sparse
git clone of `Project Files/lib/{radae_c,opus_dnn,r8brain,freedv_text}`.

- `radae_c/` - David Rowe's RADE (Radio Autoencoder) neural codec, pure-C
  port (`peterbmarks/radae_nopy` lineage). ~112MB, almost entirely the
  baked NN weight data (`rade_*_data.c`, V1 and V2 both compiled in - see
  `rade_api.h`'s own remarks: V1 vs V2 is a RUNTIME flag,
  `RADE_PROTOCOL_V2`, not a compile-time choice). `CMakeLists.txt` here is
  NOT from upstream (upstream ships a raw MSVC `.vcxproj` for Thetis's own
  non-CMake build) - its source list and defines are copied verbatim from
  `radae_c/msvc/radae_c.vcxproj` so this build matches the author's own
  verified-working configuration.
- `opus_dnn/` - a vendored subset of `xiph/opus` (pinned commit
  `940d4e5af64351ca8ba8390df3f555484c567fbb`, per `opus_dnn/commit_pin.txt`)
  providing the LPCNet feature extractor and FARGAN vocoder radae_c needs.
  Built via Opus's own real upstream `CMakeLists.txt` (not hand-authored -
  SV1EIA's own build hand-picks files into a raw MSVC project instead,
  since Opus at this commit ships no MSVC project of its own; this project
  already uses CMake throughout, so using Opus's real CMake build directly
  was simpler here than it was for Thetis). Root `CMakeLists.txt` forces
  `OPUS_DRED=ON OPUS_OSCE=ON OPUS_DEEP_PLC=ON` (radae_c needs all three)
  and `OPUS_DISABLE_INTRINSICS=ON` (see below) and shadows `BUILD_TESTING`
  locally for this one `add_subdirectory` call (this project's own
  `enable_testing()` otherwise leaks into Opus's `if(OPUS_BUILD_TESTING OR
  BUILD_TESTING)` and pulls in `test_opus_*` targets whose `tests/`
  sources were never vendored).
  - SV1EIA's own vendored copy of `opus_dnn/` was missing every
    architecture-specific intrinsics subdirectory (`celt/x86`, `celt/arm`,
    `silk/x86`, `silk/arm`, `silk/fixed/arm`, `dnn/x86`, `dnn/arm`, ...) -
    not a mistake on this project's part, genuinely absent upstream in
    their fork, because their own raw-MSVC build hand-picks files and
    never exercises Opus's CMake x86-intrinsics code path the way
    `add_subdirectory(opus_dnn)` here does. Re-fetched the complete real
    `silk/`, `celt/`, `dnn/`, `include/`, `src/`, `cmake/` trees from
    upstream `xiph/opus` at the exact pinned commit above to fill the
    gaps - diffed file-by-file against SV1EIA's copy first to confirm
    nothing legitimate was lost (**`dnn/` needed its original SV1EIA copy
    restored and merged with upstream's `x86`/`arm` subdirs, NOT a
    wholesale replacement** - SV1EIA's `dnn/` carries real baked model
    weights, e.g. `fargan_data.c` ~22MB, `dred_rdovae_enc_data.c` ~27MB,
    that are not part of a plain git clone of that commit and are not
    reproducible from source without the separate model-training/export
    step `dnn/download_model.bat` points at).
  - `OPUS_DISABLE_INTRINSICS=ON`: correctness-first choice for the first
    build-feasibility milestone, since SV1EIA's gap above meant the x86
    RTCD code path had never been exercised by anyone. Revisit for
    performance once a real app integration exists to benchmark against.
  - `add_subdirectory(third_party/opus_dnn)` / `add_subdirectory(third_party/radae_c)`
    in the root `CMakeLists.txt` must NOT use `EXCLUDE_FROM_ALL` (unlike
    `codec2/` above) - with it, `cmake --build --target radae_c` under the
    Visual Studio generator tries to open a bare `radae_c.vcxproj` by
    filename instead of its real nested path and fails with MSB1009. A
    real CMake/VS-generator quirk specific to `EXCLUDE_FROM_ALL` targets
    in a nested subdirectory, not anything specific to this library.
- `r8brain/` - `avaneev/r8brain-free-src`, sample-rate conversion on
  radae_c's encoder I/O. Small (536KB), vendored but not yet wired into
  any CMake target (no app integration exists yet - see below).
- `freedv_text/` - `drowe67/freedv-gui`'s `rade_text` LDPC-encoded EOO
  (End-Of-Over) callsign codec. Small (115KB), vendored but not yet wired
  into any CMake target.

**Verified working end-to-end 2026-10-03**: `tools/radae_smoke_test` opens
both RADE V1 and RADE V2 (same handle type, `RADE_PROTOCOL_V2` flag),
encodes ~3 seconds of a deterministic dummy feature vector with repeated
`rade_tx()` calls (one call's ~100ms output is far too short for an
OFDM-style acquisition algorithm - this needs a real multi-second signal,
the same way continuous speech would produce one), feeds it straight back
into the same handle's `rade_rx()` in `rade_nin()`-sized chunks, and
confirms `rade_sync()` goes true with a sane SNR estimate for BOTH
protocols (V1: synced, 3dB; V2: synced, -2dB) - a genuine, if synthetic,
round-trip through the real neural encoder/decoder, not just "it compiles".
Zero warnings, zero errors, 852/852 of this project's own existing tests
still pass unaffected.

**Not yet done** (a future session's work, not started): LPCNet feature
extraction from real audio in and FARGAN speech synthesis out (the smoke
test above encodes a synthetic dummy vector, not real voice - "note
vocoder is not encapsulated in API in this version", `rade_api.h`'s own
remark), `r8brain` resampling wired in, `rade_text` EOO callsign wiring,
any actual TX/RX chain or GUI integration into `hl2_gui`, and a real
decision on whether/how to replace `rade-mingw-prebuilt/`'s existing live
link in `hl2_freedv` now that this native build is proven to work. See
project memory (`project_hl2_cpp23_20261003_translated_tx_power_fix_and_session_close.md`
and its own follow-up) for the full research trail.

## r8brain/ - sample rate converter, rade_text/ - EOO callsign codec, radae_micdsp/ + rnnoise/ + libebur128/ + webrtc_agc/ - RADE TX mic chain

Completes the full RADE TX-path dependency set, all vendored 2026-10-03/04
from `sv1eia/Thetis-RADE` and proven working by `tools/radae_smoke_test`
(real streaming round-trips, not just "it compiles" - see that tool's own
`main.cpp` for the actual test code). Real architecture (how all of this
chains together: FIFO order, the real RADE_TX_SCALE_V1/V2 gain constants,
the mono-audio-through-WDSP's-normal-TX-chain answer to the long-open
"does RADE bypass SSB modulation" question) is documented in project
memory, `project_hl2_cpp23_rade_real_architecture_20261004.md` - **read
that file before writing any RADE TX/RX integration code**, not this one.

- **`r8brain/`** - `avaneev/r8brain-free-src` (MIT), the 24-bit linear-phase
  resampler RADE's real TX path uses for 48kHz<->16kHz (mic side) and
  8kHz<->outrate (modem side). Mostly header-only template-class C++; only
  PFFFT (`fft/*.c`) needs compiling. `r8b::InterpFilterFracs` is declared
  `extern` and deliberately left for the consumer to define (confirmed
  against Thetis's own real consumer, `r8brain_wrap.cpp`) - this project's
  own definition lives in `tools/radae_smoke_test/main.cpp` for now, will
  need to move somewhere shared once a real app integration exists.
  `NOMINMAX` is required before including any r8brain header (its PFFFT
  headers transitively pull in `<windows.h>`).
- **`freedv_text/`** (the `rade_text` EOO codec) - see its own
  `commit_pin.txt` for full detail, already documented there.
- **`radae_micdsp/`** - Thetis's own glue (`Source/ChannelMaster/
  radae_micdsp.c`, no upstream project of its own) chaining RNNoise ->
  ITU-R BS.1770 K-weighted AGC -> 3-band biquad EQ, exactly RADE's real
  TX mic-conditioning stage. Self-contained (verified via grep before
  vendoring: zero references to any other Thetis global).
  - **`rnnoise/`** - `xiph/rnnoise` (BSD), the standalone library (distinct
    from `opus_dnn/`'s own internal RNN-derived DRED/OSCE code). Its baked
    model weights (`src/rnnoise_data.c`, ~75MB) are NOT committed to any
    git repo, upstream's own or SV1EIA's fork - fetched separately via the
    real documented URL pattern from upstream's own `download_model.sh`:
    `https://media.xiph.org/rnnoise/models/rnnoise_data-<model_version>.tar.gz`
    (the hash comes from this directory's own `model_version` file).
    SHA-256 verified against that same hash before vendoring. Same
    missing-`x86/`-subdirectory gap as `opus_dnn/` (SV1EIA's own raw-MSVC
    build never exercises a generic CMake x86-intrinsics path) - re-fetched
    from upstream `xiph/rnnoise`, same fix shape.
  - **`libebur128/`** - `jiixyj/libebur128` (MIT), the real loudness
    measurement library (ITU-R BS.1770) the AGC stage uses, matching
    FreeDV-GUI's own -23 LUFS default. `<sys/queue.h>` (BSD, no MSVC
    equivalent) initially looked missing, but SV1EIA's own vendored copy
    DOES include upstream's own bundled portable replacement - just one
    level deeper (`ebur128/queue/sys/queue.h`) than the first include
    path reached. Fixed by pointing the include path there, not by
    fetching anything extra.
  - **`webrtc_agc/`** - the WebRTC project's standalone AGC/soft-limiter
    module (`agc.c`/`.h` only - `main.c`, a demo entry point, deliberately
    excluded, matching Thetis's own real `.vcxproj` file list).
    `agc.h`'s `#include "../../util/sanitizers.h"` is a Thetis-project-
    relative path that only resolves inside their own directory layout -
    **local patch** (same documented shape as `rade_text.c`'s own
    `ulog_stub.h` fix): points at a local `sanitizers.h` instead, vendored
    verbatim from SV1EIA's own real stub at `Project Files/util/
    sanitizers.h` (they'd already solved this exact problem).

**Verified working** (`tools/radae_smoke_test`, same session): r8brain
real streaming 48k->16k->48k round-trip, peak preserved almost exactly
(0.5001 vs 0.5 input). rade_text: a real callsign round-trips through the
actual on-air LDPC/QPSK wire format. radae_micdsp: 1 real second of audio
through RNNoise->AGC->EQ, sane non-silent output. All 852 pre-existing
tests and `hl2_gui`'s own build still pass unaffected throughout.

## libspecbleach/ - spectral noise reduction (the NR4 receive noise reduction)

`lucianodato/libspecbleach` v0.5.0 (commit 5ab0e06, 2026-12-13), LGPL 2.1 or
later (see its LICENSE); brings its own copy of PFFFT (thirdparty/pffft/
LICENSE.txt). Vendored 2026-12-17, sources unchanged; tests, examples and
extras left out. Built as a static library by the root CMakeLists.txt, which
adds `/experimental:c11atomics` for MSVC and leaves the AVX file out (the
library only uses it with GCC). Used only by `src/hl2/audio/rx_denoiser.cpp`.
