#pragma once

#include <QPixmap>
#include <QPoint>
#include <QString>
#include <QWidget>

namespace hl2::gui {

/// A user-chosen logo shown as a frameless, transparent-background window that can be dragged anywhere on screen
/// (over NN-SDR or the desktop). Use a PNG/WebP with an alpha channel for a see-through logo. Settings > Display >
/// Logo drives it; position is remembered. Left-drag moves it, Ctrl+wheel resizes it, right-click gives a small
/// menu (lock in place / hide). "Locked" makes it click-through so it never gets in the way.
class LogoWindow : public QWidget {
    Q_OBJECT
public:
    explicit LogoWindow(QWidget* parent = nullptr);

    /// Loads the image at `path`; returns false (and hides the logo) if it can't be read.
    bool SetImagePath(const QString& path);
    void SetScalePercent(int percent);
    void SetOpacityPercent(int percent);
    void SetAlwaysOnTop(bool onTop);
    /// Locked = click-through (mouse events pass to whatever is underneath), so it can't be dragged or clicked.
    void SetLocked(bool locked);
    /// Shows or hides the logo (only actually shown when an image is loaded).
    void SetLogoVisible(bool visible);

    [[nodiscard]] bool HasImage() const { return !_source.isNull(); }

signals:
    void ScalePercentChanged(int percent); // Ctrl+wheel resized it
    void LockedChanged(bool locked);        // right-click menu changed it
    void HideRequested();                   // right-click menu "Hide logo"

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;

private:
    void Rescale();
    void RestorePosition();
    void SavePosition() const;

    QPixmap _source;
    QPixmap _scaled;
    int _scalePercent = 50;
    int _opacityPercent = 100;
    bool _wantVisible = false;
    bool _locked = false;
    bool _onTop = true;
    bool _dragging = false;
    QPoint _dragOffset;
    bool _positionRestored = false;
};

} // namespace hl2::gui
