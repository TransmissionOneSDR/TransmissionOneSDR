#pragma once

#include <span>
#include <string>
#include <string_view>

namespace hl2::translate {

/// A downloadable voice model (Kokoro v1.0, packaged for sherpa-onnx). Not bundled with the program: fetched on request.
struct TtsModelInfo {
    const char* id;
    const char* label;
    const char* archiveFile;     ///< File name of the .tar.bz2 download.
    const char* url;
    const char* folderName;      ///< Folder the archive unpacks to.
    const char* modelFile;       ///< ONNX file inside that folder.
    int approxMegabytes;         ///< Size of the DOWNLOAD (the whole .tar.bz2 archive) - used for the progress/size UI
                                  ///< and the post-download sanity check, never for checking the extracted model file's
                                  ///< own size (see modelFileApproxMegabytes - 2026-10-03 bug fix: the archive bundles
                                  ///< dictionaries/lexicons/voices.bin alongside the model file, so the model file
                                  ///< alone is always smaller than the archive's own total size).
    int modelFileApproxMegabytes; ///< Size of JUST the extracted modelFile (model.onnx/model.int8.onnx), used by
                                   ///< VoiceModelInstalled's own completeness check.
    const char* sha256;           ///< The archive's published SHA-256 (hex); the download is discarded if it does not match.
};

[[nodiscard]] std::span<const TtsModelInfo> TtsModels();
[[nodiscard]] const TtsModelInfo& FindTtsModel(std::string_view id);

/// One speaker in the Kokoro model.
struct VoiceInfo {
    int speakerId;
    const char* label;
};

/// English voices, best first. The default is "Heart", generally rated the most natural.
[[nodiscard]] std::span<const VoiceInfo> EnglishVoices();
[[nodiscard]] constexpr int DefaultEnglishVoiceId() { return 3; }

/// A language the operator can transmit in. The voice (Kokoro) speaks it; `code` is the ISO 639-1 code, `name` the English name.
struct TxLanguage {
    const char* code;
    const char* name;
};

/// Languages with a natural-sounding voice in the Kokoro model.
[[nodiscard]] std::span<const TxLanguage> TxLanguages();

/// The voices that speak `languageCode` (empty if none), best first.
[[nodiscard]] std::span<const VoiceInfo> VoicesForLanguage(std::string_view languageCode);

} // namespace hl2::translate
