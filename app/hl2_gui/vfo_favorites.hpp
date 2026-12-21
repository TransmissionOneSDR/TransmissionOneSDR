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
};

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
