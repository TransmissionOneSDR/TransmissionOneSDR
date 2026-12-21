#include "hl2/wdsp/puresignal_capture.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace hl2::wdsp {

namespace {
constexpr size_t kMinSamples = 20000;      // about 0.1 s at 192 kHz
constexpr size_t kSkip = 19200;            // the first 0.1 s of a transmission is the transmitter ramping up: not analysed
constexpr double kSilence = 1e-4;          // below this RMS a receiver is treated as carrying nothing
constexpr double kMatch = 0.8;             // envelope correlation that counts as "follows"
constexpr double kIdenticalMatch = 0.995;  // waveform match that counts as "the same signal"
constexpr int kMaxLag = 2000;              // +- about 10 ms at 192 kHz
}

FeedbackCapture::FeedbackCapture(size_t maxSamples, double sampleRateHz) : _max(maxSamples), _rate(sampleRateHz) {
    for (auto& v : _rx) v.reserve(std::min<size_t>(maxSamples, 1u << 20));
}

void FeedbackCapture::FeedAll(const std::vector<std::vector<Iq>>& perReceiver, bool transmitting) {
    if (!transmitting || Full() || perReceiver.size() < 4) return;
    size_t n = _max - _rx[0].size();
    for (int r = 0; r < 4; ++r) n = std::min(n, perReceiver[static_cast<size_t>(r)].size());
    for (int r = 0; r < 4; ++r) {
        const auto& src = perReceiver[static_cast<size_t>(r)];
        _rx[static_cast<size_t>(r)].insert(_rx[static_cast<size_t>(r)].end(), src.begin(), src.begin() + static_cast<std::ptrdiff_t>(n));
    }
}

void FeedbackCapture::Feed(const std::vector<Iq>& coupler, const std::vector<Iq>& reference, bool transmitting) {
    const size_t n = std::min(coupler.size(), reference.size());
    const std::vector<Iq> silence(n, Iq(0, 0));
    FeedAll({silence, silence, std::vector<Iq>(coupler.begin(), coupler.begin() + static_cast<std::ptrdiff_t>(n)),
             std::vector<Iq>(reference.begin(), reference.begin() + static_cast<std::ptrdiff_t>(n))}, transmitting);
}

FeedbackReport FeedbackCapture::Analyse() const {
    FeedbackReport r;
    r.sampleRateHz = _rate;
    r.samples = _rx[0].size();
    if (r.samples < kMinSamples + kSkip) {
        r.text = "Too little data was captured. Key the two-tone test and keep it on for a couple of seconds, then try again.";
        return r;
    }
    const size_t first = kSkip, n = r.samples - kSkip;
    r.samples = n;
    for (size_t k = 0; k < 4; ++k) {
        double s = 0;
        for (size_t i = first; i < first + n; ++i) {
            const double m = std::abs(_rx[k][i]);
            s += m * m;
            r.receiver[k].peak = std::max(r.receiver[k].peak, m);
        }
        r.receiver[k].rms = std::sqrt(s / static_cast<double>(n));
    }
    r.rmsCoupler = r.receiver[2].rms;
    r.peakCoupler = r.receiver[2].peak;
    r.rmsReference = r.receiver[3].rms;
    r.peakReference = r.receiver[3].peak;

    // Waveform identity of every pair of non-silent receivers.
    for (int a = 0; a < 4; ++a) {
        for (int b = a + 1; b < 4; ++b) {
            if (r.receiver[static_cast<size_t>(a)].rms < kSilence || r.receiver[static_cast<size_t>(b)].rms < kSilence) continue;
            std::complex<double> acc(0, 0);
            for (size_t i = first; i < first + n; ++i) {
                acc += std::complex<double>(_rx[static_cast<size_t>(a)][i]) * std::conj(std::complex<double>(_rx[static_cast<size_t>(b)][i]));
            }
            StreamPair p;
            p.a = a + 1;
            p.b = b + 1;
            const double na = r.receiver[static_cast<size_t>(a)].rms, nb = r.receiver[static_cast<size_t>(b)].rms;
            p.match = std::abs(acc) / (static_cast<double>(n) * na * nb);
            p.rmsRatio = nb / na;
            p.identical = p.match > kIdenticalMatch && p.rmsRatio > 0.97 && p.rmsRatio < 1.03;
            r.pairs.push_back(p);
        }
    }

    std::ostringstream t;
    char buf[300];
    const auto tail = [&] {
        t << "\n\nLevels (RMS / peak):";
        for (int k = 0; k < 4; ++k) {
            std::snprintf(buf, sizeof buf, "\n  receiver %d: %.4f / %.4f", k + 1, r.receiver[static_cast<size_t>(k)].rms, r.receiver[static_cast<size_t>(k)].peak);
            t << buf;
        }
        for (const auto& p : r.pairs) {
            std::snprintf(buf, sizeof buf, "\n  receivers %d and %d: waveform match %.3f, level ratio %.3f%s", p.a, p.b, p.match, p.rmsRatio, p.identical ? "  (IDENTICAL)" : "");
            t << buf;
        }
        t << "\n(The transmitted signal's copy should be near the HW Peak setting, 0.233.)";
    };

    if (r.receiver[3].rms < kSilence) {
        r.verdict = FeedbackReport::Verdict::NoReference;
        t << "Receiver 4 (expected: the signal sent to the DAC) carried nothing. Either this radio does not send it there, or PureSignal feedback was not enabled.";
        tail();
        r.text = t.str();
        return r;
    }
    if (r.receiver[2].rms < kSilence) {
        r.verdict = FeedbackReport::Verdict::NoCoupler;
        t << "Receiver 3 (expected: the coupler / amplifier-output feedback) carried nothing. Check the feedback connection and the feedback attenuation.";
        tail();
        r.text = t.str();
        return r;
    }
    for (const auto& p : r.pairs) {
        if (p.a == 3 && p.b == 4 && p.identical) {
            r.verdict = FeedbackReport::Verdict::Identical;
            t << "Receivers 3 and 4 carry the SAME signal (waveform match " << p.match << "). Receiver 4 is therefore not a separate copy of the transmitted signal: "
                 "the assumed receiver assignment does not hold on this radio, or the PureSignal bit did not route it.";
            tail();
            r.text = t.str();
            return r;
        }
    }

    // Envelope comparison of receivers 3 and 4: zero-mean so a steady level does not count, then the lag with the best normalised correlation.
    std::vector<double> ec(n), er(n);
    double mc = 0, mr = 0;
    for (size_t i = 0; i < n; ++i) {
        ec[i] = std::abs(_rx[2][first + i]);
        er[i] = std::abs(_rx[3][first + i]);
        mc += ec[i];
        mr += er[i];
    }
    mc /= static_cast<double>(n);
    mr /= static_cast<double>(n);
    double vc = 0, vr = 0;
    for (size_t i = 0; i < n; ++i) { ec[i] -= mc; er[i] -= mr; vc += ec[i] * ec[i]; vr += er[i] * er[i]; }
    double best = -1.0;
    int bestLag = 0;
    if (vc > 1e-12 && vr > 1e-12) {
        const double norm = std::sqrt(vc * vr);
        for (int lag = -kMaxLag; lag <= kMaxLag; ++lag) {   // receiver 3 [i + lag] against receiver 4 [i]
            const size_t lo = lag < 0 ? static_cast<size_t>(-lag) : 0;
            const size_t hi = lag > 0 ? n - static_cast<size_t>(lag) : n;
            double acc = 0;
            for (size_t i = lo; i < hi; ++i) acc += er[i] * ec[static_cast<size_t>(static_cast<long long>(i) + lag)];
            const double c = acc / norm;
            if (c > best) { best = c; bestLag = lag; }
        }
    }
    r.envelopeCorrelation = std::clamp(best, 0.0, 1.0);
    r.bestLagSamples = bestLag;
    r.bestLagMicroseconds = static_cast<double>(bestLag) / _rate * 1e6;
    if (r.envelopeCorrelation >= kMatch) {
        r.verdict = FeedbackReport::Verdict::LooksOk;
        std::snprintf(buf, sizeof buf, "Looks right: receiver 3's envelope follows receiver 4's but they are different signals (envelope match %.2f, delay %.1f microseconds).", r.envelopeCorrelation, r.bestLagMicroseconds);
    } else {
        r.verdict = FeedbackReport::Verdict::Mismatch;
        std::snprintf(buf, sizeof buf, "The two feedback receivers do NOT follow each other (best envelope match %.2f). The receiver assignment or timing is not what was expected.", r.envelopeCorrelation);
    }
    t << buf;
    tail();
    r.text = t.str();
    return r;
}

std::string FeedbackCapture::MagnitudeCsv(size_t rows) const {
    std::ostringstream out;
    out << "index,rx1,rx2,rx3,rx4\n";
    const size_t total = _rx[0].size();
    const size_t start = total > rows ? (total - rows) / 2 : 0;
    const size_t n = std::min(rows, total - start);
    for (size_t i = 0; i < n; ++i) {
        out << (start + i);
        for (size_t k = 0; k < 4; ++k) out << ',' << std::abs(_rx[k][start + i]);
        out << '\n';
    }
    return out.str();
}

} // namespace hl2::wdsp
