#pragma once

#include <array>

#include <QString>

#include "hl2/wdsp/wdsp_channel.hpp"

// VFO Favorites (2026-08-01, "VFO Favorites") - a
// user-curated, numbered list of frequency+mode presets, deliberately
// separate from "BandStack" (automatic per-band last-frequency recall,
// explicitly skipped for this app per the user's own 2026-08-03
// instruction: "use vfo memory for favourites, ignore bandstacks").
//
// Persistence via QSettings - no equivalent settings file exists yet in
// this project, and QSettings
// is the idiomatic, zero-new-dependency Qt choice for a small persisted
// key/value list like this.
namespace hl2::gui {

/// One favorite slot - FrequencyMhz == 0.0 means "empty/never saved"
/// (this app's simpler double-based representation has no separate
/// "unset" enum value, and 0 Hz is never a real usable frequency anyway).
struct VfoFavoriteSlot {
    double FrequencyMhz = 0.0;
    hl2::wdsp::RxMode Mode = hl2::wdsp::RxMode::Usb;
    QString Notes;   // the operator's own notes for this favourite (e.g. "20m FT8"); empty = none
    // A scan range (2026-12-22): when ToMhz is above 0 the row runs from FrequencyMhz to ToMhz, and choosing it scans that range.
    double ToMhz = 0.0;
    double StepKhz = 0.0;
};

/// The band a frequency is in, for naming scan ranges; "Other" outside the list.
[[nodiscard]] inline QString BandNameFor(double mhz) {
    struct Band { double from, to; const char* name; };
    static constexpr Band kBands[] = {
        {0.1357, 0.1378, "2200 m amateur"}, {0.472, 0.479, "630 m amateur"}, {0.52, 1.71, "Medium wave broadcast"},
        {1.8, 2.0, "160 m amateur"},        {3.5, 4.0, "80 m amateur"},       {5.25, 5.45, "60 m amateur"},
        {7.0, 7.3, "40 m amateur"},         {10.1, 10.15, "30 m amateur"},    {14.0, 14.35, "20 m amateur"},
        {18.068, 18.168, "17 m amateur"},   {21.0, 21.45, "15 m amateur"},    {24.89, 24.99, "12 m amateur"},
        {26.5, 27.999, "11 m CB"},          {28.0, 29.7, "10 m amateur"},     {50.0, 54.0, "6 m amateur"},
        {70.0, 70.5, "4 m amateur"},        {87.5, 108.0, "Broadcast FM radio"}, {108.0, 117.975, "Air navigation"},
        {117.975, 137.0, "Airband"},        {144.0, 148.0, "2 m amateur"},    {156.0, 162.05, "Marine VHF"},
        {174.0, 240.0, "DAB radio"},        {430.0, 440.0, "70 cm amateur"},  {446.0, 446.2, "PMR446"},
        {1240.0, 1300.0, "23 cm amateur"}};
    const char* name = "Other";
    double width = 1e9;
    for (const Band& b : kBands) {   // where two share an edge, the narrower wins
        if (mhz >= b.from && mhz <= b.to && b.to - b.from < width) { name = b.name; width = b.to - b.from; }
    }
    return QString::fromLatin1(name);
}

/// The note a new scan-range row gets: the band (of the middle of the range), then the step. Kept short for the HUD list.
[[nodiscard]] inline QString ScanRangeNote(double fromMhz, double toMhz, double stepKhz) {
    return QString("%1, %2 kHz").arg(BandNameFor((fromMhz + toMhz) / 2.0)).arg(stepKhz);
}

/// Load/Save a fixed-size favorites list via QSettings. Not a class
/// instance - this app has exactly one favorites list (global, not
/// per-receiver).
class VfoFavorites {
public:
    static constexpr int SlotCount = 18;
    /// True for a slot that exists. Anything reaching a slot from outside (a MIDI button's number) must be checked with this.
    [[nodiscard]] static constexpr bool IsSlot(int slot) { return slot >= 0 && slot < SlotCount; }

    static std::array<VfoFavoriteSlot, SlotCount> Load();
    static void Save(const std::array<VfoFavoriteSlot, SlotCount>& slots);
};

} // namespace hl2::gui
