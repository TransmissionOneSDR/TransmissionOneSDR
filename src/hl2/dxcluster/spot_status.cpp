#include "hl2/dxcluster/spot_status.hpp"

#include <algorithm>
#include <cctype>

#include "hl2/logbook/dxcc_lookup.hpp"

namespace hl2::dxcluster {

namespace {
bool EqualsCaseInsensitive(const std::optional<std::string>& a, const char* b) {
    if (!a.has_value()) return false;
    if (a->size() != std::char_traits<char>::length(b)) return false;
    return std::equal(a->begin(), a->end(), b, [](unsigned char c1, char c2) {
        return std::tolower(c1) == std::tolower(static_cast<unsigned char>(c2));
    });
}
} // namespace

std::string SpotStatusResult::ColorHex() const {
    switch (state) {
        case SpotState::Needed: return "#22c55e";
        case SpotState::NewStation: return "#f59e0b";
        case SpotState::Worked: return "#5b6470";
        case SpotState::Unknown:
        default: return "#c026d3";
    }
}

SpotStatusResult SpotStatus::Evaluate(hl2::logbook::QsoRepository& repo, const std::string& call, const std::optional<std::string>& band) {
    auto country = hl2::logbook::LookupCountry(call, band);
    if (!country.has_value()) return {};
    if (!EqualsCaseInsensitive(band, "11M")) {
        SpotStatusResult r;
        r.country = country;
        return r;
    }

    auto wb = repo.WorkedBefore("11m", country, std::string("11M"));
    auto cwb = repo.CallsignWorkedBefore("11m", call, std::string("11M"));
    bool needed = !wb.worked;
    bool callWorked = cwb.worked;

    SpotStatusResult r;
    r.country = country;
    r.needed = needed;
    r.callWorked = callWorked;
    r.state = needed ? SpotState::Needed : (callWorked ? SpotState::Worked : SpotState::NewStation);
    return r;
}

} // namespace hl2::dxcluster
