#pragma once

#include <array>
#include <complex>
#include <string>
#include <vector>

// PureSignal listen-only feedback check (2026-11-07): collects what the radio sends on its receivers while the operator keys a two-tone test
// into a dummy load, and says whether two of them look like the pair PureSignal needs (the amplifier-input reference and the amplifier-output
// coupler). It applies NO correction and transmits nothing by itself. Pure and tested; the app feeds it from the receive thread.
//
// First real run (2026-11-07, 27.755 MHz): receivers 3 and 4 gave IDENTICAL readings (same RMS and peak, envelope match 0.999999 at zero delay)
// at a tiny level (peak 0.0077, where the DAC reference should be near the 0.233 HW Peak) - i.e. receiver 4 was NOT the DAC feedback, both
// were the same antenna-side signal. The first version said "looks right" there; that was wrong, so identical streams are now detected and
// all four receivers are recorded and compared so the real assignment can be found.
namespace hl2::wdsp {

using Iq = std::complex<float>;

struct ReceiverStats {
    double rms = 0.0;
    double peak = 0.0;
};

struct StreamPair {
    int a = 0, b = 0;            // 1-based receiver numbers
    double match = 0.0;          // |sum a*conj(b)| / sqrt(sum|a|^2 * sum|b|^2) at zero delay: 1 = the same waveform
    double rmsRatio = 0.0;       // rms(b) / rms(a)
    bool identical = false;      // match above 0.995 and the levels within 3 %: the two receivers carry the same signal
};

struct FeedbackReport {
    size_t samples = 0;            // samples compared (per receiver)
    double sampleRateHz = 192000.0;
    std::array<ReceiverStats, 4> receiver{};   // receivers 1..4
    double rmsCoupler = 0.0;       // receiver 3
    double peakCoupler = 0.0;
    double rmsReference = 0.0;     // receiver 4
    double peakReference = 0.0;    // compare with the "HW Peak" setting (0.233 for the HL2)
    double envelopeCorrelation = 0.0;   // best normalised correlation of receiver 3's and 4's envelopes, 0..1
    int bestLagSamples = 0;        // receiver 3 delayed by this many samples relative to receiver 4
    double bestLagMicroseconds = 0.0;
    std::vector<StreamPair> pairs; // every pair of non-silent receivers
    enum class Verdict { TooFewSamples, NoReference, NoCoupler, Identical, Mismatch, LooksOk } verdict = Verdict::TooFewSamples;
    std::string text;              // plain-language result for the operator
};

/// Collects the receivers' streams while `transmitting` is true, up to `maxSamples` each, then analyses them.
class FeedbackCapture {
public:
    explicit FeedbackCapture(size_t maxSamples = 384000, double sampleRateHz = 192000.0);
    /// Appends one packet from all receivers (needs at least four; extra ones are ignored; the shortest length is used). Ignored when not transmitting.
    void FeedAll(const std::vector<std::vector<Iq>>& perReceiver, bool transmitting);
    /// Convenience for tests and two-receiver use: receivers 3 and 4 only (receivers 1 and 2 are recorded as silence).
    void Feed(const std::vector<Iq>& coupler, const std::vector<Iq>& reference, bool transmitting);
    [[nodiscard]] bool Full() const { return _rx[0].size() >= _max; }
    [[nodiscard]] size_t Size() const { return _rx[0].size(); }
    [[nodiscard]] FeedbackReport Analyse() const;
    /// "index,rx1,rx2,rx3,rx4" magnitudes for `rows` samples starting in the MIDDLE of the capture (the start is where the transmitter is still
    /// ramping up), for sending the raw look to a developer.
    [[nodiscard]] std::string MagnitudeCsv(size_t rows) const;

private:
    size_t _max;
    double _rate;
    std::array<std::vector<Iq>, 4> _rx;
};

} // namespace hl2::wdsp
