#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "hl2/translate/speech_mixer.hpp"
#include "hl2/translate/speech_synthesizer.hpp"

namespace hl2::translate {

/// Speaks text: a worker thread synthesises each queued sentence, converts it to the mixer's sample rate and hands it to
/// the SpeechMixer. The voice model is loaded on that same thread by the supplied factory, so loading never stalls the
/// caller. If speech cannot keep up, the oldest waiting sentences are dropped so the voice stays close to real time.
class SpeechSpeaker {
public:
    using SynthesizerFactory = std::function<std::shared_ptr<ISpeechSynthesizer>(std::string& errorMessage)>;
    using StatusCallback = std::function<void(bool ok, const std::string& text)>;

    /// `mixer` must outlive the speaker. `mixerRateHz` is the mixer's sample rate (48000).
    SpeechSpeaker(SynthesizerFactory factory, SpeechMixer& mixer, StatusCallback onStatus, int mixerRateHz = 48000,
                  std::size_t maxQueuedSentences = 3);
    ~SpeechSpeaker();
    SpeechSpeaker(const SpeechSpeaker&) = delete;
    SpeechSpeaker& operator=(const SpeechSpeaker&) = delete;

    /// Queues a sentence. Safe from any thread; returns at once.
    void Speak(std::string text);
    /// Same, but spoken in `voiceId` whatever voice is currently selected for the speaker (a fixed announcement voice).
    void Speak(std::string text, int voiceId);

    /// Silences the speaker for good, ahead of destroying it (which can take a while, as it waits for a sentence being worked on).
    /// Waiting sentences are dropped, and once this returns nothing more reaches the mixer. Returns at once.
    void Cancel();
    /// The voice has finished loading (or failed to) and no sentence is waiting or being worked on. Speech already handed to the
    /// mixer plays on without the speaker.
    [[nodiscard]] bool Idle() const;

    void SetVoice(int speakerId) { _voice.store(speakerId); }
    void SetSpeed(float speed) { _speed.store(speed); }

    [[nodiscard]] bool Ready() const { return _ready.load(); }
    [[nodiscard]] std::uint64_t Dropped() const { return _dropped.load(); }
    [[nodiscard]] std::uint64_t Spoken() const { return _spoken.load(); }

private:
    void WorkerLoop();

    SynthesizerFactory _factory;
    SpeechMixer& _mixer;
    StatusCallback _onStatus;
    int _mixerRate;
    std::size_t _maxQueued;

    mutable std::mutex _mutex;
    bool _loading = true;       // both guarded by _mutex
    bool _working = false;
    std::condition_variable _cv;
    struct Sentence {
        std::string text;
        int voice = -1; // -1 = the speaker's current voice
    };
    std::deque<Sentence> _queue;
    std::atomic<bool> _stop{false};
    std::atomic<bool> _ready{false};
    std::atomic<int> _voice{3};
    std::atomic<float> _speed{1.0f};
    std::atomic<std::uint64_t> _dropped{0};
    std::atomic<std::uint64_t> _spoken{0};
    std::thread _worker;
};

} // namespace hl2::translate
