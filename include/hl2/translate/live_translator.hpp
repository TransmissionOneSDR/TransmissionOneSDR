#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "hl2/translate/speech_recognizer.hpp"
#include "hl2/translate/text_translator.hpp"
#include "hl2/translate/utterance_segmenter.hpp"

namespace hl2::freedv {
class Resampler;
}

namespace hl2::translate {

/// One finished caption.
struct CaptionEvent {
    std::string text;       ///< UTF-8, already cleaned. In translate mode this is the English text.
    std::string originalText; ///< What was actually said, in the spoken language; empty when it is the same as `text`.
    std::string language;   ///< Detected spoken language (ISO code), possibly empty.
    float confidence = 1.0f;        ///< How sure the recogniser was, 0..1.
    /// True when the recogniser was only moderately sure (of its words or of the language): shown, but flagged, and not spoken aloud.
    bool uncertain = false;
    bool translatedByModel = false; ///< True when a translation model (not the recogniser's own translate mode) made `text`.
    double audioSeconds = 0.0;      ///< Length of the utterance that produced it.
    double processingSeconds = 0.0; ///< How long recognition took.
    std::chrono::system_clock::time_point at{};
};

/// Where the pipeline is, for a status line.
enum class TranslatorState { Stopped, LoadingModel, Listening, Processing, Failed };

/// Live captions for a receiver: takes the demodulated audio, finds spoken utterances, recognises them on a worker
/// thread and reports each as a CaptionEvent.
///
///   RX audio (48 kHz) -> resample to 16 kHz -> UtteranceSegmenter -> [queue] -> recognizer -> CaptionEvent
///
/// PushAudio48k() is meant to be called from the real-time receive thread: it only resamples, measures energy and
/// hands finished utterances to a small bounded queue (the oldest is dropped when recognition cannot keep up), so it
/// never waits on the recogniser. The recogniser is created on the worker thread by the supplied factory, so loading a
/// large model never stalls the caller.
class LiveTranslator {
public:
    using RecognizerFactory = std::function<std::shared_ptr<ISpeechRecognizer>(std::string& errorMessage)>;
    using CaptionCallback = std::function<void(const CaptionEvent&)>;
    using StateCallback = std::function<void(TranslatorState, const std::string& detail)>;
    /// Creates the model that translates recognised text to English; may return nullptr (the recogniser's own, less reliable
    /// translate mode is then used). Called on the worker thread.
    using TextTranslatorFactory = std::function<std::shared_ptr<ITextTranslator>(std::string& errorMessage)>;

    struct Options {
        TranscribeTask task = TranscribeTask::TranslateToEnglish;
        std::string languageHint = "auto";
        int inputRateHz = 48000;
        std::size_t maxQueuedUtterances = 3;
        /// Recognitions the recogniser is less sure than this that the audio is speech in the language (0..1) are dropped.
        float minLanguageProbability = 0.6f;
        /// Recognitions whose words the recogniser believes less than this (0..1) are dropped.
        float minConfidence = 0.33f;   // was 0.45: real but quiet or accented speech (0.41-0.44 in the log) was being thrown away; it now shows marked "?"
        /// Below these the caption is still shown, but flagged as uncertain (and the service does not speak it).
        float certainConfidence = 0.65f;
        float certainLanguageProbability = 0.8f;
        /// Replace amateur-radio terms in the original text before it is translated ("spots" stays DX spots, "adelante" is "go ahead").
        bool radioGlossary = true;
        /// Called (on the worker thread) with one plain-text line for every utterance, saying what was heard and what became of it.
        std::function<void(const std::string&)> onDiagnostic;
        /// Called (on the worker thread) when the translation model has failed repeatedly, just before it is reloaded, so the owner can
        /// drop any cached copy of it.
        std::function<void()> onTranslatorUnhealthy;
        SegmenterParams segmenter{};
    };

    LiveTranslator(RecognizerFactory factory, CaptionCallback onCaption, StateCallback onState, const Options& options,
                   TextTranslatorFactory translatorFactory = {});
    ~LiveTranslator();
    LiveTranslator(const LiveTranslator&) = delete;
    LiveTranslator& operator=(const LiveTranslator&) = delete;

    /// Real-time safe (no waiting on the recogniser). Ignored until the model has loaded.
    void PushAudio48k(std::span<const float> samples);

    void SetTask(TranscribeTask task) { _task.store(static_cast<int>(task)); }
    void SetLanguageHint(const std::string& language);

    [[nodiscard]] TranslatorState State() const { return static_cast<TranslatorState>(_state.load()); }
    [[nodiscard]] std::uint64_t DroppedUtterances() const { return _dropped.load(); }
    [[nodiscard]] std::uint64_t CaptionCount() const { return _captions.load(); }
    /// How long the job being worked on has been running, in seconds; 0 when idle. A watchdog uses it to spot a model that has hung.
    [[nodiscard]] double BusySeconds() const;

private:
    struct Job {
        std::vector<float> pcm;
    };

    void WorkerLoop();
    void SetState(TranslatorState state, const std::string& detail = {});

    RecognizerFactory _factory;
    CaptionCallback _onCaption;
    StateCallback _onState;
    Options _options;
    TextTranslatorFactory _translatorFactory;

    std::atomic<int> _task;
    std::mutex _languageMutex;
    std::string _languageHint;

    // Only touched by the thread that calls PushAudio48k().
    std::unique_ptr<hl2::freedv::Resampler> _resampler;
    UtteranceSegmenter _segmenter;
    std::vector<float> _resampled;
    std::vector<std::vector<float>> _finished;

    std::mutex _queueMutex;
    std::condition_variable _queueCv;
    std::deque<Job> _queue;
    std::atomic<bool> _stop{false};
    std::atomic<bool> _ready{false};
    std::atomic<int> _state{static_cast<int>(TranslatorState::Stopped)};
    std::atomic<std::uint64_t> _dropped{0};
    std::atomic<std::uint64_t> _captions{0};
    std::atomic<long long> _jobStartedMs{0}; // steady-clock milliseconds when the current job began; 0 when idle
    std::thread _worker;
};

} // namespace hl2::translate
