#include "hl2/tci/tci_mode_mapper.hpp"

#include <algorithm>
#include <cctype>

namespace hl2::tci {

using hl2::wdsp::RxMode;

const char* const kAllTciModes[10] = {"AM", "SAM", "DSB", "LSB", "USB", "FM", "DIGL", "DIGU", "CWL", "CWU"};

std::optional<std::string> ToTciString(RxMode mode) {
    switch (mode) {
        case RxMode::Lsb: return "LSB";
        case RxMode::Usb: return "USB";
        case RxMode::Dsb: return "DSB";
        case RxMode::CwL: return "CWL";
        case RxMode::CwU: return "CWU";
        case RxMode::Fm: return "FM"; // always "FM" outbound, never "NFM"
        case RxMode::Am: return "AM";
        case RxMode::DigU: return "DIGU";
        case RxMode::DigL: return "DIGL";
        case RxMode::Sam: return "SAM";
        // Spec/Drm/Wbfm: no TCI representation - see this file's own
        // header remarks. Deliberately NOT fabricated.
        case RxMode::Spec:
        case RxMode::Drm:
        case RxMode::Wbfm:
            return std::nullopt;
    }
    return std::nullopt;
}

std::optional<RxMode> TryFromTciString(const std::string& tciMode) {
    std::string lower = tciMode;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    if (lower == "lsb") return RxMode::Lsb;
    if (lower == "usb") return RxMode::Usb;
    if (lower == "dsb") return RxMode::Dsb;
    if (lower == "cwl") return RxMode::CwL;
    if (lower == "cwu") return RxMode::CwU;
    // Both "fm" and "nfm" are accepted inbound for the same mode.
    if (lower == "fm" || lower == "nfm") return RxMode::Fm;
    if (lower == "am") return RxMode::Am;
    if (lower == "digu") return RxMode::DigU;
    if (lower == "digl") return RxMode::DigL;
    if (lower == "sam") return RxMode::Sam;
    return std::nullopt;
}

std::optional<std::string> AgcModeToTciString(hl2::wdsp::AgcMode mode) {
    using hl2::wdsp::AgcMode;
    switch (mode) {
        case AgcMode::Off: return "off";
        case AgcMode::Long: return "long";
        case AgcMode::Slow: return "slow";
        case AgcMode::Medium: return "med";
        case AgcMode::Fast: return "fast";
        case AgcMode::Custom: return "custom";
    }
    return std::nullopt;
}

std::optional<hl2::wdsp::AgcMode> AgcModeFromTciString(const std::string& tciAgcMode) {
    using hl2::wdsp::AgcMode;
    std::string lower = tciAgcMode;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    if (lower == "off" || lower == "fixd") return AgcMode::Off;
    if (lower == "long") return AgcMode::Long;
    if (lower == "slow") return AgcMode::Slow;
    if (lower == "med" || lower == "normal" || lower == "medium") return AgcMode::Medium;
    if (lower == "fast") return AgcMode::Fast;
    if (lower == "custom") return AgcMode::Custom;
    return std::nullopt;
}

} // namespace hl2::tci
