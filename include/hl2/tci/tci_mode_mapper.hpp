#pragma once

#include <optional>
#include <string>

#include "hl2/wdsp/wdsp_channel.hpp"

// RxMode <-> TCI modulation-string mapping - this app's own implementation
// of the TCI protocol's modulation field, verified against real TCI client
// behaviour rather than the spec PDF alone. Wire format:
//  - The TCI modulation-string set covers 10 modes: lsb/usb/dsb/am/sam/fm/
//    digl/digu/cwl/cwu, emitted uppercase on the wire ("FM", not "fm"),
//    while accepting either case inbound.
//  - "fm" AND "nfm" are BOTH accepted inbound, collapsing to the same
//    internal mode - but only "FM" is ever emitted outbound, never "NFM".
//  - "cw" as a bare alias for cwl/cwu is not modelled here - this app
//    always keeps the cwl/cwu split (matching its own "no CAT or CW
//    keyer" scope anyway).
//  - Spec/Drm/Wbfm have no TCI representation at all - NOT fabricated
//    here (an earlier implementation invented "SPEC"/"DRM" strings and
//    mapped Wbfm to "NFM" as a guess; this deliberately does not
//    reproduce that) - ToTciString returns nullopt for these three, and
//    the TCI server simply omits reporting a modulation change while the
//    receiver is in one of them, rather than sending a value no real
//    client would recognise.
namespace hl2::tci {

/// The 10 supported TCI modulation strings, in RxMode declaration order -
/// what this server advertises as MODULATIONS_LIST.
extern const char* const kAllTciModes[10];

[[nodiscard]] std::optional<std::string> ToTciString(hl2::wdsp::RxMode mode);
[[nodiscard]] std::optional<hl2::wdsp::RxMode> TryFromTciString(const std::string& tciMode);

/// AgcMode <-> TCI agc_mode wire string, 2026-08-21 - agc_mode values:
/// "off"/"fixd", "long", "slow", "fast", "custom", "normal"/"med" (both
/// synonyms accepted inbound; outbound emits one canonical lowercase
/// token per mode - "med" chosen for Medium as the more standard short
/// form, not independently re-confirmed against a live capture of which
/// of the two synonyms a given real client actually emits, same caveat a
/// few other TCI field choices in this project already carry).
[[nodiscard]] std::optional<std::string> AgcModeToTciString(hl2::wdsp::AgcMode mode);
[[nodiscard]] std::optional<hl2::wdsp::AgcMode> AgcModeFromTciString(const std::string& tciAgcMode);

} // namespace hl2::tci
