#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace hl2::translate {

enum class TranscribeTask {
    Transcribe,          ///< Text in the language that was spoken.
    TranslateToEnglish,  ///< English text, whatever language was spoken.
};

struct RecognitionResult {
    std::string text;       ///< UTF-8.
    std::string language;   ///< ISO 639-1 code of the detected (or given) spoken language, e.g. "fr"; may be empty.
    float confidence = 1.0f; ///< 0..1, mean probability of the words kept; 1 when the recogniser cannot tell.
    float languageProbability = 1.0f; ///< How sure the recogniser was of the language when it had to detect it (1 when it was given).
    float noSpeechProbability = 0.0f; ///< Highest "this is not speech" probability among the segments.
    std::string languageNote; ///< Set when the language the operator asked for was not used (for the log).
};

/// Turns one spoken utterance into text. Implementations may be slow (seconds); callers run them on a worker thread.
/// A language chosen by the operator is a preference, not a fact about the audio. When the chosen language is very unlikely
/// (the audio is clearly something else) and another language is detected with confidence, the detected one is used - otherwise a
/// station in another language than the one set is silently thrown away as doubtful. Static never gets a confident detection
/// (0.3-0.5 against 0.99 for real speech), so it is still refused.
[[nodiscard]] inline bool PreferDetectedLanguage(float givenProbability, float detectedProbability) {
    return givenProbability < 0.15f && detectedProbability >= 0.8f;
}

class ISpeechRecognizer {
public:
    virtual ~ISpeechRecognizer() = default;

    /// `pcm16k`: mono float samples at 16 kHz, one utterance. `languageHint`: an ISO code such as "de", or empty /
    /// "auto" to detect it. Returns nullopt if recognition failed (not if it merely heard nothing - that is an empty
    /// text).
    [[nodiscard]] virtual std::optional<RecognitionResult> Recognize(std::span<const float> pcm16k, TranscribeTask task,
                                                                    std::string_view languageHint) = 0;

    /// Optional: words the next utterances are likely to contain (a vocabulary hint that makes a recogniser far better at short
    /// commands and callsigns). Empty clears it. Recognisers that cannot use it ignore it.
    virtual void SetInitialPrompt(const std::string& prompt) { (void)prompt; }
};

/// True for the stock phrases speech recognisers invent from silence or static ("Thank you.", "[BLANK_AUDIO]",
/// "Subtitles by ...", music notes, ...). Such results are dropped rather than shown as captions.
[[nodiscard]] bool IsLikelyHallucination(std::string_view text);

/// True when a recognition is too doubtful or implausible to show: a stock hallucination, very low confidence, more text than
/// anyone could speak in that time, or a phrase repeating in a loop (the signature of a recogniser inventing words from noise).
[[nodiscard]] bool LooksInvented(std::string_view text, double audioSeconds, float confidence);

/// Recognisers sometimes get stuck in a loop and repeat one phrase until the audio ends ("record, record, record, ..."), usually after
/// some genuine speech. Returns the text up to and including the FIRST occurrence of a phrase that repeats, dropping the loop; text
/// without such a loop is returned unchanged. Works for spaced (words) and unspaced (Chinese, Japanese) text.
[[nodiscard]] std::string TrimRepetition(std::string_view text);

/// Trims spaces and control characters from both ends and collapses runs of whitespace.
[[nodiscard]] std::string CleanCaptionText(std::string_view text);

} // namespace hl2::translate
