#include "weather_popup.hpp"

#include <QDate>
#include <QFrame>
#include <QHBoxLayout>

namespace hl2::gui {
namespace {

// "2026-08-30" -> "Sun" - the forecast row's own compact day label.
// Falls back to the raw ISO string if it doesn't parse (defensive only -
// Open-Meteo always sends ISO dates).
QString ShortDayName(const QString& isoDate) {
    QDate date = QDate::fromString(isoDate, Qt::ISODate);
    return date.isValid() ? date.toString("ddd") : isoDate;
}

} // namespace

WeatherPopup::WeatherPopup(QWidget* parent) : QWidget(parent, Qt::Popup) {
    setObjectName("weatherPopup");
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(8);

    auto* title = new QLabel("Weather", this);
    title->setObjectName("sectionLabel");
    root->addWidget(title);

    _currentLabel = new QLabel("—", this);
    _currentLabel->setStyleSheet("font-size: 28px; font-weight: 600;");
    root->addWidget(_currentLabel);

    _detailLabel = new QLabel(this);
    _detailLabel->setObjectName("captionLabel");
    root->addWidget(_detailLabel);

    auto* divider = new QFrame(this);
    divider->setFrameShape(QFrame::HLine);
    root->addWidget(divider);

    _forecastLayout = new QVBoxLayout();
    _forecastLayout->setSpacing(4);
    root->addLayout(_forecastLayout);

    setFixedWidth(220);
}

void WeatherPopup::SetData(const WeatherData& weather) {
    _currentLabel->setText(QString("%1°C").arg(weather.tempC));
    _detailLabel->setText(QString("%1 · Wind %2 km/h · Humidity %3%")
                               .arg(weather.desc)
                               .arg(weather.windKmh)
                               .arg(weather.humidity));

    QLayoutItem* item;
    while ((item = _forecastLayout->takeAt(0)) != nullptr) {
        delete item->widget();
        delete item;
    }
    // Skip day 0 (today - already shown as "current conditions" above),
    // so the strip only shows the upcoming days.
    for (size_t i = 1; i < weather.days.size(); ++i) {
        const ForecastDay& day = weather.days[i];
        auto* row = new QHBoxLayout();
        auto* dayLabel = new QLabel(ShortDayName(day.date), this);
        dayLabel->setFixedWidth(36);
        auto* descLabel = new QLabel(day.desc, this);
        descLabel->setObjectName("captionLabel");
        auto* rangeLabel = new QLabel(QString("%1° / %2°").arg(day.hiC).arg(day.loC), this);
        row->addWidget(dayLabel);
        row->addWidget(descLabel, 1);
        row->addWidget(rangeLabel);
        _forecastLayout->addLayout(row);
    }
}

void WeatherPopup::SetError(const QString& reason) {
    _currentLabel->setText("—");
    _detailLabel->setText("Weather unavailable: " + reason);
}

} // namespace hl2::gui
