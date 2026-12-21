#include "hl2/logbook/adif.hpp"

#include <cctype>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <unordered_map>

namespace hl2::logbook {

namespace {

std::string ToUpperAscii(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

void WriteField(std::ostringstream& out, const std::string& name, const std::string& value) {
    if (value.empty()) return;
    out << '<' << name << ':' << value.size() << '>' << value << ' ';
}

void WriteOptField(std::ostringstream& out, const std::string& name, const std::optional<std::string>& value) {
    if (value.has_value()) WriteField(out, name, *value);
}

} // namespace

std::string ExportAdif(const std::vector<Qso>& qsos) {
    std::ostringstream out;
    out << "Transmission One SDR Logbook ADIF export\n";
    WriteField(out, "ADIF_VER", "3.1.4");
    WriteField(out, "PROGRAMID", "Transmission One SDR");
    out << "<EOH>\n";

    for (const Qso& q : qsos) {
        WriteField(out, "CALL", q.call);
        WriteField(out, "QSO_DATE", q.qsoDate);
        WriteField(out, "TIME_ON", q.timeOn);
        WriteOptField(out, "TIME_OFF", q.timeOff);
        if (q.freqKhz.has_value()) {
            // ADIF's own FREQ field is real MHz (decimal), this struct's own
            // freqKhz is kHz (matches QsoRepository's own real column unit).
            std::ostringstream freq;
            freq << std::fixed << std::setprecision(6) << (*q.freqKhz / 1000.0);
            WriteField(out, "FREQ", freq.str());
        }
        WriteOptField(out, "BAND", q.band);
        WriteOptField(out, "MODE", q.mode);
        WriteOptField(out, "RST_SENT", q.rstSent);
        WriteOptField(out, "RST_RCVD", q.rstRcvd);
        if (q.txPowerW.has_value()) {
            std::ostringstream pwr;
            pwr << std::fixed << std::setprecision(1) << *q.txPowerW;
            WriteField(out, "TX_PWR", pwr.str());
        }
        WriteOptField(out, "COUNTRY", q.dxccName);
        WriteOptField(out, "NAME", q.name);
        WriteOptField(out, "COMMENT", q.comment);
        WriteOptField(out, "GRIDSQUARE", q.gridSquare);
        WriteField(out, "QSL_SENT", q.qslSent);
        // QSL_SENT_VIA/QSL_RCVD_VIA, 2026-09-28 - real ADIF defines this
        // field as a routing-path enum (B/D/E/M = Bureau/Direct/
        // Electronic/Manager), not a confirmation-SERVICE label - this
        // app's own value (a free-text preset: Paper/LoTW/eQSL/Club Log/
        // Other, see qso_repository.hpp's own qslSentVia remarks) is a
        // deliberate, simpler substitute for the operator's own tracking,
        // not a strict-spec enum value. Same pragmatic-deviation precedent
        // this file already has for MODE ("USB"/"LSB" as the mode itself
        // rather than SSB+SUBMODE) - written as plain text; a strict
        // importer elsewhere would at worst ignore an unrecognized value
        // for this one field, no other field is affected.
        WriteOptField(out, "QSL_SENT_VIA", q.qslSentVia);
        WriteField(out, "QSL_RCVD", q.qslRcvd);
        WriteOptField(out, "QSL_RCVD_VIA", q.qslRcvdVia);
        WriteOptField(out, "STX_STRING", q.stxString);
        WriteOptField(out, "SRX_STRING", q.srxString);
        WriteOptField(out, "APP_NNSDR_CBCHANNEL", q.cbChannel);
        out << "<EOR>\n";
    }
    return out.str();
}

std::vector<Qso> ImportAdif(const std::string& adifText) {
    std::vector<Qso> result;
    std::unordered_map<std::string, std::string> fields;

    const size_t n = adifText.size();
    size_t pos = 0;
    while (pos < n) {
        size_t lt = adifText.find('<', pos);
        if (lt == std::string::npos) break;
        size_t gt = adifText.find('>', lt);
        if (gt == std::string::npos) break;
        std::string tag = adifText.substr(lt + 1, gt - lt - 1);
        pos = gt + 1;

        size_t colon = tag.find(':');
        std::string name = ToUpperAscii(colon == std::string::npos ? tag : tag.substr(0, colon));

        if (name == "EOH") {
            // Real ADIF shape: a headerless file (no <EOH> at all) is
            // explicitly allowed by the spec, and this loop handles it for
            // free - fields just accumulate straight into the first
            // record's own map since EOH never fires to clear them first.
            fields.clear();
            continue;
        }
        if (name == "EOR") {
            auto get = [&](const std::string& key) -> std::optional<std::string> {
                auto it = fields.find(key);
                if (it == fields.end() || it->second.empty()) return std::nullopt;
                return it->second;
            };

            Qso q;
            q.call = get("CALL").value_or("");
            q.qsoDate = get("QSO_DATE").value_or("");
            q.timeOn = get("TIME_ON").value_or("");
            q.timeOff = get("TIME_OFF");
            if (auto freq = get("FREQ")) {
                try {
                    const double khz = std::round(std::stod(*freq) * 1000.0 * 10.0) / 10.0;
                    if (std::isfinite(khz)) q.freqKhz = khz;   // "nan"/"inf" parse as numbers: they would reach the database as a frequency
                } catch (const std::exception&) {
                    // Malformed FREQ value from a hand-edited/third-party file - leave unset
                    // rather than fail the whole record over one bad field.
                }
            }
            q.band = get("BAND");
            if (q.band.has_value()) q.band = ToUpperAscii(*q.band);
            q.mode = get("MODE");
            if (q.mode.has_value()) {
                q.mode = ToUpperAscii(*q.mode);
                // This app's own ExportAdif never writes SUBMODE (see its own
                // remarks) - this path exists only for files written by other
                // programs, which correctly write MODE=SSB + SUBMODE=USB/LSB
                // per the real ADIF spec, distinct from this app's own
                // "USB"/"LSB" as the mode itself convention.
                // MFSK is the same case: FT4, Q65 and FST4 are written as MFSK + SUBMODE, and the log should name the mode.
                if (*q.mode == "SSB" || *q.mode == "MFSK") {
                    if (auto submode = get("SUBMODE")) q.mode = ToUpperAscii(*submode);
                }
            }
            q.rstSent = get("RST_SENT");
            q.rstRcvd = get("RST_RCVD");
            if (auto pwr = get("TX_PWR")) {
                try {
                    const double watts = std::stod(*pwr);
                    if (std::isfinite(watts)) q.txPowerW = watts;
                } catch (const std::exception&) {
                }
            }
            q.dxccName = get("COUNTRY");
            q.name = get("NAME");
            q.comment = get("COMMENT");
            q.gridSquare = get("GRIDSQUARE");
            q.qslSent = get("QSL_SENT").value_or("N");
            q.qslSentVia = get("QSL_SENT_VIA");
            q.qslRcvd = get("QSL_RCVD").value_or("N");
            q.qslRcvdVia = get("QSL_RCVD_VIA");
            q.stxString = get("STX_STRING");
            q.srxString = get("SRX_STRING");
            q.cbChannel = get("APP_NNSDR_CBCHANNEL");

            // CALL/QSO_DATE are the two fields every other real field
            // (routing by band, display formatting, duplicate-check) already
            // assumes are present - see Qso's own header remarks (qsoDate/
            // timeOn are the only two non-optional string fields besides
            // call). A record missing either is almost certainly a stray
            // <EOR> or a non-QSO record type, not a real contact.
            if (!q.call.empty() && !q.qsoDate.empty()) result.push_back(std::move(q));
            fields.clear();
            continue;
        }

        if (colon == std::string::npos) continue; // malformed tag (no length) - skip, don't crash the whole import
        std::string rest = tag.substr(colon + 1);
        size_t colon2 = rest.find(':');
        std::string lenStr = colon2 == std::string::npos ? rest : rest.substr(0, colon2);
        int len = 0;
        try {
            len = std::stoi(lenStr);
        } catch (const std::exception&) {
            continue;
        }
        if (len < 0 || pos + static_cast<size_t>(len) > n) continue;
        fields[name] = adifText.substr(pos, static_cast<size_t>(len));
        pos += static_cast<size_t>(len);
    }

    return result;
}

} // namespace hl2::logbook
