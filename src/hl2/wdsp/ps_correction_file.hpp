#pragma once

#include <string>

namespace hl2::wdsp {

/// True when `path` is a correction file WDSP can read in full (right version, all three curves, good checksum).
[[nodiscard]] bool IsPureSignalCorrectionFile(const std::string& path);

/// True once a save has finished: the closing checksum line is there and the whole file reads back. Safe to ask while
/// WDSP is still writing.
[[nodiscard]] bool IsPureSignalCorrectionComplete(const std::string& path);

} // namespace hl2::wdsp
