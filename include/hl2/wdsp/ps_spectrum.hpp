#pragma once

#include <complex>
#include <cstddef>
#include <mutex>
#include <vector>

// Live spectrum of the PureSignal feedback receiver (receiver 3 = the coupler copy of what the radio actually transmits), so the operator can
// see the transmitted distortion with the correction off and on (2026-11-08). Pure and tested: the receive thread pushes samples, the GUI asks
// for a spectrum. Levels are relative (dB below the strongest peak), because the coupler level has no absolute meaning.
namespace hl2::wdsp {

/// What the two-tone analysis found. dBc values are relative to the two tones (the mean of their levels); more negative = cleaner.
struct ToneReport {
    bool valid = false;            // two similar-level tones found, far enough apart
    double tone1Hz = 0.0;          // offsets from the receiver's tuned frequency (negative = below)
    double tone2Hz = 0.0;
    double toneLevelDb = 0.0;      // the mean tone level in the same dB scale as the spectrum (for the 0 dBc line)
    double imd3LowDbc = -200.0;    // 2*f1 - f2
    double imd3HighDbc = -200.0;   // 2*f2 - f1
    double imd5LowDbc = -200.0;    // 3*f1 - 2*f2
    double imd5HighDbc = -200.0;   // 3*f2 - 2*f1
    double imd7LowDbc = -200.0;    // 4*f1 - 3*f2
    double imd7HighDbc = -200.0;   // 4*f2 - 3*f1
    [[nodiscard]] double WorstImd7Dbc() const { return imd7LowDbc > imd7HighDbc ? imd7LowDbc : imd7HighDbc; }
    [[nodiscard]] double WorstImd3Dbc() const { return imd3LowDbc > imd3HighDbc ? imd3LowDbc : imd3HighDbc; }
    [[nodiscard]] double WorstImd5Dbc() const { return imd5LowDbc > imd5HighDbc ? imd5LowDbc : imd5HighDbc; }
};

class PsSpectrum {
public:
    static constexpr size_t kFftSize = 8192;

    explicit PsSpectrum(double sampleRateHz = 192000.0);

    /// Receive thread: adds samples (a ring keeps the latest ones). Thread-safe.
    void Push(const std::complex<float>* samples, size_t count);
    /// Forgets everything pushed so far (call when transmit starts, so key-up noise is never averaged in).
    void Clear();

    /// GUI thread: averages up to `averages` (1-32) back-to-back windows of the newest samples into the power spectrum. Returns false when there
    /// are not yet enough samples for even one window (the previous spectrum is kept). The result is shifted so index 0 = -fs/2.
    bool Compute(int averages);
    [[nodiscard]] const std::vector<float>& Db() const { return _db; }   // dB, 0 = the strongest bin
    [[nodiscard]] double BinHz() const { return _sampleRateHz / static_cast<double>(kFftSize); }
    [[nodiscard]] double SampleRateHz() const { return _sampleRateHz; }

    /// Finds the two tones and the intermodulation products in a spectrum from Compute() (or any spectrum with `binHz` spacing, index 0 = -fs/2).
    [[nodiscard]] static ToneReport Analyze(const std::vector<float>& db, double binHz);

    /// In-place radix-2 FFT (size a power of two). Exposed for the tests.
    static void Fft(std::vector<std::complex<double>>& data);

private:
    double _sampleRateHz;
    std::mutex _mutex;
    std::vector<std::complex<float>> _ring;   // newest kRingSize samples, circular
    size_t _writePos = 0;
    size_t _filled = 0;
    std::vector<float> _db;
    std::vector<double> _window;
};

} // namespace hl2::wdsp
