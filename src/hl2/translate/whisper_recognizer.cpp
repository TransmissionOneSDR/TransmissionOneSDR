#include "hl2/translate/whisper_recognizer.hpp"

#include <algorithm>
#include <mutex>
#include <thread>
#include <vector>

#ifdef HL2_HAVE_WHISPER
#include <whisper.h>
#ifndef _WIN32
#include <ggml-backend.h>
#endif
#endif

namespace hl2::translate {

#ifdef HL2_HAVE_WHISPER

namespace {

class WhisperRecognizer final : public ISpeechRecognizer {
public:
    WhisperRecognizer(whisper_context* context, int threads) : _context(context), _threads(threads) {}
    void SetInitialPrompt(const std::string& prompt) override {
        std::lock_guard lock(_mutex);
        _prompt = prompt;
    }
    ~WhisperRecognizer() override {
        if (_context) whisper_free(_context);
    }

    std::optional<RecognitionResult> Recognize(std::span<const float> pcm16k, TranscribeTask task,
                                               std::string_view languageHint) override {
        std::lock_guard lock(_mutex);
        if (pcm16k.empty()) return RecognitionResult{};

        whisper_full_params params = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
        params.n_threads = _threads;
        params.translate = task == TranscribeTask::TranslateToEnglish;
        params.no_context = true;        // each utterance stands alone: no invented continuation from earlier text
        params.single_segment = false;
        params.print_special = false;
        params.print_progress = false;
        params.print_realtime = false;
        params.print_timestamps = false;
        params.suppress_blank = true;
        params.suppress_nst = true;
        params.no_speech_thold = 0.6f;
        params.temperature = 0.0f;
        params.temperature_inc = 0.0f;   // no random re-tries: they are where invented text comes from
        if (!_prompt.empty()) params.initial_prompt = _prompt.c_str();

        // Whisper needs at least one second of audio; pad short utterances with silence at the end.
        std::vector<float> padded;
        std::span<const float> samples = pcm16k;
        constexpr std::size_t kMinSamples = 16000 + 1600;
        if (samples.size() < kMinSamples) {
            padded.assign(pcm16k.begin(), pcm16k.end());
            padded.resize(kMinSamples, 0.0f);
            samples = padded;
        }

        // Ask the recogniser how likely it is that this audio really is speech in the language in question (the one detected,
        // or the one the operator chose). On static it cannot be sure of ANY language (probabilities of 0.3-0.5, against
        // 0.99 for real speech), yet it will still invent words in whatever language it is told to expect.
        std::string language = (languageHint.empty() || languageHint == "auto") ? std::string() : std::string(languageHint);
        float languageProbability = 1.0f;
        std::string languageNote;
        {
            std::vector<float> probabilities(static_cast<std::size_t>(whisper_lang_max_id() + 1), 0.0f);
            if (whisper_pcm_to_mel(_context, samples.data(), static_cast<int>(samples.size()), _threads) != 0) return std::nullopt;
            const int detected = whisper_lang_auto_detect(_context, 0, _threads, probabilities.data());
            if (detected < 0) return std::nullopt;
            if (language.empty()) {
                language = whisper_lang_str(detected);
                languageProbability = probabilities[static_cast<std::size_t>(detected)];
            } else if (const int given = whisper_lang_id(language.c_str()); given >= 0) {
                languageProbability = probabilities[static_cast<std::size_t>(given)];
                const float detectedProbability = probabilities[static_cast<std::size_t>(detected)];
                if (detected != given && PreferDetectedLanguage(languageProbability, detectedProbability)) {
                    languageNote = "asked for " + language + ", audio is " + whisper_lang_str(detected);
                    language = whisper_lang_str(detected);
                    languageProbability = detectedProbability;
                }
            }
        }
        params.language = language.c_str();
        params.detect_language = false;

        if (whisper_full(_context, params, samples.data(), static_cast<int>(samples.size())) != 0) return std::nullopt;

        RecognitionResult result;
        const int segments = whisper_full_n_segments(_context);
        const whisper_token eot = whisper_token_eot(_context);
        double probabilitySum = 0.0;
        int tokenCount = 0;
        for (int i = 0; i < segments; ++i) {
            const char* text = whisper_full_get_segment_text(_context, i);
            if (!text) continue;
            // How sure was the recogniser about this segment's words (text tokens only, not timestamps)?
            double segmentSum = 0.0;
            int segmentTokens = 0;
            const int tokens = whisper_full_n_tokens(_context, i);
            for (int j = 0; j < tokens; ++j) {
                const whisper_token_data data = whisper_full_get_token_data(_context, i, j);
                if (data.id >= eot) continue;
                segmentSum += data.p;
                ++segmentTokens;
            }
            const float average = segmentTokens > 0 ? static_cast<float>(segmentSum / segmentTokens) : 0.0f;
            const float noSpeech = whisper_full_get_segment_no_speech_prob(_context, i);
            result.noSpeechProbability = std::max(result.noSpeechProbability, noSpeech);
            // Drop segments that are probably not speech, or that the recogniser itself barely believes.
            if ((noSpeech > 0.6f && average < 0.6f) || average < 0.30f) continue;
            if (!result.text.empty()) result.text.push_back(' ');
            result.text += text;
            probabilitySum += segmentSum;
            tokenCount += segmentTokens;
        }
        result.confidence = tokenCount > 0 ? static_cast<float>(probabilitySum / tokenCount) : 0.0f;
        result.languageProbability = languageProbability;
        result.languageNote = languageNote;
        const int lang = whisper_full_lang_id(_context);
        if (lang >= 0) {
            if (const char* code = whisper_lang_str(lang)) result.language = code;
        }
        return result;
    }

private:
    whisper_context* _context;
    int _threads;
    std::mutex _mutex;
    std::string _prompt;
};

} // namespace

bool WhisperAvailable() { return true; }

std::shared_ptr<ISpeechRecognizer> LoadWhisperRecognizer(const std::string& modelPath, int threads, std::string& error) {
    whisper_context_params cparams = whisper_context_default_params();
    // Use the graphics card when this build has a GPU backend (Vulkan) and one is present; otherwise, or if the card
    // cannot load the model, fall back to the processor.
#ifndef _WIN32
    static const bool loaded = (ggml_backend_load_all(), true);   // Ubuntu keeps ggml's back ends in separate libraries: once is enough
    (void)loaded;
#endif
    cparams.use_gpu = true;
    whisper_context* context = whisper_init_from_file_with_params(modelPath.c_str(), cparams);
    if (!context) {
        cparams.use_gpu = false;
        context = whisper_init_from_file_with_params(modelPath.c_str(), cparams);
    }
    if (!context) {
        error = "Could not load the speech model: " + modelPath;
        return nullptr;
    }
    if (threads <= 0) {
        const unsigned hardware = std::thread::hardware_concurrency();
        threads = static_cast<int>(std::clamp<unsigned>(hardware / 2, 2u, 8u));
    }
    return std::make_shared<WhisperRecognizer>(context, threads);
}

#else // !HL2_HAVE_WHISPER

bool WhisperAvailable() { return false; }

std::shared_ptr<ISpeechRecognizer> LoadWhisperRecognizer(const std::string&, int, std::string& error) {
    error = "This build of the program does not include the Whisper speech recogniser.";
    return nullptr;
}

#endif

} // namespace hl2::translate
