#include "hl2/translate/speech_synthesizer.hpp"

#include <algorithm>
#include <cstring>
#include <mutex>
#include <thread>

#ifdef HL2_HAVE_SHERPA
#include <sherpa-onnx/c-api/c-api.h>
#endif

namespace hl2::translate {

#ifdef HL2_HAVE_SHERPA

namespace {

class KokoroSynthesizer final : public ISpeechSynthesizer {
public:
    explicit KokoroSynthesizer(const SherpaOnnxOfflineTts* tts) : _tts(tts) {}
    ~KokoroSynthesizer() override {
        if (_tts) SherpaOnnxDestroyOfflineTts(_tts);
    }

    std::optional<SynthAudio> Synthesize(std::string_view textUtf8, int voiceId, float speed) override {
        if (textUtf8.empty()) return SynthAudio{};
        const std::string text(textUtf8);
        std::lock_guard lock(_mutex);

        SherpaOnnxGenerationConfig config;
        std::memset(&config, 0, sizeof(config));
        config.sid = voiceId;
        config.speed = std::clamp(speed, 0.5f, 2.0f);
        config.silence_scale = 0.2f;

        const SherpaOnnxGeneratedAudio* audio = SherpaOnnxOfflineTtsGenerateWithConfig(_tts, text.c_str(), &config, nullptr, nullptr);
        if (!audio) return std::nullopt;
        SynthAudio out;
        out.sampleRateHz = audio->sample_rate;
        if (audio->samples && audio->n > 0) out.samples.assign(audio->samples, audio->samples + audio->n);   // a null buffer or a negative count must not be dereferenced
        SherpaOnnxDestroyOfflineTtsGeneratedAudio(audio);
        return out;
    }

private:
    const SherpaOnnxOfflineTts* _tts;
    std::mutex _mutex;
};

} // namespace

bool SpeechSynthesisAvailable() { return true; }

std::shared_ptr<ISpeechSynthesizer> LoadKokoroSynthesizer(const std::string& modelFolder, const std::string& modelFileName,
                                                          int threads, std::string& error, std::string_view language) {
    auto join = [&](const char* name) { return modelFolder + "/" + name; };
    const std::string model = join(modelFileName.c_str());
    const std::string voices = join("voices.bin");
    const std::string tokens = join("tokens.txt");
    const std::string dataDir = join("espeak-ng-data");
    // English and Chinese use pronunciation lexicons; the other languages are spoken through espeak-ng rules only (an English
    // lexicon would make them pronounce shared words the English way).
    std::string lexicon;
    std::string espeakLang = "en-us";
    std::string dictDir;
    std::string ruleFsts;
    if (language == "en") {
        lexicon = join("lexicon-us-en.txt") + "," + join("lexicon-gb-en.txt");
    } else if (language == "zh") {
        lexicon = join("lexicon-us-en.txt") + "," + join("lexicon-zh.txt");
        dictDir = join("dict");
        ruleFsts = join("phone-zh.fst") + "," + join("date-zh.fst") + "," + join("number-zh.fst");
        espeakLang = "en-us";
    } else if (language == "pt") {
        espeakLang = "pt-br";
    } else {
        espeakLang = std::string(language);
    }

    if (threads <= 0) {
        const unsigned hardware = std::thread::hardware_concurrency();
        threads = static_cast<int>(std::clamp<unsigned>(hardware / 2, 2u, 8u));
    }

    SherpaOnnxOfflineTtsConfig config;
    std::memset(&config, 0, sizeof(config));
    config.model.kokoro.model = model.c_str();
    config.model.kokoro.voices = voices.c_str();
    config.model.kokoro.tokens = tokens.c_str();
    config.model.kokoro.data_dir = dataDir.c_str();
    config.model.kokoro.lexicon = lexicon.c_str();
    config.model.kokoro.lang = espeakLang.c_str();
    if (!dictDir.empty()) config.model.kokoro.dict_dir = dictDir.c_str();
    if (!ruleFsts.empty()) config.rule_fsts = ruleFsts.c_str();
    config.model.kokoro.length_scale = 1.0f;
    config.model.num_threads = threads;
    config.model.debug = 0;
    config.model.provider = "cpu";
    config.max_num_sentences = 1;
    config.silence_scale = 0.2f;

    const SherpaOnnxOfflineTts* tts = SherpaOnnxCreateOfflineTts(&config);
    if (!tts) {
        error = "Could not load the voice model in " + modelFolder;
        return nullptr;
    }
    return std::make_shared<KokoroSynthesizer>(tts);
}

#else // !HL2_HAVE_SHERPA

bool SpeechSynthesisAvailable() { return false; }

std::shared_ptr<ISpeechSynthesizer> LoadKokoroSynthesizer(const std::string&, const std::string&, int, std::string& error,
                                                          std::string_view) {
    error = "This build of the program does not include the speech engine.";
    return nullptr;
}

#endif

} // namespace hl2::translate
