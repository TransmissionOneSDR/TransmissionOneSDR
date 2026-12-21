#include "hl2/translate/live_translator.hpp"

#include "hl2/freedv/freedv_resampler.hpp"

#include <algorithm>
#include <cstdio>
#include <utility>

namespace hl2::translate {

namespace {
constexpr int kRecognizerRateHz = 16000;

long long NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count() + 1;
}
}

LiveTranslator::LiveTranslator(RecognizerFactory factory, CaptionCallback onCaption, StateCallback onState,
                               const Options& options, TextTranslatorFactory translatorFactory)
    : _factory(std::move(factory)),
      _onCaption(std::move(onCaption)),
      _onState(std::move(onState)),
      _options(options),
      _translatorFactory(std::move(translatorFactory)),
      _task(static_cast<int>(options.task)),
      _languageHint(options.languageHint),
      _segmenter([&options] {
          SegmenterParams params = options.segmenter;
          params.sampleRateHz = kRecognizerRateHz;
          return params;
      }()) {
    _resampler = std::make_unique<hl2::freedv::Resampler>(_options.inputRateHz, kRecognizerRateHz);
    _worker = std::thread([this] { WorkerLoop(); });
}

LiveTranslator::~LiveTranslator() {
    // Close out any utterance still in progress rather than silently
    // dropping the last few words spoken right before a settings change
    // destroys this instance (TranslationService::Restart() does exactly
    // that mid-session). Safe to touch _segmenter directly here despite it
    // being "only touched by the PushAudio48k thread" elsewhere (see this
    // class's own header remarks): TranslationService::Stop()'s atomic
    // shared_ptr exchange means no NEW PushAudio48k() call can reach this
    // instance once teardown has started, and shared_ptr ref-counting
    // guarantees this destructor itself never runs while an already-in-
    // flight PushAudio48k() call on this instance is still executing -
    // either that call already returned (destructor runs on whichever
    // thread drops the last reference, e.g. the GUI thread inside Stop()),
    // or this destructor IS that last reference being dropped, on the
    // audio thread, sequentially after PushAudio48k's own stack frame has
    // already unwound.
    _finished.clear();
    _segmenter.Flush(_finished);
    if (!_finished.empty()) {
        std::lock_guard lock(_queueMutex);
        for (auto& utterance : _finished) _queue.push_back(Job{std::move(utterance)});
    }
    _stop.store(true);
    _queueCv.notify_all();
    if (_worker.joinable()) _worker.join();
}

double LiveTranslator::BusySeconds() const {
    const long long started = _jobStartedMs.load();
    return started == 0 ? 0.0 : static_cast<double>(NowMs() - started) / 1000.0;
}

void LiveTranslator::SetLanguageHint(const std::string& language) {
    std::lock_guard lock(_languageMutex);
    _languageHint = language;
}

void LiveTranslator::SetState(TranslatorState state, const std::string& detail) {
    _state.store(static_cast<int>(state));
    if (_onState) _onState(state, detail);
}

void LiveTranslator::PushAudio48k(std::span<const float> samples) {
    if (!_ready.load() || _stop.load() || samples.empty()) return;

    _resampled.clear();
    _resampler->Process(samples, _resampled);
    _finished.clear();
    _segmenter.Push(_resampled, _finished);
    if (_finished.empty()) return;

    std::lock_guard lock(_queueMutex);
    for (auto& utterance : _finished) {
        if (_queue.size() >= _options.maxQueuedUtterances) {
            _queue.pop_front(); // recognition is behind: drop the oldest rather than fall further behind
            _dropped.fetch_add(1);
        }
        _queue.push_back(Job{std::move(utterance)});
    }
    _finished.clear();
    _queueCv.notify_one();
}

void LiveTranslator::WorkerLoop() {
    std::shared_ptr<ISpeechRecognizer> recognizer;
    std::shared_ptr<ITextTranslator> textTranslator;

    auto loadRecognizer = [&](std::string& error) {
        try {
            recognizer = _factory ? _factory(error) : nullptr;
        } catch (const std::exception& e) {
            error = e.what();
            recognizer.reset();
        } catch (...) {
            // WorkerLoop is a thread's own entry point, so anything that escapes here calls std::terminate() and crashes the
            // whole app instead of reaching the graceful Failed state.
            error = "An unknown error occurred while loading the speech model.";
            recognizer.reset();
        }
        return recognizer != nullptr;
    };
    auto loadTranslator = [&] {
        textTranslator.reset();
        if (!_translatorFactory) return;
        std::string translatorError;
        try {
            textTranslator = _translatorFactory(translatorError);
        } catch (...) {
            textTranslator.reset();
        }
        if (textTranslator) {
            // The first translation on a graphics card spends a while preparing; do that now, not on the first station.
            try {
                (void)textTranslator->Translate("Hello.", "fr", "en");
            } catch (...) {
            }
        }
    };
    // Waits up to `seconds` for a stop request; true when stopping.
    auto sleepOrStop = [&](int seconds) {
        std::unique_lock lock(_queueMutex);
        return _queueCv.wait_for(lock, std::chrono::seconds(seconds), [this] { return _stop.load(); });
    };

    // A load that fails (the graphics card busy, out of memory for a moment) is retried instead of leaving captions
    // dead until the operator notices and switches them off and on.
    SetState(TranslatorState::LoadingModel, "Loading speech model...");
    for (;;) {
        std::string error;
        if (loadRecognizer(error)) break;
        SetState(TranslatorState::Failed,
                 (error.empty() ? std::string("The speech model could not be loaded.") : error) + " Retrying in 20 seconds.");
        if (sleepOrStop(20)) {
            SetState(TranslatorState::Stopped, "Stopped");
            return;
        }
        SetState(TranslatorState::LoadingModel, "Loading speech model...");
    }
    if (_translatorFactory) {
        SetState(TranslatorState::LoadingModel, "Loading translation model...");
        loadTranslator();
    }
    auto lastTranslatorTry = std::chrono::steady_clock::now();
    int recognizerFailures = 0;
    int translatorFailures = 0;
    _ready.store(true);
    SetState(TranslatorState::Listening,
             textTranslator || !_translatorFactory ? "Listening" : "Listening (translation model not loaded - using the speech model's own translation)");

    // Drains whatever is left in _queue before honoring _stop (checked by
    // queue-emptiness below, not by the loop condition) - the destructor
    // pushes one final flushed utterance right before requesting stop, and
    // it would otherwise be silently abandoned if the worker woke up and
    // saw _stop already set before getting to pop it.
    while (true) {
        Job job;
        {
            std::unique_lock lock(_queueMutex);
            _queueCv.wait(lock, [this] { return _stop.load() || !_queue.empty(); });
            if (_queue.empty()) {
                if (_stop.load()) break;
                continue; // spurious wake: stop not requested and nothing queued yet
            }
            job = std::move(_queue.front());
            _queue.pop_front();
        }

        SetState(TranslatorState::Processing, "Working...");
        _jobStartedMs.store(NowMs());
        // The translation model could not be loaded earlier (or was dropped as unhealthy): try again now and then.
        if (!textTranslator && _translatorFactory && std::chrono::steady_clock::now() - lastTranslatorTry > std::chrono::seconds(60)) {
            lastTranslatorTry = std::chrono::steady_clock::now();
            loadTranslator();
            if (textTranslator && _options.onDiagnostic) { try { _options.onDiagnostic("translation model reloaded"); } catch (...) {} }
        }
        std::string hint;
        {
            std::lock_guard lock(_languageMutex);
            hint = _languageHint;
        }
        const auto started = std::chrono::steady_clock::now();
        std::optional<RecognitionResult> result;
        // With a translation model, always transcribe first (the recogniser is far more reliable at that than at translating)
        // and translate the text afterwards.
        const auto wantedTask = static_cast<TranscribeTask>(_task.load());
        const bool viaModel = wantedTask == TranscribeTask::TranslateToEnglish && textTranslator;
        const TranscribeTask recogniserTask = viaModel ? TranscribeTask::Transcribe : wantedTask;
        try {
            result = recognizer->Recognize(job.pcm, recogniserTask, hint);
        } catch (...) {
            result.reset();
        }

        const double audioSeconds = static_cast<double>(job.pcm.size()) / kRecognizerRateHz;
        if (result) {
            recognizerFailures = 0;
        } else if (++recognizerFailures >= 3) {
            // Three failures in a row: the engine is wedged (a lost graphics device, for instance), not unlucky. Load it afresh.
            recognizerFailures = 0;
            if (_options.onDiagnostic) { try { _options.onDiagnostic("the speech model failed 3 times in a row - reloading it"); } catch (...) {} }
            std::string reloadError;
            if (!loadRecognizer(reloadError) && _options.onDiagnostic) {
                try { _options.onDiagnostic("reloading the speech model failed: " + reloadError); } catch (...) {}
            }
        }
        auto note = [&](const std::string& line) {
            if (!_options.onDiagnostic) return;
            char head[160];
            std::snprintf(head, sizeof head, "%.1fs audio, %.1fs work: ", audioSeconds,
                          std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count());
            try { _options.onDiagnostic(head + line); } catch (...) {}
        };
        auto numbers = [&](const RecognitionResult& r) {
            char buf[160];
            std::snprintf(buf, sizeof buf, "lang=%s (sure %.2f) words-sure=%.2f", r.language.c_str(), r.languageProbability, r.confidence);
            return std::string(buf) + (r.languageNote.empty() ? std::string() : ", " + r.languageNote);
        };

        // This is a thread's own entry point: anything that escapes the processing below (text clean-up, the glossary, the caption callback) would
        // call std::terminate and end the whole program, so one bad utterance is reported and skipped instead.
        try {
        if (!result) {
            note("the speech model failed on this utterance");
        } else {
            std::string text = CleanCaptionText(result->text);
            // A recogniser stuck in a loop still said something real before it got stuck: keep that, drop the loop.
            const std::string trimmed = TrimRepetition(text);
            const bool wasLooping = trimmed != text;
            if (wasLooping) {
                note("repetition loop removed (kept \"" + trimmed + "\")");
                text = trimmed;
            }
            // What is left of a stuck decoder loop, once trimmed, is usually one of its stock phrases ("I don't know what I mean."), not speech.
            const bool loopFragment = wasLooping && result->languageProbability < 0.85f &&
                                      std::count(text.begin(), text.end(), ' ') < 7;
            const bool doubtful = result->languageProbability < _options.minLanguageProbability || result->confidence < _options.minConfidence;
            if (text.empty()) {
                note("nothing recognised (" + numbers(*result) + ")");
            } else if (doubtful) {
                note("dropped as doubtful (" + numbers(*result) + ") \"" + text + "\"");
            } else if (loopFragment) {
                note("dropped as a fragment of a stuck loop (" + numbers(*result) + ") \"" + text + "\"");
            } else if (LooksInvented(text, audioSeconds, result->confidence)) {
                note("dropped as invented text (" + numbers(*result) + ") \"" + text + "\"");
            } else {
                CaptionEvent event;
                event.confidence = result->confidence;
                event.uncertain = result->confidence < _options.certainConfidence || result->languageProbability < _options.certainLanguageProbability;
                event.language = result->language;
                bool keep = true;
                if (viaModel && !result->language.empty() && result->language != "en") {
                    std::optional<std::string> english;
                    try {
                        english = textTranslator->Translate(_options.radioGlossary ? ApplyRadioGlossary(text, result->language) : text, result->language, "en");
                    } catch (...) {
                        english.reset();
                    }
                    if (english) {
                        translatorFailures = 0;
                    } else if (++translatorFailures >= 3) {
                        translatorFailures = 0;
                        if (_options.onDiagnostic) { try { _options.onDiagnostic("the translation model failed 3 times in a row - reloading it"); } catch (...) {} }
                        if (_options.onTranslatorUnhealthy) { try { _options.onTranslatorUnhealthy(); } catch (...) {} }
                        lastTranslatorTry = std::chrono::steady_clock::now();
                        loadTranslator();
                    }
                    const std::string cleaned = english ? StripTranslatorChatter(CleanCaptionText(*english), text) : std::string();
                    if (cleaned.empty()) {
                        keep = false; // a translation that failed is better skipped than shown wrong
                        note(std::string(english ? "the translation model returned nothing" : "the translation model FAILED") + " for \"" + text + "\"");
                    } else {
                        event.originalText = text;
                        text = cleaned;
                        event.translatedByModel = true;
                    }
                }
                if (keep) {
                    event.text = text;
                    event.audioSeconds = audioSeconds;
                    event.processingSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
                    event.at = std::chrono::system_clock::now();
                    _captions.fetch_add(1);
                    note("caption (" + numbers(*result) + ") \"" + (event.originalText.empty() ? std::string() : event.originalText + "\" -> \"") + event.text + "\"");
                    if (_onCaption) _onCaption(event);
                }
            }
        }
        } catch (const std::exception& e) {
            note(std::string("an error while handling this utterance was skipped: ") + e.what());
        } catch (...) {
            note("an unknown error while handling this utterance was skipped");
        }
        _jobStartedMs.store(0);
        if (!_stop.load()) SetState(TranslatorState::Listening, "Listening");
    }
    SetState(TranslatorState::Stopped, "Stopped");
}

} // namespace hl2::translate
