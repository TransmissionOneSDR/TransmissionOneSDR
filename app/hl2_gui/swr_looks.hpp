#pragma once

// Two drawn looks for an SWR-against-frequency graph (9 December 2026), shared by the Antenna Analyzer's sweep chart and the Antenna Designer's
// comparison chart: "Colour strip" (the band as a strip coloured by SWR, with the best reading in big figures) and "Bars" (one bar per
// measurement). Look 0 is each chart's own classic line graph.

#include <functional>
#include <utility>
#include <vector>

#include <QRectF>
#include <QString>

class QMenu;
class QPainter;

namespace hl2::gui {

/// The saved look for both charts: 0 classic, 1 colour strip, 2 bars.
[[nodiscard]] int LoadSwrLook();
void SaveSwrLook(int look);
/// The "Chart look" submenu; `changed` runs after a choice has been saved.
void AddSwrLookMenu(QMenu& menu, int current, const std::function<void(int)>& chosen);

/// Room a chart asks the colour strip look to leave right under its frequency labels, and what draws there (`drawBelowAxis` gets the top y).
struct SwrLookExtras {
    double reservedBelowAxis = 0.0;
    std::function<void(double y)> drawBelowAxis;
};

/// Draws the chosen look into `area`. `points` are (MHz, SWR) in any order. `extras` only matters to the colour strip look.
void PaintSwrLook(QPainter& p, const QRectF& area, int look, std::vector<std::pair<double, double>> points, double startMhz, double stopMhz,
                  const QString& emptyText, const SwrLookExtras& extras = {});

} // namespace hl2::gui
