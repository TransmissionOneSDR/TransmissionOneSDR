#pragma once

#include <QWidget>

class QWebEngineView;

namespace hl2::gui {

/// The zoomable street map in the Rotator window (2026-12-28): home, the antenna's heading and beam, and click to aim. The web
/// page is only loaded once the tab is first shown.
class RotatorMapWidget : public QWidget {
    Q_OBJECT

public:
    explicit RotatorMapWidget(QWidget* parent = nullptr);

    /// azimuth / target below 0 = not known. Beam 0 = not shaded.
    void SetHeading(int azimuth, int target, int beamDeg);

signals:
    void AzimuthClicked(int degrees);

protected:
    void showEvent(QShowEvent* event) override;

private:
    void Push();
    void OnTitle(const QString& title);

    QWebEngineView* _view = nullptr;
    bool _loaded = false;
    int _azimuth = -1;
    int _target = -1;
    int _beam = 0;
};

} // namespace hl2::gui
