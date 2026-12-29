#include "ps_correction_file.hpp"

#include <fstream>
#include <iterator>
#include <memory>

// Kept in its own file: WDSP's curve headers define macros the rest of the channel code does not need.
extern "C" {
#include "nurbs_spline.h"
}

namespace hl2::wdsp {

bool IsPureSignalCorrectionFile(const std::string& path) {
    NS_Spline* gain = nullptr;
    NS_Spline* cosine = nullptr;
    NS_Spline* sine = nullptr;
    auto averages = std::make_unique<CurveEMA[]>(3);
    if (ReadCorrectionFileV2(path.c_str(), &gain, &averages[0], &cosine, &averages[1], &sine, &averages[2]) != 0) return false;
    ns_free(gain);
    ns_free(cosine);
    ns_free(sine);
    return true;
}

bool IsPureSignalCorrectionComplete(const std::string& path) {
    // The last line first, so that a half-written file is never handed to the full reader.
    std::ifstream file(path);
    if (!file) return false;
    const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (text.empty() || text.back() != '\n') return false;
    const auto before = text.rfind('\n', text.size() - 2);
    if (before == std::string::npos || text.compare(before + 1, 9, "checksum ") != 0) return false;
    return IsPureSignalCorrectionFile(path);
}

} // namespace hl2::wdsp
