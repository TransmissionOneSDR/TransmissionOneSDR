#pragma once

#include <span>
#include <utility>
#include <vector>

// A thin wrapper around WDSP's own spectrum analyzer (analyzer.c in the
// WDSP source this project already vendors, third_party/wdsp/Source),
// which exports CreateAnalyzer/SetAnalyzer/Spectrum/GetPixels/
// DestroyAnalyzer - the FFT engine is WDSP's (credit: Warren Pratt, NR0V),
// NOT reimplemented here; this class adds the RAII lifetime, the frame
// caching, zoom/pan cropping and the display-orientation fix below. It
// calls those functions directly, the same "no interop boundary" approach
// as RxChannel/TxChannel. (Wording revised 2026-09-25: an earlier version
// described this as ported from another application's display code; it
// only ever used WDSP's own analyzer API.)
namespace hl2::wdsp {

/// A safe RAII wrapper around one WDSP spectrum analyzer "display" - a
/// SEPARATE index space from RXA/TXA channel indices (WDSP's own
/// dMAX_DISPLAYS = 72, comm.h) - opens on construction, closes on
/// destruction, same discipline as RxChannel/TxChannel.
class SpectrumAnalyzer {
public:
    /// disp: display index, must be unique across every open analyzer in
    /// the process (separate namespace from RX/TX channel indices).
    /// sampleRate: the rate Feed()'s I/Q samples arrive at.
    /// bufferSize: samples per Feed() call - must match whatever chunk
    /// size the caller's own RX accumulate loop already produces (fed
    /// straight through to SetAnalyzer's own bf_sz/buff_size parameter).
    /// fftSize: real FFT transform size - 4096 matches a known-good
    /// reference implementation's own real default (fft_size field).
    /// frameRate: target spectrum updates/sec - 15 matches that reference
    /// implementation's own real default (frame_rate field) - drives the
    /// overlap-per-FFT-frame calculation the same way it computes it.
    /// pixelCount: number of pixel values GetPixels() returns per call -
    /// the width the caller intends to render at.
    SpectrumAnalyzer(int disp, int sampleRate, int bufferSize, int fftSize = 4096, int frameRate = 15, int pixelCount = 800);
    ~SpectrumAnalyzer();

    SpectrumAnalyzer(const SpectrumAnalyzer&) = delete;
    SpectrumAnalyzer& operator=(const SpectrumAnalyzer&) = delete;
    SpectrumAnalyzer(SpectrumAnalyzer&&) = delete;
    SpectrumAnalyzer& operator=(SpectrumAnalyzer&&) = delete;

    /// Feeds one buffer's worth of I/Q samples (exactly bufferSize each,
    /// the value passed to the constructor) into the analyzer's own
    /// internal accumulation/FFT pipeline. Throws std::invalid_argument if
    /// either span's size doesn't match.
    void Feed(std::span<const float> i, std::span<const float> q);

    /// Pulls the most recently computed pixel frame (dB-scaled amplitude
    /// per pixel, pixelCount values) into `out` (resized to pixelCount).
    /// Returns false if no new frame is ready yet (matches WDSP's own
    /// GetPixels flag=0 "try again later" - not every call produces fresh
    /// data, spectrum frames arrive at frameRate, not every audio buffer).
    [[nodiscard]] bool GetPixels(std::vector<float>& out);

    /// Sets zoom (0.0 = full span, 1.0 = maximum zoom-in) and pan (0.0 =
    /// low-frequency edge, 1.0 = high-frequency edge of the CURRENT
    /// zoomed span) - same "feel" formula as a known-good reference
    /// implementation's own real zoom/pan sliders (zoom_slider =
    /// log10(9*z+1), width = pixelCount*(1-(1-1/100)*zoom_slider),
    /// span_clip_l = floor(pan*(pixelCount-width))), but applied PURELY
    /// client-side now (2026-08-27 rewrite) - see this class's own .cpp
    /// remarks for why. Never re-invokes SetAnalyzer (the analyzer is
    /// configured once, at construction, for the full unclipped span, and
    /// never reconfigured again) - matches another SDR project's own real,
    /// hardware-verified crop-spectrum design ("the analyzer
    /// is never reconfigured, so the trace can't be corrupted by a live
    /// re-setup"). No frequency-offset term (this class has no concept
    /// of a separate VFO offset yet) - pan alone picks which part of the
    /// already-zoomed span is shown.
    void SetZoomPan(double zoom, double pan);

    /// Returns the currently visible frequency window as (lowOffsetHz,
    /// highOffsetHz), relative to the tuned center frequency (0 Hz = the
    /// LO). Reflects whatever zoom/pan SetZoomPan last set (the full
    /// span, (-samplerate/2, +samplerate/2), if SetZoomPan was never
    /// called). sampleRateHz is the caller's own known sample rate (not
    /// stored by this class - see the constructor's own remarks, it's
    /// only ever used transiently to size _overlap/_maxW). Added
    /// 2026-08-03 for click-to-tune: GetPixels()' own pixelCount values
    /// map linearly across exactly this range, so a caller with a pixel/
    /// canvas-fraction from a mouse click can turn it into a real
    /// frequency without duplicating the crop arithmetic. 2026-08-27:
    /// this formula and GetPixels()' own client-side crop now share the
    /// EXACT same width/spanClipL computation (see the .cpp), so the two
    /// can no longer disagree the way a from-scratch reimplementation of
    /// WDSP's internal span-clip interpretation previously risked -
    /// see this class's own .cpp remarks for the real bug this replaced.
    [[nodiscard]] std::pair<double, double> GetVisibleOffsetRangeHz(double sampleRateHz) const;

    [[nodiscard]] int PixelCount() const noexcept { return _pixelCount; }

    /// Detector mode - real WDSP `SetDisplayDetectorMode` (analyzer.c),
    /// confirmed directly from its own detector() switch: 0 = positive
    /// peak (a known-good reference implementation's own real live default AND WDSP's own construction
    /// default - this class never explicitly pushed it before 2026-08-21,
    /// so it was already correct by accident; pushed explicitly now to
    /// stop relying on that coincidence), 1 = rosenfell (a rise/fall
    /// hybrid detector, not used by this app).
    void SetDetectorMode(int mode);

    /// Averaging mode + time constant - real WDSP `SetDisplayAverageMode`/
    /// `SetDisplayAvBackmult` (analyzer.c). Confirmed directly from the
    /// real detector-averaging switch's own source comments: -1 = peak-
    /// hold, 0 = no averaging (WDSP's own construction default - this
    /// app was silently using this, NOT a known-good reference
    /// implementation's real "Log Recursive" live default, since nothing
    /// ever called this before 2026-08-21),
    /// 1 = weighted averaging of LINEAR data ("Recursive"), 2 = window
    /// averaging of linear data ("Sliding"), 3 = weighted averaging of
    /// LOG data (source's own comment: "looks nice, not accurate for
    /// time-varying signals") - THIS is that reference implementation's
    /// real "Log Recursive". timeConstantSeconds is that reference's own
    /// real "Time" field (Display panel) - converted to WDSP's own
    /// per-frame backmult coefficient via the standard exponential-
    /// smoothing formula exp(-framePeriod/timeConstant), framePeriod from
    /// this instance's own real frameRate (constructor param, default
    /// 15fps matching that reference's own real default) - NOT
    /// independently verified against that reference's own C# conversion
    /// formula (that bridge code lives in a compiled class this project couldn't
    /// locate the source for), but derived directly from wcpAGC-style
    /// exponential smoothing math matching WDSP's own real per-frame
    /// recursion (`av_sum = backmult*av_sum + (1-backmult)*new`, analyzer.c) -
    /// same standard DSP technique, not guessed. Applies to whichever
    /// single pixout stream this class's own GetPixels/Feed already use
    /// (pixout=0, this app never uses WDSP's multi-pixout capability) -
    /// note this means the SAME averaging feeds both the spectrum trace
    /// AND (via the GPU renderer's own PushRow) the waterfall row copied
    /// from it, unlike the dB COLOR range which OpenGLSpectrumRenderer
    /// can independently re-map per consumer (SetWaterfallDbRange) since
    /// that's pure display-side math, not WDSP's own internal state.
    void SetAverageMode(int mode, double timeConstantSeconds);

private:
    int _disp;
    int _bufferSize;
    int _pixelCount;
    // Saved so SetAverageMode can convert a real "Time" seconds value into
    // WDSP's own per-frame backmult coefficient - see that method's own
    // remarks.
    double _framePeriodSeconds;
    // Reused across Feed() calls (avoids a per-call allocation) - see
    // spectrum_analyzer.cpp's own remarks on why Spectrum() needs double,
    // not float.
    std::vector<double> _iScratch;
    std::vector<double> _qScratch;

    // The analyzer is configured ONCE at construction (full span, no
    // clip - see the .cpp) and never reconfigured, so unlike before
    // 2026-08-27 none of SetAnalyzer's own parameters need to be
    // remembered as members for a later re-invocation.

    // Raw, full-span pixel frame straight from WDSP's own GetPixels (no
    // zoom/pan cropping applied yet) - reused across GetPixels() calls
    // so a frame with no fresh WDSP data (flag=0) still has something
    // valid to re-crop from. See GetPixels()'s own .cpp remarks.
    std::vector<float> _rawCache;

    // Last zoom/pan SetZoomPan was called with (0.0/0.5 = full span) -
    // read by both GetPixels() (to crop/resample _rawCache) and
    // GetVisibleOffsetRangeHz() (to report that same crop's Hz window) -
    // the two share one formula now (see the .cpp) so they can't disagree.
    double _zoom = 0.0;
    double _pan = 0.5;
};

} // namespace hl2::wdsp
