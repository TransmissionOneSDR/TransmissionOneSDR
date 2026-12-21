#include "voice_finishing_preview.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>

#include "hl2/audio/biquad.hpp"
#include "hl2/audio/tx_finishing_chain.hpp"

namespace hl2::gui {

std::vector<float> RenderWithFinishing(const std::vector<float>& input, int sampleRate, const VoiceFinishingSettings& s) {
    std::vector<float> out = input;
    const bool anything = s.deEsser || s.reverb || s.popFilter || s.exciter;
    if (!anything || out.empty() || sampleRate <= 0) return out;
    if (s.reverb) out.insert(out.end(), static_cast<size_t>(sampleRate) * 3 / 2, 0.0f);   // 1.5 s for the reverb tail
    hl2::audio::TxFinishingChain chain(static_cast<double>(sampleRate));
    chain.PopFilter().SetThresholdDb(s.popThresholdDb);   // (each stage is set up before its switch, as the live chain does)
    chain.PopFilter().SetDepth(s.popDepth);
    chain.SetPopFilterEnabled(s.popFilter);
    chain.DeEsser().SetCenterFreqHz(s.deEsserFreqHz);
    chain.DeEsser().SetThresholdDb(s.deEsserThresholdDb);
    chain.DeEsser().SetRatio(s.deEsserRatio);
    chain.SetDeEsserEnabled(s.deEsser);
    chain.Exciter().SetFreqHz(s.exciterFreqHz);
    chain.Exciter().SetDrive(s.exciterDrive);
    chain.Exciter().SetMix(s.exciterMix);
    chain.SetExciterEnabled(s.exciter);
    chain.Reverb().SetDamping(s.reverbDamping);
    chain.Reverb().SetDecay(s.reverbDecay);
    chain.Reverb().SetMix(s.reverbMix);
    chain.Reverb().SetPredelayMs(s.reverbPredelayMs);
    chain.SetReverbEnabled(s.reverb);
    constexpr size_t kChunk = 64;   // the live chain's own buffer size
    for (size_t at = 0; at < out.size(); at += kChunk) chain.Process(std::span<float>(out.data() + at, std::min(kChunk, out.size() - at)));
    return out;
}

std::vector<float> AsHeardOnTheAir(const std::vector<float>& input, int sampleRate, double lowHz, double highHz, double noiseBelowVoiceDb) {
    std::vector<float> out = input;
    if (out.empty() || sampleRate <= 0) return out;
    double sum = 0.0;
    for (const float x : out) sum += static_cast<double>(x) * x;
    const double voiceRms = std::sqrt(sum / static_cast<double>(out.size()));
    const double noiseRms = voiceRms * std::pow(10.0, -noiseBelowVoiceDb / 20.0);
    uint32_t state = 0x1234567u;   // a fixed seed: the same noise at every playback
    for (float& x : out) {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        const double white = (static_cast<double>(state) / 4294967295.0 * 2.0 - 1.0) * 1.7320508;   // uniform, unit variance
        x += static_cast<float>(white * noiseRms);
    }
    const double rate = static_cast<double>(sampleRate);
    hl2::audio::Biquad hp1, hp2, lp1, lp2;   // the passband: two cascaded 2nd-order Butterworth sections at each edge
    hp1.SetCoeffs(hl2::audio::MakeHighpassButterworth2(rate, std::clamp(lowHz, 20.0, rate / 3.0)));
    hp2.SetCoeffs(hl2::audio::MakeHighpassButterworth2(rate, std::clamp(lowHz, 20.0, rate / 3.0)));
    lp1.SetCoeffs(hl2::audio::MakeLowpassButterworth2(rate, std::clamp(highHz, 300.0, rate / 2.5)));
    lp2.SetCoeffs(hl2::audio::MakeLowpassButterworth2(rate, std::clamp(highHz, 300.0, rate / 2.5)));
    for (float& x : out) x = lp2.ProcessSample(lp1.ProcessSample(hp2.ProcessSample(hp1.ProcessSample(x))));
    return out;
}

}  // namespace hl2::gui
