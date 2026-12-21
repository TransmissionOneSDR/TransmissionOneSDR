#include "hl2/audio/tx_plate_reverb.hpp"

#include <algorithm>
#include <cmath>

namespace hl2::audio {

namespace {
// Comb delay times, ms - this implementation's own choice (deliberately
// non-integer-ratio spacing so the 4 combs' periodicities don't reinforce
// each other, avoiding an obvious "ringing" comb-filter artifact). Kept
// short (under 30ms) per this class's own "air, not a hall" design intent.
constexpr std::array<double, TxPlateReverb::kCombCount> kCombMs = {23.1, 27.7, 19.3, 15.9};
// Allpass diffuser times, ms - short, standard "smear without obvious
// echo" range for a diffuser stage.
constexpr std::array<double, TxPlateReverb::kAllpassCount> kAllpassMs = {6.1, 3.7};
constexpr float kAllpassG = 0.5f; // standard allpass feedback/feedforward coefficient
} // namespace

TxPlateReverb::TxPlateReverb(double sampleRate) : _sampleRate(sampleRate) {
    for (size_t i = 0; i < _combs.size(); i++) {
        size_t len = static_cast<size_t>(sampleRate * kCombMs[i] / 1000.0);
        _combs[i].buffer.assign(std::max<size_t>(len, 1), 0.0f);
    }
    for (size_t i = 0; i < _allpasses.size(); i++) {
        size_t len = static_cast<size_t>(sampleRate * kAllpassMs[i] / 1000.0);
        _allpasses[i].buffer.assign(std::max<size_t>(len, 1), 0.0f);
    }
    // The delay line is sized once for the longest predelay and never touched again (see SetPredelayMs).
    _predelayBuffer.assign(std::max<size_t>(static_cast<size_t>(sampleRate * kMaxPredelayMs / 1000.0), 2), 0.0f);
    SetPredelayMs(5.0);
}

void TxPlateReverb::SetDamping(double damping) {
    _damping.store(static_cast<float>(std::clamp(damping, 0.0, 1.0)), std::memory_order_relaxed);
}

void TxPlateReverb::SetDecay(double decay) {
    _feedback.store(static_cast<float>(std::clamp(decay, 0.0, kMaxFeedback)), std::memory_order_relaxed);
}

void TxPlateReverb::SetMix(double mix) {
    _mix.store(static_cast<float>(std::clamp(mix, 0.0, 1.0)), std::memory_order_relaxed);
}

void TxPlateReverb::SetPredelayMs(double predelayMs) {
    // Only the read distance moves: the buffer is not reallocated or cleared, so this is safe while the TX thread is inside Process() (it used to
    // reassign the vector, which freed the storage under the audio thread whenever any reverb control was touched while transmitting).
    const double clamped = std::clamp(predelayMs, 0.0, kMaxPredelayMs);
    const auto samples = static_cast<size_t>(_sampleRate * clamped / 1000.0);
    _predelaySamples.store(std::min(samples, _predelayBuffer.size()), std::memory_order_relaxed);
}

float TxPlateReverb::ProcessComb(Comb& c, float x, float damping, float feedback) {
    float delayed = c.buffer[c.writePos];
    // One-pole lowpass in the feedback path - real rooms/plates absorb
    // high frequencies fastest, so the tail darkens as it decays.
    c.damped = delayed + damping * (c.damped - delayed);
    c.buffer[c.writePos] = x + feedback * c.damped;
    c.writePos = (c.writePos + 1) % c.buffer.size();
    return delayed;
}

float TxPlateReverb::ProcessAllpass(Allpass& a, float x, float g) {
    float delayed = a.buffer[a.writePos];
    float y = -g * x + delayed;
    a.buffer[a.writePos] = x + g * y;
    a.writePos = (a.writePos + 1) % a.buffer.size();
    return y;
}

void TxPlateReverb::Process(std::span<float> samples) {
    // The GUI thread may change any of these mid-block: read each once so one block is processed with one consistent set.
    const float mix = _mix.load(std::memory_order_relaxed);
    if (mix <= 0.0f) {
        _wetPercent.store(0.0f, std::memory_order_relaxed);
        return; // bypassed - leave the buffer untouched, no predelay/comb state drift while off
    }
    double dryPower = 0.0, wetPower = 0.0;
    const float damping = _damping.load(std::memory_order_relaxed);
    const float feedback = _feedback.load(std::memory_order_relaxed);
    const size_t bufferSize = _predelayBuffer.size();
    const size_t delay = std::clamp<size_t>(_predelaySamples.load(std::memory_order_relaxed), 1, bufferSize);   // at least one sample, as before

    for (auto& s : samples) {
        float dry = s;

        // Predelay - a short initial gap before the reverb tail starts,
        // matching how a real reflection takes a moment to arrive.
        float predelayed = _predelayBuffer[(_predelayWritePos + bufferSize - delay) % bufferSize];
        _predelayBuffer[_predelayWritePos] = dry;
        _predelayWritePos = (_predelayWritePos + 1) % bufferSize;

        float wet = 0.0f;
        for (auto& comb : _combs) wet += ProcessComb(comb, predelayed, damping, feedback);
        wet /= static_cast<float>(kCombCount);
        for (size_t i = 0; i < _allpasses.size(); i++) wet = ProcessAllpass(_allpasses[i], wet, kAllpassG);

        const float drySide = dry * (1.0f - mix), wetSide = wet * mix;
        dryPower += static_cast<double>(drySide) * drySide;
        wetPower += static_cast<double>(wetSide) * wetSide;
        s = drySide + wetSide;
    }
    const double dryLevel = std::sqrt(dryPower), wetLevel = std::sqrt(wetPower);
    _wetPercent.store(dryLevel + wetLevel > 1e-6 ? static_cast<float>(100.0 * wetLevel / (dryLevel + wetLevel)) : 0.0f, std::memory_order_relaxed);
}

} // namespace hl2::audio
