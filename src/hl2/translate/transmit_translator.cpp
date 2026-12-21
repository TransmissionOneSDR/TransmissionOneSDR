#include "hl2/translate/transmit_translator.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>

#include "hl2/freedv/freedv_resampler.hpp"

namespace hl2::translate {

namespace {
constexpr int kRecognizerRateHz = 16000;
constexpr int kRadioRateHz = 48000;
constexpr double kMinDictationSeconds = 0.4;
constexpr double kMaxDictationSeconds = 30.0;
constexpr double kMaxSpeechSeconds = 40.0;

// Stage timing, 2026-10-03 (user: "is there anyway to reduce the wait on
// translation to transmit" + "it should be using my rtx 3060 for this
// work") - surfaces real per-stage elapsed time in the status text instead
// of leaving the operator to guess where the delay actually is. Model
// LOADING time (first use only) is deliberately excluded - these timers
// start only once a model is already loaded, so they reflect the steady-
// state per-utterance cost an operator would actually want to reduce, not
// a one-time startup cost. A real investigation this same session confirmed
// the GPU (Vulkan) path is correctly available and bundled for speech
// recognition and translation - Kokoro voice synthesis is CPU-only
// regardless (the vendored sherpa-onnx build has no GPU execution
// provider) - so synthesis is the one stage timing here can't speed up via
// GPU, only via a smaller/compressed voice model.
std::string FormatSeconds(std::chrono::steady_clock::time_point start) {
    const double seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1fs", seconds);
    return buf;
}
} // namespace

TransmitTranslator::TransmitTranslator(RecognizerFactory recognizer, TranslatorFactory translator,
                                       SynthesizerFactory synthesizer, Callbacks callbacks)
    : _recognizerFactory(std::move(recognizer)),
      _translatorFactory(std::move(translator)),
      _synthesizerFactory(std::move(synthesizer)),
      _callbacks(std::move(callbacks)) {
    _worker = std::thread([this] { WorkerLoop(); });
}

TransmitTranslator::~TransmitTranslator() {
    _stop.store(true);
    _cv.notify_all();
    if (_worker.joinable()) _worker.join();
}

void TransmitTranslator::SetTarget(const std::string& languageCode, int voiceId, float speed) {
    std::lock_guard lock(_mutex);
    _language = languageCode;
    _voice = voiceId;
    _speed = speed;
}

void TransmitTranslator::Translate(std::vector<float> microphone48k) {
    std::lock_guard lock(_mutex);
    _jobs.push_back(Job{Job::Kind::Translate, std::move(microphone48k), {}, _generation.load()});
    _cv.notify_one();
}

void TransmitTranslator::Speak(std::string text) {
    std::lock_guard lock(_mutex);
    _jobs.push_back(Job{Job::Kind::Speak, {}, std::move(text), _generation.load()});
    _cv.notify_one();
}

void TransmitTranslator::CancelPending() {
    std::lock_guard lock(_mutex);
    _generation.fetch_add(1); // anything queued or running under an older generation is discarded
    _jobs.clear();
}

void TransmitTranslator::WorkerLoop() {
    while (!_stop.load()) {
        Job job;
        {
            std::unique_lock lock(_mutex);
            _cv.wait(lock, [this] { return _stop.load() || !_jobs.empty(); });
            if (_stop.load()) break;
            job = std::move(_jobs.front());
            _jobs.pop_front();
        }
        _busy.store(true);
        try {
            if (job.kind == Job::Kind::Translate) DoTranslate(job);
            else DoSpeak(job);
        } catch (const std::exception& e) {
            Status(std::string("Something went wrong: ") + e.what(), true);
        } catch (...) {
            Status("Something went wrong.", true);
        }
        _busy.store(false);
    }
}

void TransmitTranslator::DoTranslate(Job& job) {
    std::string language;
    {
        std::lock_guard lock(_mutex);
        language = _language;
    }
    const double seconds = static_cast<double>(job.audio.size()) / kRadioRateHz;
    if (seconds < kMinDictationSeconds) {
        Status("That was too short - hold the button while you speak.", true);
        return;
    }
    if (seconds > kMaxDictationSeconds) job.audio.resize(static_cast<std::size_t>(kMaxDictationSeconds * kRadioRateHz));

    if (!_recognizer) {
        Status("Loading the speech recogniser...");
        std::string error;
        _recognizer = _recognizerFactory ? _recognizerFactory(error) : nullptr;
        if (!_recognizer) {
            Status(error.empty() ? "The speech recogniser could not be loaded." : error, true);
            return;
        }
    }
    if (!_translator) {
        Status("Loading the translation model...");
        std::string error;
        _translator = _translatorFactory ? _translatorFactory(error) : nullptr;
        if (!_translator) {
            Status(error.empty() ? "The translation model could not be loaded." : error, true);
            return;
        }
        // The first translation on a graphics card spends a while preparing it; do that now rather than on the first real sentence.
        (void)_translator->Translate("Hello.", "en", language);
    }
    if (job.generation != _generation.load()) return;

    Status("Recognising what you said...");
    const auto recognizeStart = std::chrono::steady_clock::now();
    std::vector<float> audio16;
    {
        hl2::freedv::Resampler resampler(kRadioRateHz, kRecognizerRateHz);
        resampler.Process(job.audio, audio16);
    }
    const auto heard = _recognizer->Recognize(audio16, TranscribeTask::Transcribe, "en");
    const std::string recognizeTime = FormatSeconds(recognizeStart);
    if (!heard) {
        Status("The speech could not be recognised.", true);
        return;
    }
    const std::string source = CleanCaptionText(heard->text);
    if (IsLikelyHallucination(source)) {
        Status("Nothing was heard - check the microphone level and try again.", true);
        return;
    }
    if (job.generation != _generation.load()) return;

    Status("Recognised in " + recognizeTime + ". Translating...");
    const auto translateStart = std::chrono::steady_clock::now();
    const auto translated = _translator->Translate(source, "en", language);
    const std::string translateTime = FormatSeconds(translateStart);
    if (!translated || translated->empty()) {
        Status("The translation failed.", true);
        return;
    }
    if (job.generation != _generation.load()) return;
    if (_callbacks.onTranslated) _callbacks.onTranslated(source, *translated);
    Status("Check the translation, then transmit it. (Heard in " + recognizeTime + ", translated in " + translateTime + ".)");
}

void TransmitTranslator::DoSpeak(Job& job) {
    std::string language;
    int voice;
    float speed;
    {
        std::lock_guard lock(_mutex);
        language = _language;
        voice = _voice;
        speed = _speed;
    }
    const std::string text = CleanCaptionText(job.text);
    if (text.empty()) {
        Status("There is nothing to say.", true);
        return;
    }
    if (!_synthesizer || _synthesizerLanguage != language) {
        Status("Loading the voice...");
        _synthesizer.reset();
        std::string error;
        _synthesizer = _synthesizerFactory ? _synthesizerFactory(language, error) : nullptr;
        if (!_synthesizer) {
            Status(error.empty() ? "The voice could not be loaded." : error, true);
            return;
        }
        _synthesizerLanguage = language;
    }
    if (job.generation != _generation.load()) return;

    Status("Preparing the voice...");
    const auto synthesizeStart = std::chrono::steady_clock::now();
    const auto audio = _synthesizer->Synthesize(text, voice, speed);
    const std::string synthesizeTime = FormatSeconds(synthesizeStart);
    if (!audio || audio->samples.empty() || audio->sampleRateHz <= 0) {
        Status("The voice could not speak that.", true);
        return;
    }
    if (job.generation != _generation.load()) return;

    std::vector<float> out;
    if (audio->sampleRateHz == kRadioRateHz) {
        out = audio->samples;
    } else {
        hl2::freedv::Resampler resampler(audio->sampleRateHz, kRadioRateHz);
        resampler.Process(audio->samples, out);
    }
    if (static_cast<double>(out.size()) / kRadioRateHz > kMaxSpeechSeconds) {
        Status("That is too long to send in one transmission - shorten what you say.", true);
        return;
    }
    // Peak-normalise so the level does not depend on the voice; the caller applies the transmitter's own level compensation.
    float peak = 0.0f;
    for (float s : out) peak = std::max(peak, std::abs(s));
    if (peak > 1e-4f) {
        const float scale = 0.9f / peak;
        for (float& s : out) s *= scale;
    }
    Status("Voice ready in " + synthesizeTime + " - transmitting...");
    if (_callbacks.onSpeech) _callbacks.onSpeech(std::move(out));
}

} // namespace hl2::translate
