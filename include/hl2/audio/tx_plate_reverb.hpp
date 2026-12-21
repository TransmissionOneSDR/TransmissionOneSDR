#pragma once

#include <array>
#include <atomic>
#include <span>
#include <vector>

// voice-finishing chain, stage 6 of 6 - see tx_finishing_chain.hpp's own remarks.
namespace hl2::audio {

/// Small algorithmic reverb - 4 parallel damped comb filters feeding 2
/// series allpass diffusers (the classic Schroeder/Moorer topology: comb
/// filters build the reverb's decay/density, allpass filters smear
/// individual echoes into a smoother tail without adding obvious
/// coloration). Comb/allpass delay lengths and damping/feedback here are
/// this implementation's own tuning (chosen from target delay TIMES, not
/// copied from any published sample-count table) - deliberately tuned
/// SHORT (a few tens of ms predelay+decay) so it reads as "air"/room tone
/// on a voice signal rather than a music-hall reverb, appropriate for an
/// ESSB-width (not full-bandwidth) transmitted signal.
class TxPlateReverb {
public:
    static constexpr int kCombCount = 4;
    static constexpr int kAllpassCount = 2;

    explicit TxPlateReverb(double sampleRate);

    /// 0..1 - how much high frequency content is absorbed in the comb
    /// feedback path per pass (higher = darker, faster-decaying highs -
    /// how a real room/plate's own high-frequency air absorption sounds).
    void SetDamping(double damping);
    /// 0..1 - comb feedback amount; higher = longer decay tail. Capped at kMaxFeedback internally: a feedback of 1.0 never decays (and any
    /// DC offset in the microphone feed then ramps up without limit), so the top of the range is held just short of that.
    void SetDecay(double decay);
    static constexpr double kMaxFeedback = 0.95;
    static constexpr double kMaxPredelayMs = 250.0;
    /// 0..1 - dry/wet balance (0 = bypass, kept for headroom rather than
    /// letting the caller push all the way to fully-wet on a voice signal).
    void SetMix(double mix);
    /// Safe to call from the GUI thread while Process() runs on the TX thread: the delay line is allocated once at its maximum length and only the
    /// read distance changes, so nothing is reallocated or cleared mid-transmission.
    void SetPredelayMs(double predelayMs);

    /// Reverberates `samples` in place (dry+wet mixed per SetMix).
    /// Stateful - one instance per continuous TX audio stream.
    void Process(std::span<float> samples);

    /// How much of the last block's sound was reverb, 0..100 (by level). For the meter; any thread.
    [[nodiscard]] float WetPercent() const { return _wetPercent.load(std::memory_order_relaxed); }

private:
    struct Comb {
        std::vector<float> buffer;
        size_t writePos = 0;
        float damped = 0.0f; // one-pole lowpass state in the feedback path
    };
    struct Allpass {
        std::vector<float> buffer;
        size_t writePos = 0;
    };

    double _sampleRate;
    // Written by the GUI thread, read by the TX thread - atomics (relaxed) so the hand-over is well defined.
    std::atomic<float> _damping{0.5f};
    std::atomic<float> _feedback{0.5f};
    std::atomic<float> _mix{0.15f};
    std::vector<float> _predelayBuffer;   // fixed size (kMaxPredelayMs), never reallocated after construction
    size_t _predelayWritePos = 0;
    std::atomic<size_t> _predelaySamples{0};
    std::atomic<float> _wetPercent{0.0f};

    std::array<Comb, kCombCount> _combs;
    std::array<Allpass, kAllpassCount> _allpasses;

    [[nodiscard]] static float ProcessComb(Comb& c, float x, float damping, float feedback);
    [[nodiscard]] static float ProcessAllpass(Allpass& a, float x, float g);
};

} // namespace hl2::audio
