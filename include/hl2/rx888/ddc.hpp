#pragma once

#include <atomic>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "hl2/protocol2/p2_packets.hpp"   // IqSampleF

// Software tuner for the RX-888 (2026-10-28). The RX-888 streams the raw 16-bit samples of its ADC (64 to 130 million per second) and has
// no tuner of its own, so the PC mixes the wanted frequency down to 0 Hz and decimates to the 192 kHz complex rate the rest of the app uses
// for every receiver. Chain: mixer (4-lane complex oscillator, SSE2) -> FIR decimate by 8 -> two more FIR decimators whose factors multiply to
// the rest -> 192 kHz I/Q. All filters are Kaiser-windowed sinc designs: flat to +-85 kHz, at least 80 dB against anything that would alias
// into that band. Output orientation: a signal above the tuned frequency appears at a positive frequency (RadioLink turns it round for the app).
// Amplitude: a full-scale sine at the tuned frequency gives a complex output of magnitude 1.0 (outputGain 2 makes up the real signal's
// split into positive and negative frequency).
namespace hl2::rx888 {

constexpr int kOutputRateHz = 192000;
constexpr double kPassbandEdgeHz = 85000.0;

struct DdcPlan {
    int adcRateHz = 0;
    std::vector<int> stages;   // decimation factor of each FIR stage; their product is adcRateHz / kOutputRateHz
};

/// The stage plan for an ADC clock, or nothing when the clock is not 192 kHz x N with N a multiple of 8 that splits into two more factors.
[[nodiscard]] std::optional<DdcPlan> MakeDdcPlan(int adcRateHz);

/// Kaiser-windowed-sinc low-pass: passes up to `passEdgeHz`, rejects from `stopEdgeHz` by about `attenuationDb`, at sample rate `rateHz`.
/// Unity gain at DC. Exposed for the tests.
[[nodiscard]] std::vector<float> DesignLowPass(double rateHz, double passEdgeHz, double stopEdgeHz, double attenuationDb);

class Ddc {
public:
    explicit Ddc(const DdcPlan& plan);
    ~Ddc();
    Ddc(const Ddc&) = delete;
    Ddc& operator=(const Ddc&) = delete;

    /// The frequency (Hz, 0 to half the ADC clock) that becomes 0 Hz in the output. Safe to call from another thread; takes effect at the
    /// next block, with the oscillator phase kept continuous.
    void SetTuneHz(double hz) { _tuneHz.store(hz < 0.0 ? 0.0 : (hz > _maxTuneHz ? _maxTuneHz : hz), std::memory_order_relaxed); }   // clamped to 0 .. half the ADC clock (above that is an alias)
    [[nodiscard]] double TuneHz() const { return _tuneHz.load(std::memory_order_relaxed); }

    /// Feeds raw ADC samples (any count) and appends the finished 192 kHz I/Q samples to `out`.
    void Process(std::span<const std::int16_t> in, std::vector<hl2::protocol2::IqSampleF>& out);

    /// Largest absolute input sample seen since the last call, 0..32768 (for the overload indicator), and resets it.
    [[nodiscard]] int TakePeak();

private:
    struct Impl;
    Impl* _impl;
    std::atomic<double> _tuneHz{0.0};
    double _maxTuneHz = 0.0;
};

} // namespace hl2::rx888
