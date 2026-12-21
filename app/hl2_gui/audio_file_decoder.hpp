#pragma once

#include <vector>

#include <QString>

namespace hl2::gui {

/// Decodes an audio file (MP3, WAV, M4A/AAC, WMA, FLAC - whatever Windows can play) to mono float samples at 48 kHz, using the
/// Windows Media Foundation decoders already on the PC, so no extra codec needs installing. At most `maxSeconds` are read; `*truncated`
/// (if given) is set when the file was longer. Returns false with a plain-language message in `error` when the file cannot be read.
/// Call from the GUI thread.
bool DecodeAudioFileToMono48k(const QString& path, std::vector<float>& out, QString& error, double maxSeconds = 3.0,
                              bool* truncated = nullptr);

} // namespace hl2::gui
