#include "hl2/translate/note_dictator.hpp"

#include <algorithm>
#include <cmath>

#include "hl2/freedv/freedv_resampler.hpp"

namespace hl2::translate {

namespace {
constexpr int kMicRateHz = 48000;
constexpr int kRecognizerRateHz = 16000;
constexpr double kMinSeconds = 0.4;
constexpr float kMinLanguageProbability = 0.5f;
constexpr float kMinConfidence = 0.4f;
// A spoken command is one to three words, so the recogniser is less sure of the language and of its words.
constexpr double kMinCommandSeconds = 0.3;
constexpr float kMinCommandLanguageProbability = 0.25f;
constexpr float kMinCommandConfidence = 0.3f;
const char* kCommandPrompt =
    "Radio commands. Tune to seven point one nine five. Forty metres. Upper sideband. Lower sideband. Volume up. Volume fifty. "
    "Noise reduction on. Replay thirty seconds. What is the signal. What is the frequency. Band conditions. Who is on. Help.";
} // namespace

NoteDictator::NoteDictator(RecognizerFactory factory, Callback callback)
    : _factory(std::move(factory)), _callback(std::move(callback)) {
    _worker = std::thread([this] { WorkerLoop(); });
}

NoteDictator::~NoteDictator() {
    _stop.store(true);
    _cv.notify_all();
    if (_worker.joinable()) _worker.join();
}

void NoteDictator::Transcribe(std::vector<float> microphone48k, std::string languageHint, Purpose purpose) {
    {
        std::lock_guard lock(_mutex);
        _pending = Job{std::move(microphone48k), std::move(languageHint), purpose};
        _busy.store(true);
    }
    _cv.notify_one();
}

void NoteDictator::WorkerLoop() {
    while (true) {
        Job job;
        {
            std::unique_lock lock(_mutex);
            _cv.wait(lock, [this] { return _stop.load() || _pending.has_value(); });
            if (_stop.load()) return;
            job = std::move(*_pending);
            _pending.reset();
        }
        Result result;
        try {
            result = Process(job);
        } catch (...) {
            result = Result{false, {}, "The note could not be transcribed."};
            result.purpose = job.purpose;
        }
        result.purpose = job.purpose;
        if (!_stop.load() && _callback) _callback(result);
        std::lock_guard lock(_mutex);
        _busy.store(_pending.has_value());
    }
}

NoteDictator::Result NoteDictator::Process(const Job& job) {
    const double seconds = static_cast<double>(job.audio.size()) / kMicRateHz;
    const bool command = job.purpose == Purpose::Command;
    if (seconds < (command ? kMinCommandSeconds : kMinSeconds)) {
        return {false, {}, "No microphone audio was received. Check that the radio is connected and the microphone is on."};
    }
    // Silence (a muted microphone) is reported as such rather than sent to the recogniser, which would invent words.
    float peak = 0.0f;
    for (float s : job.audio) peak = std::max(peak, std::abs(s));
    if (peak < 0.002f) return {false, {}, "The microphone level was silent. Check the microphone."};

    if (!_recognizer) {
        std::string error;
        try {
            _recognizer = _factory ? _factory(error) : nullptr;
        } catch (const std::exception& e) {
            error = e.what();
        }
        if (!_recognizer) return {false, {}, error.empty() ? "The speech model could not be loaded." : error};
    }
    _recognizer->SetInitialPrompt(command ? std::string(kCommandPrompt) : std::string());

    hl2::freedv::Resampler resampler(kMicRateHz, kRecognizerRateHz);
    std::vector<float> pcm16k;
    resampler.Process(job.audio, pcm16k);

    const auto recognised = _recognizer->Recognize(pcm16k, TranscribeTask::Transcribe, job.language);
    if (!recognised) return {false, {}, "The speech model failed on this note."};

    std::string text = TrimRepetition(CleanCaptionText(recognised->text));
    if (text.empty() || IsLikelyHallucination(text)) return {false, {}, "Nothing clear was heard."};
    const float minLanguage = command ? kMinCommandLanguageProbability : kMinLanguageProbability;
    const float minConfidence = command ? kMinCommandConfidence : kMinConfidence;
    if (recognised->languageProbability < minLanguage || recognised->confidence < minConfidence ||
        LooksInvented(text, seconds, recognised->confidence)) {
        return {false, {}, "It was not clear enough to write down. Speak closer to the microphone and try again."};
    }
    return {true, text, "Note added."};
}

} // namespace hl2::translate
