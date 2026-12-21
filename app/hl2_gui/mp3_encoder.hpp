#pragma once

#include <atomic>
#include <filesystem>
#include <string>

// MP3 saving for the receive recorder, using the MP3 encoder that ships with Windows (Media Foundation), so no extra library is needed.
namespace hl2::gui {

/// Encodes a mono 16-bit PCM WAV file (the kind hl2::audio::WavRecorder writes) to an MP3 file at `kbps` (32..320 for mono; the encoder may refuse the higher ones). The WAV is
/// streamed in one-second pieces, so long recordings do not need much memory. Runs for a while on a long file - call it from a worker thread.
/// kbps <= 0 means "the best this PC's encoder will make": the highest of 320, 256, 224, 192, 160, 128 ... 32 kbps that it accepts for mono audio.
/// `usedKbps`, when given, receives the bitrate actually used.
/// `cancel`, when given, is checked every second of audio: set it to stop early (returns false, "Cancelled", the partial MP3 is removed).
/// On failure returns false and, when `error` is not null, says why (for example the Windows MP3 encoder is not installed).
[[nodiscard]] bool EncodeWavToMp3(const std::filesystem::path& wavPath, const std::filesystem::path& mp3Path, int kbps, std::string* error = nullptr,
                               const std::atomic<bool>* cancel = nullptr, int* usedKbps = nullptr);

} // namespace hl2::gui
