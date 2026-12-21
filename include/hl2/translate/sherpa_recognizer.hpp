#pragma once

#include <memory>
#include <string>

#include "hl2/translate/model_catalog.hpp"
#include "hl2/translate/speech_recognizer.hpp"

namespace hl2::translate {

/// True when this build contains the sherpa-onnx engine that runs the NVIDIA Parakeet and Canary models.
[[nodiscard]] bool SherpaRecognizerAvailable();

/// Loads the recogniser for `model`. `path` is the model file for Whisper models and the unpacked folder for archive
/// (Parakeet / Canary) models. Returns nullptr with `error` filled in on failure. Loading can take seconds: call it off the
/// user-interface thread.
[[nodiscard]] std::shared_ptr<ISpeechRecognizer> LoadSpeechRecognizer(const WhisperModelInfo& model, const std::string& path,
                                                                      int threads, std::string& error);

} // namespace hl2::translate
