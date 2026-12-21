#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace hl2::translate {

/// Translates text from one language to another. Slow (up to a second or two), so callers use a worker thread.
class ITextTranslator {
public:
    virtual ~ITextTranslator() = default;

    /// `fromCode` / `toCode` are ISO 639-1 codes ("en", "fr", ...). Returns nullopt on failure; an empty result means the
    /// model produced nothing usable.
    [[nodiscard]] virtual std::optional<std::string> Translate(std::string_view text, std::string_view fromCode,
                                                               std::string_view toCode) = 0;
};

/// A translation model the user can download (TranslateGemma in GGUF format). Fetched on request, never bundled.
struct TranslationModelInfo {
    const char* id;
    const char* label;
    const char* fileName;
    const char* url;
    int approxMegabytes;
    const char* sha256;   ///< The file's published SHA-256 (hex); the download is discarded if it does not match.
};

[[nodiscard]] std::span<const TranslationModelInfo> TranslationModels();
/// The model with this id, or the first (smaller) one if unknown.
[[nodiscard]] const TranslationModelInfo& FindTranslationModel(std::string_view id);

/// The exact prompt TranslateGemma was trained on (source language `fromName`/`fromCode`, target `toName`/`toCode`,
/// the text to translate), including the turn markers. The tokenizer adds the start-of-text token itself.
[[nodiscard]] std::string BuildTranslateGemmaPrompt(std::string_view text, std::string_view fromName, std::string_view fromCode,
                                                    std::string_view toName, std::string_view toCode);

/// Amateur-radio words a general translation model gets wrong ("indicatif" is a callsign, not the indicative mood; "cambio" or
/// "приём" at the end of a turn means "over", not "change" or "receiving"). They are replaced by their English radio terms before the
/// text is translated. `fromCode` is the ISO code of the spoken language; other languages are returned unchanged.
[[nodiscard]] std::string ApplyRadioGlossary(std::string_view text, std::string_view fromCode);

/// Removes the end-of-turn marker, quotes and surrounding whitespace a model sometimes wraps around its answer.
[[nodiscard]] std::string CleanTranslation(std::string_view raw);

/// Removes what a translation model adds around the translation itself: a lead-in such as "Here's what's happening:", quotation marks
/// wrapped round the whole sentence, and explanatory (bracketed) notes that were not in the original. The original text is needed to
/// tell an added note from brackets the speaker actually produced.
[[nodiscard]] std::string StripTranslatorChatter(std::string_view translation, std::string_view original);

/// True when this build contains the translation engine (llama.cpp).
[[nodiscard]] bool TextTranslationAvailable();

/// Loads a TranslateGemma GGUF model; returns nullptr with `error` filled in on failure. Uses the graphics card when
/// there is one (all layers offloaded), otherwise the processor. `threads` = 0 chooses automatically.
[[nodiscard]] std::shared_ptr<ITextTranslator> LoadLlamaTranslator(const std::string& modelPath, int threads,
                                                                   std::string& error);

/// Wraps `inner` so a sentence translated before (same text, same languages) is answered from memory instead of by the model:
/// stock phrases ("CQ", "73", "over") and a station repeating itself come back instantly and do not queue behind the model.
/// Keeps the `capacity` most recently used translations; failures and empty results are not remembered. Returns nullptr for nullptr.
[[nodiscard]] std::shared_ptr<ITextTranslator> MakeCachingTranslator(std::shared_ptr<ITextTranslator> inner, std::size_t capacity = 256);

} // namespace hl2::translate
