#include "hl2/textmodes/sstv_modulator.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace hl2::textmodes {

namespace {

constexpr float kPeak = 0.9f;
constexpr double kBlackHz = 1500.0;
constexpr double kWhiteHz = 2300.0;
constexpr double kSyncHz = 1200.0;

// Timings in seconds, from the published mode definitions.
constexpr double kMartinSync = 0.004862;
constexpr double kMartinPorch = 0.000572;
constexpr double kScottieSync = 0.009;
constexpr double kScottiePorch = 0.0015;
constexpr double kRobotSync = 0.009;
constexpr double kRobotPorch = 0.003;
constexpr double kRobotSeparator = 0.0045;
constexpr double kRobotChromaPorch = 0.0015;
constexpr double kPdSync = 0.020;
constexpr double kPdPorch = 0.00208;

const SstvSpec kSpecs[kSstvModeCount] = {
    {SstvMode::MartinM1, "Martin M1", 44, 320, 256, SstvKind::Martin, 0.146432},
    {SstvMode::MartinM2, "Martin M2", 40, 320, 256, SstvKind::Martin, 0.073216},
    {SstvMode::ScottieS1, "Scottie S1", 60, 320, 256, SstvKind::Scottie, 0.13824},
    {SstvMode::ScottieS2, "Scottie S2", 56, 320, 256, SstvKind::Scottie, 0.088064},
    {SstvMode::Robot36, "Robot 36", 8, 320, 240, SstvKind::Robot36, 0.0},
    {SstvMode::Robot72, "Robot 72", 12, 320, 240, SstvKind::Robot72, 0.0},
    {SstvMode::Pd50, "PD50", 93, 320, 256, SstvKind::Pd, 0.09152},
    {SstvMode::Pd90, "PD90", 99, 320, 256, SstvKind::Pd, 0.17024},
    {SstvMode::Pd120, "PD120", 95, 640, 496, SstvKind::Pd, 0.1216},
    {SstvMode::Pd160, "PD160", 98, 512, 400, SstvKind::Pd, 0.195584},
    {SstvMode::Pd180, "PD180", 96, 640, 496, SstvKind::Pd, 0.18304},
    {SstvMode::Pd240, "PD240", 97, 640, 496, SstvKind::Pd, 0.24448},
    {SstvMode::Pd290, "PD290", 94, 800, 616, SstvKind::Pd, 0.2288},
};

double Clamp255(double v) { return std::clamp(v, 0.0, 255.0); }

/// Appends tones; the phase carries over so there is no click between tones. The rounding of each segment's length is carried too, so
/// the lines do not drift in time.
class ToneWriter {
public:
    ToneWriter(std::vector<float>& out, double sampleRate) : _out(out), _rate(sampleRate) {}

    void Tone(double hz, double seconds) {
        _owed += seconds * _rate;
        const auto n = static_cast<size_t>(_owed);
        _owed -= static_cast<double>(n);
        const double step = 2.0 * std::numbers::pi * hz / _rate;
        for (size_t i = 0; i < n; ++i) {
            _out.push_back(kPeak * static_cast<float>(std::sin(_phase)));
            _phase += step;
        }
        _phase = std::fmod(_phase, 2.0 * std::numbers::pi);
    }

    /// A scan of `values.size()` pixels over `seconds`, each pixel its own tone (brightness 0..255).
    void Scan(const std::vector<double>& values, double seconds) {
        const double pixelSeconds = seconds / static_cast<double>(values.size());
        for (double v : values) Tone(kBlackHz + (kWhiteHz - kBlackHz) * Clamp255(v) / 255.0, pixelSeconds);
    }

private:
    std::vector<float>& _out;
    double _rate;
    double _phase = 0.0;
    double _owed = 0.0;
};

std::vector<double> Channel(const std::uint8_t* row, int width, int channel) {
    std::vector<double> v(static_cast<size_t>(width));
    for (int x = 0; x < width; ++x) v[static_cast<size_t>(x)] = row[x * 3 + channel];
    return v;
}

/// Y, R-Y and B-Y of every pixel of a row.
void RowYuv(const std::uint8_t* row, int width, std::vector<double>& y, std::vector<double>& ry, std::vector<double>& by) {
    y.resize(static_cast<size_t>(width));
    ry.resize(static_cast<size_t>(width));
    by.resize(static_cast<size_t>(width));
    for (int x = 0; x < width; ++x) SstvRgbToYuv(row[x * 3], row[x * 3 + 1], row[x * 3 + 2], y[static_cast<size_t>(x)], ry[static_cast<size_t>(x)], by[static_cast<size_t>(x)]);
}

/// Average of `count` neighbouring values (halving the width for Robot, or combining two rows for PD when count == 1 with two inputs).
std::vector<double> HalveWidth(const std::vector<double>& v) {
    std::vector<double> out(v.size() / 2);
    for (size_t i = 0; i < out.size(); ++i) out[i] = 0.5 * (v[2 * i] + v[2 * i + 1]);
    return out;
}

} // namespace

const SstvSpec& SstvSpecOf(SstvMode mode) { return kSpecs[static_cast<int>(mode)]; }
int SstvWidth(SstvMode mode) { return SstvSpecOf(mode).width; }
int SstvHeight(SstvMode mode) { return SstvSpecOf(mode).height; }
const char* SstvModeName(SstvMode mode) { return SstvSpecOf(mode).name; }
int SstvVisCode(SstvMode mode) { return SstvSpecOf(mode).vis; }

namespace {
constexpr double kBandKhz[kSstvBandCount] = {3730.0, 7043.0, 14230.0, 21340.0, 28680.0};
constexpr const char* kBandNames[kSstvBandCount] = {"80 m", "40 m", "20 m", "15 m", "10 m"};
} // namespace

double SstvBandKhz(int band, bool americas) {
    if (band < 0 || band >= kSstvBandCount) return 0.0;
    if (americas && band == 0) return 3845.0;
    if (americas && band == 1) return 7171.0;
    return kBandKhz[band];
}
const char* SstvBandName(int band) { return band >= 0 && band < kSstvBandCount ? kBandNames[band] : ""; }
bool SstvBandIsLowerSideband(int band) { return SstvBandKhz(band) > 0.0 && SstvBandKhz(band) < 10000.0; }

int NextSstvScanBand(int current, int mask) {
    for (int step = 1; step <= kSstvBandCount; ++step) {
        const int band = (std::clamp(current, -1, kSstvBandCount - 1) + step + kSstvBandCount) % kSstvBandCount;
        if (mask & (1 << band)) return band;
    }
    return -1;
}

void SstvRgbToYuv(double r, double g, double b, double& y, double& ry, double& by) {
    y = 16.0 + (65.738 * r + 129.057 * g + 25.064 * b) / 256.0;
    ry = 128.0 + (112.439 * r - 94.154 * g - 18.285 * b) / 256.0;
    by = 128.0 + (-37.945 * r - 74.494 * g + 112.439 * b) / 256.0;
}

void SstvYuvToRgb(double y, double ry, double by, double& r, double& g, double& b) {
    r = (298.082 * (y - 16.0) + 408.583 * (ry - 128.0)) / 256.0;
    g = (298.082 * (y - 16.0) - 100.291 * (by - 128.0) - 208.120 * (ry - 128.0)) / 256.0;
    b = (298.082 * (y - 16.0) + 516.411 * (by - 128.0)) / 256.0;
}

double SstvDurationSeconds(SstvMode mode) {
    const SstvSpec& s = SstvSpecOf(mode);
    const double header = 0.3 + 0.01 + 0.3 + 0.03 + 8 * 0.03 + 0.03;
    switch (s.kind) {
    case SstvKind::Martin: return header + s.height * (kMartinSync + 4 * kMartinPorch + 3 * s.scanSeconds);
    case SstvKind::Scottie: return header + kScottieSync + s.height * (3 * kScottiePorch + 3 * s.scanSeconds + kScottieSync); // one more sync ahead of line one
    case SstvKind::Robot36: return header + s.height * 0.150;
    case SstvKind::Robot72: return header + s.height * 0.300;
    case SstvKind::Pd: return header + (s.height / 2) * (kPdSync + kPdPorch + 4 * s.scanSeconds);
    }
    return header;
}

std::vector<float> GenerateSstvAudio(const std::vector<std::uint8_t>& rgb, SstvMode mode, double sampleRate) {
    const SstvSpec& spec = SstvSpecOf(mode);
    const int width = spec.width, height = spec.height;
    if (sampleRate <= 0.0 || rgb.size() != static_cast<size_t>(width) * static_cast<size_t>(height) * 3) return {};
    std::vector<float> out;
    out.reserve(static_cast<size_t>(SstvDurationSeconds(mode) * sampleRate) + 1024);
    ToneWriter w(out, sampleRate);

    // VIS header: leader, break, leader, start bit, seven code bits (least significant first) and an even parity bit, stop bit.
    w.Tone(1900.0, 0.3);
    w.Tone(kSyncHz, 0.01);
    w.Tone(1900.0, 0.3);
    w.Tone(kSyncHz, 0.03);
    const int code = spec.vis;
    int ones = 0;
    for (int b = 0; b < 7; ++b) {
        const int bit = (code >> b) & 1;
        ones += bit;
        w.Tone(bit ? 1100.0 : 1300.0, 0.03);
    }
    w.Tone((ones & 1) ? 1100.0 : 1300.0, 0.03); // parity makes the total number of ones even
    w.Tone(kSyncHz, 0.03);

    const auto row = [&](int y) { return rgb.data() + static_cast<size_t>(y) * static_cast<size_t>(width) * 3; };
    const double scan = spec.scanSeconds;

    switch (spec.kind) {
    case SstvKind::Martin:
        for (int y = 0; y < height; ++y) {
            w.Tone(kSyncHz, kMartinSync);
            w.Tone(kBlackHz, kMartinPorch);
            w.Scan(Channel(row(y), width, 1), scan); // green first,
            w.Tone(kBlackHz, kMartinPorch);
            w.Scan(Channel(row(y), width, 2), scan); // then blue,
            w.Tone(kBlackHz, kMartinPorch);
            w.Scan(Channel(row(y), width, 0), scan); // then red
            w.Tone(kBlackHz, kMartinPorch);
        }
        break;
    case SstvKind::Scottie:
        w.Tone(kSyncHz, kScottieSync); // one sync ahead of the first line; after that the sync sits between blue and red
        for (int y = 0; y < height; ++y) {
            w.Tone(kBlackHz, kScottiePorch);
            w.Scan(Channel(row(y), width, 1), scan);
            w.Tone(kBlackHz, kScottiePorch);
            w.Scan(Channel(row(y), width, 2), scan);
            w.Tone(kSyncHz, kScottieSync);
            w.Tone(kBlackHz, kScottiePorch);
            w.Scan(Channel(row(y), width, 0), scan);
        }
        break;
    case SstvKind::Robot36:
        // Luminance for every line, then colour difference shared by a pair of lines (R-Y on the even one, B-Y on the odd).
        for (int y = 0; y < height; ++y) {
            const bool even = (y & 1) == 0;
            std::vector<double> luma, ry, by;
            RowYuv(row(y), width, luma, ry, by);
            std::vector<double> a0, b0, c0, a1, b1, c1; // the row pair's Y, R-Y, B-Y
            RowYuv(row(y & ~1), width, a0, b0, c0);
            RowYuv(row(std::min(height - 1, (y & ~1) + 1)), width, a1, b1, c1);
            std::vector<double> mix(static_cast<size_t>(width));
            for (int x = 0; x < width; ++x) mix[static_cast<size_t>(x)] = 0.5 * ((even ? b0 : c0)[static_cast<size_t>(x)] + (even ? b1 : c1)[static_cast<size_t>(x)]);
            w.Tone(kSyncHz, kRobotSync);
            w.Tone(kBlackHz, kRobotPorch);
            w.Scan(luma, 0.088);
            w.Tone(even ? kBlackHz : kWhiteHz, kRobotSeparator);
            w.Tone(1900.0, kRobotChromaPorch);
            w.Scan(HalveWidth(mix), 0.044);
        }
        break;
    case SstvKind::Robot72:
        // Every line carries its own colour: Y, then R-Y, then B-Y.
        for (int y = 0; y < height; ++y) {
            std::vector<double> luma, ry, by;
            RowYuv(row(y), width, luma, ry, by);
            w.Tone(kSyncHz, kRobotSync);
            w.Tone(kBlackHz, kRobotPorch);
            w.Scan(luma, 0.138);
            w.Tone(kBlackHz, kRobotSeparator);
            w.Tone(1900.0, kRobotChromaPorch);
            w.Scan(HalveWidth(ry), 0.069);
            w.Tone(kWhiteHz, kRobotSeparator);
            w.Tone(1900.0, kRobotChromaPorch);
            w.Scan(HalveWidth(by), 0.069);
        }
        break;
    case SstvKind::Pd:
        // Two image lines per sync pulse: Y of the first line, R-Y and B-Y averaged over both, Y of the second line.
        for (int y = 0; y + 1 < height; y += 2) {
            std::vector<double> y0, ry0, by0, y1, ry1, by1;
            RowYuv(row(y), width, y0, ry0, by0);
            RowYuv(row(y + 1), width, y1, ry1, by1);
            std::vector<double> ry(static_cast<size_t>(width)), by(static_cast<size_t>(width));
            for (size_t x = 0; x < ry.size(); ++x) {
                ry[x] = 0.5 * (ry0[x] + ry1[x]);
                by[x] = 0.5 * (by0[x] + by1[x]);
            }
            w.Tone(kSyncHz, kPdSync);
            w.Tone(kBlackHz, kPdPorch);
            w.Scan(y0, scan);
            w.Scan(ry, scan);
            w.Scan(by, scan);
            w.Scan(y1, scan);
        }
        break;
    }
    return out;
}

} // namespace hl2::textmodes
