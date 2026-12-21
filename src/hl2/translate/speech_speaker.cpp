#include "hl2/translate/speech_speaker.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>

#include "hl2/freedv/freedv_resampler.hpp"

namespace hl2::translate {

SpeechSpeaker::SpeechSpeaker(SynthesizerFactory factory, SpeechMixer& mixer, StatusCallback onStatus, int mixerRateHz,
                             std::size_t maxQueuedSentences)
    : _factory(std::move(factory)),
      _mixer(mixer),
      _onStatus(std::move(onStatus)),
      _mixerRate(mixerRateHz),
      _maxQueued(maxQueuedSentences) {
    _worker = std::thread([this] { WorkerLoop(); });
}

void SpeechSpeaker::Cancel() {
    {
        std::lock_guard lock(_mutex);
        _stop.store(true);
        _queue.clear();
    }
    _cv.notify_all();
}

bool SpeechSpeaker::Idle() const {
    std::lock_guard lock(_mutex);
    return !_loading && !_working && _queue.empty();
}

SpeechSpeaker::~SpeechSpeaker() {
    _stop.store(true);
    _cv.notify_all();
    if (_worker.joinable()) _worker.join();
}

void SpeechSpeaker::Speak(std::string text) { Speak(std::move(text), -1); }

void SpeechSpeaker::Speak(std::string text, int voiceId) {
    if (text.empty()) return;
    std::lock_guard lock(_mutex);
    if (_queue.size() >= _maxQueued) {
        _queue.pop_front();
        _dropped.fetch_add(1);
    }
    _queue.push_back(Sentence{std::move(text), voiceId});
    _cv.notify_one();
}

void SpeechSpeaker::WorkerLoop() {
    std::string error;
    std::shared_ptr<ISpeechSynthesizer> synthesizer;
    try {
        synthesizer = _factory ? _factory(error) : nullptr;
    } catch (const std::exception& e) {
        error = e.what();
    }
    if (!synthesizer) {
        if (_onStatus && !_stop.load()) _onStatus(false, error.empty() ? "The voice could not be loaded." : error);
        std::lock_guard lock(_mutex);
        _loading = false;
        _queue.clear();   // nothing will ever say them
        return;
    }
    _ready.store(true);
    if (_onStatus && !_stop.load()) _onStatus(true, "Voice ready");
    {
        std::lock_guard lock(_mutex);
        _loading = false;
    }

    std::map<int, std::unique_ptr<hl2::freedv::Resampler>> resamplers; // one per synthesiser sample rate
    std::vector<float> converted;

    while (!_stop.load()) {
        std::string text;
        int voice = -1;
        {
            std::unique_lock lock(_mutex);
            _working = false;
            _cv.wait(lock, [this] { return _stop.load() || !_queue.empty(); });
            if (_stop.load()) break;
            text = std::move(_queue.front().text);
            voice = _queue.front().voice;
            _queue.pop_front();
            _working = true;
        }

        std::optional<SynthAudio> audio;
        try {
            audio = synthesizer->Synthesize(text, voice >= 0 ? voice : _voice.load(), _speed.load());
        } catch (...) {
            audio.reset();
        }
        if (!audio || audio->samples.empty() || audio->sampleRateHz <= 0) continue;

        converted.clear();
        if (audio->sampleRateHz == _mixerRate) {
            converted = std::move(audio->samples);
        } else {
            auto& resampler = resamplers[audio->sampleRateHz];
            if (!resampler) resampler = std::make_unique<hl2::freedv::Resampler>(audio->sampleRateHz, _mixerRate);
            resampler->Process(audio->samples, converted);
            // Flush the resampler's tail with a little silence so the last syllable is not cut short.
            std::vector<float> tail(static_cast<std::size_t>(audio->sampleRateHz / 20), 0.0f);
            resampler->Process(tail, converted);
            resampler->Reset();
        }
        // Synthesised voices come out fairly quiet (peaks of 0.3-0.5). Bring every sentence to the same strong level, so the
        // Voice volume setting is a real volume control and the translation is easy to hear over the radio.
        float peak = 0.0f;
        for (float s : converted) peak = std::max(peak, std::abs(s));
        if (peak > 0.01f) {
            const float scale = std::min(0.9f / peak, 6.0f);
            for (float& s : converted) s *= scale;
        }
        {
            std::lock_guard lock(_mutex);   // with Cancel: nothing reaches the mixer after it has returned
            if (_stop.load()) break;
            _mixer.Push(converted);
        }
        _spoken.fetch_add(1);
    }
}

} // namespace hl2::translate
