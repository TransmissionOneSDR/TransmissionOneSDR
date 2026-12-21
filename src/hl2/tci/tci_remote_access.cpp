#include "hl2/tci/tci_remote_access.hpp"

#include "hl2/tci/tci_command.hpp"

#include <algorithm>
#include <array>
#include <string_view>

namespace hl2::tci {

std::string FormatDialCapabilities(bool rotatorAllowed) {
    return TciCommand::Format("nn_caps", {"1", "controls=1", "settings=0", rotatorAllowed ? "hardware=1" : "hardware=0", "transmit=0"});
}

std::string SanitizeWireText(const std::string& raw, size_t maxChars) {
    std::string out;
    for (unsigned char ch : raw) {
        if (ch < 0x20 || ch == 0x7f || ch == ';' || ch == ',' || ch == ':') continue;   // control characters and the wire's own separators
        out.push_back(static_cast<char>(ch));
    }
    const size_t a = out.find_first_not_of(' ');
    if (a == std::string::npos) return {};
    out = out.substr(a, out.find_last_not_of(' ') - a + 1);
    if (out.size() > maxChars) {
        out.resize(maxChars);
        // Do not leave half a UTF-8 character at the end: drop continuation bytes back to the lead byte, and that lead byte too if the
        // character is not complete (a complete one that ends exactly here is also dropped - harmless).
        while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0) == 0x80) out.pop_back();
        if (!out.empty() && static_cast<unsigned char>(out.back()) >= 0xC0) out.pop_back();
        const size_t last = out.find_last_not_of(' ');   // the cut can leave spaces at the end that were trimmed from the untruncated text
        out = last == std::string::npos ? std::string() : out.substr(0, last + 1);
    }
    return out;
}

bool IsControlCommand(const std::string& name) {
    static constexpr std::array<std::string_view, 18> kControl = {
        "vfo", "dds", "modulation", "agc_mode", "rit_enable", "rit_offset", "split_enable", "sql_enable", "sql_level",
        "rx_volume", "rx_nb_enable_ex", "rx_nr_enable", "rx_anf_enable", "rx_filter_width_ex", "drive", "tune_drive",
        "rx_step_att_enabled_ex", "rx_step_att_ex"};
    return std::find(kControl.begin(), kControl.end(), std::string_view(name)) != kControl.end();
}

} // namespace hl2::tci
