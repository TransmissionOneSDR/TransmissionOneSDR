#pragma once

// Two drawn looks for the Maps window's Coverage map (9 December 2026): "Reach rings" (you in the middle, stations by bearing and distance,
// a click on a spot tunes) and "Spots by band" (a bar per band with the farthest spot). The painter takes plain data so it can be drawn and
// checked on its own.

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <QRectF>

class QPainter;

namespace hl2::gui {

struct CoverageWorked { double lat = 0.0, lon = 0.0; };
struct CoverageSpot { std::string call, mode; double freqKhz = 0.0, lat = 0.0, lon = 0.0; };

/// Draws look 1 or 2 into `area`. Returns the clickable rectangles of the spots (reach rings only): rectangle -> index into `spots`.
std::vector<std::pair<QRectF, int>> PaintCoverageLook(QPainter& painter, const QRectF& area, int look, const std::optional<std::pair<double, double>>& home,
                                                     const std::vector<CoverageWorked>& worked, const std::vector<CoverageSpot>& spots);

} // namespace hl2::gui
