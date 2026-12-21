#include "hl2/logbook/cabrillo.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>

namespace hl2::logbook {

namespace {

std::string Upper(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return s;
}

// "20250102" -> "2025-01-02"
std::string IsoDate(const std::string& yyyymmdd) {
    if (yyyymmdd.size() != 8) return yyyymmdd;
    return yyyymmdd.substr(0, 4) + "-" + yyyymmdd.substr(4, 2) + "-" + yyyymmdd.substr(6, 2);
}

// "123456" or "1234" -> "1234"
std::string HhMm(const std::string& hhmmss) {
    return hhmmss.size() >= 4 ? hhmmss.substr(0, 4) : hhmmss;
}

std::string Field(const std::optional<std::string>& value) {
    if (!value.has_value() || value->empty()) return "-";
    std::string out = *value;
    std::replace(out.begin(), out.end(), '\n', ' ');   // a Cabrillo line must stay on one line
    std::replace(out.begin(), out.end(), '\r', ' ');
    return out;
}

} // namespace

std::string CabrilloMode(const std::string& mode) {
    const std::string m = Upper(mode);
    if (m == "CW") return "CW";
    if (m == "RTTY" || m == "RY") return "RY";
    if (m == "DIGI" || m == "FT8" || m == "FT4" || m == "PSK31" || m == "JT65" || m == "JT9" || m == "DG" || m == "WSPR" || m == "JTTY") return "DG";
    return "PH";
}

std::string CabrilloQsoLine(const Qso& qso, const std::string& ownCall) {
    std::ostringstream out;
    const long khz = qso.freqKhz.has_value() ? std::lround(*qso.freqKhz) : 0;
    out << "QSO: " << khz << " " << CabrilloMode(qso.mode.value_or("")) << " " << IsoDate(qso.qsoDate) << " " << HhMm(qso.timeOn) << " "
        << Upper(ownCall) << " " << Field(qso.rstSent) << " " << Field(qso.stxString) << " " << Upper(qso.call) << " " << Field(qso.rstRcvd) << " "
        << Field(qso.srxString);
    return out.str();
}

std::string ExportCabrillo(const std::vector<Qso>& qsos, const CabrilloHeader& header) {
    std::ostringstream out;
    out << "START-OF-LOG: 3.0\n";
    out << "CALLSIGN: " << Upper(header.callsign) << "\n";
    if (!header.contest.empty()) out << "CONTEST: " << header.contest << "\n";
    out << "CATEGORY-OPERATOR: " << header.categoryOperator << "\n";
    out << "CATEGORY-BAND: " << header.categoryBand << "\n";
    if (!header.categoryMode.empty()) out << "CATEGORY-MODE: " << header.categoryMode << "\n";
    out << "CATEGORY-POWER: " << header.categoryPower << "\n";
    if (!header.name.empty()) out << "NAME: " << header.name << "\n";
    out << "CREATED-BY: Transmission One SDR\n";
    for (const Qso& q : qsos) out << CabrilloQsoLine(q, header.callsign) << "\n";
    out << "END-OF-LOG:\n";
    return out.str();
}

} // namespace hl2::logbook
