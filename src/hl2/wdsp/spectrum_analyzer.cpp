#include "hl2/wdsp/spectrum_analyzer.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

// Deliberately flat extern "C" declarations, not an analyzer.h include -
// same reasoning as wdsp_channel.cpp's own remarks (comm.h, which
// analyzer.h pulls in, has no include guard - only one WDSP header may
// ever be included per translation unit). Signatures confirmed directly
// against third_party/wdsp/Source/analyzer.h/analyzer.c.
//
// REAL BUG found 2026-08-03 via AddressSanitizer (a genuine, reproducible
// heap-buffer-overflow READ inside Spectrum() itself, analyzer.c:1651) -
// root-caused after the crash was first (wrongly) suspected to be an
// FFTW-planner thread-safety race (tried fftw_make_planner_thread_safe(),
// did not help, see wdsp_channel.cpp's own remarks). ASan pointed at
// Spectrum() directly; a temporary diagnostic printf inside analyzer.c
// confirmed sizeof(dINREAL)==8 (double) at actual runtime, contradicting
// this comment's own PREVIOUS claim that dINREAL is always float. Root
// cause: comm.h itself (third_party/wdsp/Source/comm.h:104) does a bare,
// UNCONDITIONAL `#define _Thetis` ("manage differences among consoles" -
// WDSP's own upstream default, not anything this project's CMake
// controls), which makes dINREAL resolve to `double` via comm.h's own
// `#ifdef _Thetis` branch - NOT `float` as this file wrongly assumed
// when first written. dOUTREAL (GetPixels' own pixel type) has no such
// conditional - it's unconditionally `float` - so only Spectrum()'s pI/pQ
// parameters were affected. This was a 100%-deterministic type-size bug
// (every real call over-read exactly 2x the intended byte count from a
// float buffer) - NOT a race condition, despite how it looked (the
// resulting heap overrun only crashed VISIBLY when it happened to land
// on an unmapped page, which is what made it look load/timing-dependent
// across different test runs).
extern "C" {
void XCreateAnalyzer(int disp, int* success, int m_size, int m_num_fft, int m_stitch, char* app_data_path);
void DestroyAnalyzer(int disp);
void SetAnalyzer(
    int disp, int n_pixout, int n_fft, int typ, int* flp, int sz, int bf_sz, int win_type, double pi,
    int ovrlp, int clp, double fscLin, double fscHin, int n_pix, int n_stch, int calset, double fmin,
    double fmax, int max_w);
void Spectrum(int disp, int ss, int LO, double* pI, double* pQ); // dINREAL == double here, see this block's own remarks
void GetPixels(int disp, int pixout, float* pix, int* flag); // dOUTREAL is unconditionally float - unaffected
void SetDisplayDetectorMode(int disp, int pixout, int mode);
void SetDisplayAverageMode(int disp, int pixout, int mode);
void SetDisplayAvBackmult(int disp, int pixout, double mult);
}

namespace {
// Client-side crop + linear resample of the analyzer's raw, full-span
// pixel cache down to whatever zoom/pan window is currently selected -
// 2026-08-27 replacement for asking WDSP itself to do this windowing
// via SetAnalyzer's own clp/fsc_lin/fsc_hin parameters (see this file's
// own top-of-constructor remarks for why). Mirrors another SDR project's
// own real, hardware-verified crop-spectrum design (this project's own
// hardware-confirmed-working reference on the same HL2) - same
// crop-in-software approach, just keeping THIS app's own existing
// zoom-curve/pan-slider feel (a known-good reference implementation's
// log-curve zoom, a real pan slider that other project's own simpler
// fixed-center design doesn't have) rather than copying that project's
// own formula verbatim.
//
// `raw` and `out` may be the same width (pixelCount) - crops a
// [spanClipL, spanClipL+width) slice of `raw` and linearly resamples it
// back up to raw.size() output points, exactly the way GetVisibleOffsetRangeHz
// computes the Hz window this same crop represents (same width/
// spanClipL formula in both places, deliberately - see that function's
// own remarks for why this pairing matters).
void CropAndResample(const std::vector<float>& raw, std::vector<float>& out, double zoom, double pan) {
    const int n = static_cast<int>(raw.size());
    out.resize(static_cast<size_t>(n));
    if (n == 0) return;

    double zoomSlider = std::log10(9.0 * zoom + 1.0);
    constexpr double kZoomLimit = 100.0;
    double width = std::clamp(
        static_cast<double>(n) * (1.0 - (1.0 - 1.0 / kZoomLimit) * zoomSlider), 1.0, static_cast<double>(n));
    // NOT floored (unlike the old WDSP-side clip this replaced, which
    // needed an integer bin count) - CropAndResample's own resample loop
    // already handles a fractional start exactly via linear
    // interpolation, so keeping spanClipL as a real number gives an
    // exactly-symmetric crop at pan=0.5 instead of rounding it off by up
    // to half a display pixel.
    double spanClipL = pan * (n - width);

    if (width >= n) {
        out = raw;
        return;
    }

    // Same "clamp span to at least 1.0 sample" edge case that other project's own
    // cropSpectrum uses at maximum zoom - avoids a divide-by-zero/
    // fully-flat output when width rounds down to exactly 1.
    double span = (width > 1.0) ? (width - 1.0) : 1.0;
    double denom = std::max(1.0, static_cast<double>(n - 1));
    for (int i = 0; i < n; i++) {
        double srcf = spanClipL + (static_cast<double>(i) / denom) * span;
        int i0 = static_cast<int>(std::floor(srcf));
        double frac = srcf - i0;
        if (i0 < 0) { i0 = 0; frac = 0.0; }
        if (i0 >= n - 1) { i0 = n - 2; frac = 1.0; }
        out[static_cast<size_t>(i)] =
            raw[static_cast<size_t>(i0)] * static_cast<float>(1.0 - frac)
            + raw[static_cast<size_t>(i0 + 1)] * static_cast<float>(frac);
    }
}
} // namespace

namespace hl2::wdsp {

SpectrumAnalyzer::SpectrumAnalyzer(int disp, int sampleRate, int bufferSize, int fftSize, int frameRate, int pixelCount)
    : _disp(disp), _bufferSize(bufferSize), _pixelCount(pixelCount),
      _framePeriodSeconds(1.0 / static_cast<double>(frameRate)) {
    int success = 0;
    // m_num_fft=1, m_stitch=1 - no spur elimination / no sub-span
    // stitching, matching a known-good reference implementation's own
    // simplest real console-display config (its own SetAnalyzer call: "spur elimination
    // FFTs: not used for simple console display" / "stitches: no display
    // stitching used"). app_data_path unused by XCreateAnalyzer's own
    // body (only referenced by the FFTW-wisdom path elsewhere in WDSP) -
    // nullptr is safe.
    XCreateAnalyzer(disp, &success, fftSize, /*m_num_fft=*/1, /*m_stitch=*/1, nullptr);

    // clp=0, fscLin=fscHin=0.0 - ALWAYS the full, unclipped span, and
    // NEVER reconfigured again after this one call (SetZoomPan used to
    // re-invoke SetAnalyzer with a recalculated clip/span-clip every
    // time the zoom/pan slider moved - see the git history for the full
    // old formula). Real bug found 2026-08-27, user-reported ("this does
    // not align as it does on that other project"): comparing directly against
    // another SDR project's own real, hardware-verified analyzer setup
    // (wdsp_engine.cpp's configureAnalyzerForRx: clp=0, fsc_lin/
    // fsc_hin=0.0 always, zoom/pan handled ENTIRELY client-side in
    // WdspEngine::cropSpectrum) showed this app was the ONLY one of the
    // two asking WDSP itself to window/resample the display via clp/
    // fsc_lin/fsc_hin - a mechanism this app's own GetVisibleOffsetRangeHz
    // had to independently REIMPLEMENT in C++ to know what Hz range the
    // result represented, with no way to confirm that reimplementation
    // exactly matched WDSP's own real internal interpretation bin-for-
    // bin. That's exactly the shape of bug a long-open, never-resolved
    // investigation had been chasing (click-to-tune landing on the wrong
    // frequency, by an offset that grew with distance from center - see
    // this project's own session notes) - this rewrite removes the
    // whole class of bug instead of chasing the exact formula mismatch:
    // WDSP now always hands back the FULL span (clip cancels out
    // trivially, since there IS no clip), and this class's own
    // CropAndResample (above) does 100% of the zoom/pan windowing
    // itself, in the exact same formula GetVisibleOffsetRangeHz uses to
    // describe it - the two literally cannot disagree with each other
    // any more, unlike a from-scratch reimplementation of WDSP's own
    // internal span-clip math.
    constexpr int kClip = 0;
    constexpr double kKaiserPi = 14.0; // a known-good reference implementation's own real constant (only used if win_type selects Kaiser)
    constexpr int kWindowType = 6; // a known-good reference implementation's own real default (window_type field)
    int flip[1] = {0}; // "no spur elimination => only one spur_elim_fft and it's spectrum is not flipped" - a reference implementation's own comment
    constexpr double kKeepTimeSec = 0.1; // a known-good reference implementation's own real constant

    int overlap = static_cast<int>(std::max(0.0, std::ceil(fftSize - static_cast<double>(sampleRate) / frameRate)));
    int maxW = fftSize + static_cast<int>(std::min(kKeepTimeSec * sampleRate, kKeepTimeSec * fftSize * frameRate));

    SetAnalyzer(
        disp, /*n_pixout=*/1, /*n_fft=*/1, /*typ=*/1 /*complex I/Q*/, flip, fftSize, bufferSize, kWindowType,
        kKaiserPi, overlap, kClip, /*fscLin=*/0.0, /*fscHin=*/0.0, pixelCount, /*n_stch=*/1, /*calset=*/0,
        /*fmin=*/0.0, /*fmax=*/0.0, maxW);

    // Detector/Averaging, 2026-08-21 - see SetDetectorMode/SetAverageMode's
    // own header remarks for the full real-mode-number provenance. Applied
    // here at construction (a known-good reference implementation's own
    // real universal defaults for every display, not something that
    // varies per-instance) rather than requiring every one of this app's
    // 3 call sites (RX1/RX2/TX) to remember to push it separately. 0.030s
    // ("30ms") is that reference implementation's own real live
    // Panadapter "Time" value (confirmed for RX1; used
    // uniformly here since RX2/TX's own real values weren't individually
    // confirmed) - see SetAverageMode's own remarks for why only ONE
    // averaging setting is possible here at all (this analyzer's single
    // pixout feeds both the spectrum trace AND, via the GPU renderer's
    // own PushRow, the waterfall row copied from it).
    SetDetectorMode(0); // positive peak - matches WDSP's own construction default already, pushed explicitly now instead of relying on that coincidence
    SetAverageMode(3, 0.030); // weighted averaging of log data = real reference "Log Recursive" - WDSP's own construction default was 0 (no averaging) until this call
}

void SpectrumAnalyzer::SetDetectorMode(int mode) { SetDisplayDetectorMode(_disp, /*pixout=*/0, mode); }

void SpectrumAnalyzer::SetAverageMode(int mode, double timeConstantSeconds) {
    SetDisplayAverageMode(_disp, /*pixout=*/0, mode);
    // Standard exponential-smoothing coefficient - see this method's own
    // header remarks for why this formula (not independently verified
    // against the reference implementation's own C# conversion, but derived from the same
    // math WDSP's own per-frame recursion already uses).
    double backmult = std::exp(-_framePeriodSeconds / timeConstantSeconds);
    SetDisplayAvBackmult(_disp, /*pixout=*/0, backmult);
}

SpectrumAnalyzer::~SpectrumAnalyzer() {
    DestroyAnalyzer(_disp);
}

void SpectrumAnalyzer::Feed(std::span<const float> i, std::span<const float> q) {
    if (i.size() != static_cast<size_t>(_bufferSize) || q.size() != static_cast<size_t>(_bufferSize))
        throw std::invalid_argument("SpectrumAnalyzer::Feed: input size must equal the analyzer's bufferSize");
    // Convert to double - Spectrum()'s real ABI takes dINREAL* (double in
    // this build), see the extern "C" block's own remarks. Callers still
    // think in float (matching this project's existing I/Q buffer type
    // everywhere else, RxChannel/TxChannel included) - this conversion is
    // purely a boundary detail of this one native call.
    _iScratch.assign(i.begin(), i.end());
    _qScratch.assign(q.begin(), q.end());
    // ss=0, LO=0 - single sub-span, single LO position (no stitching/spur
    // elimination, matching this analyzer's own SetAnalyzer config).
    Spectrum(_disp, /*ss=*/0, /*LO=*/0, _iScratch.data(), _qScratch.data());
}

void SpectrumAnalyzer::SetZoomPan(double zoom, double pan) {
    // No SetAnalyzer call any more - see this class's own header/
    // constructor remarks. Purely a stored preference now, read back by
    // GetPixels()' own CropAndResample call and by
    // GetVisibleOffsetRangeHz below.
    _zoom = std::clamp(zoom, 0.0, 1.0);
    _pan = std::clamp(pan, 0.0, 1.0);
}

std::pair<double, double> SpectrumAnalyzer::GetVisibleOffsetRangeHz(double sampleRateHz) const {
    // Deliberately the EXACT same width/spanClipL formula CropAndResample
    // (spectrum_analyzer.cpp, anonymous namespace) uses on _pixelCount -
    // see this function's own header remarks for why sharing one formula
    // (rather than two independent ones that both need to agree with
    // WDSP's own internal behavior) is the actual fix here. "n/2.0" is
    // exactly the LO/0Hz reference bin now (no clip to cancel out - the
    // analyzer's raw output trivially spans the full sample rate).
    int n = _pixelCount;
    double zoomSlider = std::log10(9.0 * _zoom + 1.0);
    constexpr double kZoomLimit = 100.0;
    double width = std::clamp(static_cast<double>(n) * (1.0 - (1.0 - 1.0 / kZoomLimit) * zoomSlider), 1.0, static_cast<double>(n));
    double spanClipL = _pan * (n - width); // not floored - see CropAndResample's own remarks
    double hzPerPixel = sampleRateHz / static_cast<double>(n);
    double loOffsetHz = (spanClipL - n / 2.0) * hzPerPixel;
    double hiOffsetHz = (spanClipL + width - n / 2.0) * hzPerPixel;
    return {loOffsetHz, hiOffsetHz};
}

bool SpectrumAnalyzer::GetPixels(std::vector<float>& out) {
    // Pull WDSP's own raw, full-span frame into _rawCache. Same "retain
    // the last good frame on flag=0" discipline that other project's own copySpectrum
    // uses (this analyzer's single pixout feeds both the trace and, via
    // the renderer's own PushRow, the waterfall - both need something
    // valid even on a frame with no fresh WDSP data yet) - first-call
    // init to a quiet floor rather than leaving it default-constructed
    // empty/zero.
    if (static_cast<int>(_rawCache.size()) != _pixelCount) {
        _rawCache.assign(static_cast<size_t>(_pixelCount), -200.0f);
    }
    int flag = 0;
    ::GetPixels(_disp, /*pixout=*/0, _rawCache.data(), &flag);

    // REAL BUG FIXED 2026-09-05 (confirmed live: user compared this app's
    // spectrum against a real known-good reference HL2 session tuned to
    // the identical real frequency in USB - the SAME known signal sat on
    // the WRONG side
    // of the tuning line here, while sounding correct in both USB and LSB
    // through the speaker). Audio being correct rules out an I/Q-swap
    // upstream (RxChannel/fexchange2 gets the identical, correctly-
    // ordered I/Q this analyzer's own Feed() does, see that method's own
    // remarks) - so the mirror is isolated to WDSP's raw analyzer output
    // itself, not this app's I/Q feed. This project's own rule is to keep
    // WDSP as close to upstream as possible (only the few small, documented
    // patches listed in third_party/README.md), so the
    // fix lives entirely on this side of the native boundary: reverse the
    // raw frame once, right here, before EITHER consumer below (the fast
    // full-span path and CropAndResample) ever sees it - every renderer,
    // the waterfall (fed from this same GetPixels() via PushRow), and
    // GetVisibleOffsetRangeHz's own ascending-index-is-ascending-frequency
    // assumption all become correct from this single choke point, without
    // touching click math, ruler math, or any renderer separately. This
    // also directly explains the ALSO-open click-to-tune mirror
    // investigation: with the trace itself flipped, clicking the visually
    // correct signal bump was clicking the WRONG fractionX for that real
    // frequency (a project note
    // investigation) - expected to close as a side effect of this fix.
    //
    // Gated on flag!=0 (real bug fixed 2026-09-05, code-review audit):
    // when flag==0, WDSP's own ::GetPixels leaves _rawCache untouched
    // (still holding whichever frame the LAST real, flag!=0 call already
    // reversed) - reversing it again here would flip it back to mirrored
    // order every time this is polled with no fresh data (this app's own
    // 8ms spectrum-timer poll rate is faster than real frame delivery, so
    // most calls have flag==0). Currently harmless only because every
    // caller gates on this method's own boolean return and never reads a
    // flag==0 result - gating the reverse itself removes that fragility
    // instead of relying on every future caller getting the gate right.
    if (flag != 0) std::reverse(_rawCache.begin(), _rawCache.end());

    // Full span, no zoom - hand the cached frame straight back, same
    // fast path that other project's own copySpectrum takes (avoids the resample loop
    // entirely on the common "not zoomed in" case).
    if (_zoom <= 0.0) {
        out = _rawCache;
    } else {
        CropAndResample(_rawCache, out, _zoom, _pan);
    }
    return flag != 0;
}

} // namespace hl2::wdsp
