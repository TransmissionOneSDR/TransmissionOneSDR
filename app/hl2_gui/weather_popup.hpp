#pragma once

#include <QLabel>
#include <QVBoxLayout>
#include <QWidget>

#include "weather_forecast.hpp"

// Weather popup (2026-08-30). This
// panel has no lightweight web-embed (QtWebEngine is the
// Live Map tab's own multi-hour-Chromium-compile dependency, see
// maps_window.hpp's history - not worth pulling in just for a weather
// popup), so this is a small native panel instead: current
// conditions + 4-day forecast, no map. Qt::Popup (same "click away to
// dismiss" behavior as a combo box dropdown) rather than a modal dialog -
// this is a glanceable readout, not a settings surface.
namespace hl2::gui {

class WeatherPopup : public QWidget {
    Q_OBJECT
public:
    explicit WeatherPopup(QWidget* parent = nullptr);

    void SetData(const WeatherData& data);
    void SetError(const QString& reason);

private:
    QLabel* _currentLabel;
    QLabel* _detailLabel;
    QVBoxLayout* _forecastLayout;
};

} // namespace hl2::gui
