#pragma once

#include <string>
#include <vector>

// Wire antenna design maths for the Antenna Designer window (2026-10-20). Our own implementation from textbook formulas (end-effect length
// factors, the mutual-resistance of parallel half-wave dipoles for the ground reflection, a series-resonant model for the SWR curve). These
// are planning estimates: they get the wire length close and show the expected shape of the SWR curve, and the Antenna Analyzer's real
// sweep then tells how far the finished wire is off (see TrimAdvice).
namespace hl2::antenna {

enum class AntennaType {
    Dipole,          // horizontal half-wave dipole, centre fed
    InvertedV,       // dipole with the centre high and the ends drooping
    EndFedHalfWave,  // half-wave wire fed at one end through a high-ratio transformer
    OffCentreFed,    // off-centre-fed dipole (feed one third along), 4:1 balun
    QuarterWaveVertical,
    FullWaveLoop,
    // Added 2026-10-27 (appended: the type is saved as its number).
    DeltaLoop,       // full-wave triangular loop, apex up, fed at the middle of the bottom side
    Yagi2,           // two-element wire Yagi (reflector + driven)
    Yagi3,           // three-element wire Yagi (reflector + driven + director)
    Moxon,           // wire Moxon rectangle (bent driven element and reflector, no director)
    Quad2,           // two-element square quad (driven loop + reflector loop)
    DeltaBeam2,      // two-element delta loop beam (driven delta + reflector delta)
    // Added 2026-12-22 (VHF/UHF).
    JPole,           // half-wave radiator on a quarter-wave matching stub, no radials
    // Added 2026-12-23 (VHF/UHF).
    VerticalDipole,  // half-wave dipole stood on end, centre fed
    GroundPlane,     // quarter-wave radiator with four radials sloping down
    FiveEighthWave,  // 5/8-wave vertical with a base coil and radials
    SlimJim,         // folded J-pole, often made from 300 ohm ribbon
};

/// True for the directional antennas (more than one element).
[[nodiscard]] bool IsBeam(AntennaType type);

enum class GroundQuality { Poor, Average, Good };

struct DesignInput {
    AntennaType type = AntennaType::Dipole;
    double frequencyMhz = 7.1;
    double heightM = 10.0;             // dipole / loop height, or the vertical's feed height above ground
    double wireDiameterMm = 2.0;
    double velocityFactor = 1.0;       // 1.0 bare wire; about 0.97 for insulated wire (the wire is then cut shorter)
    double apexAngleDeg = 120.0;       // inverted-V only: angle between the two legs
    GroundQuality ground = GroundQuality::Average;
    double systemOhms = 50.0;          // what the feed line expects
    double transformerRatio = 0.0;     // impedance ratio of the matching transformer / balun (feed-side : radio-side, 4 = 4:1; 0.5 = a 1:2 step-up); 0 = the usual one for this antenna type
};

struct Dimension {
    std::string label;
    double metres = 0.0;
};

struct Design {
    double totalWireM = 0.0;           // all wire in the antenna (dipole: both legs; loop: the perimeter; vertical: the radiator)
    double drivenWireM = 0.0;          // the driven element's wire (the same as totalWireM for a single-element antenna)
    std::vector<Dimension> dimensions; // the cutting list for the new types (delta loop and the beams)
    double gainDbi = 0.0;              // approximate free-space gain; 0 = not stated
    double frontToBackDb = 0.0;        // approximate front-to-back ratio; 0 = not stated
    double legM = 0.0;                 // one leg of a dipole / inverted-V / half of an off-centre-fed split; the radiator for a vertical
    double legLongM = 0.0;             // off-centre-fed: the long leg
    double loopSideM = 0.0;            // square loop: the length of one side
    double feedResistanceOhms = 0.0;   // estimated resistance at the feed point
    double qFactor = 0.0;              // used for the curve
    double transformerRatio = 1.0;     // the ratio used (user's or the default)
    double swrAtDesign = 1.0;
    double bandwidth2to1Khz = 0.0;     // width of the 2:1 SWR window around the design frequency
    std::string notes;                 // practical advice for this antenna type
};

struct SwrPoint {
    double frequencyMhz = 0.0;
    double swr = 1.0;
};

/// Cosine integral Ci(x) for x > 0 (series for small x, asymptotic expansion for large x).
[[nodiscard]] double CosineIntegral(double x);

/// Mutual resistance (ohms) of two parallel half-wave dipoles `spacingWavelengths` apart, side by side.
[[nodiscard]] double MutualResistanceHalfWave(double spacingWavelengths);

/// Dipole feed resistance at `heightWavelengths` above ground (perfect-ground image scaled by the ground's reflection).
[[nodiscard]] double DipoleResistanceOverGround(double heightWavelengths, GroundQuality ground);

[[nodiscard]] Design ComputeDesign(const DesignInput& input);

/// Predicted SWR across [startMhz, stopMhz] for the design, `points` samples.
[[nodiscard]] std::vector<SwrPoint> PredictSwrCurve(const DesignInput& input, double startMhz, double stopMhz, int points);

/// The frequency of the lowest SWR in a measured sweep (frequency in MHz, SWR); 0 when the list is empty.
[[nodiscard]] double MeasuredResonanceMhz(const std::vector<SwrPoint>& measured);

/// Text telling how much wire to trim (or add) given where the real antenna resonates against where it was designed to.
[[nodiscard]] std::string TrimAdvice(const DesignInput& input, double measuredResonanceMhz);

[[nodiscard]] const char* TypeName(AntennaType type);

// ---- Other bands (2026-12-18) ----

enum class BandUse {
    Works,      // the antenna as built resonates in the band
    Close,      // resonates just outside it: trimming or a tuner brings it in
    Addition,   // needs something added
};

struct OtherBand {
    std::string band;
    BandUse use = BandUse::Addition;
    std::string how;
};

/// Every amateur band other than the one designed for, saying whether this antenna covers it and how to get there. Planning estimates.
[[nodiscard]] std::vector<OtherBand> OtherBands(const DesignInput& input);

// ---- Sweep helpers for the Antenna Analyzer (2026-10-27) ----

struct BandRange {
    const char* name;
    double startMhz;
    double stopMhz;
};

/// Above this the design is VHF/UHF: element thickness shortens the lengths further, and the other bands listed change.
inline constexpr double kVhfFromMhz = 60.0;

/// The bands a design can be made for above the analyzer's (4 m, 2 m, 70 cm; the UK/European allocation).
[[nodiscard]] const std::vector<BandRange>& VhfUhfBands();

/// The amateur bands the analyzer can sweep in one click (160 m to 6 m; the usual allocation, not every region's exact edges).
[[nodiscard]] const std::vector<BandRange>& AmateurBands();
/// Whether the whole range lies within one of the bands above (the analyser asks before it transmits anywhere else).
[[nodiscard]] bool InsideOneBand(double startMhz, double stopMhz);

/// The second pass of a quick sweep: the frequencies `fineMhz` apart between the coarse points either side of the dip at `bestMhz`
/// (inside [startMhz, stopMhz], leaving out the points the coarse pass already measured).
[[nodiscard]] std::vector<double> QuickFineFrequencies(double startMhz, double stopMhz, double coarseMhz, double fineMhz, double bestMhz);

/// A step in kHz (from a short list of round values) that covers [startMhz, stopMhz] in no more than `maxSteps` steps.
[[nodiscard]] int SuggestedStepKhz(double startMhz, double stopMhz, int maxSteps = 100);

struct SweepSummary {
    bool valid = false;            // false when the sweep is empty
    double bestMhz = 0.0;          // lowest SWR
    double bestSwr = 0.0;
    bool hasBandwidth = false;     // true when the best point is at or under the threshold
    double lowMhz = 0.0;           // edges of the unbroken stretch around the best point that stays at or under the threshold
    double highMhz = 0.0;
    double bandwidthKhz = 0.0;
};

/// Best point and the threshold bandwidth (edges interpolated between points) of a sweep sorted by frequency.
[[nodiscard]] SweepSummary SummariseSweep(const std::vector<SwrPoint>& sweep, double threshold = 2.0);

/// Reads a saved sweep: this app's CSV, a Rig Expert export (an SWR column, or the resistance and reactance columns AntScope2 writes, from
/// which the SWR is worked out for `systemOhms`) or a Touchstone .s1p file. A header or bad lines are skipped; sorted by frequency.
[[nodiscard]] std::vector<SwrPoint> ParseSweepCsv(const std::string& text, double systemOhms = 50.0);


} // namespace hl2::antenna
