#include "hl2/translate/sherpa_recognizer.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <mutex>

#include "hl2/translate/whisper_recognizer.hpp"

#ifdef HL2_HAVE_SHERPA
#include <sherpa-onnx/c-api/c-api.h>
#endif

namespace hl2::translate {

#ifdef HL2_HAVE_SHERPA

namespace {

bool IsCanaryLanguage(const std::string& code) { return code == "en" || code == "es" || code == "de" || code == "fr"; }

/// NVIDIA Parakeet (transducer) or Canary through sherpa-onnx. Parakeet needs no language; Canary is told the spoken language
/// when the recogniser is created, so it is rebuilt when the language changes (the model files load in about a second).
class SherpaRecognizer final : public ISpeechRecognizer {
public:
    SherpaRecognizer(const WhisperModelInfo& model, std::string folder, int threads)
        : _canary(model.engine == SpeechEngine::NemoCanary),
          _englishOnly(std::string_view(model.id) == "parakeet-v2-int8"),
          _folder(std::move(folder)), _threads(std::max(threads, 0)) {}

    ~SherpaRecognizer() override { Destroy(); }

    bool Load(const std::string& srcLang, const std::string& tgtLang, std::string& error) {
        Destroy();
        const std::string encoder = _folder + "/encoder.int8.onnx";
        const std::string decoder = _folder + "/decoder.int8.onnx";
        const std::string joiner = _folder + "/joiner.int8.onnx";
        const std::string tokens = _folder + "/tokens.txt";

        SherpaOnnxOfflineRecognizerConfig config;
        std::memset(&config, 0, sizeof(config));
        config.feat_config.sample_rate = 16000;
        config.feat_config.feature_dim = 80;
        config.model_config.tokens = tokens.c_str();
        config.model_config.num_threads = _threads > 0 ? _threads : 4;
        config.model_config.provider = "cpu";
        config.decoding_method = "greedy_search";
        if (_canary) {
            config.model_config.canary.encoder = encoder.c_str();
            config.model_config.canary.decoder = decoder.c_str();
            config.model_config.canary.src_lang = srcLang.c_str();
            config.model_config.canary.tgt_lang = tgtLang.c_str();
            config.model_config.canary.use_pnc = 1;
        } else {
            config.model_config.transducer.encoder = encoder.c_str();
            config.model_config.transducer.decoder = decoder.c_str();
            config.model_config.transducer.joiner = joiner.c_str();
            config.model_config.model_type = "nemo_transducer";
        }
        _recognizer = SherpaOnnxCreateOfflineRecognizer(&config);
        if (!_recognizer) {
            error = "The speech model could not be loaded (the files may be damaged - download it again).";
            return false;
        }
        _src = srcLang;
        _tgt = tgtLang;
        return true;
    }

    std::optional<RecognitionResult> Recognize(std::span<const float> pcm16k, TranscribeTask task,
                                               std::string_view languageHint) override {
        std::lock_guard lock(_mutex);
        if (pcm16k.empty()) return RecognitionResult{};   // nothing to recognise (the Whisper recogniser does the same); never hand the engine a null buffer
        RecognitionResult out;
        std::string language(languageHint);
        if (language == "auto") language.clear();

        if (_canary) {
            // Canary cannot detect the language: use the one chosen, English when none is.
            if (language.empty()) language = "en";
            if (!IsCanaryLanguage(language)) {
                out.language = language;
                out.languageNote = "Canary speaks only English, Spanish, German and French";
                return out; // nothing recognised: the caption is simply skipped
            }
            const std::string target = task == TranscribeTask::TranslateToEnglish ? "en" : language;
            if (!_recognizer || _src != language || _tgt != target) {
                // A load that failed is not tried again for a while (damaged files stay damaged; each retry would stall every utterance).
                // A different language or task is a different load, so it is tried at once.
                const auto now = std::chrono::steady_clock::now();
                if (_failedSrc == language && _failedTgt == target && now - _failedAt < kRetryAfterFailure) return std::nullopt;
                std::string error;
                if (!Load(language, target, error)) {
                    _failedSrc = language;
                    _failedTgt = target;
                    _failedAt = now;
                    return std::nullopt;
                }
                _failedSrc.clear();
                _failedTgt.clear();
            }
        } else if (!_recognizer) {
            return std::nullopt;
        }

        const SherpaOnnxOfflineStream* stream = SherpaOnnxCreateOfflineStream(_recognizer);
        if (!stream) return std::nullopt;
        SherpaOnnxAcceptWaveformOffline(stream, 16000, pcm16k.data(), static_cast<int32_t>(pcm16k.size()));
        SherpaOnnxDecodeOfflineStream(_recognizer, stream);
        const SherpaOnnxOfflineRecognizerResult* result = SherpaOnnxGetOfflineStreamResult(stream);
        if (result) {
            if (result->text) out.text = result->text;
            if (result->lang && result->lang[0]) out.language = result->lang;
            SherpaOnnxDestroyOfflineRecognizerResult(result);
        }
        SherpaOnnxDestroyOfflineStream(stream);
        // These models report no confidence; report the language that was given (empty when it was left on automatic).
        if (out.language.empty()) out.language = _canary ? language : std::string(languageHint == "auto" ? "" : languageHint);
        // Parakeet v2 only ever hears English, so on automatic the language is known (the translation step then knows nothing needs translating).
        // Parakeet v3 hears 25 languages but does not say which: say so rather than leaving the second translation step with nothing to go on.
        if (!_canary && out.language.empty()) {
            if (_englishOnly) out.language = "en";
            else if (task == TranscribeTask::TranslateToEnglish) out.languageNote = "Set the spoken language so this model's text can be translated to English";
        }
        const bool translated = _canary && task == TranscribeTask::TranslateToEnglish;
        if (translated) out.language = "en"; // already English: no second translation step
        return out;
    }

private:
    void Destroy() {
        if (_recognizer) SherpaOnnxDestroyOfflineRecognizer(_recognizer);
        _recognizer = nullptr;
    }

    bool _canary;
    bool _englishOnly;   // Parakeet v2
    std::string _folder;
    int _threads;
    std::string _src, _tgt;
    static constexpr std::chrono::seconds kRetryAfterFailure{30};
    std::string _failedSrc, _failedTgt;   // the language pair whose load last failed, and when
    std::chrono::steady_clock::time_point _failedAt{};
    const SherpaOnnxOfflineRecognizer* _recognizer = nullptr;
    std::mutex _mutex;
};

} // namespace

bool SherpaRecognizerAvailable() { return true; }

std::shared_ptr<ISpeechRecognizer> LoadSpeechRecognizer(const WhisperModelInfo& model, const std::string& path, int threads,
                                                        std::string& error) {
    if (!IsArchiveModel(model)) return LoadWhisperRecognizer(path, threads, error);
    auto recognizer = std::make_shared<SherpaRecognizer>(model, path, threads);
    if (model.engine == SpeechEngine::NemoCanary) return recognizer; // loaded on the first utterance, when the language is known
    if (!recognizer->Load("", "", error)) return nullptr;
    return recognizer;
}

#else

bool SherpaRecognizerAvailable() { return false; }

std::shared_ptr<ISpeechRecognizer> LoadSpeechRecognizer(const WhisperModelInfo& model, const std::string& path, int threads,
                                                        std::string& error) {
    if (!IsArchiveModel(model)) return LoadWhisperRecognizer(path, threads, error);
    error = "This build of the program does not include the engine for this speech model.";
    return nullptr;
}

#endif

} // namespace hl2::translate
