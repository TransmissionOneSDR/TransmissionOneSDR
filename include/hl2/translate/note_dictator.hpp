#pragma once

#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "hl2/translate/speech_recognizer.hpp"

namespace hl2::translate {

/// Turns a spoken note (microphone audio, 48 kHz mono) into text for the logbook ("Dictate note" in the Logbook window). It only
/// listens: it never touches the radio or the transmitter. The speech model is loaded on the worker thread the first time it is
/// needed, so the caller never waits.
///
/// A result is only reported as text when the recogniser was reasonably sure; static, a silent microphone or a recognition that
/// looks invented gives an explanatory message instead, so a doubtful guess never lands in a log entry.
class NoteDictator {
public:
    using RecognizerFactory = std::function<std::shared_ptr<ISpeechRecognizer>(std::string& error)>;

    /// A note for the logbook is judged strictly; a spoken command is short, so it is judged a little more leniently (and the
    /// recogniser is given the command vocabulary as a hint).
    enum class Purpose { Note, Command };

    struct Result {
        bool ok = false;
        std::string text;      ///< the cleaned note (when ok)
        std::string message;   ///< what to tell the operator (progress or the reason nothing was produced)
        Purpose purpose = Purpose::Note;   // set by the dictator from the request
    };
    using Callback = std::function<void(const Result&)>;

    NoteDictator(RecognizerFactory factory, Callback callback);
    ~NoteDictator();
    NoteDictator(const NoteDictator&) = delete;
    NoteDictator& operator=(const NoteDictator&) = delete;

    /// Transcribes `microphone48k`. `languageHint` is an ISO code ("en") or "auto". Returns at once; the answer arrives through the
    /// callback (on the worker thread). Only the newest request is kept if one is already running.
    void Transcribe(std::vector<float> microphone48k, std::string languageHint, Purpose purpose = Purpose::Note);

    [[nodiscard]] bool Busy() const { return _busy.load(); }

private:
    struct Job {
        std::vector<float> audio;
        std::string language;
        Purpose purpose = Purpose::Note;
    };
    void WorkerLoop();
    Result Process(const Job& job);

    RecognizerFactory _factory;
    Callback _callback;
    std::mutex _mutex;
    std::condition_variable _cv;
    std::optional<Job> _pending;
    std::atomic<bool> _stop{false};
    std::atomic<bool> _busy{false};
    std::shared_ptr<ISpeechRecognizer> _recognizer; // worker thread only
    std::thread _worker;
};

} // namespace hl2::translate
