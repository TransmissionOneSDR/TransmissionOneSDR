#pragma once

#include <cstddef>
#include <deque>
#include <span>
#include <vector>

namespace hl2::translate {

/// Tunables for UtteranceSegmenter. The defaults suit narrow-band HF voice (300-2700 Hz, noisy, fading): they follow
/// the band's own noise floor rather than assuming a fixed level.
struct SegmenterParams {
    int sampleRateHz = 16000;
    double frameMs = 20.0;
    /// Speech starts when a frame is this many dB above the tracked noise floor (and above minAbsoluteDb) for
    /// `startFrames` frames in a row.
    double startAboveFloorDb = 9.0;
    int startFrames = 3;
    /// Speech continues while frames stay this many dB above the floor.
    double endAboveFloorDb = 5.0;
    /// Never treat anything quieter than this (dB relative to full scale, mean power) as speech.
    double minAbsoluteDb = -60.0;
    /// Silence needed after speech before the utterance is closed.
    double hangoverMs = 700.0;
    /// Shorter bursts than this are discarded as clicks or static.
    double minSpeechMs = 350.0;
    /// Audio kept from before the detected start, so the first syllable is not clipped.
    double preRollMs = 300.0;
    /// Utterances are cut at this length even if the talker has not paused (a broadcast station never pauses). The cut is made
    /// at the quietest moment of the last `cutSearchSec`, so it falls between words rather than through one, and the rest of
    /// the speech carries on as the next utterance. Kept short because recognisers drift into repetition on long stretches.
    double maxUtteranceSec = 14.0;
    double cutSearchSec = 3.0;
    /// Once an utterance is this long, a much shorter pause is enough to close it, so continuous speech is split at its natural
    /// breaths and captions arrive promptly.
    double longUtteranceSec = 6.0;
    double longHangoverMs = 250.0;
    /// How quickly the noise floor estimate may rise while no speech is present (dB per second).
    double floorRiseDbPerSec = 1.5;
};

/// Splits a continuous mono audio stream into separate spoken utterances using an energy detector that tracks the
/// noise floor. Pure logic (no threads, no I/O) so it can be tested with synthetic audio.
///
/// Call Push() with consecutive blocks of any size; every finished utterance is appended to `out` as its own buffer of
/// samples (including the pre-roll, and the hangover trimmed back to a short tail).
class UtteranceSegmenter {
public:
    explicit UtteranceSegmenter(const SegmenterParams& params = {});

    void Push(std::span<const float> pcm, std::vector<std::vector<float>>& out);

    /// Closes any utterance in progress (for example when captions are switched off).
    void Flush(std::vector<std::vector<float>>& out);

    /// Forgets everything, including the noise floor estimate.
    void Reset();

    [[nodiscard]] bool InSpeech() const { return _inSpeech; }
    [[nodiscard]] double NoiseFloorDb() const { return _floorDb; }

private:
    void ProcessFrame(std::span<const float> frame, std::vector<std::vector<float>>& out);
    void CloseUtterance(std::vector<std::vector<float>>& out);
    void SplitAtQuietest(std::vector<std::vector<float>>& out);

    SegmenterParams _p;
    std::size_t _frameSamples = 0;
    std::size_t _preRollFrames = 0;
    std::size_t _hangoverFrames = 0;
    std::size_t _minSpeechFrames = 0;
    std::size_t _maxFrames = 0;
    std::size_t _longFrames = 0;
    std::size_t _longHangoverFrames = 0;
    std::size_t _cutSearchFrames = 0;

    std::vector<float> _partial;                  // samples of the frame being assembled
    std::deque<std::vector<float>> _preRoll;      // recent silent frames
    std::vector<float> _utterance;                // samples of the utterance in progress
    std::vector<float> _frameDbs;                 // level of every frame of the utterance in progress
    bool _inSpeech = false;
    int _aboveStart = 0;                          // consecutive loud frames while not in speech
    std::vector<std::vector<float>> _pending;     // loud frames seen while confirming a start
    std::size_t _silentFrames = 0;                // consecutive quiet frames while in speech
    std::size_t _speechFrames = 0;                // loud frames in the current utterance
    std::size_t _frameCount = 0;                  // frames in the current utterance
    double _floorDb = -80.0;
    bool _floorInitialised = false;
};

} // namespace hl2::translate
