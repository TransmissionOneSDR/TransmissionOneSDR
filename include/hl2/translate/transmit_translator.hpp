#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "hl2/translate/speech_recognizer.hpp"
#include "hl2/translate/speech_synthesizer.hpp"
#include "hl2/translate/text_translator.hpp"

namespace hl2::translate {

/// The transmit side of live translation: the operator speaks English, and this turns it into speech in another language.
///
///   English microphone audio -> speech recognition (English) -> translation -> [text shown to the operator] ->
///   speech synthesis in the target language -> audio ready to transmit
///
/// It never touches the radio. Two separate steps, so the operator can read (and change) the translation before anything
/// is sent: Translate() produces the text, Speak() turns the approved text into audio. All work happens on one worker
/// thread; the models are loaded on it the first time they are needed by the supplied factories, so the caller never
/// waits.
class TransmitTranslator {
public:
    using RecognizerFactory = std::function<std::shared_ptr<ISpeechRecognizer>(std::string& error)>;
    using TranslatorFactory = std::function<std::shared_ptr<ITextTranslator>(std::string& error)>;
    /// Creates a synthesiser able to speak `languageCode`.
    using SynthesizerFactory = std::function<std::shared_ptr<ISpeechSynthesizer>(const std::string& languageCode, std::string& error)>;

    struct Callbacks {
        /// Progress and error text for the operator ("Loading the translation model...", "Nothing was heard.").
        std::function<void(const std::string& text, bool failed)> onStatus;
        /// What was heard and its translation.
        std::function<void(const std::string& heard, const std::string& translated)> onTranslated;
        /// The translated speech, mono, 48 kHz, ready for the transmitter.
        std::function<void(std::vector<float> speech48k)> onSpeech;
    };

    TransmitTranslator(RecognizerFactory recognizer, TranslatorFactory translator, SynthesizerFactory synthesizer,
                       Callbacks callbacks);
    ~TransmitTranslator();
    TransmitTranslator(const TransmitTranslator&) = delete;
    TransmitTranslator& operator=(const TransmitTranslator&) = delete;

    /// The language to translate into (ISO 639-1), the voice's speaker number and the speaking speed. Take effect on the
    /// next job.
    void SetTarget(const std::string& languageCode, int voiceId, float speed);

    /// Recognises `microphone48k` (mono, 48 kHz, English) and translates it. Returns at once.
    void Translate(std::vector<float> microphone48k);
    /// Speaks `text` in the target language. Returns at once; the audio arrives through onSpeech.
    void Speak(std::string text);

    /// Drops jobs that have not started yet (the one running finishes but its result is discarded).
    void CancelPending();

    [[nodiscard]] bool Busy() const { return _busy.load(); }

private:
    struct Job {
        enum class Kind { Translate, Speak } kind;
        std::vector<float> audio;
        std::string text;
        std::uint64_t generation = 0;
    };

    void WorkerLoop();
    void DoTranslate(Job& job);
    void DoSpeak(Job& job);
    void Status(const std::string& text, bool failed = false) const {
        if (_callbacks.onStatus) _callbacks.onStatus(text, failed);
    }

    RecognizerFactory _recognizerFactory;
    TranslatorFactory _translatorFactory;
    SynthesizerFactory _synthesizerFactory;
    Callbacks _callbacks;

    std::mutex _mutex;
    std::condition_variable _cv;
    std::deque<Job> _jobs;
    std::atomic<bool> _stop{false};
    std::atomic<bool> _busy{false};
    std::atomic<std::uint64_t> _generation{0};

    std::string _language = "fr";
    int _voice = 0;
    float _speed = 1.0f;

    // Worker thread only.
    std::shared_ptr<ISpeechRecognizer> _recognizer;
    std::shared_ptr<ITextTranslator> _translator;
    std::shared_ptr<ISpeechSynthesizer> _synthesizer;
    std::string _synthesizerLanguage;

    std::thread _worker;
};

} // namespace hl2::translate
