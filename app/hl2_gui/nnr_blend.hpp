#pragma once

#include <cstddef>
#include <vector>

namespace hl2::gui {

// RNNoise has no strength of its own, so a milder setting mixes the unfiltered sound back in. That sound has to be held back
// by exactly as long as the filter takes, or the two comb against each other.
class NnrBlend {
public:
    static constexpr std::size_t kDelay = 1440;   // 48 kHz samples, measured: the frame StreamDenoiser holds, and two of RNNoise's own

    /// `dry` is what went into the filter and `wet` what came out, the same length. `mix` is the filtered share, 0 to 1.
    void Apply(const std::vector<float>& dry, std::vector<float>& wet, float mix) {
        if (_held.empty()) _held.assign(kDelay, 0.0f);
        _held.insert(_held.end(), dry.begin(), dry.end());
        for (std::size_t i = 0; i < wet.size() && i < _held.size(); ++i) wet[i] = mix * wet[i] + (1.0f - mix) * _held[i];
        _held.erase(_held.begin(), _held.begin() + static_cast<std::ptrdiff_t>(dry.size()));
    }
    void Reset() { _held.clear(); }

private:
    std::vector<float> _held;
};

} // namespace hl2::gui
