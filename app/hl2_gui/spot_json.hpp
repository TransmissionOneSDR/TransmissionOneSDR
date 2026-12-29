#pragma once

#include <string>

#include <QString>

#include "hl2/dxcluster/spot_parser.hpp"

// Maps Phase 1 (2026-08-14) - Tab 2 (Live)'s spot-to-JSON encoder, split
// out of LiveMapWidget into its own tiny, dependency-light function
// (QtCore + hl2_dxcluster/hl2_logbook only - no QWidget/QWebEngineView)
// specifically so it can be unit tested without spinning up a real
// QWebEngineView in the test process. Fields (dx/freqKhz/band/
// mode/lat/lon/color) mirror what the JS-side map rendering expects.
// lat/lon are resolved internally via
// hl2::logbook::DxccLookup::LookupLatLon (same lookup DxClusterPanel/
// StatsWindow/CoverageMapWidget already use) and encoded as JSON null
// when unresolved - logbook-maps.html's own plotSpot() already treats
// `spot.lat == null` as "skip this spot", so no separate has-position
// flag is needed on the wire.
namespace hl2::gui {

/// Encodes `spot` (plus its already-computed `colorHex`, from
/// hl2::dxcluster::SpotStatus::Evaluate(...).ColorHex() - same call
/// DxClusterPanel::RowColorHex already makes) as a compact JSON object
/// string suitable for `plotSpot(<this>)` in live_map.html.
[[nodiscard]] QString SpotToJson(const hl2::dxcluster::Spot& spot, const std::string& colorHex);

} // namespace hl2::gui
