#pragma once

// Which of the program's FreeDV versions a station on the FreeDV Reporter is using (2026-12-21). No Qt, so it can be tested.
// The values are the data of the FreeDV "Mode" box: 0 = FreeDV 1600, 1 = RADE V1, 2 = RADE V2 (receive only).

#include <cctype>
#include <string>

namespace hl2::gui {

// -1 = a version this program does not have (700D, 2020 and so on): leave the Mode box alone.
[[nodiscard]] inline int FreeDvVersionForReporterMode(const std::string& reporterMode) {
    std::string m;
    for (const char c : reporterMode)
        if (std::isalnum(static_cast<unsigned char>(c))) m += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    if (m.find("1600") != std::string::npos) return 0;
    if (m.rfind("RADE", 0) != 0) return -1;
    const std::string rest = m.substr(4);   // "RADE" alone is the first version: what stations call it today
    if (rest.empty() || rest == "V1" || rest == "1") return 1;
    if (rest == "V2" || rest == "2") return 2;
    return -1;
}

} // namespace hl2::gui
