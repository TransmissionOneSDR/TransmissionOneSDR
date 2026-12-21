#pragma once

#include <atomic>
#include <cstddef>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

/// Extra noise reduction on the received audio, after the WDSP receive chain: 48 kHz mono, full scale 1.0.
/// The engines work in fixed frames; StreamDenoiser feeds them from whatever block sizes the radio loop produces.
namespace hl2::audio {

/// Keeps step with DeepFilterNet's own tally of late frames, so it can be stopped in good time: it closes the whole
/// program at about its hundredth ("Processing too slow"). The same marks as the plugin's: a 10 ms frame that took 10 ms
/// or more is late (it then holds one frame more in hand), and after some ten seconds a quick one wins one back. Taking
/// 9 to 10 ms is ordinary with two or three frames arriving at once, and must not count.
class LateFrames {
public:
    static constexpr int kLimit = 60;
    void Note(double milliseconds) {
        if (_late >= kLimit) return;   // given up: it stays so
        ++_since;
        if (milliseconds >= 10.0) {
            ++_late;
            _since = 0;
        } else if (_late > 0 && _since > 1100 && milliseconds < 5.0) {   // the plugin's is 1000: ours is never the kinder
            --_late;
            _since = 0;
        }
    }
    [[nodiscard]] bool TooMany() const { return _late >= kLimit; }

private:
    int _late = 0;
    int _since = 0;
};

/// NR4's adjustments. The defaults are what it starts with.
struct SpectralNrSettings {
    float reductionDb = 15.0f;   // the most noise taken away, 0 to 40
    float smoothing = 30.0f;     // 0 to 100: steadier hiss, at the price of a little sharpness
    float whitening = 0.0f;      // 0 to 100: evens out the colour of the noise that is left
};

class FrameDenoiser {
public:
    virtual ~FrameDenoiser() = default;
    [[nodiscard]] virtual std::size_t FrameSize() const = 0;
    /// Cleans FrameSize() samples. `in` and `out` do not overlap.
    virtual void Process(const float* in, float* out) = 0;
    /// The most noise to take away, in dB (100: no limit), and how much harder to push on what is left (0: off, up to
    /// 0.05). Only DeepFilterNet has these; the others ignore them.
    virtual void Tune(float /*limitDb*/, float /*postFilter*/) {}
    /// NR4's adjustments; the others ignore them.
    virtual void TuneSpectral(const SpectralNrSettings& /*settings*/) {}
    /// True once the engine could not keep up and has stopped cleaning (it passes sound through).
    [[nodiscard]] virtual bool GaveUp() const { return false; }
};

/// RNNoise (xiph, BSD licence): a small neural network trained on speech.
[[nodiscard]] std::unique_ptr<FrameDenoiser> MakeRnNoiseDenoiser();

/// DeepFilterNet3 from the plugin DLL at `dllPath`; nullptr when it cannot be loaded. Takes a moment (it reads the model).
[[nodiscard]] std::unique_ptr<FrameDenoiser> MakeDeepFilterDenoiser(const std::wstring& dllPath);

/// Spectral noise reduction from libspecbleach (LGPL 2.1 or later): it keeps following the noise, so there is nothing to
/// learn or capture first. nullptr when it cannot be set up.
[[nodiscard]] std::unique_ptr<FrameDenoiser> MakeSpectralDenoiser();

/// How much quieter sound came out than it went in, averaged over about a third of a second, for a meter. Fed by the
/// audio thread, read by any.
class NoiseCutLevel {
public:
    /// The sums of squares of one block going in and coming out, and its length in 48 kHz samples.
    void Add(double powerIn, double powerOut, std::size_t samples);
    void Reset();
    /// 0 once nothing has been added for half a second (stopped, unplugged, or not transmitting).
    [[nodiscard]] float Db() const;

private:
    double _in = 0.0;
    double _out = 0.0;
    std::atomic<float> _db{0.0f};
    std::atomic<long long> _addedMs{0};
};

[[nodiscard]] double SumOfSquares(const float* samples, std::size_t count);

class StreamDenoiser {
public:
    /// Which engine to run; nullptr switches it off. Any thread: the engine is built by the caller, away from the audio loop.
    void Use(std::unique_ptr<FrameDenoiser> engine);

    /// The engine's adjustments (FrameDenoiser::Tune), kept and given to every engine used from now on. Any thread.
    void Tune(float limitDb, float postFilter);

    /// The same for NR4's adjustments. Any thread.
    void TuneSpectral(const SpectralNrSettings& settings);

    /// The engine in use could not keep up and has stopped. Any thread; cleared by Use.
    [[nodiscard]] bool GaveUp() const { return _gaveUp.load(); }

    /// Cleans `audio` in place, keeping its length; the sound comes out one frame later. With `wanted` false, or no engine,
    /// the audio is left alone and what was waiting inside is thrown away.
    void Process(std::vector<float>& audio, bool wanted);

    /// How much quieter the last moments came out than they went in, in dB (0 when off). For the meter; any thread.
    [[nodiscard]] float CutDb() const { return _cut.Db(); }

private:
    std::mutex _mutex;
    std::unique_ptr<FrameDenoiser> _engine;
    float _limitDb = 100.0f;
    float _postFilter = 0.0f;
    SpectralNrSettings _spectral;
    std::atomic<bool> _gaveUp{false};
    std::vector<float> _in;
    std::vector<float> _out;
    bool _running = false;
    NoiseCutLevel _cut;
};

} // namespace hl2::audio
