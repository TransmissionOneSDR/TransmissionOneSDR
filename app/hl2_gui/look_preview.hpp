#pragma once

// Look previews (9 December 2026, user request): hover an entry in any Look menu and a small sketch of that look appears beside the menu, so
// you do not have to switch to see it. The sketches are drawn pictures of the idea of each look (not the live window), shared by every menu.

#include <vector>

#include <QPixmap>
#include <QSize>
#include <QString>
#include <QStringList>

class QMenu;

namespace hl2::gui {

enum class LookSketch {
    TableClassic, TableList, TableCards,
    MapWorld, MapRings, MapBoard, MapSpotsByBand,
    ChartLine, ChartStrip, ChartBars,
    PortButtons, PortTiles, PortLadder,
    MetersClassic, MetersGauges, ReadoutBig,
    CardsClassic, Scoreboard,
    SliceForm, SliceCards, SliceBandStrip, SliceCompact,
};

/// The sketch for `look` at `size` (device-independent pixels; the pixmap carries the screen's pixel ratio).
[[nodiscard]] QPixmap DrawLookSketch(LookSketch look, QSize size, double pixelRatio = 1.0);

/// Shows a sketch beside `menu` while its n-th action is highlighted; `sketches[n]` goes with the n-th action. Does nothing for an action
/// without a sketch, and hides the picture when the menu closes.
void AttachLookPreviews(QMenu* menu, std::vector<LookSketch> sketches);

/// The sketches for a Look menu from its entry names (readout boards pass their own names); empty where a name has none.
[[nodiscard]] std::vector<LookSketch> SketchesForNames(const QStringList& names);

} // namespace hl2::gui
