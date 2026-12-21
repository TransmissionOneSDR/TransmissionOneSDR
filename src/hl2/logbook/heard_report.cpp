#include "hl2/logbook/heard_report.hpp"

#include <cctype>
#include <cstdlib>

namespace hl2::logbook {

namespace {

std::string Unescape(std::string_view in) {
    std::string out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '&') {
            const auto semi = in.find(';', i);
            if (semi != std::string_view::npos && semi - i <= 6) {
                const std::string_view entity = in.substr(i, semi - i + 1);
                if (entity == "&amp;") { out += '&'; i = semi; continue; }
                if (entity == "&lt;") { out += '<'; i = semi; continue; }
                if (entity == "&gt;") { out += '>'; i = semi; continue; }
                if (entity == "&quot;") { out += '"'; i = semi; continue; }
                if (entity == "&apos;") { out += '\''; i = semi; continue; }
            }
        }
        out += in[i];
    }
    return out;
}

// Value of attribute `name` in the tag text between '<' and '>' (name="value" or name='value'); empty optional if absent.
std::optional<std::string> Attribute(std::string_view tag, std::string_view name) {
    size_t pos = 0;
    while (pos < tag.size()) {
        const auto found = tag.find(name, pos);
        if (found == std::string_view::npos) return std::nullopt;
        const bool startOk = found == 0 || std::isspace(static_cast<unsigned char>(tag[found - 1]));
        size_t after = found + name.size();
        while (after < tag.size() && std::isspace(static_cast<unsigned char>(tag[after]))) ++after;
        if (startOk && after < tag.size() && tag[after] == '=') {
            ++after;
            while (after < tag.size() && std::isspace(static_cast<unsigned char>(tag[after]))) ++after;
            if (after < tag.size() && (tag[after] == '"' || tag[after] == '\'')) {
                const char quote = tag[after];
                const auto end = tag.find(quote, after + 1);
                if (end == std::string_view::npos) return std::nullopt;
                return Unescape(tag.substr(after + 1, end - after - 1));
            }
        }
        pos = found + name.size();
    }
    return std::nullopt;
}

}  // namespace

std::vector<HeardReport> ParsePskReporterReports(std::string_view xml) {
    std::vector<HeardReport> reports;
    constexpr std::string_view kOpen = "<receptionReport";
    size_t pos = 0;
    while ((pos = xml.find(kOpen, pos)) != std::string_view::npos) {
        const size_t end = xml.find('>', pos);
        if (end == std::string_view::npos) break;
        const std::string_view tag = xml.substr(pos + kOpen.size(), end - pos - kOpen.size());
        pos = end;
        // not "<receptionReports ..." (the container) - that has an 's' right after the name, so it was skipped by the find above only
        // when followed by a space; guard anyway
        if (!tag.empty() && !std::isspace(static_cast<unsigned char>(tag.front())) && tag.front() != '/') continue;

        HeardReport r;
        const auto call = Attribute(tag, "receiverCallsign");
        const auto freq = Attribute(tag, "frequency");
        if (!call || call->empty() || !freq) continue;
        r.receiverCall = *call;
        r.frequencyHz = std::strtod(freq->c_str(), nullptr);
        if (r.frequencyHz <= 0.0) continue;
        if (const auto loc = Attribute(tag, "receiverLocator")) r.receiverLocator = *loc;
        if (const auto mode = Attribute(tag, "mode")) r.mode = *mode;
        if (const auto snr = Attribute(tag, "sNR"); snr && !snr->empty()) r.snrDb = static_cast<int>(std::strtol(snr->c_str(), nullptr, 10));
        if (const auto t = Attribute(tag, "flowStartSeconds")) r.timeUnix = std::strtoll(t->c_str(), nullptr, 10);
        reports.push_back(std::move(r));
    }
    return reports;
}

std::optional<std::pair<double, double>> MaidenheadCentre(std::string_view locator) {
    if (locator.size() != 4 && locator.size() != 6 && locator.size() != 8) return std::nullopt;
    auto up = [](char c) { return static_cast<char>(std::toupper(static_cast<unsigned char>(c))); };
    const char f1 = up(locator[0]), f2 = up(locator[1]);
    if (f1 < 'A' || f1 > 'R' || f2 < 'A' || f2 > 'R') return std::nullopt;
    if (!std::isdigit(static_cast<unsigned char>(locator[2])) || !std::isdigit(static_cast<unsigned char>(locator[3]))) return std::nullopt;
    double lon = (f1 - 'A') * 20.0 - 180.0 + (locator[2] - '0') * 2.0;
    double lat = (f2 - 'A') * 10.0 - 90.0 + (locator[3] - '0') * 1.0;
    double lonSize = 2.0, latSize = 1.0;
    if (locator.size() >= 6) {
        const char s1 = up(locator[4]), s2 = up(locator[5]);
        if (s1 < 'A' || s1 > 'X' || s2 < 'A' || s2 > 'X') return std::nullopt;
        lon += (s1 - 'A') * (2.0 / 24.0);
        lat += (s2 - 'A') * (1.0 / 24.0);
        lonSize = 2.0 / 24.0;
        latSize = 1.0 / 24.0;
    }
    if (locator.size() == 8) {
        if (!std::isdigit(static_cast<unsigned char>(locator[6])) || !std::isdigit(static_cast<unsigned char>(locator[7]))) return std::nullopt;
        lon += (locator[6] - '0') * (lonSize / 10.0);
        lat += (locator[7] - '0') * (latSize / 10.0);
        lonSize /= 10.0;
        latSize /= 10.0;
    }
    return std::make_pair(lat + latSize / 2.0, lon + lonSize / 2.0);
}

std::string HeardBandName(double hz) {
    struct Band { double lo, hi; const char* name; };
    static constexpr Band kBands[] = {
        {1.8e6, 2.0e6, "160m"},   {3.5e6, 4.0e6, "80m"},   {5.25e6, 5.45e6, "60m"}, {7.0e6, 7.3e6, "40m"},   {10.1e6, 10.15e6, "30m"},
        {14.0e6, 14.35e6, "20m"}, {18.068e6, 18.168e6, "17m"}, {21.0e6, 21.45e6, "15m"}, {24.89e6, 24.99e6, "12m"}, {28.0e6, 29.7e6, "10m"},
        {50.0e6, 54.0e6, "6m"},   {144.0e6, 148.0e6, "2m"},
    };
    for (const Band& b : kBands) {
        if (hz >= b.lo && hz <= b.hi) return b.name;
    }
    return {};
}

}  // namespace hl2::logbook
