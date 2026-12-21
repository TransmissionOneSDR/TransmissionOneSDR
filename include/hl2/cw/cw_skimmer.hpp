#pragma once

#include <complex>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "hl2/cw/cw_decoder.hpp"

// CW skimmer, 2026-11-02: decodes every CW signal in the receiver's whole passband at once (the radio's 192 kHz of spectrum), not just the
// one the receiver is tuned to. Our own implementation, same textbook idea as the single-signal CwDecoder it reuses:
//   1. a 2048-point FFT every 1024 samples (Hann window) gives 93.75 Hz wide bins about 187 times a second;
//   2. each bin keeps a slowly averaged noise level; a bin whose level jumps well above it and falls back again, several times in a few
//      seconds, is a keyed signal (a carrier or a noise spike does not toggle);
//   3. a signal gets a channel: the level of its bin (and the two beside it) over time is the key-down / key-up envelope, which is turned
//      into a 700 Hz tone of that shape and handed to a CwDecoder, so the dot length, gaps and characters come from the same tested code;
//   4. when a channel's text pauses or the signal stays away, the text is handed out as a line with its frequency, speed and strength.
// Qt-free; call Process from one thread at a time.
namespace hl2::cw {

struct SkimLine {
    double offsetHz = 0.0;  ///< where the signal is, relative to the receiver's centre frequency (positive = above)
    std::string text;       ///< decoded text, word gaps as spaces
    double wpm = 0.0;
    double snrDb = 0.0;     ///< how far the signal stood above the noise in its bin
};

class CwSkimmer {
public:
    explicit CwSkimmer(double sampleRateHz = 192000.0, int maxChannels = 16);
    ~CwSkimmer();
    CwSkimmer(const CwSkimmer&) = delete;
    CwSkimmer& operator=(const CwSkimmer&) = delete;

    /// Feed receiver I/Q (separate arrays, `count` samples each).
    void Process(const float* i, const float* q, std::size_t count);

    /// Returns and clears the lines finished since the last call.
    std::vector<SkimLine> TakeLines();

    /// Forget everything (after a retune): channels, noise levels and half-built text. Unfinished text is dropped.
    void Reset();

    /// Number of signals being followed right now.
    [[nodiscard]] int ActiveChannels() const;

    static constexpr int kFftSize = 2048;
    static constexpr int kHop = 1024;
    static constexpr int kHistoryFrames = 640; // about 3.5 s of amplitudes kept for a new channel to replay

private:
    struct Channel;

    void ProcessFrame();
    void UpdateChannels();
    void FeedChannel(Channel& channel, float amplitude);
    void CloseChannel(Channel& channel);

    double _fs;
    int _maxChannels;
    double _binHz;
    double _frameSeconds;

    std::vector<std::complex<float>> _buffer;
    std::vector<float> _window;
    std::vector<std::complex<float>> _fft;     // work area for one frame
    std::vector<std::complex<float>> _twiddle;
    std::vector<int> _bitReverse;

    std::vector<float> _power;                 // this frame, per bin
    std::vector<float> _noise;                 // slow average per bin
    std::vector<float> _toggles;               // decaying count of key-down/up changes per bin
    std::vector<float> _history;               // kHistoryFrames rows of kFftSize amplitudes, a ring
    size_t _historyPos = 0;
    int _historyFilled = 0;
    std::vector<float> _hold;                  // peak-held power per bin, to pick the strongest bin of a signal
    std::vector<unsigned char> _on;            // debounced key-down state per bin
    std::vector<unsigned char> _rawRun;        // frames the raw decision has disagreed with _on
    int _firstBin = 0, _lastBin = 0;           // the usable range of bins (not the edges of the passband, not DC)
    long long _frames = 0;

    std::vector<std::unique_ptr<Channel>> _channels;
    std::vector<SkimLine> _lines;
};

} // namespace hl2::cw
