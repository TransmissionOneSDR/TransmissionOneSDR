#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>
#include <random>
#include <sstream>
#include <thread>
#include <vector>

#include "hl2/translate/live_translator.hpp"
#include "hl2/translate/model_catalog.hpp"
#include "hl2/translate/speech_recognizer.hpp"
#include "hl2/translate/utterance_segmenter.hpp"

using namespace hl2::translate;

namespace {

constexpr double kPi = 3.14159265358979323846;

// Steady low-level noise, about -60 dBFS.
std::vector<float> Noise(int rate, double seconds, float amplitude = 0.0014f, unsigned seed = 1) {
    std::mt19937 gen(seed);
    std::uniform_real_distribution<float> dist(-amplitude, amplitude);
    std::vector<float> v(static_cast<std::size_t>(rate * seconds));
    for (auto& s : v) s = dist(gen);
    return v;
}

// A voice-like burst: a 400 Hz tone amplitude-modulated at 4 Hz, plus a little noise.
std::vector<float> Speech(int rate, double seconds, float amplitude = 0.3f) {
    std::vector<float> v(static_cast<std::size_t>(rate * seconds));
    auto n = Noise(rate, seconds, 0.0014f, 7);
    for (std::size_t i = 0; i < v.size(); ++i) {
        const double t = static_cast<double>(i) / rate;
        const double env = 0.6 + 0.4 * std::sin(2.0 * kPi * 4.0 * t);
        v[i] = static_cast<float>(amplitude * env * std::sin(2.0 * kPi * 400.0 * t)) + n[i];
    }
    return v;
}

void Append(std::vector<float>& to, const std::vector<float>& from) { to.insert(to.end(), from.begin(), from.end()); }

std::vector<std::vector<float>> Segment(const std::vector<float>& audio, std::size_t block = 512, bool flush = false) {
    UtteranceSegmenter segmenter;
    std::vector<std::vector<float>> out;
    for (std::size_t i = 0; i < audio.size(); i += block) {
        const std::size_t n = std::min(block, audio.size() - i);
        segmenter.Push(std::span<const float>(audio.data() + i, n), out);
    }
    if (flush) segmenter.Flush(out);
    return out;
}

} // namespace

TEST_CASE("UtteranceSegmenter's Flush clears stale pre-roll instead of splicing it onto the next utterance", "[translate]") {
    // Feed enough quiet audio to fill the 300ms pre-roll buffer, Flush (simulating captions switched
    // off), then push speech with NO intervening quiet audio - any pre-roll content the next utterance
    // picks up can only be the stale frames from before the flush, not anything genuinely new.
    UtteranceSegmenter flushed;
    std::vector<std::vector<float>> flushedOut;
    flushed.Push(Noise(16000, 0.5), flushedOut);
    flushed.Flush(flushedOut);
    flushedOut.clear();
    flushed.Push(Speech(16000, 2.0), flushedOut);
    flushed.Push(Noise(16000, 2.0, 0.0014f, 3), flushedOut);
    REQUIRE(flushedOut.size() == 1);

    // Same procedure but with Reset() (already correctly clears _preRoll) as the known-good baseline.
    UtteranceSegmenter reset;
    std::vector<std::vector<float>> resetOut;
    reset.Push(Noise(16000, 0.5), resetOut);
    reset.Reset();
    resetOut.clear();
    reset.Push(Speech(16000, 2.0), resetOut);
    reset.Push(Noise(16000, 2.0, 0.0014f, 3), resetOut);
    REQUIRE(resetOut.size() == 1);

    // Equal within one frame (20ms) of rounding - if Flush left stale pre-roll behind, the flushed
    // utterance would run about 300ms (the full pre-roll buffer) longer than the reset baseline.
    REQUIRE(flushedOut[0].size() == Catch::Approx(static_cast<double>(resetOut[0].size())).margin(16000 * 0.02));
}

TEST_CASE("UtteranceSegmenter is not blinded by a NaN audio frame at the start", "[translate]") {
    std::vector<float> audio(16000 / 10, std::nanf(""));   // the first frames of a broken source
    Append(audio, Noise(16000, 1.0));
    Append(audio, Speech(16000, 2.0));
    Append(audio, Noise(16000, 2.0, 0.0014f, 3));
    REQUIRE(Segment(audio).size() == 1);   // a NaN floor would have meant no speech was ever detected
}

TEST_CASE("UtteranceSegmenter finds one spoken phrase between stretches of noise", "[translate]") {
    std::vector<float> audio = Noise(16000, 1.0);
    Append(audio, Speech(16000, 2.0));
    Append(audio, Noise(16000, 2.0, 0.0014f, 3));

    const auto utterances = Segment(audio);
    REQUIRE(utterances.size() == 1);
    const double seconds = static_cast<double>(utterances[0].size()) / 16000.0;
    REQUIRE(seconds > 2.0);   // the phrase plus a little pre-roll and tail
    REQUIRE(seconds < 3.2);
}

TEST_CASE("UtteranceSegmenter separates two phrases that have a pause between them", "[translate]") {
    std::vector<float> audio = Noise(16000, 0.5);
    Append(audio, Speech(16000, 1.5));
    Append(audio, Noise(16000, 1.6, 0.0014f, 3));
    Append(audio, Speech(16000, 1.2));
    Append(audio, Noise(16000, 1.6, 0.0014f, 4));
    REQUIRE(Segment(audio).size() == 2);
}

TEST_CASE("UtteranceSegmenter ignores background noise and very short clicks", "[translate]") {
    REQUIRE(Segment(Noise(16000, 6.0)).empty());

    std::vector<float> audio = Noise(16000, 1.0);
    Append(audio, Speech(16000, 0.1)); // a click, far shorter than any word
    Append(audio, Noise(16000, 2.0, 0.0014f, 3));
    REQUIRE(Segment(audio).empty());
}

TEST_CASE("UtteranceSegmenter follows a raised noise floor", "[translate]") {
    // Steady hiss at about -32 dBFS from the very start, then speech well above it.
    std::vector<float> audio = Noise(16000, 3.0, 0.03f);
    std::vector<float> talk = Speech(16000, 2.0, 0.4f);
    Append(audio, talk);
    Append(audio, Noise(16000, 2.0, 0.03f, 5));
    const auto utterances = Segment(audio);
    REQUIRE(utterances.size() == 1);
}

TEST_CASE("UtteranceSegmenter cuts endless speech at the maximum length", "[translate]") {
    std::vector<float> audio = Noise(16000, 0.5);
    Append(audio, Speech(16000, 30.0));
    Append(audio, Noise(16000, 2.0, 0.0014f, 3));
    const auto utterances = Segment(audio);
    REQUIRE(utterances.size() >= 2);
    for (const auto& u : utterances) REQUIRE(static_cast<double>(u.size()) / 16000.0 <= 15.0);
}

TEST_CASE("UtteranceSegmenter splits endless speech into short pieces and loses none of it", "[translate]") {
    std::vector<float> audio = Noise(16000, 0.5);
    Append(audio, Speech(16000, 40.0));
    Append(audio, Noise(16000, 2.0, 0.0014f, 3));
    const auto utterances = Segment(audio);
    REQUIRE(utterances.size() >= 3);
    std::size_t total = 0;
    for (const auto& u : utterances) {
        const double seconds = static_cast<double>(u.size()) / 16000.0;
        REQUIRE(seconds <= 15.0);
        REQUIRE(seconds >= 3.0); // never a sliver
        total += u.size();
    }
    REQUIRE(static_cast<double>(total) / 16000.0 > 39.0); // the cuts carry the speech on, none is thrown away
}

TEST_CASE("UtteranceSegmenter closes a long utterance at a short pause", "[translate]") {
    std::vector<float> audio = Noise(16000, 0.5);
    Append(audio, Speech(16000, 8.0));          // long enough that a brief breath ends it
    Append(audio, Noise(16000, 0.4, 0.0014f, 3)); // 0.4 s pause: too short for a normal utterance, enough after 6 s
    Append(audio, Speech(16000, 3.0));
    Append(audio, Noise(16000, 2.0, 0.0014f, 4));
    REQUIRE(Segment(audio).size() == 2);
}

TEST_CASE("TrimRepetition keeps the real speech and drops the loop", "[translate]") {
    REQUIRE(TrimRepetition("Good evening, this is a test.") == "Good evening, this is a test.");
    REQUIRE(TrimRepetition("no no, no way") == "no no, no way");
    REQUIRE(TrimRepetition("Good evening everyone, record, record, record, record, record, record") == "Good evening everyone, record");
    REQUIRE(TrimRepetition("we are going home we are going home we are going home we are going home") == "we are going home");
    REQUIRE(IsLikelyHallucination("... ... ... ... ... ...")); // nothing but punctuation is dropped whole, not trimmed
    // Text without spaces (Chinese): the repeated stretch is dropped, the sentence before it kept.
    std::string zh = "今天天气很好"; // the sentence before the loop
    for (int i = 0; i < 10; ++i) zh += "在这里";                          // then a 3-character phrase, ten times
    const std::string kept = TrimRepetition(zh);
    REQUIRE(kept.size() < zh.size());
    REQUIRE(kept.starts_with("\xE4\xBB\x8A\xE5\xA4\xA9\xE5\xA4\xA9\xE6\xB0\x94\xE5\xBE\x88\xE5\xA5\xBD"));
}

TEST_CASE("UtteranceSegmenter gives the same result whatever the block size", "[translate]") {
    std::vector<float> audio = Noise(16000, 1.0);
    Append(audio, Speech(16000, 1.5));
    Append(audio, Noise(16000, 2.0, 0.0014f, 3));
    const auto a = Segment(audio, 512);
    const auto b = Segment(audio, 137);
    REQUIRE(a.size() == b.size());
    REQUIRE(a.size() == 1);
    REQUIRE(a[0].size() == b[0].size());
}

TEST_CASE("UtteranceSegmenter Flush closes a phrase still in progress", "[translate]") {
    std::vector<float> audio = Noise(16000, 1.0);
    Append(audio, Speech(16000, 1.5)); // ends without any trailing silence
    REQUIRE(Segment(audio).empty());
    REQUIRE(Segment(audio, 512, true).size() == 1);
}

TEST_CASE("IsLikelyHallucination rejects stock phrases and keeps real speech", "[translate]") {
    REQUIRE(IsLikelyHallucination(""));
    REQUIRE(IsLikelyHallucination("   "));
    REQUIRE(IsLikelyHallucination("[BLANK_AUDIO]"));
    REQUIRE(IsLikelyHallucination("(music)"));
    REQUIRE(IsLikelyHallucination(" Thank you. "));
    REQUIRE(IsLikelyHallucination("Thanks for watching!"));
    REQUIRE(IsLikelyHallucination("no no no no no no no"));
    REQUIRE(IsLikelyHallucination("..."));

    REQUIRE_FALSE(IsLikelyHallucination("CQ CQ CQ this is Golf Four Alpha Bravo Charlie"));
    REQUIRE_FALSE(IsLikelyHallucination("Thank you for the report, your signal is five nine"));
    REQUIRE_FALSE(IsLikelyHallucination("73"));
    REQUIRE_FALSE(IsLikelyHallucination("Okay"));
}

TEST_CASE("CleanCaptionText collapses whitespace and strips control characters", "[translate]") {
    REQUIRE(CleanCaptionText("  hello \n\t world  ") == "hello world");
    REQUIRE(CleanCaptionText(std::string("a\x01" "b")) == "a b");
    REQUIRE(CleanCaptionText("").empty());
}

TEST_CASE("Model catalogue lists downloadable models and languages", "[translate]") {
    REQUIRE(WhisperModels().size() >= 3);
    for (const auto& model : WhisperModels()) {
        REQUIRE(std::string(model.url).starts_with("https://"));
        REQUIRE(std::string(model.url).ends_with(model.fileName));
        REQUIRE(model.approxMegabytes > 50);
    }
    REQUIRE(std::string(FindWhisperModel("small").id) == "small");
    REQUIRE(std::string(FindWhisperModel("no such model").id) == "small"); // falls back to the default
    REQUIRE(WhisperModelPath("C:/models", FindWhisperModel("base")) == "C:/models/ggml-base.bin");
    REQUIRE(WhisperModelPath("C:/models/", FindWhisperModel("base")) == "C:/models/ggml-base.bin");
    REQUIRE(LanguageName("fr") == "French");
    REQUIRE(LanguageName("xx") == "xx");
    REQUIRE(std::string(SpokenLanguages()[0].code) == "auto");
    REQUIRE(SpokenLanguages().size() >= 99); // every language Whisper knows, plus "auto"
    for (const auto& language : SpokenLanguages()) {
        REQUIRE(language.code != nullptr);
        REQUIRE(language.name != nullptr);
    }
}

namespace {

class FakeRecognizer final : public ISpeechRecognizer {
public:
    explicit FakeRecognizer(std::string text) : _text(std::move(text)) {}
    std::optional<RecognitionResult> Recognize(std::span<const float> pcm, TranscribeTask task,
                                               std::string_view hint) override {
        ++calls;
        lastSamples = pcm.size();
        lastTask = task;
        lastHint = std::string(hint);
        RecognitionResult r{_text, "fr", confidence};
        r.languageProbability = languageProbability;
        return r;
    }
    float confidence = 1.0f;
    float languageProbability = 1.0f;
    std::atomic<int> calls{0};
    std::atomic<std::size_t> lastSamples{0};
    TranscribeTask lastTask = TranscribeTask::Transcribe;
    std::string lastHint;

private:
    std::string _text;
};

class FakeTextTranslator final : public ITextTranslator {
public:
    explicit FakeTextTranslator(std::optional<std::string> answer) : _answer(std::move(answer)) {}
    std::optional<std::string> Translate(std::string_view text, std::string_view from, std::string_view to) override {
        ++calls;
        lastText = std::string(text);
        lastFrom = std::string(from);
        lastTo = std::string(to);
        return _answer;
    }
    std::atomic<int> calls{0};
    std::string lastText, lastFrom, lastTo;

private:
    std::optional<std::string> _answer;
};

// Feeds 48 kHz audio in receive-sized blocks, the way the radio's audio callback does.
void Feed(LiveTranslator& t, const std::vector<float>& audio48k) {
    for (std::size_t i = 0; i < audio48k.size(); i += 1024) {
        const std::size_t n = std::min<std::size_t>(1024, audio48k.size() - i);
        t.PushAudio48k(std::span<const float>(audio48k.data() + i, n));
    }
}

template <class Pred>
bool WaitFor(Pred pred, int milliseconds = 5000) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
    while (std::chrono::steady_clock::now() < end) {
        if (pred()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return pred();
}

std::vector<float> Phrase48k() {
    std::vector<float> audio = Noise(48000, 1.0);
    Append(audio, Speech(48000, 2.0));
    Append(audio, Noise(48000, 1.5, 0.0014f, 3));
    return audio;
}

} // namespace

TEST_CASE("LiveTranslator turns a spoken phrase into one caption", "[translate]") {
    auto fake = std::make_shared<FakeRecognizer>("  Hello   from France ");
    std::mutex mutex;
    std::vector<CaptionEvent> captions;
    std::vector<TranslatorState> states;

    LiveTranslator::Options options;
    options.task = TranscribeTask::TranslateToEnglish;
    options.languageHint = "fr";
    {
        LiveTranslator translator(
            [fake](std::string&) { return fake; },
            [&](const CaptionEvent& e) { std::lock_guard l(mutex); captions.push_back(e); },
            [&](TranslatorState s, const std::string&) { std::lock_guard l(mutex); states.push_back(s); }, options);

        REQUIRE(WaitFor([&] { return translator.State() == TranslatorState::Listening; }));
        Feed(translator, Phrase48k());
        REQUIRE(WaitFor([&] { std::lock_guard l(mutex); return !captions.empty(); }));
    }
    std::lock_guard l(mutex);
    REQUIRE(captions.size() == 1);
    REQUIRE(captions[0].text == "Hello from France");
    REQUIRE(captions[0].language == "fr");
    REQUIRE(captions[0].audioSeconds > 1.5);
    REQUIRE(captions[0].audioSeconds < 3.5);
    REQUIRE(fake->calls == 1);
    REQUIRE(fake->lastTask == TranscribeTask::TranslateToEnglish);
    REQUIRE(fake->lastHint == "fr");
    REQUIRE(fake->lastSamples > 16000);
    REQUIRE(states.front() == TranslatorState::LoadingModel);
    REQUIRE(states.back() == TranslatorState::Stopped);
}

TEST_CASE("LiveTranslator flushes an utterance still in progress when destroyed, instead of dropping it", "[translate]") {
    // No trailing silence at all after the speech - the segmenter is still
    // mid-utterance (hasn't seen the ~700ms hangover it needs to close the
    // utterance on its own) when the LiveTranslator goes out of scope.
    auto fake = std::make_shared<FakeRecognizer>("Still talking");
    std::mutex mutex;
    std::vector<CaptionEvent> captions;

    LiveTranslator::Options options;
    {
        LiveTranslator translator(
            [fake](std::string&) { return fake; },
            [&](const CaptionEvent& e) { std::lock_guard l(mutex); captions.push_back(e); }, {}, options);
        REQUIRE(WaitFor([&] { return translator.State() == TranslatorState::Listening; }));
        std::vector<float> audio = Noise(48000, 1.0);
        Append(audio, Speech(48000, 2.0));
        Feed(translator, audio);
        // ~destructor runs here: must flush and recognize the open utterance
        // before returning (WorkerLoop drains the queue before honoring
        // _stop, and the destructor joins the worker), so no WaitFor is
        // needed after this scope closes.
    }
    std::lock_guard l(mutex);
    REQUIRE(captions.size() == 1);
    REQUIRE(captions[0].text == "Still talking");
}

TEST_CASE("LiveTranslator drops captions that are only recogniser hallucinations", "[translate]") {
    auto fake = std::make_shared<FakeRecognizer>("Thank you.");
    std::atomic<int> captions{0};
    LiveTranslator translator([fake](std::string&) { return fake; }, [&](const CaptionEvent&) { ++captions; },
                              [](TranslatorState, const std::string&) {}, {});
    REQUIRE(WaitFor([&] { return translator.State() == TranslatorState::Listening; }));
    Feed(translator, Phrase48k());
    REQUIRE(WaitFor([&] { return fake->calls == 1; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    REQUIRE(captions == 0);
}

TEST_CASE("LiveTranslator transcribes first and translates the text with the translation model", "[translate]") {
    auto fake = std::make_shared<FakeRecognizer>("Bonjour tout le monde");
    auto model = std::make_shared<FakeTextTranslator>(std::string(" Hello everyone. "));
    std::mutex mutex;
    std::vector<CaptionEvent> captions;
    LiveTranslator translator([fake](std::string&) { return fake; },
                              [&](const CaptionEvent& e) { std::lock_guard l(mutex); captions.push_back(e); },
                              [](TranslatorState, const std::string&) {}, {},
                              [model](std::string&) { return model; });
    REQUIRE(WaitFor([&] { return translator.State() == TranslatorState::Listening; }));
    Feed(translator, Phrase48k());
    REQUIRE(WaitFor([&] { std::lock_guard l(mutex); return !captions.empty(); }));
    std::lock_guard l(mutex);
    REQUIRE(captions.size() == 1);
    REQUIRE(fake->lastTask == TranscribeTask::Transcribe); // never the recogniser's own translate mode
    REQUIRE(captions[0].text == "Hello everyone.");
    REQUIRE(captions[0].originalText == "Bonjour tout le monde");
    REQUIRE(captions[0].translatedByModel);
    REQUIRE(captions[0].language == "fr");
    REQUIRE(model->lastFrom == "fr");
    REQUIRE(model->lastTo == "en");
    REQUIRE(model->lastText == "Bonjour tout le monde");
}

TEST_CASE("LiveTranslator skips a caption whose translation failed", "[translate]") {
    auto fake = std::make_shared<FakeRecognizer>("Bonjour tout le monde");
    auto model = std::make_shared<FakeTextTranslator>(std::nullopt);
    std::atomic<int> captions{0};
    LiveTranslator translator([fake](std::string&) { return fake; }, [&](const CaptionEvent&) { ++captions; },
                              [](TranslatorState, const std::string&) {}, {}, [model](std::string&) { return model; });
    REQUIRE(WaitFor([&] { return translator.State() == TranslatorState::Listening; }));
    Feed(translator, Phrase48k());
    REQUIRE(WaitFor([&] { return model->calls >= 2; })); // 1 warm-up + 1 real
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    REQUIRE(captions == 0);
}

TEST_CASE("LiveTranslator drops recognitions the recogniser itself doubts", "[translate]") {
    auto fake = std::make_shared<FakeRecognizer>("Bonjour tout le monde");
    fake->confidence = 0.2f;
    std::atomic<int> captions{0};
    LiveTranslator translator([fake](std::string&) { return fake; }, [&](const CaptionEvent&) { ++captions; },
                              [](TranslatorState, const std::string&) {}, {});
    REQUIRE(WaitFor([&] { return translator.State() == TranslatorState::Listening; }));
    Feed(translator, Phrase48k());
    REQUIRE(WaitFor([&] { return fake->calls == 1; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    REQUIRE(captions == 0);
}

TEST_CASE("LiveTranslator drops audio the recogniser cannot place in any language (static)", "[translate]") {
    auto fake = std::make_shared<FakeRecognizer>("Bonjour tout le monde");
    fake->languageProbability = 0.05f; // what a real model reports for static, even with the language forced
    std::atomic<int> captions{0};
    LiveTranslator translator([fake](std::string&) { return fake; }, [&](const CaptionEvent&) { ++captions; },
                              [](TranslatorState, const std::string&) {}, {});
    REQUIRE(WaitFor([&] { return translator.State() == TranslatorState::Listening; }));
    Feed(translator, Phrase48k());
    REQUIRE(WaitFor([&] { return fake->calls == 1; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    REQUIRE(captions == 0);
}

TEST_CASE("LooksInvented spots doubtful, impossible and looping text", "[translate]") {
    REQUIRE_FALSE(LooksInvented("Good evening, this is a test of the station.", 3.0, 0.9f));
    REQUIRE(LooksInvented("Good evening, this is a test.", 3.0, 0.2f));                    // low confidence
    REQUIRE(LooksInvented("Thank you.", 3.0, 0.9f));                                          // stock phrase
    REQUIRE(LooksInvented(std::string(200, 'a') + " bbbbbbbbbb", 2.0, 0.9f));                 // far too much text for 2 s
    REQUIRE(LooksInvented("we are going to we are going to we are going to home", 6.0, 0.9f)); // phrase loop
    REQUIRE(LooksInvented("no no no no", 4.0, 0.9f));                                         // word loop
    REQUIRE_FALSE(LooksInvented("no no, no way", 4.0, 0.9f));                                 // ordinary repetition is fine

    // Non-Latin scripts run 2-3 UTF-8 bytes per character: the "too many
    // characters per second" check used to count bytes, so a perfectly
    // normal-rate non-English caption could trip it on byte count alone.
    // 50 Cyrillic letters (100 bytes) over 2s is 25 chars/sec - ordinary
    // speech - but 50 bytes/sec, which the byte-counting bug would have
    // flagged as impossibly fast.
    std::string cyrillic;
    for (int i = 0; i < 50; ++i) cyrillic += "\xD0\xB0"; // U+0430, Cyrillic small letter a, 2 UTF-8 bytes
    REQUIRE_FALSE(LooksInvented(cyrillic, 2.0, 0.9f));
}

TEST_CASE("LiveTranslator reports a model that fails to load", "[translate]") {
    std::mutex mutex;
    std::string detail;
    LiveTranslator translator(
        [](std::string& error) -> std::shared_ptr<ISpeechRecognizer> { error = "no such model"; return nullptr; },
        [](const CaptionEvent&) {}, [&](TranslatorState s, const std::string& d) {
            if (s == TranslatorState::Failed) { std::lock_guard l(mutex); detail = d; }
        }, {});
    REQUIRE(WaitFor([&] { return translator.State() == TranslatorState::Failed; }));
    std::lock_guard l(mutex);
    REQUIRE(detail == "no such model Retrying in 20 seconds.");
    REQUIRE(translator.BusySeconds() == 0.0); // idle: nothing for a watchdog to act on
    // Audio pushed after a failure is simply ignored.
    Feed(translator, Phrase48k());
}

// ---------------------------------------------------------------------------------------------------------------
// Optional end-to-end check with a real Whisper model. Hidden by default (needs a multi-hundred-megabyte model file).
// Run with:  hl2_tests "[.whisper]"  after setting
//   HL2_WHISPER_MODEL  path to a ggml model (for example ggml-base.bin)
//   HL2_WHISPER_WAV    a 16 kHz, 16-bit, mono WAV of speech
//   HL2_WHISPER_EXPECT a word that must appear in the recognised text (case-insensitive)
// ---------------------------------------------------------------------------------------------------------------
#include <cstdlib>
#include <fstream>

#include "hl2/translate/whisper_recognizer.hpp"

TEST_CASE("Whisper recognises real speech from a WAV file", "[.whisper]") {
    const char* model = std::getenv("HL2_WHISPER_MODEL");
    const char* wav = std::getenv("HL2_WHISPER_WAV");
    const char* expect = std::getenv("HL2_WHISPER_EXPECT");
    if (!model || !wav) SKIP("HL2_WHISPER_MODEL / HL2_WHISPER_WAV not set");
    REQUIRE(WhisperAvailable());

    std::ifstream file(wav, std::ios::binary);
    REQUIRE(file.good());
    std::vector<char> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    REQUIRE(bytes.size() > 44);
    std::vector<float> pcm;
    for (std::size_t i = 44; i + 1 < bytes.size(); i += 2) {
        const auto v = static_cast<std::int16_t>(static_cast<unsigned char>(bytes[i]) | (static_cast<unsigned char>(bytes[i + 1]) << 8));
        pcm.push_back(static_cast<float>(v) / 32768.0f);
    }

    std::string error;
    auto recognizer = LoadWhisperRecognizer(model, 4, error);
    INFO(error);
    REQUIRE(recognizer);
    const auto start = std::chrono::steady_clock::now();
    const auto result = recognizer->Recognize(pcm, TranscribeTask::Transcribe, "auto");
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    REQUIRE(result.has_value());
    WARN("Recognised (" << seconds << " s for " << pcm.size() / 16000.0 << " s of audio): " << result->text
                        << "  [language " << result->language << "]");
    REQUIRE_FALSE(IsLikelyHallucination(result->text));
    if (expect) {
        std::string lower = result->text;
        for (auto& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        REQUIRE(lower.find(expect) != std::string::npos);
    }
}

// ---------------------------------------------------------------------------------------------------------------
// Spoken translation: mixer, speaker, voice catalogue.
// ---------------------------------------------------------------------------------------------------------------
#include "hl2/translate/speech_mixer.hpp"
#include "hl2/translate/speech_speaker.hpp"
#include "hl2/translate/voice_catalog.hpp"

namespace {
std::vector<float> Tone(int rate, double seconds, float amplitude) {
    std::vector<float> v(static_cast<std::size_t>(rate * seconds));
    for (std::size_t i = 0; i < v.size(); ++i) v[i] = amplitude * static_cast<float>(std::sin(2.0 * kPi * 300.0 * static_cast<double>(i) / rate));
    return v;
}
float Peak(const std::vector<float>& v, std::size_t from = 0, std::size_t to = static_cast<std::size_t>(-1)) {
    float p = 0;
    for (std::size_t i = from; i < std::min(v.size(), to); ++i) p = std::max(p, std::abs(v[i]));
    return p;
}
} // namespace

TEST_CASE("SpeechMixer leaves the radio audio alone when there is no speech", "[translate][speech]") {
    SpeechMixer mixer;
    std::vector<float> radio = Tone(48000, 0.5, 0.4f);
    const auto original = radio;
    mixer.MixInto(radio);
    REQUIRE(radio == original);
    REQUIRE_FALSE(mixer.Active());
}

TEST_CASE("SpeechMixer adds the voice and turns the radio down while it speaks", "[translate][speech]") {
    SpeechMixer mixer;
    mixer.SetDuckAmount(0.8f);
    mixer.SetVoiceGain(1.0f);
    mixer.Push(Tone(48000, 0.5, 0.2f)); // half a second of voice

    std::vector<float> radio(96000, 0.5f); // constant radio level 0.5, two seconds
    mixer.MixInto(radio);

    // Once the level has settled (after the ~30 ms duck), the radio is at 0.5 * 0.2 = 0.1 plus the voice (up to 0.2).
    REQUIRE(Peak(radio, 4000, 20000) > 0.2f);
    REQUIRE(Peak(radio, 4000, 20000) <= 0.31f);
    // After the voice ends, the radio returns to its full level.
    REQUIRE(radio.back() > 0.49f);
    REQUIRE(mixer.QueuedSamples() == 0);
    REQUIRE(mixer.Active() == false);
}

TEST_CASE("SpeechMixer consumes queued speech in order across blocks and never clips", "[translate][speech]") {
    SpeechMixer mixer;
    mixer.SetDuckAmount(0.0f);
    mixer.Push(Tone(48000, 1.0, 0.9f));
    std::size_t blocks = 0;
    while (mixer.QueuedSamples() > 0 && blocks < 100) {
        std::vector<float> radio(1024, 0.8f);
        mixer.MixInto(radio);
        for (float s : radio) REQUIRE(std::abs(s) <= 1.0f);
        ++blocks;
    }
    REQUIRE(blocks == 47); // 48000 / 1024, rounded up
}

TEST_CASE("SpeechMixer caps its queue and can be cleared", "[translate][speech]") {
    SpeechMixer mixer;
    mixer.Push(Tone(48000, 40.0, 0.1f));
    REQUIRE(mixer.QueuedSamples() <= 48000u * 30u);
    mixer.Clear();
    REQUIRE(mixer.QueuedSamples() == 0);
}

namespace {
class FakeSynth final : public ISpeechSynthesizer {
public:
    std::optional<SynthAudio> Synthesize(std::string_view text, int voice, float speed) override {
        ++calls;
        lastText = std::string(text);
        lastVoice = voice;
        lastSpeed = speed;
        SynthAudio audio;
        audio.sampleRateHz = 24000;
        audio.samples = Tone(24000, 0.5, 0.3f); // half a second at Kokoro's native rate
        return audio;
    }
    std::atomic<int> calls{0};
    std::string lastText;
    std::atomic<int> lastVoice{-1};
    std::atomic<float> lastSpeed{0};
};
} // namespace

TEST_CASE("SpeechSpeaker synthesises a sentence and delivers it to the mixer at the mixer's rate", "[translate][speech]") {
    SpeechMixer mixer;
    auto synth = std::make_shared<FakeSynth>();
    SpeechSpeaker speaker([synth](std::string&) { return synth; }, mixer, [](bool, const std::string&) {});
    REQUIRE(WaitFor([&] { return speaker.Ready(); }));
    speaker.SetVoice(11);
    speaker.SetSpeed(1.1f);
    speaker.Speak("Hello from the radio");
    REQUIRE(WaitFor([&] { return speaker.Spoken() == 1; }));
    REQUIRE(synth->lastText == "Hello from the radio");
    REQUIRE(synth->lastVoice == 11);
    REQUIRE(synth->lastSpeed > 1.09f);
    // 0.5 s at 24 kHz becomes about 0.5 s (plus a short tail) at 48 kHz.
    REQUIRE(mixer.QueuedSamples() > 22000);
    REQUIRE(mixer.QueuedSamples() < 27000);
}

TEST_CASE("SpeechSpeaker reports a voice that fails to load and drops sentences it cannot keep up with", "[translate][speech]") {
    SpeechMixer mixer;
    std::atomic<bool> failed{false};
    {
        SpeechSpeaker bad([](std::string& e) -> std::shared_ptr<ISpeechSynthesizer> { e = "no voice"; return nullptr; }, mixer,
                          [&](bool ok, const std::string& t) { if (!ok && t == "no voice") failed = true; });
        REQUIRE(WaitFor([&] { return failed.load(); }));
        bad.Speak("ignored"); // no worker any more: must not crash or block
    }
}

namespace {
// Stays inside Synthesize until let go, so a test can act while a sentence is being worked on.
class HeldSynth final : public ISpeechSynthesizer {
public:
    std::optional<SynthAudio> Synthesize(std::string_view, int, float) override {
        entered = true;
        while (!release) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        SynthAudio audio;
        audio.sampleRateHz = 48000;
        audio.samples = Tone(48000, 0.1, 0.3f);
        return audio;
    }
    std::atomic<bool> entered{false};
    std::atomic<bool> release{false};
};
} // namespace

TEST_CASE("SpeechSpeaker is idle only once it has loaded and has nothing to say", "[translate][speech]") {
    SpeechMixer mixer;
    auto synth = std::make_shared<HeldSynth>();
    SpeechSpeaker speaker([synth](std::string&) { return synth; }, mixer, [](bool, const std::string&) {});
    REQUIRE(WaitFor([&] { return speaker.Idle(); }));
    speaker.Speak("one");
    CHECK_FALSE(speaker.Idle());
    REQUIRE(WaitFor([&] { return synth->entered.load(); }));
    CHECK_FALSE(speaker.Idle()); // being worked on
    synth->release = true;
    REQUIRE(WaitFor([&] { return speaker.Idle(); }));
    CHECK(mixer.QueuedSamples() > 0);
}

TEST_CASE("SpeechSpeaker sends nothing to the mixer after Cancel, even for the sentence being worked on", "[translate][speech]") {
    SpeechMixer mixer;
    auto synth = std::make_shared<HeldSynth>();
    {
        SpeechSpeaker speaker([synth](std::string&) { return synth; }, mixer, [](bool, const std::string&) {});
        speaker.Speak("being made when the switch goes off");
        speaker.Speak("still waiting");
        REQUIRE(WaitFor([&] { return synth->entered.load(); }));
        speaker.Cancel();
        synth->release = true;
    } // joins the worker
    CHECK(mixer.QueuedSamples() == 0);
}

TEST_CASE("Voice catalogue lists models and English voices", "[translate][speech]") {
    REQUIRE(TtsModels().size() >= 2);
    for (const auto& m : TtsModels()) {
        REQUIRE(std::string(m.url).starts_with("https://"));
        REQUIRE(std::string(m.url).ends_with(m.archiveFile));
        REQUIRE(m.approxMegabytes > 50);
        // Regression test, 2026-10-03: real bug found live - VoiceModelInstalled
        // used to check the extracted model file against approxMegabytes (the
        // WHOLE archive's own download size, which also bundles dictionaries/
        // lexicons/voices.bin), so it always failed even on a perfect install.
        // modelFileApproxMegabytes must be sane AND strictly smaller than the
        // archive's own size (the model file is always a subset of the archive).
        REQUIRE(m.modelFileApproxMegabytes > 50);
        REQUIRE(m.modelFileApproxMegabytes < m.approxMegabytes);
    }
    REQUIRE(std::string(FindTtsModel("kokoro-int8").modelFile) == "model.int8.onnx");
    REQUIRE(std::string(FindTtsModel("nope").id) == "kokoro"); // default
    REQUIRE(EnglishVoices().size() >= 10);
    REQUIRE(EnglishVoices()[0].speakerId == DefaultEnglishVoiceId());
}

// Optional end-to-end check of the real Kokoro voice. Hidden by default (needs the voice model on disk).
//   HL2_KOKORO_DIR   the unpacked model folder, e.g. ...\tts\kokoro-multi-lang-v1_0
//   HL2_KOKORO_FILE  model file inside it (model.onnx or model.int8.onnx; default model.onnx)
//   HL2_KOKORO_WAV   optional: where to write the result as a 16-bit mono WAV
#include "hl2/translate/speech_synthesizer.hpp"

TEST_CASE("Kokoro voice speaks a sentence", "[.kokoro]") {
    const char* dir = std::getenv("HL2_KOKORO_DIR");
    if (!dir) SKIP("HL2_KOKORO_DIR not set");
    const char* file = std::getenv("HL2_KOKORO_FILE");
    REQUIRE(SpeechSynthesisAvailable());
    std::string error;
    const auto loadStart = std::chrono::steady_clock::now();
    auto synth = LoadKokoroSynthesizer(dir, file ? file : "model.onnx", 4, error);
    INFO(error);
    REQUIRE(synth);
    const double loadSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - loadStart).count();

    const auto start = std::chrono::steady_clock::now();
    const auto audio = synth->Synthesize("CQ CQ, this is a test of the live translation voice. Your signal is five nine.", 3, 1.0f);
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    REQUIRE(audio.has_value());
    REQUIRE(audio->sampleRateHz == 24000);
    const double length = static_cast<double>(audio->samples.size()) / audio->sampleRateHz;
    WARN("Voice loaded in " << loadSeconds << " s; spoke " << length << " s of audio in " << seconds << " s");
    REQUIRE(length > 3.0);
    REQUIRE(length < 12.0);
    REQUIRE(Peak(audio->samples) > 0.05f);

    if (const char* out = std::getenv("HL2_KOKORO_WAV")) {
        std::ofstream wav(out, std::ios::binary);
        const std::uint32_t dataBytes = static_cast<std::uint32_t>(audio->samples.size() * 2);
        auto w32 = [&](std::uint32_t v) { wav.write(reinterpret_cast<const char*>(&v), 4); };
        auto w16 = [&](std::uint16_t v) { wav.write(reinterpret_cast<const char*>(&v), 2); };
        wav.write("RIFF", 4); w32(36 + dataBytes); wav.write("WAVEfmt ", 8); w32(16); w16(1); w16(1);
        w32(static_cast<std::uint32_t>(audio->sampleRateHz)); w32(static_cast<std::uint32_t>(audio->sampleRateHz) * 2); w16(2); w16(16);
        wav.write("data", 4); w32(dataBytes);
        for (float s : audio->samples) w16(static_cast<std::uint16_t>(static_cast<std::int16_t>(std::clamp(s, -1.0f, 1.0f) * 32767.0f)));
    }
}

// ---------------------------------------------------------------------------------------------------------------
// Transmit side: the translation prompt, answer cleaning, and the optional real-model check.
// ---------------------------------------------------------------------------------------------------------------
#include "hl2/translate/text_translator.hpp"

TEST_CASE("TranslateGemma prompt matches the model's own template", "[translate][tx]") {
    const std::string p = BuildTranslateGemmaPrompt("  Hello, my name is Ray.\n", "English", "en", "French", "fr");
    REQUIRE(p.starts_with("<start_of_turn>user\nYou are a professional English (en) to French (fr) translator. "));
    REQUIRE(p.find("adhering to French grammar, vocabulary, and cultural sensitivities.\n") != std::string::npos);
    REQUIRE(p.find("Produce only the French translation, without any additional explanations or commentary. "
                   "Please translate the following English text into French:\n\n\nHello, my name is Ray.<end_of_turn>\n"
                   "<start_of_turn>model\n") != std::string::npos);
    REQUIRE(p.ends_with("<start_of_turn>model\n"));
}

TEST_CASE("CleanTranslation strips markers and flattens line breaks", "[translate][tx]") {
    REQUIRE(CleanTranslation("  Bonjour, je m'appelle Ray.<end_of_turn>\n") == "Bonjour, je m'appelle Ray.");
    REQUIRE(CleanTranslation("Ligne un\nLigne deux") == "Ligne un Ligne deux");
    REQUIRE(CleanTranslation("<eos>").empty());
}

TEST_CASE("Translation model catalogue is sane", "[translate][tx]") {
    REQUIRE(TranslationModels().size() >= 2);
    for (const auto& m : TranslationModels()) {
        REQUIRE(std::string(m.url).starts_with("https://"));
        REQUIRE(std::string(m.url).ends_with(m.fileName));
        REQUIRE(m.approxMegabytes > 1000);
    }
    REQUIRE(std::string(FindTranslationModel("translategemma-12b").id) == "translategemma-12b");
    REQUIRE(std::string(FindTranslationModel("nope").id) == "translategemma-4b");
}

// Optional: HL2_TRANSLATE_MODEL = path to a TranslateGemma .gguf. Translates a few ham-style sentences and prints them.
TEST_CASE("TranslateGemma translates English sentences", "[.translate]") {
    const char* model = std::getenv("HL2_TRANSLATE_MODEL");
    if (!model) SKIP("HL2_TRANSLATE_MODEL not set");
    REQUIRE(TextTranslationAvailable());
    std::string error;
    const auto loadStart = std::chrono::steady_clock::now();
    auto translator = LoadLlamaTranslator(model, 4, error);
    INFO(error);
    REQUIRE(translator);
    WARN("Model loaded in " << std::chrono::duration<double>(std::chrono::steady_clock::now() - loadStart).count() << " s");
    for (auto [lang, text] : std::initializer_list<std::pair<const char*, const char*>>{
             {"fr", "Good morning, this is Golf Four Alpha Bravo Charlie calling CQ. Your signal is five nine."},
             {"de", "Thank you for the contact. My name is Ray and my location is Northern Ireland."},
             {"es", "The weather here is cloudy and I am using a dipole antenna with one hundred watts."}}) {
        const auto start = std::chrono::steady_clock::now();
        const auto result = translator->Translate(text, "en", lang);
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        REQUIRE(result.has_value());
        WARN("[" << lang << "] (" << seconds << " s) " << *result);
        REQUIRE_FALSE(result->empty());
        REQUIRE(*result != text);
    }
}

// Optional full round trip for the transmit side: English -> TranslateGemma -> Kokoro voice in the target language ->
// Whisper listens to it. Passes when Whisper recognises the language that was spoken. Needs all three models:
//   HL2_TRANSLATE_MODEL, HL2_KOKORO_DIR (+ HL2_KOKORO_FILE), HL2_WHISPER_MODEL
#include "hl2/freedv/freedv_resampler.hpp"

TEST_CASE("Translated speech is recognised as the target language", "[.roundtrip]") {
    const char* tm = std::getenv("HL2_TRANSLATE_MODEL");
    const char* kd = std::getenv("HL2_KOKORO_DIR");
    const char* wm = std::getenv("HL2_WHISPER_MODEL");
    if (!tm || !kd || !wm) SKIP("model paths not set");
    const char* kf = std::getenv("HL2_KOKORO_FILE");

    std::string error;
    auto translator = LoadLlamaTranslator(tm, 4, error);
    REQUIRE(translator);
    auto recognizer = LoadWhisperRecognizer(wm, 4, error);
    REQUIRE(recognizer);

    const std::string english = "Good evening. This is a test of the translation. Your signal is five nine, and the weather here is cloudy.";
    for (const char* lang : {"fr", "es", "it", "pt", "hi", "zh"}) {
        const auto voices = VoicesForLanguage(lang);
        REQUIRE_FALSE(voices.empty());
        const auto translated = translator->Translate(english, "en", lang);
        REQUIRE(translated.has_value());
        auto synth = LoadKokoroSynthesizer(kd, kf ? kf : "model.onnx", 4, error, lang);
        INFO(error);
        REQUIRE(synth);
        const auto audio = synth->Synthesize(*translated, voices[0].speakerId, 1.0f);
        REQUIRE(audio.has_value());
        std::vector<float> pcm16;
        hl2::freedv::Resampler resampler(audio->sampleRateHz, 16000);
        resampler.Process(audio->samples, pcm16);
        const auto heard = recognizer->Recognize(pcm16, TranscribeTask::Transcribe, "auto");
        REQUIRE(heard.has_value());
        WARN("[" << lang << "] " << *translated << "\n    heard as [" << heard->language << "]: " << heard->text
                 << "  (" << static_cast<double>(audio->samples.size()) / audio->sampleRateHz << " s of speech)");
        REQUIRE(heard->language == lang);
    }
}

// ---------------------------------------------------------------------------------------------------------------
// TransmitTranslator with fake components.
// ---------------------------------------------------------------------------------------------------------------
#include "hl2/translate/transmit_translator.hpp"

namespace {
class FakeEnglishRecognizer final : public ISpeechRecognizer {
public:
    explicit FakeEnglishRecognizer(std::string text) : _text(std::move(text)) {}
    std::optional<RecognitionResult> Recognize(std::span<const float> pcm, TranscribeTask, std::string_view hint) override {
        lastSamples = pcm.size();
        lastHint = std::string(hint);
        return RecognitionResult{_text, "en"};
    }
    std::atomic<std::size_t> lastSamples{0};
    std::string lastHint;
private:
    std::string _text;
};
class FakeTranslator final : public ITextTranslator {
public:
    std::optional<std::string> Translate(std::string_view text, std::string_view from, std::string_view to) override {
        std::lock_guard l(m);
        calls.push_back(std::string(text) + "|" + std::string(from) + "|" + std::string(to));
        return std::string("[") + std::string(to) + "] " + std::string(text);
    }
    std::mutex m;
    std::vector<std::string> calls;
};
class FakeVoice final : public ISpeechSynthesizer {
public:
    std::optional<SynthAudio> Synthesize(std::string_view text, int voice, float) override {
        lastText = std::string(text);
        lastVoice = voice;
        SynthAudio a;
        a.sampleRateHz = 24000;
        a.samples = Tone(24000, 1.0, 0.1f); // quiet: should be normalised up
        return a;
    }
    std::string lastText;
    std::atomic<int> lastVoice{-1};
};
} // namespace

TEST_CASE("TransmitTranslator hears, translates, then speaks the approved text", "[translate][tx]") {
    auto rec = std::make_shared<FakeEnglishRecognizer>("  Good evening from Ireland ");
    auto tr = std::make_shared<FakeTranslator>();
    auto voice = std::make_shared<FakeVoice>();
    std::mutex m;
    std::string heard, translated, lastStatus;
    std::vector<float> speech;
    std::atomic<bool> gotSpeech{false};

    TransmitTranslator::Callbacks cb;
    cb.onStatus = [&](const std::string& t, bool) { std::lock_guard l(m); lastStatus = t; };
    cb.onTranslated = [&](const std::string& h, const std::string& t) { std::lock_guard l(m); heard = h; translated = t; };
    cb.onSpeech = [&](std::vector<float> s) { { std::lock_guard l(m); speech = std::move(s); } gotSpeech = true; };
    TransmitTranslator tx([rec](std::string&) { return rec; }, [tr](std::string&) { return tr; },
                          [voice](const std::string&, std::string&) { return voice; }, cb);
    tx.SetTarget("fr", 30, 1.0f);

    tx.Translate(Tone(48000, 2.0, 0.3f));
    REQUIRE(WaitFor([&] { std::lock_guard l(m); return !translated.empty(); }));
    {
        std::lock_guard l(m);
        REQUIRE(heard == "Good evening from Ireland");
        REQUIRE(translated == "[fr] Good evening from Ireland");
    }
    REQUIRE(rec->lastHint == "en");
    REQUIRE(rec->lastSamples > 31000); // 2 s at 16 kHz
    REQUIRE(rec->lastSamples < 33500);

    // The operator edits the text, then approves it.
    tx.Speak("Bonsoir d'Irlande");
    REQUIRE(WaitFor([&] { return gotSpeech.load(); }));
    REQUIRE(voice->lastText == "Bonsoir d'Irlande");
    REQUIRE(voice->lastVoice == 30);
    std::lock_guard l(m);
    REQUIRE(speech.size() > 46000);   // 1 s at 24 kHz became about 1 s at 48 kHz
    REQUIRE(speech.size() < 50000);
    REQUIRE(Peak(speech) > 0.85f);    // normalised up from 0.1
    REQUIRE(Peak(speech) <= 0.91f);
}

TEST_CASE("TransmitTranslator refuses too-short audio and silence-only recognitions", "[translate][tx]") {
    auto rec = std::make_shared<FakeEnglishRecognizer>("Thank you.");
    auto tr = std::make_shared<FakeTranslator>();
    std::mutex m;
    std::vector<std::string> statuses;
    std::atomic<int> translated{0};
    TransmitTranslator::Callbacks cb;
    cb.onStatus = [&](const std::string& t, bool failed) { if (failed) { std::lock_guard l(m); statuses.push_back(t); } };
    cb.onTranslated = [&](const std::string&, const std::string&) { ++translated; };
    TransmitTranslator tx([rec](std::string&) { return rec; }, [tr](std::string&) { return tr; },
                          [](const std::string&, std::string&) { return std::shared_ptr<ISpeechSynthesizer>(); }, cb);
    tx.SetTarget("es", 28, 1.0f);
    tx.Translate(Tone(48000, 0.1, 0.3f));  // a tap of the button
    REQUIRE(WaitFor([&] { std::lock_guard l(m); return statuses.size() >= 1; }));
    tx.Translate(Tone(48000, 1.5, 0.3f));  // recognised only as a stock phrase
    REQUIRE(WaitFor([&] { std::lock_guard l(m); return statuses.size() >= 2; }));
    REQUIRE(translated == 0);
    std::lock_guard l(m);
    REQUIRE(statuses[0].find("too short") != std::string::npos);
    REQUIRE(statuses[1].find("Nothing was heard") != std::string::npos);
}

TEST_CASE("TransmitTranslator reports a model that cannot be loaded and CancelPending discards results", "[translate][tx]") {
    std::mutex m;
    std::string failure;
    TransmitTranslator::Callbacks cb;
    cb.onStatus = [&](const std::string& t, bool failed) { if (failed) { std::lock_guard l(m); failure = t; } };
    TransmitTranslator tx([](std::string& e) -> std::shared_ptr<ISpeechRecognizer> { e = "no speech model"; return nullptr; },
                          [](std::string&) { return std::shared_ptr<ITextTranslator>(); },
                          [](const std::string&, std::string&) { return std::shared_ptr<ISpeechSynthesizer>(); }, cb);
    tx.Translate(Tone(48000, 1.0, 0.3f));
    REQUIRE(WaitFor([&] { std::lock_guard l(m); return !failure.empty(); }));
    REQUIRE(failure == "no speech model");
    tx.CancelPending();
    REQUIRE(WaitFor([&] { return !tx.Busy(); }));
}

TEST_CASE("SpeechMixer ducks the radio in receive-sized blocks while a voice speaks", "[translate][speech]") {
    SpeechMixer mixer;
    mixer.SetDuckAmount(0.7f);
    mixer.SetVoiceGain(1.0f);
    mixer.Push(std::vector<float>(48000 * 2, 0.0f)); // two seconds of a silent voice: only the ducking is visible
    std::vector<float> levels;
    for (int block = 0; block < 150; ++block) { // about 3.2 s of 1024-sample blocks
        std::vector<float> radio(1024, 0.5f);
        mixer.MixInto(radio);
        levels.push_back(radio.back());
    }
    REQUIRE(levels[10] < 0.2f);   // ducked to about 0.5 * 0.3 within the first blocks
    REQUIRE(levels[80] < 0.2f);   // still ducked well into the speech
    REQUIRE(levels.back() > 0.49f); // and fully back afterwards
}

// ---------------------------------------------------------------------------------------------------------------
// Calibration aid (hidden): how does a real Whisper model behave on band-limited noise, and on speech buried in it?
// Prints text / confidence / language probability / no-speech probability for each case so the "is this invented?"
// thresholds can be chosen from data.  HL2_WHISPER_MODEL and HL2_WHISPER_WAV (16 kHz mono 16-bit speech) are required.
// ---------------------------------------------------------------------------------------------------------------
namespace {

// Noise shaped like a 300-2700 Hz SSB receive passband: white noise through two one-pole filters, then a slow fade.
std::vector<float> PassbandNoise(std::size_t samples, unsigned seed, double fadeHz, double crashesPerSecond) {
    std::mt19937 gen(seed);
    std::normal_distribution<float> gauss(0.0f, 1.0f);
    std::uniform_real_distribution<double> uniform(0.0, 1.0);
    std::vector<float> v(samples);
    float lp = 0.0f, hp = 0.0f, prev = 0.0f;
    const float a = std::exp(-2.0f * static_cast<float>(kPi) * 2700.0f / 16000.0f);
    const float b = std::exp(-2.0f * static_cast<float>(kPi) * 300.0f / 16000.0f);
    double crash = 0.0;
    for (std::size_t i = 0; i < samples; ++i) {
        const float x = gauss(gen);
        lp = (1.0f - a) * x + a * lp;
        hp = b * (hp + lp - prev);
        prev = lp;
        double level = 1.0;
        if (fadeHz > 0.0) level = 0.55 + 0.45 * std::sin(2.0 * kPi * fadeHz * static_cast<double>(i) / 16000.0);
        if (uniform(gen) < crashesPerSecond / 16000.0) crash = 6.0;
        crash *= 0.9995;
        v[i] = hp * static_cast<float>(level * (1.0 + crash));
    }
    float rms = 0.0f;
    for (float s : v) rms += s * s;
    rms = std::sqrt(rms / static_cast<float>(v.size()));
    for (float& s : v) s /= rms; // unit RMS
    return v;
}

std::vector<float> ReadWav16k(const char* path) {
    std::ifstream file(path, std::ios::binary);
    std::vector<char> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    std::vector<float> pcm;
    for (std::size_t i = 44; i + 1 < bytes.size(); i += 2) {
        const auto v = static_cast<std::int16_t>(static_cast<unsigned char>(bytes[i]) | (static_cast<unsigned char>(bytes[i + 1]) << 8));
        pcm.push_back(static_cast<float>(v) / 32768.0f);
    }
    return pcm;
}

} // namespace

TEST_CASE("Whisper on noise and on speech in noise (calibration)", "[.noise]") {
    const char* model = std::getenv("HL2_WHISPER_MODEL");
    const char* wav = std::getenv("HL2_WHISPER_WAV");
    if (!model || !wav) SKIP("HL2_WHISPER_MODEL / HL2_WHISPER_WAV not set");
    std::string error;
    auto recognizer = LoadWhisperRecognizer(model, 4, error);
    REQUIRE(recognizer);
    auto report = [&](const std::string& label, const std::vector<float>& audio, const char* hint = "auto") {
        const auto r = recognizer->Recognize(audio, TranscribeTask::Transcribe, hint);
        std::ostringstream line;
        if (!r) { WARN(label << ": FAILED"); return; }
        const double seconds = static_cast<double>(audio.size()) / 16000.0;
        line << label << " | conf " << r->confidence << " lang " << r->language << " p=" << r->languageProbability
             << " nospeech " << r->noSpeechProbability << " invented=" << LooksInvented(r->text, seconds, r->confidence)
             << " | \"" << r->text << "\"";
        WARN(line.str());
    };

    const auto speech = ReadWav16k(wav);
    REQUIRE(speech.size() > 16000);
    float speechRms = 0.0f;
    for (float s : speech) speechRms += s * s;
    speechRms = std::sqrt(speechRms / static_cast<float>(speech.size()));

    // Pure noise, several kinds, several seeds.
    for (unsigned seed = 1; seed <= 4; ++seed) {
        report("steady noise " + std::to_string(seed), PassbandNoise(16000 * 4, seed, 0.0, 0.0));
        report("fading noise " + std::to_string(seed), PassbandNoise(16000 * 4, seed, 0.3, 0.0));
        report("noise + static crashes " + std::to_string(seed), PassbandNoise(16000 * 4, seed, 0.2, 3.0));
    }
    // With the language forced (the operator chose it), the language check cannot help.
    for (unsigned seed = 1; seed <= 4; ++seed) {
        report("FORCED fr, fading noise " + std::to_string(seed), PassbandNoise(16000 * 4, seed, 0.3, 0.0), "fr");
        report("FORCED de, noise + crashes " + std::to_string(seed), PassbandNoise(16000 * 4, seed, 0.2, 3.0), "de");
        report("FORCED es, steady noise " + std::to_string(seed), PassbandNoise(16000 * 4, seed, 0.0, 0.0), "es");
    }
    // Speech at several signal-to-noise ratios.
    for (double snrDb : {20.0, 10.0, 5.0, 0.0, -5.0}) {
        auto noise = PassbandNoise(speech.size(), 11, 0.2, 1.0);
        const float noiseGain = speechRms / std::pow(10.0f, static_cast<float>(snrDb) / 20.0f);
        std::vector<float> mixed(speech.size());
        for (std::size_t i = 0; i < mixed.size(); ++i) mixed[i] = speech[i] + noise[i] * noiseGain;
        report("speech at SNR " + std::to_string(static_cast<int>(snrDb)) + " dB", mixed);
    }
    report("speech alone", speech);
}

TEST_CASE("SpeechMixer softly limits a loud voice instead of hard clipping", "[translate]") {
    SpeechMixer mixer(48000);
    mixer.SetVoiceGain(3.0f);
    std::vector<float> voice(4800, 0.9f);
    mixer.Push(voice);
    std::vector<float> radio(4800, 0.0f);
    mixer.MixInto(radio);
    for (float s : radio) {
        REQUIRE(s <= 1.0f);
        REQUIRE(s > 0.95f);      // very loud, but not chopped flat at exactly 1.0 by a hard clamp
    }
}

// Calibration aid (hidden): how does a translation model handle foreign amateur-radio talk?  HL2_TRANSLATE_MODEL required.
TEST_CASE("TranslateGemma translates foreign amateur radio talk to English", "[.rxtranslate]") {
    const char* model = std::getenv("HL2_TRANSLATE_MODEL");
    if (!model) SKIP("HL2_TRANSLATE_MODEL not set");
    std::string error;
    auto translator = LoadLlamaTranslator(model, 4, error);
    REQUIRE(translator);
    for (auto [lang, text] : std::initializer_list<std::pair<const char*, const char*>>{
             {"fr", "mais je pense que oui, l'indicatif ne me parle pas."},
             {"fr", "mais je pense que oui, le callsign ne me parle pas."},
             {"fr", "Je vous donnerai votre report après. Foxtrot 4 novembre, Papa Whisky."},
             {"fr", "Bonsoir, ici l'opérateur c'est Jean-Pierre, je suis en QRP avec une antenne fil, je passe la main."},
             {"de", "Ich habe Ihr Rufzeichen nicht verstanden, bitte wiederholen Sie es. Ich gebe zurück."},
             {"it", "Il mio nominativo è India Quebec Uno Alfa Bravo. Il rapporto è cinque nove."},
             {"es", "Mi indicativo es Eco Alfa Cuatro Tango, cambio."},
             {"ru", "Мой позывной Ромео Уиски один Альфа, приём."}}) {
        const auto start = std::chrono::steady_clock::now();
        const auto result = translator->Translate(text, lang, "en");
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        REQUIRE(result.has_value());
        WARN("[" << lang << "] (" << seconds << " s) " << text << "  =>  " << *result);
    }
}

TEST_CASE("ApplyRadioGlossary turns foreign radio words into English radio terms", "[translate]") {
    REQUIRE(ApplyRadioGlossary("mais je pense que oui, l'indicatif ne me parle pas.", "fr") == "mais je pense que oui, le callsign ne me parle pas.");
    REQUIRE(ApplyRadioGlossary("Mi indicativo es Eco Alfa Cuatro Tango, cambio.", "es") == "Mi callsign es Eco Alfa Cuatro Tango, over.");
    REQUIRE(ApplyRadioGlossary("Bonsoir, je passe la main.", "fr") == "Bonsoir, over.");
    // "over" phrases only count at the end of the turn; ordinary speech is left alone.
    REQUIRE(ApplyRadioGlossary("El cambio de hora es ma\xC3\xB1" "ana.", "es") == "El cambio de hora es ma\xC3\xB1" "ana.");
    REQUIRE(ApplyRadioGlossary("Mi indicativo es Eco Alfa, cambio y fuera.", "es") == "Mi callsign es Eco Alfa, over and out.");
    // Whole words only, and only for the language spoken.
    REQUIRE(ApplyRadioGlossary("indicatifs", "fr") == "indicatifs");
    REQUIRE(ApplyRadioGlossary("indicatif", "en") == "indicatif");
    REQUIRE(ApplyRadioGlossary("Bonsoir", "") == "Bonsoir");
}

TEST_CASE("LiveTranslator flags moderately sure captions as uncertain", "[translate]") {
    for (auto [confidence, expectUncertain] : std::initializer_list<std::pair<float, bool>>{{0.9f, false}, {0.55f, true}}) {
        auto fake = std::make_shared<FakeRecognizer>("Bonjour tout le monde");
        fake->confidence = confidence;
        auto model = std::make_shared<FakeTextTranslator>(std::string("Hello everyone."));
        std::mutex mutex;
        std::vector<CaptionEvent> captions;
        LiveTranslator translator([fake](std::string&) { return fake; },
                                  [&](const CaptionEvent& e) { std::lock_guard l(mutex); captions.push_back(e); },
                                  [](TranslatorState, const std::string&) {}, {}, [model](std::string&) { return model; });
        REQUIRE(WaitFor([&] { return translator.State() == TranslatorState::Listening; }));
        Feed(translator, Phrase48k());
        REQUIRE(WaitFor([&] { std::lock_guard l(mutex); return !captions.empty(); }));
        std::lock_guard l(mutex);
        REQUIRE(captions[0].uncertain == expectUncertain);
    }
}

TEST_CASE("SpeechMixer with a larger queue holds a whole 60 second replay and plays it in order", "[translate][replay]") {
    SpeechMixer mixer(48000, 125);
    std::vector<float> clip(48000 * 60);
    for (std::size_t i = 0; i < clip.size(); ++i) clip[i] = 0.5f * std::sin(static_cast<float>(i) * 0.05f);
    mixer.Push(clip);
    REQUIRE(mixer.QueuedSamples() == clip.size());          // nothing cut off (the default queue keeps only 30 s)
    std::vector<float> radio(4800, 0.0f);
    mixer.MixInto(radio);
    for (std::size_t i = 0; i < radio.size(); ++i) REQUIRE(std::abs(radio[i] - clip[i]) < 1e-4f);
    REQUIRE(mixer.QueuedSamples() == clip.size() - radio.size());
    mixer.Clear();
    REQUIRE_FALSE(mixer.QueuedSamples() > 0);
}

#include "hl2/translate/announcement.hpp"

TEST_CASE("SpokenFrequency reads a frequency for the voice", "[translate][announce]") {
    REQUIRE(SpokenFrequency(7.195) == "7 point one nine five megahertz");
    REQUIRE(SpokenFrequency(14.2) == "14 point two megahertz");
    REQUIRE(SpokenFrequency(28.0) == "28 megahertz");
    REQUIRE(SpokenFrequency(3.5735) == "3 point five seven three five megahertz");
}

TEST_CASE("SpokenMode and SpokenSignal read the mode and S-meter", "[translate][announce]") {
    REQUIRE(SpokenMode("USB") == "upper sideband");
    REQUIRE(SpokenMode("LSB") == "lower sideband");
    REQUIRE(SpokenMode("CW-U") == "C W");
    REQUIRE(SpokenMode("DIGU") == "digital");
    REQUIRE(SpokenMode("XYZ") == "XYZ");

    REQUIRE(SpokenSignal(-73.0) == "S nine");
    REQUIRE(SpokenSignal(-53.0) == "S nine plus 20 dB");
    REQUIRE(SpokenSignal(-79.0) == "S eight");
    REQUIRE(SpokenSignal(-97.0) == "S five");
    REQUIRE(SpokenSignal(-103.0) == "S four");
    REQUIRE(SpokenSignal(-121.0) == "S one");
    REQUIRE(SpokenSignal(-140.0) == "S zero");
}

TEST_CASE("BuildAnnouncement puts it together", "[translate][announce]") {
    REQUIRE(BuildAnnouncement(7.195, "USB", -85.0, true) == "7 point one nine five megahertz, upper sideband, signal S seven.");
    REQUIRE(BuildAnnouncement(14.2, "LSB", -85.0, false) == "14 point two megahertz, lower sideband.");
}

#include "hl2/translate/note_dictator.hpp"

namespace {
// Audio that is loud enough not to count as a muted microphone (the fake recogniser ignores the content).
std::vector<float> MicAudio(double seconds) {
    std::vector<float> v(static_cast<std::size_t>(48000 * seconds));
    for (std::size_t i = 0; i < v.size(); ++i) v[i] = 0.2f * static_cast<float>(std::sin(static_cast<double>(i) * 0.05));
    return v;
}

class NoteFake final : public ISpeechRecognizer {
public:
    NoteFake(std::string text, float confidence, float languageProbability)
        : _text(std::move(text)), _confidence(confidence), _languageProbability(languageProbability) {}
    std::optional<RecognitionResult> Recognize(std::span<const float>, TranscribeTask, std::string_view hint) override {
        lastHint = std::string(hint);
        RecognitionResult r{_text, "en", _confidence};
        r.languageProbability = _languageProbability;
        return r;
    }
    std::string lastHint;
private:
    std::string _text;
    float _confidence, _languageProbability;
};

NoteDictator::Result RunNote(std::shared_ptr<ISpeechRecognizer> recogniser, std::vector<float> audio, std::string hint = "en") {
    std::mutex mutex;
    std::optional<NoteDictator::Result> result;
    NoteDictator dictator([recogniser](std::string&) { return recogniser; },
                          [&](const NoteDictator::Result& r) { std::lock_guard l(mutex); result = r; });
    dictator.Transcribe(std::move(audio), hint);
    REQUIRE(WaitFor([&] { std::lock_guard l(mutex); return result.has_value(); }));
    std::lock_guard l(mutex);
    return *result;
}
} // namespace

TEST_CASE("NoteDictator turns a clear spoken note into text", "[translate][notes]") {
    auto fake = std::make_shared<NoteFake>("  Name is Ray,   QTH  Belfast, five nine both ways. ", 0.9f, 0.99f);
    const auto r = RunNote(fake, MicAudio(4.0), "en");
    REQUIRE(r.ok);
    REQUIRE(r.text == "Name is Ray, QTH Belfast, five nine both ways.");
    REQUIRE(fake->lastHint == "en");
}

TEST_CASE("NoteDictator explains instead of guessing when there is no usable audio", "[translate][notes]") {
    auto fake = std::make_shared<NoteFake>("Hello", 0.9f, 0.99f);
    const auto tooShort = RunNote(fake, MicAudio(0.1));
    REQUIRE_FALSE(tooShort.ok);
    REQUIRE(tooShort.message.find("No microphone audio") != std::string::npos);
    const auto silent = RunNote(fake, std::vector<float>(48000 * 2, 0.0f));
    REQUIRE_FALSE(silent.ok);
    REQUIRE(silent.message.find("silent") != std::string::npos);
}

TEST_CASE("NoteDictator drops doubtful recognitions", "[translate][notes]") {
    REQUIRE_FALSE(RunNote(std::make_shared<NoteFake>("Thank you.", 0.9f, 0.99f), MicAudio(3.0)).ok);            // stock hallucination
    REQUIRE_FALSE(RunNote(std::make_shared<NoteFake>("Name is Ray", 0.2f, 0.99f), MicAudio(3.0)).ok);           // unsure of the words
    REQUIRE_FALSE(RunNote(std::make_shared<NoteFake>("Name is Ray", 0.9f, 0.1f), MicAudio(3.0)).ok);            // static: no language fits
    const auto loop = RunNote(std::make_shared<NoteFake>("Name is Ray, roger, roger, roger, roger, roger, roger", 0.9f, 0.99f), MicAudio(6.0));
    REQUIRE(loop.ok);                                                                                          // the loop is trimmed, the real note kept
    REQUIRE(loop.text == "Name is Ray, roger");
}

TEST_CASE("NoteDictator reports a model that will not load", "[translate][notes]") {
    std::mutex mutex;
    std::optional<NoteDictator::Result> result;
    NoteDictator dictator([](std::string& error) -> std::shared_ptr<ISpeechRecognizer> { error = "no model"; return nullptr; },
                          [&](const NoteDictator::Result& r) { std::lock_guard l(mutex); result = r; });
    dictator.Transcribe(MicAudio(2.0), "en");
    REQUIRE(WaitFor([&] { std::lock_guard l(mutex); return result.has_value(); }));
    std::lock_guard l(mutex);
    REQUIRE_FALSE(result->ok);
    REQUIRE(result->message == "no model");
}

#include "hl2/translate/voice_commands.hpp"

namespace {
VoiceCommand Cmd(const char* text) { return ParseVoiceCommand(text); }
}

TEST_CASE("ParseSpokenNumber reads numbers in words and digits", "[translate][voice]") {
    auto num = [](std::vector<std::string> words) {
        double v = -1;
        REQUIRE(ParseSpokenNumber(words, v));
        return v;
    };
    REQUIRE(num({"7.195"}) == 7.195);
    REQUIRE(num({"14200"}) == 14200);
    REQUIRE(num({"seven", "point", "one", "nine", "five"}) == 7.195);
    REQUIRE(num({"fourteen", "point", "two"}) == 14.2);
    REQUIRE(num({"forty"}) == 40);
    REQUIRE(num({"one", "hundred", "and", "sixty"}) == 160);
    REQUIRE(num({"a", "hundred"}) == 100);
    REQUIRE(num({"seven", "one", "nine", "five"}) == 7195);
    REQUIRE(num({"seventy", "five"}) == 75);
    REQUIRE(num({"three", "point", "five", "seven", "three"}) == 3.573);
    double v = 0;
    REQUIRE_FALSE(ParseSpokenNumber({"banana"}, v));
    REQUIRE_FALSE(ParseSpokenNumber({}, v));
    REQUIRE_FALSE(ParseSpokenNumber({"seven", "point"}, v));
}

TEST_CASE("ParseVoiceCommand tunes to frequencies", "[translate][voice]") {
    auto c = Cmd("Tune to seven point one nine five.");
    REQUIRE(c.action == VoiceAction::TuneFrequency);
    REQUIRE(std::abs(c.number - 7.195) < 1e-9);
    REQUIRE(std::abs(Cmd("tune to 14.2").number - 14.2) < 1e-9);
    c = Cmd("go to seven one nine five kilohertz");
    REQUIRE(c.action == VoiceAction::TuneFrequency);
    REQUIRE(std::abs(c.number - 7.195) < 1e-9);
    c = Cmd("Please tune to 14200");
    REQUIRE(c.action == VoiceAction::TuneFrequency);
    REQUIRE(std::abs(c.number - 14.2) < 1e-9);
    REQUIRE(Cmd("seven point one nine five").action == VoiceAction::TuneFrequency);   // a spoken decimal is enough
    REQUIRE(Cmd("tune to two hundred megahertz").action == VoiceAction::None);        // out of range
    REQUIRE(Cmd("seven").action == VoiceAction::None);                                // a bare number is not a command
}

TEST_CASE("ParseVoiceCommand survives absurdly long numbers and huge steps", "[translate][voice]") {
    const std::string longDigits(400, '9');   // std::stod throws on this; a recogniser could produce it
    REQUIRE_NOTHROW(ParseVoiceCommand("tune to " + longDigits));
    REQUIRE_NOTHROW(ParseVoiceCommand("volume " + longDigits));
    REQUIRE_NOTHROW(ParseVoiceCommand(longDigits + "m"));
    REQUIRE(Cmd(("tune to " + longDigits).c_str()).action == VoiceAction::None);   // out of the radio's range: not a command
    const auto step = ParseVoiceCommand("up " + longDigits + " megahertz");
    REQUIRE(step.action == VoiceAction::StepFrequency);
    REQUIRE(std::abs(step.number) <= 60'000'000.0);
}

TEST_CASE("ParseVoiceCommand selects bands, modes and steps", "[translate][voice]") {
    REQUIRE(Cmd("forty metres").action == VoiceAction::SelectBand);
    REQUIRE(Cmd("forty metres").number == 40);
    REQUIRE(Cmd("Go to twenty meters.").number == 20);
    REQUIRE(Cmd("20m").number == 20);
    REQUIRE(Cmd("band eighty").number == 80);
    REQUIRE(Cmd("one hundred and sixty metres").number == 160);
    REQUIRE(Cmd("next band").action == VoiceAction::StepBand);
    REQUIRE(Cmd("next band").number == 1);
    REQUIRE(Cmd("previous band").number == -1);

    REQUIRE(Cmd("upper sideband").text == "USB");
    REQUIRE(Cmd("Switch to LSB.").text == "LSB");
    REQUIRE(Cmd("C W").text == "CW");
    REQUIRE(Cmd("AM").text == "AM");
    REQUIRE(Cmd("f m").text == "FM");
    REQUIRE(Cmd("digital").text == "DIG");

    auto up = Cmd("up one kilohertz");
    REQUIRE(up.action == VoiceAction::StepFrequency);
    REQUIRE(up.number == 1000);
    REQUIRE(Cmd("down a hundred hertz").number == -100);
    REQUIRE(Cmd("tune up").number == 1000);                                            // default step
    REQUIRE(Cmd("down five kilohertz").number == -5000);
}

TEST_CASE("ParseVoiceCommand handles volume and receiver settings", "[translate][voice]") {
    REQUIRE(Cmd("volume up").action == VoiceAction::VolumeChange);
    REQUIRE(Cmd("louder").number == 10);
    REQUIRE(Cmd("quieter").number == -10);
    REQUIRE(Cmd("volume down").number == -10);
    auto v = Cmd("set volume to seventy five percent");
    REQUIRE(v.action == VoiceAction::VolumeSet);
    REQUIRE(v.number == 75);
    REQUIRE(Cmd("volume fifty").number == 50);
    REQUIRE(Cmd("mute").flag);
    REQUIRE_FALSE(Cmd("unmute").flag);
    REQUIRE(Cmd("unmute").action == VoiceAction::Mute);

    REQUIRE(Cmd("noise reduction on").action == VoiceAction::NoiseReduction);
    REQUIRE(Cmd("noise reduction on").flag);
    REQUIRE_FALSE(Cmd("Turn noise reduction off").flag);
    REQUIRE(Cmd("noise blanker on").action == VoiceAction::NoiseBlanker);
    REQUIRE(Cmd("auto notch off").action == VoiceAction::AutoNotch);
    REQUIRE(Cmd("narrower").action == VoiceAction::FilterNarrower);
    REQUIRE(Cmd("wider filter").action == VoiceAction::FilterWider);
}

TEST_CASE("ParseVoiceCommand reads things out and controls replay and captions", "[translate][voice]") {
    REQUIRE(Cmd("What is the frequency?").action == VoiceAction::ReadFrequency);
    REQUIRE(Cmd("What's the signal").action == VoiceAction::ReadSignal);
    REQUIRE(Cmd("S meter").action == VoiceAction::ReadSignal);
    REQUIRE(Cmd("status").action == VoiceAction::ReadStatus);
    REQUIRE(Cmd("band conditions").action == VoiceAction::ReadBandConditions);
    REQUIRE(Cmd("how are the conditions").action == VoiceAction::ReadBandConditions);
    REQUIRE(Cmd("what did they say").action == VoiceAction::ReadCaptions);
    REQUIRE(Cmd("read the captions").action == VoiceAction::ReadCaptions);
    REQUIRE(Cmd("who is on").action == VoiceAction::ReadStations);
    REQUIRE(Cmd("captions on").action == VoiceAction::CaptionsOnOff);
    REQUIRE(Cmd("captions on").flag);
    REQUIRE_FALSE(Cmd("captions off").flag);
    REQUIRE(Cmd("translation off").action == VoiceAction::SpokenTranslationOnOff);

    REQUIRE(Cmd("replay").action == VoiceAction::ReplayLast);
    REQUIRE(Cmd("replay").number == 30);
    REQUIRE(Cmd("replay sixty seconds").number == 60);
    REQUIRE(Cmd("replay last ten seconds").number == 10);
    REQUIRE(Cmd("replay one minute").number == 60);
    REQUIRE(Cmd("stop replay").action == VoiceAction::StopReplay);

    REQUIRE(Cmd("help").action == VoiceAction::Help);
    REQUIRE(Cmd("what can I say").action == VoiceAction::Help);
    REQUIRE(Cmd("repeat").action == VoiceAction::Repeat);
    REQUIRE(Cmd("say again").action == VoiceAction::Repeat);
    REQUIRE(Cmd("stop").action == VoiceAction::StopSpeaking);
    REQUIRE(Cmd("quiet").action == VoiceAction::StopSpeaking);
}

TEST_CASE("ParseVoiceCommand never turns speech into a transmission", "[translate][voice]") {
    for (const char* text : {"transmit", "start transmitting", "PTT", "push to talk PTT on", "key the transmitter", "send a carrier", "tune", "tune the antenna",
                             "start tuning", "vox on", "MOX"}) {
        INFO(text);
        REQUIRE(ParseVoiceCommand(text).action == VoiceAction::RefusedTransmit);
    }
    // ...but ordinary tuning still works.
    REQUIRE(Cmd("tune up").action == VoiceAction::StepFrequency);
    REQUIRE(Cmd("tune to seven point two").action == VoiceAction::TuneFrequency);
}

TEST_CASE("ParseVoiceCommand refuses antenna tuning regardless of word order, not just an exact phrase", "[translate][voice]") {
    // "tune up the antenna" used to slip past the refusal entirely: the exact
    // four-word phrase match could never fire because Tokenize's own filler
    // list strips "the" before any matching runs, and it fell through to the
    // frequency-stepping block instead (Has(words,"up") is true) - a real
    // bug this test pins down.
    for (const char* text : {"tune up the antenna", "tune the antenna now", "please tune antenna"}) {
        INFO(text);
        REQUIRE(ParseVoiceCommand(text).action == VoiceAction::RefusedTransmit);
    }
}

TEST_CASE("ParseVoiceCommand does nothing on a negated command rather than executing its opposite", "[translate][voice]") {
    for (const char* text : {"dont tune to seven point one", "no dont transmit", "cant tune up", "wont key the transmitter"}) {
        INFO(text);
        REQUIRE(ParseVoiceCommand(text).action == VoiceAction::None);
    }
}

TEST_CASE("ParseVoiceCommand scales a megahertz frequency step correctly, not as if it were hertz", "[translate][voice]") {
    const auto up = Cmd("move up one megahertz");
    REQUIRE(up.action == VoiceAction::StepFrequency);
    REQUIRE(up.number == Catch::Approx(1000000.0));
    const auto down = Cmd("down two mhz");
    REQUIRE(down.action == VoiceAction::StepFrequency);
    REQUIRE(down.number == Catch::Approx(-2000000.0));
}

TEST_CASE("ParseVoiceCommand parses a spoken \"for\" as the digit four in a frequency", "[translate][voice]") {
    // "for" is a common ASR rendering of "four". Compare against the
    // all-digits spelling to confirm both parse identically.
    const auto spelledOut = Cmd("tune to one four two zero zero");
    REQUIRE(spelledOut.action == VoiceAction::TuneFrequency);
    REQUIRE(spelledOut.number == Catch::Approx(14.2));
    const auto withFor = Cmd("tune to one for two zero zero");
    REQUIRE(withFor.action == VoiceAction::TuneFrequency);
    REQUIRE(withFor.number == Catch::Approx(14.2));
}

TEST_CASE("ParseVoiceCommand ignores what is not a command", "[translate][voice]") {
    REQUIRE(Cmd("").action == VoiceAction::None);
    REQUIRE(Cmd("   ").action == VoiceAction::None);
    REQUIRE(Cmd("Thank you.").action == VoiceAction::None);
    REQUIRE(Cmd("the quick brown fox").action == VoiceAction::None);
    REQUIRE(Cmd("banana").action == VoiceAction::None);
    REQUIRE_FALSE(VoiceCommandHelpText().empty());
}

TEST_CASE("NoteDictator judges a spoken command more leniently than a note, and tags the result", "[translate][notes][voice]") {
    auto run = [](NoteDictator::Purpose purpose, float confidence, float languageProbability) {
        auto fake = std::make_shared<NoteFake>("Forty metres", confidence, languageProbability);
        std::mutex mutex;
        std::optional<NoteDictator::Result> result;
        NoteDictator dictator([fake](std::string&) { return fake; }, [&](const NoteDictator::Result& r) { std::lock_guard l(mutex); result = r; });
        dictator.Transcribe(MicAudio(1.2), "en", purpose);
        REQUIRE(WaitFor([&] { std::lock_guard l(mutex); return result.has_value(); }));
        std::lock_guard l(mutex);
        return *result;
    };
    const auto command = run(NoteDictator::Purpose::Command, 0.35f, 0.3f);
    REQUIRE(command.ok);
    REQUIRE(command.purpose == NoteDictator::Purpose::Command);
    const auto note = run(NoteDictator::Purpose::Note, 0.35f, 0.3f);
    REQUIRE_FALSE(note.ok);
    REQUIRE(note.purpose == NoteDictator::Purpose::Note);
    REQUIRE_FALSE(run(NoteDictator::Purpose::Command, 0.35f, 0.05f).ok);   // static is still refused
}

TEST_CASE("A chosen language yields to a confidently detected one, but never on static", "[translate][language]") {
    // Set to English while the station is Hungarian: English is nearly impossible, Hungarian is certain -> use Hungarian.
    REQUIRE(PreferDetectedLanguage(0.01f, 0.97f));
    REQUIRE(PreferDetectedLanguage(0.10f, 0.80f));
    // The chosen language is plausible (or is the detected one anyway): keep it.
    REQUIRE_FALSE(PreferDetectedLanguage(0.60f, 0.95f));
    REQUIRE_FALSE(PreferDetectedLanguage(0.16f, 0.95f));
    // Static: no language is confidently detected (0.3-0.5), so the chosen one stays and the caption is refused as doubtful.
    REQUIRE_FALSE(PreferDetectedLanguage(0.02f, 0.45f));
    REQUIRE_FALSE(PreferDetectedLanguage(0.02f, 0.79f));
}

TEST_CASE("StripTranslatorChatter removes what the translation model added", "[translate][cleanup]") {
    // A lead-in.
    REQUIRE(StripTranslatorChatter("Here's what's happening: It's for Lorenzo, go Lorenzo.", "Va para Lorenzo, adelante Lorenzo.") ==
            "It's for Lorenzo, go Lorenzo.");
    // Quotation marks round the whole sentence, only when the speaker did not quote anything.
    REQUIRE(StripTranslatorChatter("\"Damn, Alvarito, you fell all the way down.\"", "Hostias, Alvarito, se te ha caído.") ==
            "Damn, Alvarito, you fell all the way down.");
    REQUIRE(StripTranslatorChatter("He said \"no\" and \"yes\".", "Dijo no y si.") == "He said \"no\" and \"yes\".");
    // An added explanation in brackets goes; brackets the speaker produced stay.
    REQUIRE(StripTranslatorChatter("Since I don't use RTTY (radio teletype), I removed them.", "Comme je ne fais pas de RTTY, je les virais.") ==
            "Since I don't use RTTY, I removed them.");
    REQUIRE(StripTranslatorChatter("Call sign (F4ABC) again.", "Indicatif (F4ABC) encore.") == "Call sign (F4ABC) again.");
    // Plain translations are untouched.
    REQUIRE(StripTranslatorChatter("It is strange. I have more spots in RTTY than in FT8.", "C'est bizarre.") ==
            "It is strange. I have more spots in RTTY than in FT8.");
    // Unbalanced brackets are left alone.
    REQUIRE(StripTranslatorChatter("Well (maybe", "Bon.") == "Well (maybe");
}

TEST_CASE("ApplyRadioGlossary keeps amateur-radio terms as radio terms", "[translate][glossary]") {
    // A DX "spot" is not an advertisement, whatever the language.
    REQUIRE(ApplyRadioGlossary("J'ai plus de spots en RTTY qu'en FT8.", "fr") == "J'ai plus de DX spots en RTTY qu'en FT8.");
    REQUIRE(ApplyRadioGlossary("Attends, je regarde sur le cluster.", "fr") == "Attends, je regarde sur le DX cluster.");
    REQUIRE(ApplyRadioGlossary("Attends, je regarde sur le DX cluster.", "fr") == "Attends, je regarde sur le DX cluster.");   // no "DX DX"
    REQUIRE(ApplyRadioGlossary("Il y a un relais sur 145 et une balise.", "fr") == "Il y a un repeater sur 145 et une beacon.");
    // Spanish "go ahead", both mid-sentence (before a name) and at the end.
    REQUIRE(ApplyRadioGlossary("Va para Lorenzo, adelante Lorenzo.", "es") == "Va para Lorenzo, go ahead Lorenzo.");
    REQUIRE(ApplyRadioGlossary("Adelante a uno justo Bravo Tango.", "es") == "go ahead a uno justo Bravo Tango.");
    // Turn-over phrases only at the end.
    REQUIRE(ApplyRadioGlossary("Muchas gracias por la llamada, \xC3\xA0 vous.", "fr") == "Muchas gracias por la llamada, over.");
    REQUIRE(ApplyRadioGlossary("Je vais \xC3\xA0 vous donner un rapport.", "fr") == "Je vais \xC3\xA0 vous donner un rapport.");
    REQUIRE(ApplyRadioGlossary("Vielen Dank, bitte kommen.", "de") == "Vielen Dank, over.");
    REQUIRE(ApplyRadioGlossary("Ich gebe dir 59 Rapport.", "de") == "Ich gebe dir 59 signal report.");
    REQUIRE(ApplyRadioGlossary("Avanti Roma uno.", "it") == "go ahead Roma uno.");
    // Only for the language spoken.
    REQUIRE(ApplyRadioGlossary("adelante", "fr") == "adelante");
}

namespace {
class CountingTranslator final : public ITextTranslator {
public:
    int calls = 0;
    bool failNext = false;
    std::optional<std::string> Translate(std::string_view text, std::string_view, std::string_view) override {
        ++calls;
        if (failNext) { failNext = false; return std::nullopt; }
        return std::string("en:") + std::string(text);
    }
};
} // namespace

TEST_CASE("The translation cache answers repeats without asking the model, and never remembers failures", "[translate][cache]") {
    auto inner = std::make_shared<CountingTranslator>();
    auto cached = MakeCachingTranslator(inner, 2);

    REQUIRE(*cached->Translate("bonjour", "fr", "en") == "en:bonjour");
    REQUIRE(*cached->Translate("bonjour", "fr", "en") == "en:bonjour");
    REQUIRE(inner->calls == 1);

    // Different languages are a different question.
    (void)cached->Translate("bonjour", "es", "en");
    REQUIRE(inner->calls == 2);

    // Least recently used goes first when full (capacity 2): "bonjour fr" is oldest, so it must be asked again.
    (void)cached->Translate("merci", "fr", "en");
    REQUIRE(inner->calls == 3);
    (void)cached->Translate("bonjour", "fr", "en");
    REQUIRE(inner->calls == 4);

    // A failure is not stored: the next ask reaches the model again.
    inner->failNext = true;
    REQUIRE_FALSE(cached->Translate("salut", "fr", "en").has_value());
    REQUIRE(*cached->Translate("salut", "fr", "en") == "en:salut");

    REQUIRE(MakeCachingTranslator(nullptr) == nullptr);
}
