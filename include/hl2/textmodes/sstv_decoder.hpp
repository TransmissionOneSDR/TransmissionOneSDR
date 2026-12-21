#pragma once

#include <complex>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "hl2/textmodes/sstv_modulator.hpp"

// SSTV receive decoder, 2026-11-03: Martin M1 / M2, Scottie S1 / S2, Robot 36 / 72 and the PD modes. Our own implementation of the textbook method: the
// audio is mixed down around 1900 Hz and smoothed, and the change of phase from sample to sample gives the frequency at every
// instant (an FM demodulator). A millisecond-by-millisecond version of that track is searched for the VIS header (leader, break,
// leader, start bit, eight bits at 1100 / 1300 Hz, stop bit) that names the mode. Each line is then found by looking for its 1200 Hz
// sync pulse near where the previous one predicts it (so a sound card clock that is a little off does not slant the picture), and the
// pixels are the average frequency over each pixel's time: 1500 Hz is black, 2300 Hz is white. Robot 36 sends brightness for every
// line and colour for every second line; the colour is shared between the pair. Qt-free, 48 kHz audio only; call Process from one
// thread at a time.
namespace hl2::textmodes {

class SstvDecoder {
public:
    explicit SstvDecoder(double sampleRate = 48000.0);

    void Process(const float* samples, size_t count);

    /// Forgets the picture and any partly received one.
    void Reset();

    [[nodiscard]] bool Receiving() const { return _receiving; }
    [[nodiscard]] SstvMode Mode() const { return _mode; }
    [[nodiscard]] int LinesDone() const { return _linesDone; }
    [[nodiscard]] int Height() const { return SstvHeight(_mode); }
    [[nodiscard]] int Width() const { return SstvWidth(_mode); }
    /// True once for each picture that has just ended (all lines received, or the signal ended part way).
    [[nodiscard]] bool TakeFinished() {
        const bool f = _finished;
        _finished = false;
        return f;
    }
    /// The picture so far, Width() x Height() RGB; empty before the first VIS header.
    [[nodiscard]] const std::vector<std::uint8_t>& Picture() const { return _image; }
    /// How many VIS headers have been accepted (a change tells the owner a new picture started).
    [[nodiscard]] int PicturesStarted() const { return _started; }

    /// For a "is it hearing anything" readout (none of it affects decoding).
    /// The tone heard in the latest millisecond, in Hz (0 before any audio).
    [[nodiscard]] float LastToneHz() const { return _g.empty() ? 0.0f : _g.back(); }
    /// How many of the last 300 milliseconds were near the 1900 Hz header leader tone (a transmission is starting when this is high).
    [[nodiscard]] int LeaderMilliseconds() const;
    /// Headers that looked right but were refused (a bad parity bit or a mode code the decoder does not have), and the last such code (-1 if none).
    [[nodiscard]] int RejectedHeaders() const { return _rejectedHeaders; }
    [[nodiscard]] int LastRejectedCode() const { return _lastRejectedCode; }

private:
    void FeedSample(float x);
    void AppendBlock();
    void TryVis();
    void DecodeLines();
    bool DecodeLine();
    [[nodiscard]] float FreqAt(long long index) const;
    [[nodiscard]] bool FindSync(double predicted, double syncSamples, bool useEnd, double& startOut) const;
    void ReadScan(double start, double duration, int pixels, std::vector<double>& out) const;
    void RenderYuvRow(int row, const std::vector<double>& luma);
    void Trim();

    double _fs;
    int _block;                                    // samples per millisecond
    // Front end: mixed down around 1900 Hz and smoothed by a 63 tap low-pass, so the phase step between samples is the frequency.
    std::complex<double> _osc{1.0, 0.0}, _oscStep;
    std::vector<float> _taps;
    std::vector<std::complex<float>> _hist;        // the last 63 mixed samples
    size_t _histPos = 0;
    std::complex<float> _previous{0.0f, 0.0f};
    long long _samples = 0;
    // Frequency track and its millisecond version.
    std::vector<float> _f;
    long long _fBase = 0;                          // absolute index of _f[0]
    std::vector<float> _g;
    long long _gBase = 0;                          // absolute millisecond block of _g[0]
    long long _nextBlockEnd = 0;
    // Picture.
    bool _receiving = false;
    bool _finished = false;
    int _started = 0;
    int _rejectedHeaders = 0;
    int _lastRejectedCode = -1;
    long long _lastRejectedBlock = -100000;
    SstvMode _mode = SstvMode::MartinM1;
    std::vector<std::uint8_t> _image;
    int _linesDone = 0;
    int _lostSyncs = 0;
    double _syncPredicted = 0.0;                   // absolute sample at which the next line's sync pulse should start
    double _period = 0.0;                          // samples between two sync pulses, as measured so far
    double _lastSync = -1.0;
    // Robot and PD colour: the rows' luminance and the colour differences (R-Y, B-Y) they share or carry.
    std::vector<double> _luma[2];
    std::vector<double> _ry, _by;
};

} // namespace hl2::textmodes
