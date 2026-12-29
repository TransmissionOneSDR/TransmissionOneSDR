#include "rotator_map_widget.hpp"

#include <cmath>

#include <QCoreApplication>
#include <QDir>
#include <QLabel>
#include <QShowEvent>
#include <QUrl>
#include <QVBoxLayout>
#ifdef HL2_ENABLE_LIVE_MAP
#include <QWebEngineSettings>
#include <QWebEngineView>
#endif

#include "hl2/logbook/geo_math.hpp"
#include "rotator_pointing.hpp"
#include "theme.hpp"

namespace hl2::gui {

RotatorMapWidget::RotatorMapWidget(QWidget* parent) : QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    setMinimumHeight(320);
#ifndef HL2_ENABLE_LIVE_MAP
    auto* none = new QLabel("The street map is not part of this build (it needs Qt WebEngine). The Compass tab works without it.", this);
    none->setWordWrap(true);
    layout->addWidget(none);
#endif
}

void RotatorMapWidget::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
#ifdef HL2_ENABLE_LIVE_MAP
    if (!_view) {
        _view = new QWebEngineView(this);
        _view->setContextMenuPolicy(Qt::NoContextMenu);
        // A page from disk may only fetch the map pictures with this on (see LiveMapWidget).
        _view->settings()->setAttribute(QWebEngineSettings::LocalContentCanAccessRemoteUrls, true);
        connect(_view, &QWebEngineView::loadFinished, this, [this](bool ok) {
            _loaded = ok;
            Push();
        });
        connect(_view, &QWebEngineView::titleChanged, this, &RotatorMapWidget::OnTitle);
        layout()->addWidget(_view);
        _view->load(QUrl::fromLocalFile(QDir(QCoreApplication::applicationDirPath()).filePath("resources/rotator_map.html")));
    }
#endif
    Push();   // the home location may have changed in Settings
}

void RotatorMapWidget::SetHeading(int azimuth, int target, int beamDeg) {
    if (azimuth == _azimuth && target == _target && beamDeg == _beam) return;
    _azimuth = azimuth;
    _target = target;
    _beam = beamDeg;
    Push();
}

void RotatorMapWidget::Push() {
#ifdef HL2_ENABLE_LIVE_MAP
    if (!_view || !_loaded) return;
    if (const auto home = RotatorHomeLocation())
        _view->page()->runJavaScript(QString("setHome(%1,%2)").arg(home->first, 0, 'f', 5).arg(home->second, 0, 'f', 5));
    _view->page()->runJavaScript(QString("setHeading(%1,%2,%3,'%4')").arg(_azimuth).arg(_target).arg(_beam).arg(AccentColorFor(this).name()));
#endif
}

void RotatorMapWidget::OnTitle(const QString& title) {
    if (!title.startsWith("aim:")) return;
    const QStringList parts = title.mid(4).split(',');
    const auto home = RotatorHomeLocation();
    if (parts.size() < 2 || !home) return;
    bool okLat = false, okLon = false;
    const double lat = parts[0].toDouble(&okLat), lon = parts[1].toDouble(&okLon);
    if (!okLat || !okLon) return;
    emit AzimuthClicked(static_cast<int>(std::lround(hl2::logbook::InitialBearingDeg(home->first, home->second, lat, lon))) % 360);
}

} // namespace hl2::gui
