#pragma once

#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

#include "hl2/jtty/jtty_fec.hpp"
#include "hl2/jtty/jtty_source.hpp"

// JTTY receive side (2026-10-08).
//
// DecodeFrames() looks through a short stretch of 12 kHz audio for whole frames: it finds the 13-symbol sync pattern at every
// frequency and quarter-symbol time step, tidies up the best few candidates' timing and frequency, measures the four tone energies
// in each of the 46 data symbols and hands them to the tail-biting decoder; a candidate counts only when its CRC checks and its
// source word is a valid atom. Measured on synthetic frames in white noise (the hidden "[.sweep]" test): all 20 of 20 decoded down to -12 dB signal-to-noise in a 2500 Hz bandwidth, 13 of 20 at -14 dB and 1 of 20 at -16 dB. This is our own first-generation receiver - it does not yet do WSJT-X's coherent decoding,
// signal subtraction or repeated re-search, so it will not match WSJT-X's weak-signal sensitivity or cope as well with several
// overlapping signals. The protocol it decodes (sync pattern, code, CRC, grammar) is the WSJT-X 3.2.0-rc1 one, see jtty_fec.hpp.
//
// JttyReceiver wraps that for a live audio stream: it takes receiver audio, keeps the last few seconds, runs the search a
// quarter frame at a time, drops frames it has already seen and joins the frames of one transmission into a message.
namespace hl2::jtty {

struct FrameDecode {
    Payload payload{};
    uint32_t word = 0;
    bool endOfMessage = false;
    Atom atom;
    double frequencyHz = 0.0;   // the lowest tone (tone 0)
    double startSeconds = 0.0;  // start of the frame, from the start of the audio that was searched
    double snrDb = 0.0;         // rough signal-to-noise estimate in a 2500 Hz bandwidth
};

struct DecodeOptions {
    double minFrequencyHz = 300.0;   // lowest tone-0 frequency to look at
    double maxFrequencyHz = 2800.0;  // highest tone-0 frequency to look at
    double syncThreshold = 0.40;     // mean fraction of symbol energy in the expected tone (noise alone gives about 0.25)
    int maxCandidates = 16;          // how many sync peaks to try per search
};

constexpr double kDecoderSampleRateHz = 12000.0;

/// Finds and decodes every whole frame in `audio` (12 kHz, mono).
[[nodiscard]] std::vector<FrameDecode> DecodeFrames(std::span<const float> audio, const DecodeOptions& options = {});

/// One finished (or timed-out) message.
struct MessageEvent {
    std::string text;
    double frequencyHz = 0.0;
    double snrDb = 0.0;
    int frames = 0;
    bool complete = false;         // true when the sender's end-of-message flag arrived
    double utcSeconds = 0.0;       // time of the first frame, in the clock the caller supplied
};

class JttyReceiver {
public:
    using MessageCallback = std::function<void(const MessageEvent&)>;
    explicit JttyReceiver(MessageCallback onMessage);

    /// Receiver audio at 48 kHz (any block size). Searching happens inside this call, so call it from a worker thread, not from the
    /// real-time audio callback. `nowSeconds` is a clock the caller owns (used only to label messages).
    void PushAudio48k(std::span<const float> samples, double nowSeconds);

    /// Gives up on any message still waiting for its next frame (call when the receiver is retuned).
    void Reset();

    void SetOptions(const DecodeOptions& options) { _options = options; }

private:
    struct Pending {
        std::string text;
        int frames = 0;
        double frequencyHz = 0.0;
        double lastFrameStart = 0.0;
        double snrDb = 0.0;
        double firstUtc = 0.0;
    };
    void Search(double nowSeconds);
    void AcceptFrame(const FrameDecode& frame, double absoluteStart, double nowSeconds);
    void FlushStale(double absoluteNow);
    void Emit(Pending& pending, bool complete);

    MessageCallback _onMessage;
    DecodeOptions _options;
    std::vector<float> _decimated;        // last few seconds at 12 kHz
    long long _decimatedStartSample = 0;  // absolute index (12 kHz) of _decimated[0]
    std::vector<float> _filterState;      // pending 48 kHz samples not yet decimated
    long long _totalDecimated = 0;
    long long _lastSearchSample = 0;
    struct Seen { double frequencyHz; double start; };
    std::vector<Seen> _seen;
    std::vector<Pending> _pending;
};

} // namespace hl2::jtty
