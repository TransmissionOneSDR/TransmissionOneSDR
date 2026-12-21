#pragma once

#include <functional>
#include <vector>

#include <QString>

class QWidget;

namespace hl2::gui {

/// Lays rows of controls (a receiver's band / mode buttons and its AGC ... squelch row) over a spectrum, centred, one under the other,
/// below the widgets in `above` (the frequency readout and signal meter). Only the controls themselves take the mouse: a click or wheel
/// in the gaps still reaches the spectrum. The spectrum's DX spot labels are told to stay below the rows (property "dxLabelKeepClear" on
/// the children of `area`); the trace is not held down by them. `host` is not made narrower than the widest row while they are on it.
void PlaceRowsOnSpectrum(QWidget* host, QWidget* area, const std::vector<QWidget*>& rows, const std::vector<QWidget*>& above);

/// Ends it. The rows stay children of the host until the caller puts them back into a layout. Nothing happens if none were placed.
void ReleaseRowsFromSpectrum(QWidget* host);

/// The grip that moves the rows as one group: drag it onto the spectrum (`area`) or up above it and let go. Its right-click menu does the
/// same. `move` is told the new place (true = on the spectrum), after the mouse event is over, and only when it differs from `onSpectrum`.
QWidget* MakeRowsMoveHandle(const QString& text, std::function<QWidget*()> area, std::function<bool()> onSpectrum,
                            std::function<void(bool)> move, QWidget* parent);

} // namespace hl2::gui
