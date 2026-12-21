#pragma once

#include <span>
#include <string>
#include <string_view>

namespace hl2::translate {

/// A speech-recognition model the user can download (Whisper, ggml format, from the whisper.cpp model repository).
/// Models are not bundled with the program: they are large and are fetched on request into the user's data folder.
/// Which speech engine runs a model. Whisper models are one ggml file; the others are sherpa-onnx (NVIDIA NeMo) archives that
/// are unpacked into a folder.
enum class SpeechEngine { Whisper, NemoTransducer /* Parakeet */, NemoCanary };

struct WhisperModelInfo {
    const char* id;          ///< Stable identifier stored in settings.
    const char* label;       ///< Shown in the model list.
    const char* fileName;    ///< File name inside the models folder.
    const char* url;         ///< Where it is downloaded from.
    int approxMegabytes;
    const char* sha256;      ///< The file's published SHA-256 (hex); the download is discarded if it does not match.
    SpeechEngine engine = SpeechEngine::Whisper;
    const char* unpackFolder = nullptr;  ///< Archive models: folder (inside the models folder's "asr" folder) the archive unpacks to.
    const char* markerFile = nullptr;    ///< Archive models: the biggest file in that folder, used to tell a complete install.
    int markerMegabytes = 0;
};

/// True for models that arrive as a .tar.bz2 archive and run through sherpa-onnx.
[[nodiscard]] inline bool IsArchiveModel(const WhisperModelInfo& model) { return model.engine != SpeechEngine::Whisper; }

[[nodiscard]] std::span<const WhisperModelInfo> WhisperModels();

/// The model with this id, or the default ("small") if the id is unknown.
[[nodiscard]] const WhisperModelInfo& FindWhisperModel(std::string_view id);

/// Full path of the model file inside `modelsFolder` (no check that it exists).
[[nodiscard]] std::string WhisperModelPath(const std::string& modelsFolder, const WhisperModelInfo& model);

/// A spoken language the user can choose.
struct LanguageInfo {
    const char* code;   ///< ISO 639-1, or "auto".
    const char* name;
};

[[nodiscard]] std::span<const LanguageInfo> SpokenLanguages();

/// Display name for a language code ("fr" -> "French"); the code itself if unknown.
[[nodiscard]] std::string LanguageName(std::string_view code);

} // namespace hl2::translate
