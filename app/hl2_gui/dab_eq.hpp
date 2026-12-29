#pragma once

// DAB Radio's own graphic equaliser (user, 2026-12-24): ten octave bands for its stereo sound, leaving the radio's RX sound alone.

#include <algorithm>
#include <array>
#include <cmath>
#include <span>

namespace hl2::gui {

class DabEq {
public:
    static constexpr int kBands = 10;
    static constexpr std::array<double, kBands> kHz = {31, 62, 125, 250, 500, 1000, 2000, 4000, 8000, 16000};
    static constexpr int kMostDb = 12;

    void SetGains(const std::array<int, kBands>& db) {
        for (int i = 0; i < kBands; ++i) _db[static_cast<std::size_t>(i)] = std::clamp(db[static_cast<std::size_t>(i)], -kMostDb, kMostDb);
        _rate = 0;   // work the filters out again
    }
    /// Interleaved left/right, changed in place.
    void Process(std::span<float> samples, int rateHz) {
        if (rateHz <= 0 || std::all_of(_db.begin(), _db.end(), [](int v) { return v == 0; })) return;
        if (rateHz != _rate) Design(rateHz);
        for (std::size_t n = 0; n + 1 < samples.size(); n += 2) {
            for (int channel = 0; channel < 2; ++channel) {
                double x = samples[n + static_cast<std::size_t>(channel)] * _headroom;
                for (auto& band : _bands) {
                    if (!band.on) continue;
                    double& z1 = band.z[static_cast<std::size_t>(channel)][0];
                    double& z2 = band.z[static_cast<std::size_t>(channel)][1];
                    const double y = band.b0 * x + z1;
                    z1 = band.b1 * x - band.a1 * y + z2;
                    z2 = band.b2 * x - band.a2 * y;
                    x = y;
                }
                samples[n + static_cast<std::size_t>(channel)] = static_cast<float>(std::clamp(x, -1.0, 1.0));
            }
        }
    }

private:
    struct Band {
        bool on = false;
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        std::array<std::array<double, 2>, 2> z{};
    };
    void Design(int rateHz) {
        _rate = rateHz;
        int most = 0;
        for (int i = 0; i < kBands; ++i) {
            Band& band = _bands[static_cast<std::size_t>(i)];
            const int db = _db[static_cast<std::size_t>(i)];
            const double hz = kHz[static_cast<std::size_t>(i)];
            band = {};
            band.on = db != 0 && hz < rateHz * 0.45;
            if (!band.on) continue;
            most = std::max(most, db);
            const double a = std::pow(10.0, db / 40.0), w = 2.0 * 3.14159265358979323846 * hz / rateHz;
            const double alpha = std::sin(w) / (2.0 * 1.41), a0 = 1.0 + alpha / a;
            band.b0 = (1.0 + alpha * a) / a0;
            band.b1 = -2.0 * std::cos(w) / a0;
            band.b2 = (1.0 - alpha * a) / a0;
            band.a1 = band.b1;
            band.a2 = (1.0 - alpha / a) / a0;
        }
        _headroom = std::pow(10.0, -most / 20.0);   // a boost must not clip a loud broadcast
    }

    std::array<int, kBands> _db{};
    std::array<Band, kBands> _bands{};
    double _headroom = 1.0;
    int _rate = 0;
};

} // namespace hl2::gui
