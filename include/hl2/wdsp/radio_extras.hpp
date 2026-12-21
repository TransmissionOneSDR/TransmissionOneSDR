#pragma once

#include <array>
#include <span>
#include <vector>

// WDSP's diversity mixer and EER splitter, for radios that have the hardware (2026-12-08). NOTHING IN THE APP USES THESE YET: the
// Hermes-Lite 2 has neither, and the radio side (a second coherent receiver; an envelope output) is still to be written.
namespace hl2::wdsp {

/// Adds two (or more) receivers' IQ, each turned and scaled first, so that a wanted signal adds up or an unwanted one cancels.
class DiversityMixer {
public:
    static constexpr int kMaxBlock = 2048;   // complex samples, WDSP's own buffer size

    DiversityMixer(int id, int receivers);
    ~DiversityMixer();
    DiversityMixer(const DiversityMixer&) = delete;
    DiversityMixer& operator=(const DiversityMixer&) = delete;

    /// How much of one receiver goes into the sum: size (1 = as it is) and phase.
    void SetRotation(int receiver, double gain, double phaseDegrees);

    /// `inputs`: one interleaved IQ block per receiver, all the same length. Returns the mixed interleaved IQ.
    [[nodiscard]] std::vector<double> Process(std::span<const std::vector<double>> inputs);

private:
    int _id;
    int _receivers;
    std::array<double, 4> _i{1.0, 1.0, 1.0, 1.0};
    std::array<double, 4> _q{0.0, 0.0, 0.0, 0.0};
};

/// Envelope elimination and restoration: splits transmit IQ into a constant-size phase signal and an unchanged copy, from whose
/// size the radio side takes the envelope.
class EerSplitter {
public:
    static constexpr int kMaxBlock = 2048;

    struct Result {
        std::vector<float> phaseI, phaseQ, modulationI, modulationQ;
    };

    EerSplitter(int id, int sampleRate);
    ~EerSplitter();
    EerSplitter(const EerSplitter&) = delete;
    EerSplitter& operator=(const EerSplitter&) = delete;

    [[nodiscard]] Result Process(std::span<const float> i, std::span<const float> q);

private:
    int _id;
};

}  // namespace hl2::wdsp
