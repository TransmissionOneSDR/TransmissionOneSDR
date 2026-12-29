#include "ps_window.hpp"

#include <algorithm>
#include <cmath>

#include <QCloseEvent>
#include <QFontInfo>
#include <QResizeEvent>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QPainter>
#include <QScreen>
#include <QScrollArea>
#include <QSettings>
#include <QSplitter>
#include <QVBoxLayout>

#include "theme.hpp"
#include "window_options_menu.hpp"

namespace hl2::gui {

namespace {
constexpr const char* kGeometryKey = "pureSignalWindow/geometry";
}

PureSignalWindow::PureSignalWindow(QWidget* controls, QWidget* meter, QWidget* spectrumView, QWidget* distortion, QWidget* ampView, QWidget* parent)
    : QWidget(parent, Qt::Window) {
    setWindowTitle("Transmission One SDR - PureSignal");
    MarkAsPanel(this);
    EnableWindowOptionsMenu(this, {false, {}, {}, true, {}, {}, {}});   // right-click: Settings and close
    OfferHudInOptionsMenu(this, "puresignal");   // 2026-12-09: the feedback meter as a HUD

    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(controls);
    _controlsScroll = scroll;

    auto* lower = new QSplitter(Qt::Horizontal, this);
    lower->addWidget(distortion);
    lower->addWidget(ampView);
    lower->setChildrenCollapsible(false);
    lower->setStretchFactor(0, 2);
    lower->setStretchFactor(1, 3);

    auto* split = new QSplitter(Qt::Vertical, this);
    split->addWidget(spectrumView);
    split->addWidget(lower);
    split->setChildrenCollapsible(false);
    split->setStretchFactor(0, 1);
    split->setStretchFactor(1, 1);

    auto* graphs = new QWidget(this);
    auto* column = new QVBoxLayout(graphs);
    column->setContentsMargins(0, 0, 0, 0);
    column->addWidget(meter);
    column->addWidget(split, 1);

    auto* columns = new QSplitter(Qt::Horizontal, this);
    columns->addWidget(scroll);
    columns->addWidget(graphs);
    columns->setChildrenCollapsible(false);
    columns->setStretchFactor(1, 1);

    // At a large screen scale, or in a small window, the whole panel scrolls instead of squashing its graphs.
    auto* whole = new QScrollArea(this);
    whole->setWidgetResizable(true);
    whole->setFrameShape(QFrame::NoFrame);
    whole->setWidget(columns);

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->addWidget(whole);

    const QByteArray saved = QSettings().value(kGeometryKey).toByteArray();
    if (saved.isEmpty() || !restoreGeometry(saved)) {
        QSize wanted(1340, 860);
        const QScreen* screen = parent ? parent->screen() : QGuiApplication::primaryScreen();
        if (screen) wanted = wanted.boundedTo(screen->availableGeometry().size() * 0.94);
        resize(wanted);
    }
}

double PureSignalWindow::ContentScale(const QSize& size) {
    // Both sides count, so the contents suit the room there is; below 0.85 the text gets hard to read and the panel scrolls instead.
    return std::clamp(std::min(size.width() / 1340.0, size.height() / 860.0), 0.85, 1.8);
}

void PureSignalWindow::ScaleContents() {
    if (_baseTextPixels <= 0) {
        ensurePolished();
        const int found = QFontInfo(font()).pixelSize();
        _baseTextPixels = found > 0 ? found : 14;
    }
    const double scale = ContentScale(size());
    const int pixels = std::max(9, static_cast<int>(std::lround(_baseTextPixels * scale)));
    if (pixels == _textPixels) return;   // only when the text size really changes: restyling lays everything out again
    _textPixels = pixels;
    // A style sheet of the panel's own, because the app's sheet sets a text size on every widget and would win over setFont.
    setStyleSheet(QString("QWidget { font-size: %1px; }").arg(pixels));
    _controlsScroll->setMinimumWidth(static_cast<int>(std::lround(410 * static_cast<double>(pixels) / _baseTextPixels)));
}

void PureSignalWindow::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.fillRect(rect(), PanelGradientBrush(rect(), QColor(0x0b, 0x0c, 0x0f)));
}

void PureSignalWindow::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    ScaleContents();
}

void PureSignalWindow::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    ScaleContents();
}

void PureSignalWindow::hideEvent(QHideEvent* event) {
    QSettings().setValue(kGeometryKey, saveGeometry());
    QWidget::hideEvent(event);
}

void PureSignalWindow::closeEvent(QCloseEvent* event) {
    event->ignore();
    hide();
}

} // namespace hl2::gui
