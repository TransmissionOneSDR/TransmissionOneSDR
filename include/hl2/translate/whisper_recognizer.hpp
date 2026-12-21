#pragma once

#include <memory>
#include <string>

#include "hl2/translate/speech_recognizer.hpp"

namespace hl2::translate {

/// True when this build of the program contains the Whisper speech recogniser (whisper.cpp).
[[nodiscard]] bool WhisperAvailable();

/// Loads a Whisper model file (ggml format) and returns a recogniser that uses it, or nullptr with `error` filled in.
/// `threads` is the number of CPU threads to use for decoding (0 = choose automatically). Loading can take several
/// seconds for large models, so call it off the user-interface thread.
[[nodiscard]] std::shared_ptr<ISpeechRecognizer> LoadWhisperRecognizer(const std::string& modelPath, int threads,
                                                                       std::string& error);

} // namespace hl2::translate
