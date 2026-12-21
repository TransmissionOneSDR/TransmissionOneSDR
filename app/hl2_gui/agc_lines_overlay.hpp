#pragma once

// AGC lines on the spectrum (2026-11-29, WDSP's GetRXAAGCThresh / GetRXAAGCHangLevel). The knee line is the level above
// which the AGC holds the audio steady: a signal peaking over it is being levelled, one under it gets full gain and is as
// quiet as it is weak. The hang line (Slow and Long only) is the level above which the AGC's hang time applies.
// Off by default: Settings > Display, next to Peak markers.

#include <functional>

#include <QWidget>

namespace hl2::gui {

/// What the lines show for one receiver, as MainWindow reads it.
struct AgcLinesState {
    bool show = false;          // switched on, connected, AGC not Off, and WDSP gave the levels
    double kneeDb = 0.0;        // on the spectrum's own dB scale
    bool showHang = false;
    double hangDb = 0.0;
    bool automatic = false;     // Auto AGC is setting the threshold, so the line cannot be dragged
};

/// The widget y of `db` in a trace that spans `height` pixels from `top`, held to the trace's edges.
[[nodiscard]] int AgcLineY(double db, double minDb, double maxDb, int top, int height);

class AgcDragHandle;

/// A see-through layer over whichever spectrum renderer is current (like SpectrumInsightOverlay), plus a small tag at the
/// right-hand end of the knee line that can be dragged. Only the tag takes the mouse.
class AgcLinesOverlay final : public QWidget {
public:
    explicit AgcLinesOverlay(QWidget* stack);

    void Feed(const AgcLinesState& state, float minDb, float maxDb);

    /// The tag was pressed, then dragged by so many dB from where it was pressed (up is positive).
    std::function<void()> onDragStart;
    std::function<void(double)> onDrag;

protected:
    void paintEvent(QPaintEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    friend class AgcDragHandle;
    void Relayout();
    void PlaceHandle();
    void TraceSpan(int& top, int& height) const;
    [[nodiscard]] double DbPerPixel() const;

    QWidget* _stack;
    AgcDragHandle* _handle = nullptr;   // a sibling, so that it can take the mouse while this layer does not
    AgcLinesState _state;
    float _minDb = -125.0f;
    float _maxDb = -25.0f;
    bool _dragging = false;
};

} // namespace hl2::gui
