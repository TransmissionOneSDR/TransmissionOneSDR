#pragma once

#include <QWidget>

class QPaintEvent;
class QResizeEvent;
class QScrollArea;

class QShowEvent;

namespace hl2::gui {

/// The one PureSignal panel (user, 2026-11-28, design 2): the controls and calibration details on the left; on the right the
/// feedback level, the spectrum, and the distortion figures beside the amplifier curves. Settings builds the parts; this only lays them out. Closing it hides it. Its text,
/// and with it the controls and graph labels, grows and shrinks with the panel.
class PureSignalWindow : public QWidget {
    Q_OBJECT
public:
    PureSignalWindow(QWidget* controls, QWidget* meter, QWidget* spectrumView, QWidget* distortion, QWidget* ampView, QWidget* parent);

    /// How big the contents are drawn for a panel of this size: 1.0 at 1340 x 860.
    [[nodiscard]] static double ContentScale(const QSize& size);
    /// The text size in use, in widget units.
    [[nodiscard]] int TextPixels() const { return _textPixels; }

protected:
    void paintEvent(QPaintEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    void ScaleContents();

    QScrollArea* _controlsScroll = nullptr;
    int _baseTextPixels = 0;   // the app's own text size, which the Text size setting may have changed
    int _textPixels = 0;
};

} // namespace hl2::gui
