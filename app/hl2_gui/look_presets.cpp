#include "look_presets.hpp"

#include <QSettings>
#include <iterator>

namespace hl2::gui {

namespace {
struct Entry { const char* key; int modern; };   // classic is 0 for every entry

// Only windows whose look 0 is the original drawing are listed.
constexpr Entry kEntries[] = {
    {"beaconWindow/look", 1},   {"cwSkimmerWindow/look", 1},    {"freeDvReporterWindow/look", 1}, {"logbookWindow/look", 1},
    {"remindersWindow/look", 1}, {"shortwaveWindow/look", 1},   {"txLogWindow/look", 1},         {"vfoFavoritesWindow/look", 1},
    {"digitalDecodes/look", 1}, {"dxSpots/look", 1},            {"rxMeters/look", 1},             {"txMeters/look", 1},
    {"amplifier/look", 1},      {"heard/look", 1},              {"puresignal/look", 1},           {"swrChart/look", 1},
    {"antennaSwitchWindow/look", 1}, {"atr1000Window/look", 1}, {"statsWindow/look", 1},          {"slicesWindow/look", 1},
    {"beaconMap/look", 1},      {"coverageMap/look", 1},     {"touchConsole/look", 1},
};
} // namespace

std::size_t ApplyLookPreset(LookPreset preset) {
    QSettings settings;
    for (const Entry& e : kEntries) settings.setValue(e.key, preset == LookPreset::Modern ? e.modern : 0);
    return std::size(kEntries);
}

} // namespace hl2::gui
