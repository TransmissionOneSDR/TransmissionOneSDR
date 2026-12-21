#pragma once

#include <QLabel>

#include "custom_gradient.hpp"

// Interactive gradient strip, 2026-08-15, REWRITTEN 2026-09-04 - a real Qt
// widget for direct manipulation of gradient stops. Interaction model:
// double-click empty strip to add a stop (color linearly interpolated from
// its new neighbors), click a stop to select it, drag a non-endpoint stop
// to reposition it (clamped between its immediate neighbors so stops can't
// cross/reorder - LerpGradientStops assumes ascending order), the two
// endpoint stops (offset 0.0/1.0) never drag.
//
// REWRITE, 2026-09-04 (user: "i want true custom gradient editing... if
// this is an unfixable bug then would it make sense to use a new
// replacement"): the original implementation painted its fill directly via
// QPainter::fillRect(rect(), QLinearGradient) and never rendered correctly
// on the user's real screen across ~5 independent techniques tried over two
// sessions (QSS via drawPrimitive, QPainter fillRect/drawRect with
// QGradient::ObjectBoundingMode, even hardcoded stop data) - always a flat
// fill showing only the last-processed stop's color, root cause never
// found. This rewrite drops that whole fill mechanism and instead reuses
// the ALREADY-PROVEN-WORKING technique this app's own PresetPreviewOnly
// boxes use for their static preview strip (GradientBoxWidget::
// PreviewGradientCss/StopsToPreviewCss, gradient_box_widget.cpp): a plain
// QLabel with a `background: qlineargradient(...)` stylesheet, rebuilt via
// setStyleSheet() every time the gradient changes. Base class changed from
// QWidget to QLabel specifically to match that proven-working case exactly
// (a QLabel's own default style handling paints a stylesheet gradient
// background correctly with no extra WA_StyledBackground/etc attribute -
// confirmed by reading _previewOnlyStrip's own construction, which sets
// nothing beyond setMinimumHeight before setStyleSheet). paintEvent here
// now does only two things on top of that: call QLabel::paintEvent() first
// (paints the stylesheet background), then draw the interactive stop
// marker circles - it never fills anything itself anymore.
namespace hl2::gui {

class GradientStripWidget : public QLabel {
    Q_OBJECT

public:
    explicit GradientStripWidget(QWidget* parent = nullptr);

    // nullptr = nothing selected, editor panel should hide.
    void SetGradient(CustomGradient* gradient);
    [[nodiscard]] int SelectedStopIndex() const { return _selectedStopIndex; }

    // Called by the owning dialog's RGB sliders/hex box - the strip widget
    // itself has no color-editing UI of its own (it only handles stop
    // position/selection; colour editing lives in the owning editor).
    void SetSelectedStopColor(QColor color);
    // No-op for the two endpoint stops (offset 0.0/1.0) - not deletable,
    // matches DeleteStopButton_Click's own real backstop check.
    void DeleteSelectedStop();

    QSize sizeHint() const override { return QSize(380, 40); }

signals:
    // Fires on ANY real change (add/move/delete/recolor a stop) - listeners
    // should re-render whatever's currently displaying this gradient AND
    // persist the library (CustomGradientLibrary::Instance().Save()).
    void GradientChanged();
    // Fires when the selected stop changes (including to "none", index -1) -
    // listeners should show/hide and repopulate the RGB/hex stop editor.
    void SelectionChanged();

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;

private:
    static constexpr int kMarkerRadius = 7;

    [[nodiscard]] int HitTestStop(int pixelX) const;
    void AddStopAt(int pixelX);
    void SelectStop(int index);
    // Rebuilds and applies the `background: qlineargradient(...)` stylesheet
    // from the current gradient's stops - the ONLY fill mechanism now (see
    // this class's own top-of-file rewrite remarks). Safe to call with a
    // null/empty gradient (falls back to a flat dark fill, matching the old
    // "nothing selected" look).
    void ApplyFillStyleSheet();

    CustomGradient* _gradient = nullptr; // not owned
    int _selectedStopIndex = -1;
    bool _isDraggingStop = false;
};

} // namespace hl2::gui
