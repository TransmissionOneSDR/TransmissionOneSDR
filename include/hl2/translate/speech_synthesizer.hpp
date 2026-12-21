#pragma once

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hl2::translate {

struct SynthAudio {
    std::vector<float> samples;   ///< Mono, -1..1.
    int sampleRateHz = 0;
};

/// Turns text into speech. Slow (a fraction of real time on the CPU), so callers use a worker thread.
class ISpeechSynthesizer {
public:
    virtual ~ISpeechSynthesizer() = default;

    /// `textUtf8`: what to say. `voiceId`: the voice's speaker number in the loaded model. `speed`: 1.0 is normal.
    [[nodiscard]] virtual std::optional<SynthAudio> Synthesize(std::string_view textUtf8, int voiceId, float speed) = 0;
};

/// True when this build contains the speech engine (sherpa-onnx with the Kokoro voices).
[[nodiscard]] bool SpeechSynthesisAvailable();

/// Loads a Kokoro voice model that was unpacked into `modelFolder` (containing e.g. model.onnx, voices.bin, tokens.txt,
/// espeak-ng-data/). `language` is the ISO 639-1 code of the language it will speak (a Kokoro voice for another language needs
/// that language's pronunciation rules loaded). Returns nullptr with `error` filled in on failure. May take a few seconds.
[[nodiscard]] std::shared_ptr<ISpeechSynthesizer> LoadKokoroSynthesizer(const std::string& modelFolder,
                                                                        const std::string& modelFileName, int threads,
                                                                        std::string& error,
                                                                        std::string_view language = "en");

} // namespace hl2::translate
