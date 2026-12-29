#include "hl2/antenna/wire_antenna.hpp"

#include <cmath>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

using namespace hl2::antenna;
using Catch::Matchers::WithinAbs;

TEST_CASE("A Touchstone file with nan values is not read as a perfect match", "[antenna]") {
    const auto sweep = ParseSweepCsv("# MHz S MA R 50\n7.0 nan 0\n7.1 0.2 0\n");
    for (const auto& p : sweep) {
        if (std::abs(p.frequencyMhz - 7.0) < 1e-9) REQUIRE(p.swr > 10.0);   // never 1.0
    }
}

TEST_CASE("The cosine integral matches known values", "[antenna]") {
    REQUIRE_THAT(CosineIntegral(1.0), WithinAbs(0.337404, 1e-5));
    REQUIRE_THAT(CosineIntegral(2.0), WithinAbs(0.422981, 1e-5));
    REQUIRE_THAT(CosineIntegral(5.0), WithinAbs(-0.190030, 1e-5));
    REQUIRE_THAT(CosineIntegral(10.0), WithinAbs(-0.045456, 1e-5));
    REQUIRE_THAT(CosineIntegral(30.0), WithinAbs(-0.03303, 2e-4));   // asymptotic branch
}

TEST_CASE("Mutual resistance of close and far half-wave dipoles", "[antenna]") {
    REQUIRE_THAT(MutualResistanceHalfWave(0.001), WithinAbs(73.1, 0.6));   // nearly the self resistance
    REQUIRE_THAT(MutualResistanceHalfWave(0.5), WithinAbs(-12.5, 0.6));
}

TEST_CASE("A dipole close to the ground has a low feed resistance", "[antenna]") {
    REQUIRE(DipoleResistanceOverGround(0.01, GroundQuality::Good) < 25.0);
    const double r = DipoleResistanceOverGround(0.25, GroundQuality::Average);
    REQUIRE(r > 60.0);
    REQUIRE(r < 110.0);
}

TEST_CASE("Dipole length for 7.1 MHz", "[antenna]") {
    DesignInput in;
    in.type = AntennaType::Dipole;
    in.frequencyMhz = 7.1;
    in.heightM = 10.0;
    const Design d = ComputeDesign(in);
    REQUIRE_THAT(d.totalWireM, WithinAbs(20.05, 0.3));
    REQUIRE_THAT(d.legM, WithinAbs(d.totalWireM / 2.0, 1e-9));
    REQUIRE(d.swrAtDesign < 2.0);
    REQUIRE(d.bandwidth2to1Khz > 50.0);
}

TEST_CASE("Insulated wire is cut shorter, an inverted-V shorter still", "[antenna]") {
    DesignInput bare;
    bare.frequencyMhz = 14.2;
    DesignInput insulated = bare;
    insulated.velocityFactor = 0.97;
    DesignInput inverted = bare;
    inverted.type = AntennaType::InvertedV;
    REQUIRE(ComputeDesign(insulated).totalWireM < ComputeDesign(bare).totalWireM);
    REQUIRE(ComputeDesign(inverted).totalWireM < ComputeDesign(bare).totalWireM);
    REQUIRE(ComputeDesign(inverted).feedResistanceOhms < ComputeDesign(bare).feedResistanceOhms + 1.0);
}

TEST_CASE("Other antenna types give sensible lengths", "[antenna]") {
    DesignInput in;
    in.frequencyMhz = 10.12;
    in.type = AntennaType::QuarterWaveVertical;
    REQUIRE_THAT(ComputeDesign(in).totalWireM, WithinAbs(0.95 * 299.792458 / 10.12 / 4.0, 1e-6));
    in.type = AntennaType::FullWaveLoop;
    const Design loop = ComputeDesign(in);
    REQUIRE_THAT(loop.loopSideM * 4.0, WithinAbs(loop.totalWireM, 1e-9));
    in.type = AntennaType::OffCentreFed;
    const Design ocfd = ComputeDesign(in);
    REQUIRE_THAT(ocfd.legM + ocfd.legLongM, WithinAbs(ocfd.totalWireM, 1e-9));
    in.type = AntennaType::EndFedHalfWave;
    REQUIRE(ComputeDesign(in).transformerRatio == 64.0);
}

TEST_CASE("The predicted SWR curve has its minimum at the design frequency", "[antenna]") {
    DesignInput in;
    in.frequencyMhz = 7.1;
    in.heightM = 12.0;
    const auto curve = PredictSwrCurve(in, 6.7, 7.5, 161);
    REQUIRE(curve.size() == 161);
    REQUIRE_THAT(MeasuredResonanceMhz(curve), WithinAbs(7.1, 0.01));
    REQUIRE(curve.front().swr > curve[80].swr);
    REQUIRE(curve.back().swr > curve[80].swr);
}

TEST_CASE("Trim advice says long, short or right", "[antenna]") {
    DesignInput in;
    in.frequencyMhz = 7.1;
    const std::string longWire = TrimAdvice(in, 6.9);
    REQUIRE(longWire.find("long") != std::string::npos);
    REQUIRE(longWire.find("Remove") != std::string::npos);
    const std::string shortWire = TrimAdvice(in, 7.3);
    REQUIRE(shortWire.find("short") != std::string::npos);
    REQUIRE(shortWire.find("Add") != std::string::npos);
    REQUIRE(TrimAdvice(in, 7.099).find("right") != std::string::npos);
    REQUIRE(TrimAdvice(in, 0.0).find("No sweep") != std::string::npos);
}

TEST_CASE("TrimAdvice does not advise from a sweep whose best point is far from the design band", "[antenna]") {
    hl2::antenna::DesignInput in;
    in.type = hl2::antenna::AntennaType::Dipole;
    in.frequencyMhz = 7.1;
    const std::string advice = hl2::antenna::TrimAdvice(in, 3.6);   // lowest SWR at 3.6 MHz: a different band
    CHECK(advice.find("far from") != std::string::npos);
    CHECK(advice.find("Remove") == std::string::npos);
    CHECK(advice.find("Add ") == std::string::npos);
}

TEST_CASE("Delta loop and wire beams give sensible cutting lists", "[antenna]") {
    DesignInput in;
    in.frequencyMhz = 14.2;
    const double lambda = 299.792458 / 14.2;

    in.type = AntennaType::DeltaLoop;
    const Design delta = ComputeDesign(in);
    REQUIRE_THAT(delta.loopSideM * 3.0, WithinAbs(delta.totalWireM, 1e-9));
    REQUIRE(delta.transformerRatio == 2.0);
    REQUIRE(delta.swrAtDesign < 1.5);   // about 110 ohm through the 2:1 balun
    in.transformerRatio = 4.0;
    REQUIRE(ComputeDesign(in).swrAtDesign > delta.swrAtDesign);   // a 4:1 balun is a poorer match for a base-fed delta
    in.transformerRatio = 0.0;

    in.type = AntennaType::Yagi2;
    const Design y2 = ComputeDesign(in);
    REQUIRE(y2.dimensions.size() == 3);
    REQUIRE(y2.dimensions[0].metres > y2.dimensions[1].metres);   // the reflector is longer than the driven element
    REQUIRE_THAT(y2.totalWireM, WithinAbs(y2.dimensions[0].metres + y2.dimensions[1].metres, 1e-9));
    REQUIRE(y2.swrAtDesign < 2.0);

    in.type = AntennaType::Yagi3;
    const Design y3 = ComputeDesign(in);
    REQUIRE(y3.dimensions[2].metres < y3.dimensions[1].metres);   // the director is shorter than the driven element
    REQUIRE(y3.swrAtDesign < 2.0);
    REQUIRE(y3.gainDbi > y2.gainDbi);

    in.type = AntennaType::Moxon;
    const Design mox = ComputeDesign(in);
    REQUIRE_THAT(mox.dimensions[0].metres, WithinAbs(0.368 * lambda, 1e-9));
    REQUIRE_THAT(mox.dimensions[4].metres, WithinAbs(mox.dimensions[1].metres + mox.dimensions[2].metres + mox.dimensions[3].metres, 1e-9));
    REQUIRE(mox.swrAtDesign < 1.2);

    in.type = AntennaType::Quad2;
    const Design quad = ComputeDesign(in);
    REQUIRE(quad.dimensions[2].metres > quad.dimensions[0].metres);
    REQUIRE(quad.swrAtDesign < 1.5);
    in.type = AntennaType::DeltaBeam2;
    REQUIRE(ComputeDesign(in).swrAtDesign < 1.5);
    REQUIRE(IsBeam(AntennaType::Moxon));
    REQUIRE_FALSE(IsBeam(AntennaType::DeltaLoop));
}

TEST_CASE("Beam trim advice scales every element", "[antenna]") {
    DesignInput in;
    in.type = AntennaType::Yagi3;
    in.frequencyMhz = 14.2;
    const std::string advice = TrimAdvice(in, 13.9);
    REQUIRE(advice.find("every element") != std::string::npos);
    REQUIRE(advice.find("shorter") != std::string::npos);
}

TEST_CASE("Sweep summary finds the best point and the 2:1 bandwidth", "[antenna]") {
    std::vector<SwrPoint> sweep = {{7.0, 3.0}, {7.05, 2.5}, {7.1, 1.5}, {7.15, 1.2}, {7.2, 1.8}, {7.25, 2.4}, {7.3, 3.0}};
    const SweepSummary s = SummariseSweep(sweep);
    REQUIRE(s.valid);
    REQUIRE_THAT(s.bestMhz, WithinAbs(7.15, 1e-9));
    REQUIRE(s.hasBandwidth);
    REQUIRE_THAT(s.lowMhz, WithinAbs(7.05 + 0.05 * (2.0 - 2.5) / (1.5 - 2.5), 1e-9));   // interpolated between 2.5 and 1.5
    REQUIRE(s.highMhz > 7.2);
    REQUIRE(s.highMhz < 7.25);
    REQUIRE(s.bandwidthKhz > 100.0);
    REQUIRE_FALSE(SummariseSweep({{7.0, 3.0}, {7.1, 2.5}}).hasBandwidth);
    REQUIRE_FALSE(SummariseSweep({}).valid);
    // A second dip elsewhere does not widen the bandwidth around the best point.
    const SweepSummary two = SummariseSweep({{7.0, 1.4}, {7.1, 3.0}, {7.2, 1.2}, {7.3, 1.9}});
    REQUIRE_THAT(two.bestMhz, WithinAbs(7.2, 1e-9));
    REQUIRE(two.lowMhz > 7.1);
}

TEST_CASE("Band presets and suggested steps", "[antenna]") {
    const auto& bands = AmateurBands();
    REQUIRE(bands.size() == 12);
    for (const auto& b : bands) {
        REQUIRE(b.stopMhz > b.startMhz);
        const int step = SuggestedStepKhz(b.startMhz, b.stopMhz);
        REQUIRE(static_cast<int>(std::round((b.stopMhz - b.startMhz) * 1000.0 / step)) + 1 <= 100);
    }
    REQUIRE(SuggestedStepKhz(7.0, 7.3) == 5);
    REQUIRE(SuggestedStepKhz(28.0, 29.7) == 20);
}

TEST_CASE("A quick sweep fills in either side of the dip only", "[antenna]") {
    const auto fine = QuickFineFrequencies(7.0, 7.2, 0.020, 0.005, 7.100);
    REQUIRE(fine.size() == 6);   // 7.085 to 7.115, without 7.100 (measured) and the coarse points 7.080 and 7.120
    REQUIRE_THAT(fine.front(), WithinAbs(7.085, 1e-9));
    REQUIRE_THAT(fine.back(), WithinAbs(7.115, 1e-9));
    REQUIRE(QuickFineFrequencies(7.0, 7.2, 0.020, 0.005, 7.0).size() == 3);   // at the edge: one side only
    REQUIRE(QuickFineFrequencies(7.0, 7.2, 0.005, 0.005, 7.1).empty());
}

TEST_CASE("A sweep range is checked against the band edges", "[antenna]") {
    REQUIRE(InsideOneBand(27.265, 27.265));
    REQUIRE(InsideOneBand(26.5, 27.999));
    REQUIRE(InsideOneBand(18.068, 18.168));
    REQUIRE(InsideOneBand(14.0, 14.35));
    REQUIRE_FALSE(InsideOneBand(13.999, 14.2));
    REQUIRE_FALSE(InsideOneBand(27.5, 28.5));   // two bands with a gap between
    REQUIRE_FALSE(InsideOneBand(12.0, 12.1));
}

TEST_CASE("Sweep CSV round trip skips the header and sorts", "[antenna]") {
    const auto sweep = ParseSweepCsv("Frequency (MHz),SWR\r\n7.100,1.50\n7.000,2.10\nnot,a line\n7.200,0.5\n");
    REQUIRE(sweep.size() == 2);   // 0.5 is not a possible SWR
    REQUIRE_THAT(sweep[0].frequencyMhz, WithinAbs(7.0, 1e-9));
    REQUIRE_THAT(sweep[1].swr, WithinAbs(1.5, 1e-9));
}

TEST_CASE("Rig Expert style CSV files are read whatever the delimiter and unit", "[antenna]") {
    const auto khz = ParseSweepCsv("Frequency(kHz),SWR,Z,R,X\n7000,2.50,60,55,20\n7100,1.20,50,50,1\n7200,1.90,58,52,-18\n");
    REQUIRE(khz.size() == 3);
    REQUIRE_THAT(khz[1].frequencyMhz, WithinAbs(7.1, 1e-9));
    REQUIRE_THAT(khz[1].swr, WithinAbs(1.2, 1e-9));

    const auto semi = ParseSweepCsv("\"Freq, MHz\";\"Z\";\"SWR\"\n14,100;50;1,35\n14,2;48;1,10\n");   // semicolons and decimal commas, SWR third
    REQUIRE(semi.size() == 2);
    REQUIRE_THAT(semi[0].frequencyMhz, WithinAbs(14.1, 1e-9));
    REQUIRE_THAT(semi[0].swr, WithinAbs(1.35, 1e-9));
    REQUIRE_THAT(semi[1].frequencyMhz, WithinAbs(14.2, 1e-9));

    const auto hz = ParseSweepCsv("Frequency,SWR\n7000000,1.5\n7100000,1.3\n");   // no unit stated: guessed from the size
    REQUIRE(hz.size() == 2);
    REQUIRE_THAT(hz[0].frequencyMhz, WithinAbs(7.0, 1e-9));

    const auto tab = ParseSweepCsv("Freq(Hz)\tSWR\n3600000\t1.9\n3700000\t1.4\n");
    REQUIRE(tab.size() == 2);
    REQUIRE_THAT(tab[1].frequencyMhz, WithinAbs(3.7, 1e-9));
}

TEST_CASE("AntScope2 CSV (resistance and reactance only) and Touchstone files give SWR", "[antenna]") {
    // A pure 50 ohm load is 1:1; 100 ohm is 2:1; 50 + j50 is about 2.62:1.
    const auto csv = ParseSweepCsv("#Frequency(MHz);R;X\n7.0;50;0\n7.1;100;0\n7.2;50;50\n");
    REQUIRE(csv.size() == 3);
    REQUIRE_THAT(csv[0].swr, WithinAbs(1.0, 1e-6));
    REQUIRE_THAT(csv[1].swr, WithinAbs(2.0, 1e-6));
    REQUIRE_THAT(csv[2].swr, WithinAbs(2.618, 1e-3));
    REQUIRE_THAT(ParseSweepCsv("Freq(MHz),Rs,Xs\n7.0,75,0\n")[0].swr, WithinAbs(1.5, 1e-6));
    REQUIRE_THAT(ParseSweepCsv("#Frequency(MHz);R;X\n7.0;100;0\n", 100.0)[0].swr, WithinAbs(1.0, 1e-6));   // another system impedance

    const auto s1p = ParseSweepCsv("! Touchstone file generated by AntScope2\n# MHz S RI R 50\n7.0 0.0 0.0\n7.1 0.3333333 0.0\n7.2 0.0 0.5\n");
    REQUIRE(s1p.size() == 3);
    REQUIRE_THAT(s1p[0].swr, WithinAbs(1.0, 1e-6));
    REQUIRE_THAT(s1p[1].swr, WithinAbs(2.0, 1e-4));
    REQUIRE_THAT(s1p[2].swr, WithinAbs(3.0, 1e-6));

    const auto ma = ParseSweepCsv("# kHz S MA R 50\n7000 0.3333333 45\n7100 0.0 0\n");
    REQUIRE(ma.size() == 2);
    REQUIRE_THAT(ma[0].frequencyMhz, WithinAbs(7.0, 1e-9));
    REQUIRE_THAT(ma[0].swr, WithinAbs(2.0, 1e-4));

    const auto z = ParseSweepCsv("# MHz Z RI R 50\n7.0 1.0 0.0\n7.1 2.0 0.0\n");   // normalised impedances
    REQUIRE_THAT(z[0].swr, WithinAbs(1.0, 1e-6));
    REQUIRE_THAT(z[1].swr, WithinAbs(2.0, 1e-6));
    const auto zOhms = ParseSweepCsv("# MHz Z RI R 50\n7.0 50.0 0.0\n7.1 100.0 0.0\n");   // the same in ohms
    REQUIRE_THAT(zOhms[0].swr, WithinAbs(1.0, 1e-6));
    REQUIRE_THAT(zOhms[1].swr, WithinAbs(2.0, 1e-6));
}

TEST_CASE("Other bands: which ones a wire antenna also covers, and what to add for the rest", "[antenna]") {
    using namespace hl2::antenna;
    const auto find = [](const std::vector<OtherBand>& all, const std::string& name) {
        for (const auto& b : all) {
            if (b.band == name) return b;
        }
        return OtherBand{};
    };
    DesignInput in;
    in.frequencyMhz = 7.1;
    in.type = AntennaType::Dipole;
    const auto dipole = OtherBands(in);
    CHECK(find(dipole, "40 m").band.empty());   // the design band itself is not "another"
    CHECK(find(dipole, "15 m").use == BandUse::Close);
    CHECK(find(dipole, "20 m").use == BandUse::Addition);
    CHECK(find(dipole, "11 m").how.find("Fan dipole") != std::string::npos);
    in.type = AntennaType::EndFedHalfWave;
    const auto endFed = OtherBands(in);
    CHECK(find(endFed, "20 m").use == BandUse::Close);
    CHECK(find(endFed, "10 m").use == BandUse::Works);
    CHECK(find(endFed, "80 m").how.find("Loading coil") != std::string::npos);
    CHECK(find(endFed, "160 m").how.find("Loading coil") == std::string::npos);
    in.type = AntennaType::Yagi3;
    for (const auto& b : OtherBands(in)) CHECK(b.use == BandUse::Addition);
}

TEST_CASE("VHF and UHF designs give sensible dimensions", "[antenna]") {
    DesignInput in;
    in.wireDiameterMm = 3.0;
    in.heightM = 8.0;
    in.frequencyMhz = 145.0;
    in.type = AntennaType::Dipole;
    CHECK_THAT(ComputeDesign(in).totalWireM, WithinAbs(0.976, 0.01));   // half wave on 2 m, shortened for thickness
    in.type = AntennaType::JPole;
    const Design jpole = ComputeDesign(in);
    CHECK_THAT(jpole.legM, WithinAbs(1.48, 0.03));
    CHECK_THAT(jpole.dimensions[1].metres, WithinAbs(0.49, 0.02));
    CHECK(jpole.swrAtDesign < 1.05);
    in.frequencyMhz = 433.0;
    in.type = AntennaType::QuarterWaveVertical;
    CHECK_THAT(ComputeDesign(in).legM, WithinAbs(0.162, 0.005));
    in.frequencyMhz = 70.2;
    in.type = AntennaType::Yagi3;
    const Design yagi = ComputeDesign(in);
    CHECK(yagi.dimensions[0].metres > yagi.dimensions[1].metres);
    CHECK(yagi.dimensions[1].metres > yagi.dimensions[2].metres);
}

TEST_CASE("Thickness changes nothing on HF", "[antenna]") {
    DesignInput in;
    in.frequencyMhz = 50.2;
    in.wireDiameterMm = 25.0;
    CHECK_THAT(ComputeDesign(in).totalWireM, WithinAbs(299.792458 / 50.2 / 2.0 * 0.95, 1e-9));
}

TEST_CASE("Other bands for VHF designs are the VHF and UHF ones", "[antenna]") {
    DesignInput in;
    in.frequencyMhz = 145.0;
    in.type = AntennaType::JPole;
    bool seventy = false;
    for (const auto& b : OtherBands(in)) {
        CHECK(b.band != "40 m");
        if (b.band == "70 cm") seventy = b.use != BandUse::Addition;
    }
    CHECK(seventy);
    in.frequencyMhz = 7.1;
    in.type = AntennaType::Dipole;
    for (const auto& b : OtherBands(in)) CHECK(b.band != "2 m");
}

TEST_CASE("Trim advice at VHF is in millimetres", "[antenna]") {
    DesignInput in;
    in.frequencyMhz = 145.0;
    CHECK(TrimAdvice(in, 141.0).find(" mm ") != std::string::npos);
}

TEST_CASE("J-pole trim advice scales both elements", "[antenna]") {
    DesignInput in;
    in.type = AntennaType::JPole;
    in.frequencyMhz = 145.0;
    const std::string advice = TrimAdvice(in, 141.0);
    CHECK(advice.find("stub") != std::string::npos);
    CHECK(advice.find("each end") == std::string::npos);
}

TEST_CASE("The vertical VHF designs give sensible dimensions", "[antenna]") {
    DesignInput in;
    in.frequencyMhz = 145.0;
    in.wireDiameterMm = 3.0;
    in.type = AntennaType::VerticalDipole;
    CHECK_THAT(ComputeDesign(in).totalWireM, WithinAbs(0.976, 0.01));
    in.type = AntennaType::GroundPlane;
    const Design plane = ComputeDesign(in);
    CHECK_THAT(plane.legM, WithinAbs(0.485, 0.01));
    CHECK(plane.dimensions[0].metres > plane.legM);
    CHECK(plane.swrAtDesign < 1.05);
    in.type = AntennaType::FiveEighthWave;
    const Design five = ComputeDesign(in);
    CHECK_THAT(five.legM, WithinAbs(1.22, 0.02));
    CHECK(five.notes.find("0.19 uH") != std::string::npos);
    in.type = AntennaType::SlimJim;
    const Design slim = ComputeDesign(in);
    CHECK_THAT(slim.legM, WithinAbs(1.48, 0.03));
    CHECK(TrimAdvice(in, 141.0).find("loop") != std::string::npos);
    CHECK_FALSE(IsBeam(AntennaType::SlimJim));
}
