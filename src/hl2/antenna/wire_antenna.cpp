#include "hl2/antenna/wire_antenna.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cctype>
#include <cstdlib>
#include <numbers>

namespace hl2::antenna {

namespace {
constexpr double kC = 299.792458;       // speed of light, million metres per second (so lengths come out in metres for MHz)
constexpr double kEuler = 0.5772156649015329;
constexpr double kEndEffect = 0.95;     // a thin wire half-wave resonates at about 95 % of the free-space half wavelength

double GroundFactor(GroundQuality g) {
    switch (g) {
    case GroundQuality::Poor: return 0.45;
    case GroundQuality::Good: return 0.85;
    default: return 0.65;
    }
}

// The matching transformer a given antenna normally wants (impedance ratio).
double DefaultRatio(AntennaType type) {
    switch (type) {
    case AntennaType::EndFedHalfWave: return 64.0;   // about 3200 ohms down to 50
    case AntennaType::OffCentreFed: return 4.0;
    case AntennaType::FullWaveLoop: return 2.0;
    case AntennaType::DeltaLoop: return 2.0;
    case AntennaType::DeltaBeam2: return 2.0;
    case AntennaType::Quad2: return 2.0;
    case AntennaType::Yagi2: return 0.5;   // about 30 ohm up to 50: a hairpin/gamma match or a 1:2 step-up
    case AntennaType::Yagi3: return 0.5;
    default: return 1.0;
    }
}

double Wavelength(double mhz) { return kC / mhz; }

// VHF/UHF elements are thick for their length, so they resonate shorter than thin wire: an extra factor on the open-ended lengths
// (1.0 on HF). Planning estimate: about 1.2 % less for each tenfold drop in the half-wave / diameter ratio below 1000.
double ThickElementFactor(const DesignInput& in) {
    const double f = std::max(0.1, in.frequencyMhz);
    if (f <= kVhfFromMhz) return 1.0;
    const double slenderness = Wavelength(f) / 2.0 / (std::max(0.05, in.wireDiameterMm) / 1000.0);
    const double drop = 0.012 * std::max(0.0, std::log10(1000.0 / std::max(10.0, slenderness)));
    return (kEndEffect - drop) / kEndEffect;
}

// Characteristic impedance of a thin dipole of total length `lengthM`: 120 (ln(L/a) - 1).
double DipoleZc(double lengthM, double diameterMm) {
    const double radius = std::max(0.05, diameterMm) / 2000.0;
    return 120.0 * (std::log(std::max(2.0, lengthM / radius)) - 1.0);
}

struct Model {
    double r = 73.0;   // feed resistance, ohms
    double q = 7.0;
};

Model ModelFor(const DesignInput& in, double lengthM) {
    Model m;
    const double lambda = Wavelength(std::max(0.1, in.frequencyMhz));   // same floor ComputeDesign uses: a zero frequency must not give an infinite wavelength
    const double dipoleR = DipoleResistanceOverGround(in.heightM / lambda, in.ground);
    switch (in.type) {
    case AntennaType::Dipole:
        m.r = dipoleR;
        m.q = DipoleZc(lengthM, in.wireDiameterMm) / (2.0 * m.r);
        break;
    case AntennaType::InvertedV: {
        const double apex = std::clamp(in.apexAngleDeg, 60.0, 180.0);
        // 90 degrees between the legs gives about 55 % of the flat dipole's resistance, 180 degrees (flat) all of it.
        m.r = apex >= 90.0 ? dipoleR * (0.55 + 0.45 * (apex - 90.0) / 90.0) : dipoleR * 0.55 * (apex / 90.0);
        m.r = std::max(m.r, 15.0);
        m.q = DipoleZc(lengthM, in.wireDiameterMm) / (2.0 * dipoleR);
        break;
    }
    case AntennaType::EndFedHalfWave:
        m.r = 3200.0;
        m.q = DipoleZc(lengthM, in.wireDiameterMm) / (2.0 * 73.0);
        break;
    case AntennaType::OffCentreFed:
        m.r = 200.0;
        m.q = DipoleZc(lengthM, in.wireDiameterMm) / (2.0 * 73.0) * 0.8;   // a little broader than a centre-fed dipole
        break;
    case AntennaType::QuarterWaveVertical: {
        const double radialLoss = in.ground == GroundQuality::Poor ? 20.0 : (in.ground == GroundQuality::Good ? 4.0 : 10.0);
        m.r = 36.0 + radialLoss;
        m.q = DipoleZc(2.0 * lengthM, in.wireDiameterMm) / (2.0 * m.r);
        break;
    }
    case AntennaType::FullWaveLoop:
        m.r = 110.0;
        m.q = 6.0;
        break;
    case AntennaType::DeltaLoop:
        m.r = 110.0;   // base-fed delta: about 100 to 120 ohm
        m.q = 6.0;
        break;
    case AntennaType::Yagi2:
        m.r = 30.0;
        m.q = DipoleZc(lengthM / 2.0, in.wireDiameterMm) / (2.0 * m.r) * 0.7;
        break;
    case AntennaType::Yagi3:
        m.r = 22.0;
        m.q = DipoleZc(lengthM / 3.0, in.wireDiameterMm) / (2.0 * m.r) * 0.8;
        break;
    case AntennaType::Moxon:
        m.r = 50.0;
        m.q = 20.0;
        break;
    case AntennaType::Quad2:
        m.r = 100.0;
        m.q = 6.5;
        break;
    case AntennaType::DeltaBeam2:
        m.r = 105.0;
        m.q = 7.0;
        break;
    case AntennaType::JPole:
    case AntennaType::SlimJim:
        m.r = 50.0;   // set by where the coax is tapped on the stub
        m.q = 14.0;
        break;
    case AntennaType::VerticalDipole:
        m.r = 73.0;
        m.q = DipoleZc(lengthM, in.wireDiameterMm) / (2.0 * m.r);
        break;
    case AntennaType::GroundPlane:
        m.r = 50.0;   // the slope of the radials brings the 36 ohm of a flat ground plane up to about this
        m.q = DipoleZc(2.0 * lengthM, in.wireDiameterMm) / (2.0 * m.r);
        break;
    case AntennaType::FiveEighthWave:
        m.r = 50.0;   // once the coil has cancelled the reactance
        m.q = 8.0;
        break;
    }
    m.q = std::clamp(m.q, 2.0, 40.0);
    return m;
}

double SwrFor(const DesignInput& in, const Model& model, double ratio, double resonanceMhz, double mhz) {
    // Series-resonant model: Z = R + j R Q (f/f0 - f0/f), seen through the matching transformer.
    const double x = model.r * model.q * (mhz / resonanceMhz - resonanceMhz / mhz);
    const std::complex<double> z(model.r / ratio, x / ratio);
    const std::complex<double> gamma = (z - in.systemOhms) / (z + in.systemOhms);
    const double g = std::min(0.9999, std::abs(gamma));
    return (1.0 + g) / (1.0 - g);
}
} // namespace

const char* TypeName(AntennaType type) {
    switch (type) {
    case AntennaType::Dipole: return "Dipole (horizontal half-wave)";
    case AntennaType::InvertedV: return "Inverted-V dipole";
    case AntennaType::EndFedHalfWave: return "End-fed half-wave";
    case AntennaType::OffCentreFed: return "Off-centre-fed dipole (33 / 67)";
    case AntennaType::QuarterWaveVertical: return "Quarter-wave vertical";
    case AntennaType::FullWaveLoop: return "Full-wave loop (square)";
    case AntennaType::DeltaLoop: return "Delta loop (full-wave triangle)";
    case AntennaType::Yagi2: return "Wire Yagi beam, 2 elements";
    case AntennaType::Yagi3: return "Wire Yagi beam, 3 elements";
    case AntennaType::Moxon: return "Wire Moxon rectangle beam";
    case AntennaType::Quad2: return "Wire quad beam, 2 elements";
    case AntennaType::DeltaBeam2: return "Wire delta loop beam, 2 elements";
    case AntennaType::JPole: return "J-pole (VHF/UHF vertical)";
    case AntennaType::VerticalDipole: return "Vertical dipole (half-wave)";
    case AntennaType::GroundPlane: return "Ground plane (drooping radials)";
    case AntennaType::FiveEighthWave: return "5/8-wave vertical";
    case AntennaType::SlimJim: return "Slim Jim (VHF/UHF vertical)";
    }
    return "";
}

bool IsBeam(AntennaType type) {
    switch (type) {
    case AntennaType::Yagi2:
    case AntennaType::Yagi3:
    case AntennaType::Moxon:
    case AntennaType::Quad2:
    case AntennaType::DeltaBeam2: return true;
    default: return false;
    }
}

double CosineIntegral(double x) {
    if (x <= 0.0) return -1.0e9;
    if (x < 25.0) {
        // Ci(x) = gamma + ln x + sum_{k>=1} (-1)^k x^{2k} / (2k (2k)!)
        double sum = 0.0;
        double term = 1.0;   // x^{2k} / (2k)!
        for (int k = 1; k < 120; ++k) {
            term *= -(x * x) / ((2.0 * k - 1.0) * (2.0 * k));
            const double add = term / (2.0 * k);
            sum += add;
            if (std::abs(add) < 1.0e-14 && k > 5) break;
        }
        return kEuler + std::log(x) + sum;
    }
    // Asymptotic: Ci(x) = f(x) sin x - g(x) cos x
    const double x2 = x * x;
    const double f = (1.0 / x) * (1.0 - 2.0 / x2 + 24.0 / (x2 * x2) - 720.0 / (x2 * x2 * x2));
    const double g = (1.0 / x2) * (1.0 - 6.0 / x2 + 120.0 / (x2 * x2) - 5040.0 / (x2 * x2 * x2));
    return f * std::sin(x) - g * std::cos(x);
}

double MutualResistanceHalfWave(double d) {
    // R12 = 30 [2 Ci(kd) - Ci(k(sqrt(d^2 + L^2) + L)) - Ci(k(sqrt(d^2 + L^2) - L))] with L = lambda / 2 (all in wavelengths below).
    const double k = 2.0 * std::numbers::pi;
    const double l = 0.5;
    d = std::max(d, 1.0e-4);
    const double root = std::sqrt(d * d + l * l);
    return 30.0 * (2.0 * CosineIntegral(k * d) - CosineIntegral(k * (root + l)) - CosineIntegral(k * (root - l)));
}

double DipoleResistanceOverGround(double heightWavelengths, GroundQuality ground) {
    constexpr double kSelf = 73.13;
    // Horizontal dipole: the image carries the opposite current, so the image's coupling takes resistance away.
    const double r = kSelf - GroundFactor(ground) * MutualResistanceHalfWave(2.0 * std::max(heightWavelengths, 1.0e-3));
    return std::clamp(r, 5.0, 160.0);
}

Design ComputeDesign(const DesignInput& in) {
    Design d;
    const double f = std::max(0.1, in.frequencyMhz);
    const double lambda = Wavelength(f);
    const double vf = std::clamp(in.velocityFactor, 0.8, 1.0);
    const double thick = ThickElementFactor(in);
    const double halfWave = lambda / 2.0 * kEndEffect * vf * thick;
    char note[768];
    switch (in.type) {
    case AntennaType::Dipole:
        d.totalWireM = halfWave;
        d.legM = halfWave / 2.0;
        std::snprintf(note, sizeof(note), "Cut each leg to the length shown and trim a little at a time while watching the sweep; a 1:1 current balun at the feed point keeps the coax from radiating.");
        break;
    case AntennaType::InvertedV:
        d.totalWireM = halfWave * 0.97;   // the drooping legs make it resonate lower than a flat dipole
        d.legM = d.totalWireM / 2.0;
        std::snprintf(note, sizeof(note), "Keep the apex as high as you can and the ends well off the ground (voltage is highest there). A 1:1 balun at the apex; a steeper angle lowers the feed resistance.");
        break;
    case AntennaType::EndFedHalfWave:
        d.totalWireM = halfWave;
        d.legM = halfWave;
        std::snprintf(note, sizeof(note), "Feed it through a 49:1 or 64:1 transformer at one end. It needs a counterpoise or a few metres of coax shield after the transformer, and the feed point carries high voltage.");
        break;
    case AntennaType::OffCentreFed:
        d.totalWireM = halfWave;
        d.legM = halfWave * 0.33;
        d.legLongM = halfWave * 0.67;
        std::snprintf(note, sizeof(note), "Feed one third of the way along through a 4:1 current balun. It also works on the even harmonics, but the match on the other bands is only fair.");
        break;
    case AntennaType::QuarterWaveVertical:
        d.totalWireM = lambda / 4.0 * kEndEffect * vf * thick;
        d.legM = d.totalWireM;
        std::snprintf(note, sizeof(note), "Lay at least four quarter-wave radials (more is better; sloping them down at 45 degrees raises the feed resistance towards 50 ohms). Radial count matters more than their exact length.");
        break;
    case AntennaType::FullWaveLoop:
        d.totalWireM = lambda * 1.02 * vf;
        d.loopSideM = d.totalWireM / 4.0;
        d.legM = d.loopSideM;
        std::snprintf(note, sizeof(note), "A square with the feed at the middle of the bottom side; use a 2:1 balun (or a quarter-wave 75 ohm matching section). It is quieter on receive and has some gain over a dipole.");
        break;
    case AntennaType::DeltaLoop: {
        d.totalWireM = lambda * 1.02 * vf;
        const double side = d.totalWireM / 3.0;
        d.loopSideM = side;
        d.legM = side;
        d.dimensions = {{"Each side (equilateral)", side}, {"Height of the triangle", side * 0.866}};
        d.gainDbi = 3.3;
        std::snprintf(note, sizeof(note), "Apex up with the feed at the middle of the bottom side (a 2:1 balun brings about 110 ohm to 55), or a 4:1 balun if you feed it at a lower corner or find it nearer 200 ohm. Supported from one mast, so it suits one tall pole. Horizontal polarisation when fed at the bottom, vertical when fed at a side corner.");
        break;
    }
    case AntennaType::Yagi2: {
        const double refl = lambda * 0.495 * vf * thick, driven = lambda * 0.473 * vf * thick, spacing = lambda * 0.2;
        d.totalWireM = refl + driven;
        d.drivenWireM = driven;
        d.dimensions = {{"Reflector (rear element)", refl}, {"Driven element (centre fed)", driven}, {"Spacing, reflector to driven", spacing}};
        d.gainDbi = 7.0;
        d.frontToBackDb = 15.0;
        std::snprintf(note, sizeof(note), "Rotatable or fixed, supported on a boom or by ropes between masts. The feed is low (about 30 ohm): use a hairpin or gamma match, or a 1:2 step-up balun. Put it at least half a wavelength up.");
        break;
    }
    case AntennaType::Yagi3: {
        const double refl = lambda * 0.495 * vf * thick, driven = lambda * 0.473 * vf * thick, dir = lambda * 0.44 * vf * thick, spacing = lambda * 0.2;
        d.totalWireM = refl + driven + dir;
        d.drivenWireM = driven;
        d.dimensions = {{"Reflector (rear element)", refl}, {"Driven element (centre fed)", driven}, {"Director (front element)", dir},
                        {"Spacing between neighbouring elements", spacing}, {"Boom length overall", spacing * 2.0}};
        d.gainDbi = 8.5;
        d.frontToBackDb = 20.0;
        std::snprintf(note, sizeof(note), "A narrow match with a low feed (about 22 ohm): use a hairpin or gamma match, or a 1:2 step-up balun, and expect a narrow SWR bandwidth. Put it at least half a wavelength up.");
        break;
    }
    case AntennaType::Moxon: {
        const double a = lambda * 0.368 * vf * thick, b = lambda * 0.0486 * vf * thick, c = lambda * 0.013 * vf, dd = lambda * 0.068 * vf * thick;
        d.totalWireM = (a + 2.0 * b) + (a + 2.0 * dd);
        d.drivenWireM = a + 2.0 * b;
        d.dimensions = {{"A: width (straight part of both elements)", a},       {"B: driven element tail, each end", b},
                        {"C: gap between the tail tips", c},                    {"D: reflector tail, each end", dd},
                        {"E: depth of the whole rectangle", b + c + dd},        {"Driven element wire", a + 2.0 * b},
                        {"Reflector wire", a + 2.0 * dd}};
        d.gainDbi = 6.0;
        d.frontToBackDb = 25.0;
        std::snprintf(note, sizeof(note), "Two bent wires: the driven element (front) and the reflector (rear) have their ends turned towards each other, so no boom or director is needed and it is only about 0.13 wavelength deep. Feeds 50 ohm directly through a 1:1 balun; the bandwidth is narrow, and the front-to-back is the sharpest at the design frequency.");
        break;
    }
    case AntennaType::Quad2: {
        const double driven = lambda * 1.0217 * vf, refl = driven * 1.025, spacing = lambda * 0.2;
        d.totalWireM = driven + refl;
        d.drivenWireM = driven;
        d.loopSideM = driven / 4.0;
        d.dimensions = {{"Driven loop perimeter", driven}, {"Driven loop, each side", driven / 4.0}, {"Reflector loop perimeter", refl},
                        {"Reflector loop, each side", refl / 4.0}, {"Spacing between the loops", spacing}};
        d.gainDbi = 7.0;
        d.frontToBackDb = 18.0;
        std::snprintf(note, sizeof(note), "Two square loops on spreaders, the feed at the middle of the driven loop's bottom side through a 2:1 balun (about 100 ohm). A stub or a loop of wire can tune the reflector for the best front-to-back.");
        break;
    }
    case AntennaType::DeltaBeam2: {
        const double driven = lambda * 1.0217 * vf, refl = driven * 1.025, spacing = lambda * 0.2;
        d.totalWireM = driven + refl;
        d.drivenWireM = driven;
        d.loopSideM = driven / 3.0;
        d.dimensions = {{"Driven delta perimeter", driven}, {"Driven delta, each side", driven / 3.0}, {"Reflector delta perimeter", refl},
                        {"Reflector delta, each side", refl / 3.0}, {"Spacing between the deltas", spacing}};
        d.gainDbi = 6.8;
        d.frontToBackDb = 16.0;
        std::snprintf(note, sizeof(note), "Two triangular loops hung point-up from a boom or ropes, fed at the middle of the driven delta's bottom side through a 2:1 balun (about 105 ohm). It needs less height than a quad of the same band and the apex can hang from one support.");
        break;
    }
    case AntennaType::JPole: {
        const double longSide = lambda * 0.72 * vf * thick, stub = lambda * 0.24 * vf * thick;
        d.totalWireM = longSide + stub;
        d.drivenWireM = longSide;
        d.legM = longSide;
        d.dimensions = {{"Long element, from the bottom joint", longSide}, {"Short element (stub)", stub},
                        {"Gap between the two, centre to centre", lambda * 0.025}, {"Coax tap above the bottom joint", lambda * 0.024}};
        std::snprintf(note, sizeof(note), "A vertical with no radials: coax centre to the long element and braid to the short one at the tap, then slide the tap for the lowest SWR. Put a few turns of coax (a choke) just below it, and keep metal away from the sides.");
        break;
    }
    case AntennaType::VerticalDipole:
        d.totalWireM = halfWave;
        d.legM = halfWave / 2.0;
        std::snprintf(note, sizeof(note), "Stood on end for vertical polarisation, as FM and repeaters use. Coax centre to the top half. Take the feed line away sideways for at least a quarter wave (not down alongside the lower half) with a choke at the feed point, and use a mast that does not conduct, or hold the dipole well out from it.");
        break;
    case AntennaType::GroundPlane: {
        const double radiator = lambda / 4.0 * kEndEffect * vf * thick;
        d.totalWireM = radiator;
        d.legM = radiator;
        d.dimensions = {{"Each of the four radials", radiator * 1.05}};
        std::snprintf(note, sizeof(note), "Coax centre to the upright, braid to the four radials, spaced evenly and sloping down at about 45 degrees. Bending the radials further down raises the feed resistance, flatter lowers it, so use that to get the best SWR.");
        break;
    }
    case AntennaType::FiveEighthWave: {
        const double radiator = lambda * 0.625 * kEndEffect * vf * thick;
        d.totalWireM = radiator;
        d.legM = radiator;
        d.dimensions = {{"Each of the four radials", lambda / 4.0 * vf}};
        // About 170 ohm of capacitive reactance at the base of a thin 5/8 wave, taken out by the series coil.
        std::snprintf(note, sizeof(note), "A little more gain towards the horizon than a quarter-wave. It needs a coil in series at the base, about %.2f uH to start with: wind a turn or so extra and stretch or trim it for the lowest SWR. Coax braid to the radials.", 170.0 / (2.0 * std::numbers::pi * f));
        break;
    }
    case AntennaType::SlimJim: {
        const double overall = lambda * 0.72 * vf * thick, stub = lambda * 0.24 * vf * thick;
        d.totalWireM = 2.0 * overall + 2.0 * lambda * 0.025;
        d.drivenWireM = overall;
        d.legM = overall;
        d.dimensions = {{"Overall height of the folded loop", overall}, {"Bottom joint up to the gap (stub)", stub},
                        {"Gap in one side, above the stub", lambda * 0.012}, {"Width, centre to centre", lambda * 0.025},
                        {"Coax tap above the bottom joint", lambda * 0.024}};
        std::snprintf(note, sizeof(note), "A tall narrow loop, joined at top and bottom, with a gap in one side. Coax centre to the unbroken side and braid to the side with the gap, then slide the tap for the lowest SWR. Made from 300 ohm ribbon, set the wire factor to the ribbon's velocity factor. A few turns of coax below the tap make a choke.");
        break;
    }
    }
    d.notes = note;
    if (f > kVhfFromMhz) d.notes += " At VHF/UHF use stiff wire or tube and cut accurately (a few millimetres matter), keep the coax run short or low-loss, and set the diameter box to what you really use.";
    if (d.drivenWireM <= 0.0) d.drivenWireM = d.totalWireM;
    const double ratio = in.transformerRatio > 0.0 ? in.transformerRatio : DefaultRatio(in.type);
    d.transformerRatio = ratio;
    const Model model = ModelFor(in, d.totalWireM);
    d.feedResistanceOhms = model.r;
    d.qFactor = model.q;
    d.swrAtDesign = SwrFor(in, model, ratio, f, f);

    // The 2:1 window around the design frequency.
    double low = f, high = f;
    const double step = f * 0.0005;
    while (low > f * 0.7 && SwrFor(in, model, ratio, f, low - step) <= 2.0) low -= step;
    while (high < f * 1.3 && SwrFor(in, model, ratio, f, high + step) <= 2.0) high += step;
    d.bandwidth2to1Khz = (high - low) * 1000.0;
    return d;
}

std::vector<SwrPoint> PredictSwrCurve(const DesignInput& in, double startMhz, double stopMhz, int points) {
    std::vector<SwrPoint> curve;
    if (points < 2 || stopMhz <= startMhz) return curve;
    const Design d = ComputeDesign(in);
    const Model model = ModelFor(in, d.totalWireM);
    curve.reserve(static_cast<size_t>(points));
    for (int i = 0; i < points; ++i) {
        const double mhz = startMhz + (stopMhz - startMhz) * i / (points - 1);
        curve.push_back({mhz, std::min(SwrFor(in, model, d.transformerRatio, std::max(0.1, in.frequencyMhz), mhz), 20.0)});
    }
    return curve;
}

double MeasuredResonanceMhz(const std::vector<SwrPoint>& measured) {
    if (measured.empty()) return 0.0;
    const auto best = std::min_element(measured.begin(), measured.end(), [](const SwrPoint& a, const SwrPoint& b) { return a.swr < b.swr; });
    return best->frequencyMhz;
}

std::string TrimAdvice(const DesignInput& in, double measuredMhz) {
    if (measuredMhz <= 0.0) return "No sweep to compare yet: run a sweep in the Antenna Analyzer, then press the compare button.";
    if (std::abs(measuredMhz / in.frequencyMhz - 1.0) > 0.25) {   // the sweep's best point is nowhere near the design band: advice would be nonsense
        char farText[320];
        std::snprintf(farText, sizeof(farText), "The lowest SWR in the sweep is at %.3f MHz, far from the %.3f MHz design. Sweep around the design frequency (for example %.2f to %.2f MHz) and compare again.",
                      measuredMhz, in.frequencyMhz, in.frequencyMhz * 0.9, in.frequencyMhz * 1.1);
        return farText;
    }
    const Design d = ComputeDesign(in);
    const double ratio = in.frequencyMhz / measuredMhz;   // wire length scales inversely with the resonant frequency
    const double errorPercent = (ratio - 1.0) * 100.0;
    char text[512];
    const bool small = in.frequencyMhz > kVhfFromMhz;   // VHF/UHF: give millimetres
    if (std::abs(errorPercent) < 0.3) {
        std::snprintf(text, sizeof(text), "It resonates at %.3f MHz, within 0.3%% of the %.3f MHz design: the wire length is right.", measuredMhz, in.frequencyMhz);
        return text;
    }
    // Resonance below the target means the wire is too long (and the other way round).
    const double neededChangeM = d.totalWireM * (1.0 - measuredMhz / in.frequencyMhz);   // positive = remove
    const bool remove = neededChangeM > 0.0;
    if (IsBeam(in.type)) {   // every element and spacing scales together, so a length in metres for the whole antenna means nothing
        std::snprintf(text, sizeof(text), "It resonates at %.3f MHz against the %.3f MHz design: the beam is about %.1f%% %s. Make every element %.1f%% %s (and the spacings the same), starting with the driven element.",
                      measuredMhz, in.frequencyMhz, std::abs(errorPercent), remove ? "big" : "small", std::abs(errorPercent), remove ? "shorter" : "longer");
        return text;
    }
    if (in.type == AntennaType::SlimJim) {
        std::snprintf(text, sizeof(text), "It resonates at %.3f MHz against the %.3f MHz design: it is about %.1f%% %s. Make the whole loop and the stub each %.1f%% %s, then slide the coax tap again for the lowest SWR.",
                      measuredMhz, in.frequencyMhz, std::abs(errorPercent), remove ? "long" : "short", std::abs(errorPercent), remove ? "shorter" : "longer");
        return text;
    }
    if (in.type == AntennaType::JPole) {   // two elements of different lengths: a length "from each end" would be wrong
        std::snprintf(text, sizeof(text), "It resonates at %.3f MHz against the %.3f MHz design: it is about %.1f%% %s. Make the long element and the stub each %.1f%% %s, then slide the coax tap again for the lowest SWR.",
                      measuredMhz, in.frequencyMhz, std::abs(errorPercent), remove ? "long" : "short", std::abs(errorPercent), remove ? "shorter" : "longer");
        return text;
    }
    const bool oneEnd = in.type == AntennaType::QuarterWaveVertical || in.type == AntennaType::EndFedHalfWave ||
                        in.type == AntennaType::GroundPlane || in.type == AntennaType::FiveEighthWave;
    const int ends = oneEnd ? 1 : 2;
    const double scale = small ? 1000.0 : 1.0;
    std::snprintf(text, sizeof(text), "It resonates at %.3f MHz against the %.3f MHz design: the wire is about %.1f%% %s. %s about %.*f %s in total (%.*f %s from %s).",
                  measuredMhz, in.frequencyMhz, std::abs(errorPercent), remove ? "long" : "short", remove ? "Remove" : "Add", small ? 0 : 2, std::abs(neededChangeM) * scale,
                  small ? "mm" : "m", small ? 0 : 2, std::abs(neededChangeM) / ends * scale, small ? "mm" : "m", ends == 2 ? "each end" : "the free end");
    return text;
}

} // namespace hl2::antenna

namespace hl2::antenna {

const std::vector<BandRange>& AmateurBands() {
    static const std::vector<BandRange> bands = {
        {"160 m", 1.800, 2.000}, {"80 m", 3.500, 4.000},   {"60 m", 5.330, 5.410},   {"40 m", 7.000, 7.300},
        {"30 m", 10.100, 10.150}, {"20 m", 14.000, 14.350}, {"17 m", 18.068, 18.168}, {"15 m", 21.000, 21.450},
        {"12 m", 24.890, 24.990}, {"11 m", 26.500, 27.999},   {"10 m", 28.000, 29.700},
        {"6 m", 50.000, 54.000},
    };
    return bands;
}

const std::vector<BandRange>& VhfUhfBands() {
    static const std::vector<BandRange> bands = {{"4 m", 70.000, 70.500}, {"2 m", 144.000, 146.000}, {"70 cm", 430.000, 440.000}};
    return bands;
}

std::vector<OtherBand> OtherBands(const DesignInput& in) {
    const double f0 = std::max(0.1, in.frequencyMhz);
    const bool dipole = in.type == AntennaType::Dipole || in.type == AntennaType::InvertedV || in.type == AntennaType::VerticalDipole;
    const bool stubFed = in.type == AntennaType::JPole || in.type == AntennaType::SlimJim;
    const bool fiveEighth = in.type == AntennaType::FiveEighthWave;
    const bool endFed = in.type == AntennaType::EndFedHalfWave;
    const bool offCentre = in.type == AntennaType::OffCentreFed;
    const bool vertical = in.type == AntennaType::QuarterWaveVertical || in.type == AntennaType::GroundPlane;
    const bool loop = in.type == AntennaType::FullWaveLoop || in.type == AntennaType::DeltaLoop;
    // Where the built wire resonates again. A wire with open ends goes a little higher than the plain multiple (end effect once, not
    // once per half wave); a closed loop does not.
    std::vector<int> multiples;
    if (dipole || vertical) multiples = {3, 5};
    else if (endFed || loop) multiples = {2, 3, 4, 5, 6, 7};
    else if (offCentre) multiples = {2, 4};
    else if (stubFed) multiples = {3};

    // A VHF/UHF design is compared with 10 m upwards; an HF one with the HF bands and 6 m, as before.
    std::vector<BandRange> bands = AmateurBands();
    if (f0 > kVhfFromMhz) {
        std::erase_if(bands, [](const BandRange& b) { return b.startMhz < 28.0; });
        bands.insert(bands.end(), VhfUhfBands().begin(), VhfUhfBands().end());
    }

    std::vector<OtherBand> out;
    for (const BandRange& band : bands) {
        if (f0 >= band.startMhz && f0 <= band.stopMhz) continue;
        OtherBand row{band.name, BandUse::Addition, {}};
        char text[400];
        for (const int n : multiples) {
            const double at = loop || stubFed ? f0 * n : f0 * (n - 0.05) / 0.95;
            const double off = at < band.startMhz ? (band.startMhz - at) / band.startMhz : at > band.stopMhz ? (at - band.stopMhz) / band.stopMhz : 0.0;
            if (off > 0.05) continue;
            row.use = off == 0.0 ? BandUse::Works : BandUse::Close;
            std::snprintf(text, sizeof(text), "Resonates again near %.2f MHz (%d times the design frequency).%s%s", at, n,
                          row.use == BandUse::Close ? " That is just outside the band: use a tuner, or trim and check with the analyzer." : "",
                          loop ? " Feed it through a 4:1 balun and expect to need a tuner." : "");
            row.how = text;
            if (stubFed) row.how += " Its signal goes upwards there, so expect less range.";
            break;
        }
        if (row.how.empty()) {
            DesignInput other = in;
            other.frequencyMhz = (band.startMhz + band.stopMhz) / 2.0;
            const Design d = ComputeDesign(other);
            if (dipole) {
                std::snprintf(text, sizeof(text), "Fan dipole: add a second pair of legs, %.2f m each, to the same feed point, held apart from the first. Or feed this one with ladder line and a tuner.", d.legM);
            } else if (endFed && band.startMhz == 3.5 && f0 >= 7.0 && f0 <= 7.3) {
                std::snprintf(text, sizeof(text), "%s", "Loading coil at the far end of the wire (about 110 uH for 80 m) followed by about 2 m more wire; trim that tail on the analyzer. It covers only a narrow part of the band.");
            } else if (endFed) {
                std::snprintf(text, sizeof(text), "A second end-fed wire, %.2f m, on the same transformer or switched to it. Or a tuner, which works poorly on bands below the design.", d.legM);
            } else if (offCentre) {
                std::snprintf(text, sizeof(text), "Fan a dipole on the same balun, legs %.2f m each, and use a tuner; the off-centre feed does not suit this band by itself.", d.legM);
            } else if (vertical) {
                std::snprintf(text, sizeof(text), "Add a second radiator, %.2f m, from the same feed point, with its own radials about the same length.", d.legM);
            } else if (stubFed || fiveEighth) {
                std::snprintf(text, sizeof(text), "This antenna is cut for one band: build a second one for this band (%.2f m tall).", d.drivenWireM > 0.0 ? d.drivenWireM : d.totalWireM);
            } else if (loop) {
                std::snprintf(text, sizeof(text), "A tuner with ladder line, or a second loop of %.2f m perimeter on the same supports.", d.totalWireM);
            } else {
                std::snprintf(text, sizeof(text), "A beam is for one band. Add a second set of elements for this band (%.2f m of wire in all) on the same supports, or traps; retune both afterwards.", d.totalWireM);
            }
            row.how = text;
        }
        out.push_back(std::move(row));
    }
    return out;
}

bool InsideOneBand(double startMhz, double stopMhz) {
    constexpr double kSlack = 1e-6;   // 1 Hz: the edges are decimals that do not round-trip exactly
    return std::ranges::any_of(AmateurBands(), [&](const BandRange& b) { return startMhz >= b.startMhz - kSlack && stopMhz <= b.stopMhz + kSlack; });
}

std::vector<double> QuickFineFrequencies(double startMhz, double stopMhz, double coarseMhz, double fineMhz, double bestMhz) {
    std::vector<double> out;
    if (!(coarseMhz > 0.0) || !(fineMhz > 0.0) || fineMhz >= coarseMhz) return out;   // the coarse pass was already fine enough
    const int reach = static_cast<int>(std::ceil(coarseMhz / fineMhz - 1e-9));
    for (int i = -reach + 1; i < reach; ++i) {
        const double f = bestMhz + i * fineMhz;
        if (i != 0 && f >= startMhz - 1e-9 && f <= stopMhz + 1e-9) out.push_back(f);
    }
    return out;
}

int SuggestedStepKhz(double startMhz, double stopMhz, int maxSteps) {
    constexpr int kSteps[] = {1, 2, 5, 10, 20, 25, 50, 100, 200, 500, 1000};
    const double widthKhz = std::max(0.0, (stopMhz - startMhz) * 1000.0);
    for (int step : kSteps) {
        if (static_cast<int>(std::round(widthKhz / step)) + 1 <= maxSteps) return step;
    }
    return 1000;
}

SweepSummary SummariseSweep(const std::vector<SwrPoint>& sweep, double threshold) {
    SweepSummary s;
    if (sweep.empty()) return s;
    s.valid = true;
    size_t best = 0;
    for (size_t i = 1; i < sweep.size(); ++i) {
        if (sweep[i].swr < sweep[best].swr) best = i;
    }
    s.bestMhz = sweep[best].frequencyMhz;
    s.bestSwr = sweep[best].swr;
    if (s.bestSwr > threshold) return s;
    s.hasBandwidth = true;
    auto crossing = [&](const SwrPoint& good, const SwrPoint& bad) {   // where the line between a good and a bad point meets the threshold
        const double span = bad.swr - good.swr;
        const double t = span > 1.0e-9 ? (threshold - good.swr) / span : 0.0;
        return good.frequencyMhz + (bad.frequencyMhz - good.frequencyMhz) * std::clamp(t, 0.0, 1.0);
    };
    size_t lo = best, hi = best;
    while (lo > 0 && sweep[lo - 1].swr <= threshold) --lo;
    while (hi + 1 < sweep.size() && sweep[hi + 1].swr <= threshold) ++hi;
    s.lowMhz = lo > 0 ? crossing(sweep[lo], sweep[lo - 1]) : sweep[lo].frequencyMhz;
    s.highMhz = hi + 1 < sweep.size() ? crossing(sweep[hi], sweep[hi + 1]) : sweep[hi].frequencyMhz;
    s.bandwidthKhz = (s.highMhz - s.lowMhz) * 1000.0;
    return s;
}

namespace {
std::string Lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// Splits a CSV line on the delimiter, dropping quotes and spaces round each field.
std::vector<std::string> SplitFields(const std::string& line, char delimiter) {
    std::vector<std::string> out;
    std::string field;
    for (char c : line) {
        if (c == delimiter) {
            out.push_back(field);
            field.clear();
        } else if (c != '"' && c != '\r') {
            field += c;
        }
    }
    out.push_back(field);
    for (auto& f : out) {
        const size_t a = f.find_first_not_of(" \t");
        const size_t b = f.find_last_not_of(" \t");
        f = a == std::string::npos ? std::string() : f.substr(a, b - a + 1);
    }
    return out;
}

// A number that may use a decimal comma (when the delimiter is not a comma); false when the field is not a number.
bool ParseNumber(std::string field, double& value) {
    std::replace(field.begin(), field.end(), ',', '.');
    if (field.empty()) return false;
    char* tail = nullptr;
    value = std::strtod(field.c_str(), &tail);
    return tail != field.c_str() && *tail == '\0';
}
} // namespace

namespace {
double SwrFromGamma(double magnitude) {
    // strtod accepts "nan" and "inf", so a damaged sweep file can reach here with one; max(0, NaN) is 0, which would plot a perfect 1.0:1 match.
    if (!std::isfinite(magnitude)) return 99.0;
    const double g = std::min(0.9999, std::max(0.0, magnitude));
    return (1.0 + g) / (1.0 - g);
}

double SwrFromImpedance(double r, double x, double z0) {
    const std::complex<double> z(r, x);
    return SwrFromGamma(std::abs((z - z0) / (z + z0)));
}

// A header name without its unit, lower case: "Rs(Ohm)" -> "rs".
std::string HeaderName(const std::string& field) {
    std::string s = Lower(field);
    const size_t paren = s.find('(');
    if (paren != std::string::npos) s.erase(paren);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.pop_back();
    return s;
}

std::vector<std::string> SplitWhitespace(const std::string& line) {
    std::vector<std::string> out;
    std::string field;
    for (char c : line) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ',' || c == ';') {
            if (!field.empty()) out.push_back(field);
            field.clear();
        } else if (c != '"') {
            field += c;
        }
    }
    if (!field.empty()) out.push_back(field);
    return out;
}

// A Touchstone .s1p file (AntScope2 saves these): "# MHz S RI R 50" then lines of frequency and two numbers; S parameters are a
// reflection coefficient (real/imaginary, magnitude/angle or dB/angle), Z parameters an impedance.
std::vector<SwrPoint> ParseTouchstone(const std::vector<std::string>& lines, const std::vector<std::string>& options) {
    double unitToMhz = 1000.0;   // the standard's default unit is GHz
    char parameter = 'S';
    std::string format = "MA";
    double z0 = 50.0;
    for (size_t i = 1; i < options.size(); ++i) {
        const std::string t = Lower(options[i]);
        if (t == "hz") unitToMhz = 1.0e-6;
        else if (t == "khz") unitToMhz = 1.0e-3;
        else if (t == "mhz") unitToMhz = 1.0;
        else if (t == "ghz") unitToMhz = 1000.0;
        else if (t == "s") parameter = 'S';
        else if (t == "z") parameter = 'Z';
        else if (t == "y") parameter = 'Y';
        else if (t == "ri") format = "RI";
        else if (t == "ma") format = "MA";
        else if (t == "db") format = "DB";
        else if (t == "r" && i + 1 < options.size()) ParseNumber(options[i + 1], z0);
    }
    struct Row {
        double mhz;
        double a;
        double b;
    };
    std::vector<Row> rows;
    for (const auto& line : lines) {
        const auto trimmed = line.find_first_not_of(" \t\r");
        if (trimmed == std::string::npos || line[trimmed] == '!' || line[trimmed] == '#') continue;
        const auto f = SplitWhitespace(line);
        double freq = 0.0, a = 0.0, b = 0.0;
        if (f.size() < 3 || !ParseNumber(f[0], freq) || !ParseNumber(f[1], a) || !ParseNumber(f[2], b)) continue;
        rows.push_back({freq * unitToMhz, a, b});
    }
    // Z values are normalised to the reference resistance in the standard; if the smallest is well above a few units the file holds ohms.
    double zScale = z0;
    if (parameter == 'Z' && !rows.empty()) {
        double smallest = 1.0e30;
        for (const auto& r : rows) smallest = std::min(smallest, format == "RI" ? std::hypot(r.a, r.b) : r.a);
        if (smallest > 5.0) zScale = 1.0;
    }
    std::vector<SwrPoint> out;
    for (const auto& r : rows) {
        double swr = 0.0;
        if (parameter == 'Z') {
            std::complex<double> z = format == "RI" ? std::complex<double>(r.a, r.b) : std::polar(r.a, r.b * std::numbers::pi / 180.0);
            z *= zScale;
            swr = SwrFromImpedance(z.real(), z.imag(), z0);
        } else if (parameter == 'S') {
            double mag = 0.0;
            if (format == "RI") mag = std::hypot(r.a, r.b);
            else if (format == "DB") mag = std::pow(10.0, r.a / 20.0);
            else mag = r.a;
            swr = SwrFromGamma(mag);
        } else {
            continue;   // admittance files are not used by antenna analyzers
        }
        if (r.mhz > 0.0) out.push_back({r.mhz, swr});
    }
    std::sort(out.begin(), out.end(), [](const SwrPoint& a, const SwrPoint& b) { return a.frequencyMhz < b.frequencyMhz; });
    return out;
}
} // namespace

std::vector<SwrPoint> ParseSweepCsv(const std::string& text, double systemOhms) {
    // Reads this app's own CSV ("Frequency (MHz),SWR"), the Rig Expert analyzers' exports and Touchstone .s1p files. Worked out from the file
    // itself: the delimiter (comma, semicolon, tab or spaces), the frequency column and its unit (Hz, kHz, MHz from the header, otherwise
    // guessed from the size of the numbers), and the SWR column (found by its header, otherwise the second column). AntScope2's CSV has
    // only resistance and reactance ("#Frequency(MHz);R;X"), so when there is no SWR column the SWR is worked out from R and X.
    std::vector<std::string> lines;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string::npos) end = text.size();
        lines.push_back(text.substr(pos, end - pos));
        pos = end + 1;
    }
    for (const auto& l : lines) {   // Touchstone: an option line "# MHz S RI R 50" whose first word is a frequency unit
        const size_t first = l.find_first_not_of(" \t");
        if (first == std::string::npos || l[first] != '#') continue;
        auto words = SplitWhitespace(l.substr(first + 1));
        words.insert(words.begin(), "#");
        if (words.size() >= 2) {
            const std::string unit = Lower(words[1]);
            if (unit == "hz" || unit == "khz" || unit == "mhz" || unit == "ghz") return ParseTouchstone(lines, words);
        }
        break;
    }
    char delimiter = ' ';
    for (const auto& l : lines) {
        if (l.find(';') != std::string::npos) { delimiter = ';'; break; }
        if (l.find('\t') != std::string::npos) { delimiter = '\t'; break; }
        if (l.find(',') != std::string::npos) { delimiter = ','; break; }
    }
    size_t freqCol = 0, swrCol = 1;
    bool swrNamed = false;
    int rCol = -1, xCol = -1;
    double unitToMhz = 0.0;   // 0 = not stated in a header: guess
    struct Raw {
        double f;
        double swr;
    };
    std::vector<Raw> raw;
    for (const auto& original : lines) {
        std::string line = original;
        const size_t first = line.find_first_not_of(" \t");
        if (first != std::string::npos && line[first] == '/') continue;
        if (first != std::string::npos && line[first] == '#') line.erase(0, first + 1);   // "#Frequency(MHz);R;X"
        const auto fields = delimiter == ' ' ? SplitWhitespace(line) : SplitFields(line, delimiter);
        if (fields.size() < 2) continue;
        double f = 0.0;
        if (!ParseNumber(fields[freqCol < fields.size() ? freqCol : 0], f)) {
            // A header line: find the columns by name.
            for (size_t i = 0; i < fields.size(); ++i) {
                const std::string name = Lower(fields[i]);
                const std::string bare = HeaderName(fields[i]);
                if (name.find("freq") != std::string::npos) {
                    freqCol = i;
                    if (name.find("khz") != std::string::npos) unitToMhz = 0.001;
                    else if (name.find("mhz") != std::string::npos) unitToMhz = 1.0;
                    else if (name.find("ghz") != std::string::npos) unitToMhz = 1000.0;
                    else if (name.find("hz") != std::string::npos) unitToMhz = 1.0e-6;
                } else if (name.find("swr") != std::string::npos) {
                    swrCol = i;
                    swrNamed = true;
                } else if (bare == "r" || bare == "rs") {
                    rCol = static_cast<int>(i);
                } else if (bare == "x" || bare == "xs") {
                    xCol = static_cast<int>(i);
                }
            }
            continue;
        }
        double swr = 0.0;
        if (!swrNamed && rCol >= 0 && xCol >= 0) {
            double r = 0.0, x = 0.0;
            if (static_cast<size_t>(std::max(rCol, xCol)) >= fields.size() || !ParseNumber(fields[static_cast<size_t>(rCol)], r) || !ParseNumber(fields[static_cast<size_t>(xCol)], x)) continue;
            swr = SwrFromImpedance(r, x, systemOhms);
        } else {
            if (swrCol >= fields.size() || !ParseNumber(fields[swrCol], swr)) continue;
        }
        if (!(f > 0.0) || !(swr >= 1.0)) continue;
        raw.push_back({f, swr});
    }
    if (raw.empty()) return {};
    if (unitToMhz == 0.0) {   // no unit in the header: a sweep of the HF/VHF bands in MHz has numbers under 1000, in kHz under 1e6, otherwise Hz
        const double top = raw.back().f;
        unitToMhz = top < 1000.0 ? 1.0 : (top < 1.0e6 ? 0.001 : 1.0e-6);
    }
    std::vector<SwrPoint> out;
    out.reserve(raw.size());
    for (const auto& r : raw) out.push_back({r.f * unitToMhz, r.swr});
    std::sort(out.begin(), out.end(), [](const SwrPoint& a, const SwrPoint& b) { return a.frequencyMhz < b.frequencyMhz; });
    return out;
}

} // namespace hl2::antenna
