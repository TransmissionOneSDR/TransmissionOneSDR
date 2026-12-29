#pragma once

// Meter colours, 2026-12-09 (user: "the animated meters can they have custom gradients to suit the meter selected"). Each kind of reading has
// its own gradient, with the colour changes placed at real values (S9, SWR 1.5 and 2, clipping ...), so they land correctly whatever range the
// meter is drawn with. Any kind can instead follow the shared Meters Gradient or one from the gradient library.

#include <functional>
#include <initializer_list>

#include <QColor>
#include <QLinearGradient>
#include <QRectF>
#include <QString>

class QMenu;
class QPainter;

namespace hl2::gui {

// None = a meter with no kind of its own: it always uses the shared gradient.
enum class MeterKind { None, Signal, Mic, Level, GainReduction, Power, Swr, Temperature, Audio, Adc, Agc };

/// The gradient from `from` (the meter's minimum, `lo`) to `to` (its maximum, `hi`).
[[nodiscard]] QLinearGradient MeterGradient(MeterKind kind, double lo, double hi, const QPointF& from, const QPointF& to);
/// The colour of that gradient at `fraction` (0 = minimum, 1 = maximum).
[[nodiscard]] QColor MeterColorAt(MeterKind kind, double lo, double hi, double fraction);

/// A bar filled from the left (or the bottom, `upright`) up to `fraction`. The gradient spans the whole track, so a colour always means the
/// same value.
void FillMeterBar(QPainter& p, const QRectF& track, double fraction, MeterKind kind, double lo, double hi, bool upright = false);
/// A half-circle arc from the left, filled up to `fraction`.
void DrawMeterArc(QPainter& p, const QRectF& arc, double width, double fraction, MeterKind kind, double lo, double hi);

// The Tron look, 2026-12-16: a meter using the Tron colours also gets a faint grid and a glow round what is lit.
/// True when this reading's colours are Tron: chosen for it, or through the shared Meters Gradient.
[[nodiscard]] bool TronLook(MeterKind kind);
/// The grid behind a straight meter.
void DrawTronGrid(QPainter& p, const QRectF& area);
/// The glow round a lit bar, segment or dot. `colours` is the meter's gradient across the whole track.
void DrawTronGlow(QPainter& p, const QRectF& lit, const QLinearGradient& colours);
/// The rings and spokes behind an arc. Angles are in degrees, anticlockwise from three o'clock; `sweep` runs clockwise from `start`.
void DrawTronArcGrid(QPainter& p, const QRectF& arc, double width, double start = 180.0, double sweep = 180.0);
/// The glow round the lit part of an arc, from `start` to `fraction` of `sweep`.
void DrawTronArcGlow(QPainter& p, const QRectF& arc, double width, double fraction, const std::function<QColor(double)>& colourAt,
                     double start = 180.0, double sweep = 180.0);

/// "" = suited to the meter (default), "shared" = the Meters Gradient from Settings, "neon", "neon-pink", "neon-lime" or "tron" = those colours at
/// the same readings, otherwise a gradient library id.
[[nodiscard]] QString MeterGradientChoice(MeterKind kind);
void SetMeterGradientChoice(MeterKind kind, const QString& choice);

/// The "Meter colours" submenu for the kinds shown by a window or HUD.
void AddMeterColourMenu(QMenu& menu, std::initializer_list<MeterKind> kinds, std::function<void()> changed = {});

} // namespace hl2::gui
