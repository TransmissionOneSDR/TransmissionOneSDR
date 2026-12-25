#include "effect_meters.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

#include <QComboBox>
#include <QContextMenuEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QResizeEvent>
#include <QSettings>
#include <QTimer>
#include <QVBoxLayout>

namespace hl2::gui {

namespace {
const QColor kPanel(16, 19, 28), kTrack(29, 34, 51), kText(207, 214, 228), kBright(241, 243, 248);
constexpr int kRowHeight = 30, kColumnWidth = 116, kLedHeight = 170, kDialHeight = 128, kLedSegments = 14;
}  // namespace

QSize EffectMetersSize(int count, EffectMeterLook look) {
    const int n = std::max(count, 1);
    switch (look) {
    case EffectMeterLook::Leds: return {n * kColumnWidth + 16, kLedHeight};
    case EffectMeterLook::Dials: return {n * kColumnWidth + 16, kDialHeight};
    case EffectMeterLook::Bars: break;
    }
    return {460, n * kRowHeight + 16};
}

void PaintEffectMeters(QPainter& painter, const QRect& area, const std::vector<EffectReading>& readings, EffectMeterLook look, bool panel, bool outline) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    if (panel) painter.fillRect(area, kPanel);
    const auto write = [&painter, outline](const QRect& rect, int flags, const QString& text, const QColor& colour) {
        if (outline) {
            painter.setPen(QColor(0, 0, 0, 210));
            for (int dx = -1; dx <= 1; ++dx) {
                for (int dy = -1; dy <= 1; ++dy) {
                    if (dx != 0 || dy != 0) painter.drawText(rect.translated(dx, dy), flags, text);
                }
            }
        }
        painter.setPen(colour);
        painter.drawText(rect, flags, text);
    };
    const int count = static_cast<int>(readings.size());
    for (int i = 0; i < count; ++i) {
        const EffectReading& r = readings[static_cast<std::size_t>(i)];
        const float f = std::isfinite(r.fraction) ? std::clamp(r.fraction, 0.0f, 1.0f) : 0.0f;
        if (look == EffectMeterLook::Bars) {
            const QRect row(area.left() + 8, area.top() + 8 + i * kRowHeight, area.width() - 16, kRowHeight);
            write(QRect(row.left(), row.top(), 110, row.height()), Qt::AlignLeft | Qt::AlignVCenter, r.label, kText);
            write(QRect(row.right() - 64, row.top(), 64, row.height()), Qt::AlignRight | Qt::AlignVCenter, r.text, kText);
            const QRectF track(row.left() + 114, row.center().y() - 4, std::max(20, row.width() - 114 - 72), 10);
            painter.setPen(Qt::NoPen);
            painter.setBrush(kTrack);
            painter.drawRoundedRect(track, 3, 3);
            painter.setBrush(r.colour);
            if (f > 0.0f) painter.drawRoundedRect(QRectF(track.left(), track.top(), track.width() * f, track.height()), 3, 3);
            continue;
        }
        const int column = area.width() > 16 && count > 0 ? (area.width() - 16) / count : kColumnWidth;
        const int centre = area.left() + 8 + column * i + column / 2;
        if (look == EffectMeterLook::Leds) {
            const int lit = static_cast<int>(std::lround(f * kLedSegments));
            const int foot = area.bottom() - 46;
            painter.setPen(Qt::NoPen);
            for (int s = 0; s < kLedSegments; ++s) {
                painter.setBrush(s < lit ? r.colour : kTrack);
                painter.drawRoundedRect(QRectF(centre - 26, foot - s * 8, 52, 5), 1, 1);
            }
        } else {
            const int radius = std::min(46, column / 2 - 8);
            const QPointF hub(centre, area.top() + 14 + radius);
            const QRectF circle(hub.x() - radius, hub.y() - radius, radius * 2, radius * 2);
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(kTrack, 9, Qt::SolidLine, Qt::FlatCap));
            painter.drawArc(circle, 0, 180 * 16);
            painter.setPen(QPen(r.colour, 9, Qt::SolidLine, Qt::FlatCap));
            painter.drawArc(circle, 180 * 16, -static_cast<int>(f * 180 * 16));
            const double angle = std::numbers::pi * (1.0 - static_cast<double>(f));
            painter.setPen(QPen(kBright, 2));
            painter.drawLine(hub, hub + QPointF(std::cos(angle), -std::sin(angle)) * (radius - 8));
            painter.setPen(Qt::NoPen);
            painter.setBrush(kBright);
            painter.drawEllipse(hub, 4, 4);
        }
        write(QRect(centre - column / 2, area.bottom() - 40, column, 18), Qt::AlignCenter, r.label, kText);
        write(QRect(centre - column / 2, area.bottom() - 21, column, 18), Qt::AlignCenter, r.text, kBright);
    }
    painter.restore();
}

namespace {
const char* const kLookNames[] = {"Slim bars", "LED columns", "Needle dials"};
constexpr char kLookKey[] = "gui/effectMeterLook", kHiddenKey[] = "gui/effectMetersHidden", kPanelKey[] = "gui/effectMeterHudPanel";

// Held in memory: they are wanted several times a frame, by the window and by the HUD.
struct Choices {
    bool loaded = false;
    int look = 0;
    QStringList hidden;
    bool panel = false;
};
Choices& Stored() {
    static Choices choices;
    return choices;
}
const Choices& Saved() {
    Choices& choices = Stored();
    if (!choices.loaded) {
        const QSettings settings;
        choices = {true, std::clamp(settings.value(kLookKey, 0).toInt(), 0, 2), settings.value(kHiddenKey).toStringList(), settings.value(kPanelKey, false).toBool()};
    }
    return choices;
}
}  // namespace

void ReloadEffectMeterChoices() { Stored().loaded = false; }

EffectMetersView::EffectMetersView(std::vector<EffectMeterSource> sources, bool onHud, QWidget* parent)
    : QWidget(parent), _sources(std::move(sources)), _values(_sources.size(), 0.0f), _onHud(onHud) {
    for (std::size_t i = 0; i < _sources.size(); ++i) _values[i] = _sources[i].low;
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this] { Tick(); });
    timer->start(40);
}

EffectMeterLook EffectMetersView::Look() const {
    return static_cast<EffectMeterLook>(Saved().look);
}

void EffectMetersView::SetLook(EffectMeterLook look) {
    Saved();
    Stored().look = static_cast<int>(look);
    QSettings().setValue(kLookKey, static_cast<int>(look));
    FitHeight();
    update();
}

std::vector<QString> EffectMetersView::Shown() const {
    const QStringList& hidden = Saved().hidden;
    std::vector<QString> shown;
    for (const EffectMeterSource& s : _sources) {
        if (!hidden.contains(s.label)) shown.push_back(s.label);
    }
    return shown;
}

void EffectMetersView::SetShown(const QString& label, bool shown) {
    const std::vector<QString> now = Shown();
    if (!shown && now.size() == 1 && now.front() == label) return;   // an empty panel would leave nothing to right-click
    QStringList hidden = Saved().hidden;
    hidden.removeAll(label);
    if (!shown) hidden.append(label);
    Stored().hidden = hidden;
    QSettings().setValue(kHiddenKey, hidden);
    FitHeight();
    update();
}

QSize EffectMetersView::NaturalSize() const {
    return EffectMetersSize(static_cast<int>(Shown().size()), Look());
}

void EffectMetersView::FillMenu(QMenu& menu) {
    // The view is the context of every entry: a HUD rebuilt while its menu is open takes the connections with it.
    QMenu* styles = menu.addMenu("Meter style");
    for (int i = 0; i < 3; ++i) {
        QAction* action = styles->addAction(kLookNames[i]);
        action->setCheckable(true);
        action->setChecked(static_cast<int>(Look()) == i);
        connect(action, &QAction::triggered, this, [this, i] { SetLook(static_cast<EffectMeterLook>(i)); });
    }
    QMenu* meters = menu.addMenu("Meters shown");
    const std::vector<QString> shown = Shown();
    for (const EffectMeterSource& s : _sources) {
        const QString label = s.label;
        const bool on = std::find(shown.begin(), shown.end(), label) != shown.end();
        QAction* action = meters->addAction(label);
        action->setCheckable(true);
        action->setChecked(on);
        action->setEnabled(!on || shown.size() > 1);
        connect(action, &QAction::toggled, this, [this, label](bool wanted) { SetShown(label, wanted); });
    }
    if (!_onHud) return;
    QAction* panel = menu.addAction("Dark background behind the meters");
    panel->setCheckable(true);
    panel->setChecked(Saved().panel);
    connect(panel, &QAction::toggled, this, [this](bool on) {
        Stored().panel = on;
        QSettings().setValue(kPanelKey, on);
        update();
    });
}

void EffectMetersView::paintEvent(QPaintEvent*) {
    const std::vector<QString> shown = Shown();
    std::vector<EffectReading> readings;
    for (std::size_t i = 0; i < _sources.size(); ++i) {
        const EffectMeterSource& s = _sources[i];
        if (std::find(shown.begin(), shown.end(), s.label) == shown.end()) continue;
        const float value = _values[i];
        const int whole = static_cast<int>(std::lround(value));
        QString text = whole == 0 && s.format.startsWith('-') ? s.format.mid(1).arg(0) : s.format.arg(whole);   // never "-0 dB"
        if (s.low < 0 && value <= s.low) text = "-";
        readings.push_back({s.label, text, s.full > s.low ? (value - s.low) / (s.full - s.low) : 0.0f, s.colour});
    }
    QPainter painter(this);
    if (!_onHud) {
        PaintEffectMeters(painter, rect(), readings, Look());
        return;
    }
    const QSize natural = NaturalSize();
    const double scale = std::min(width() / static_cast<double>(natural.width()), height() / static_cast<double>(natural.height()));
    painter.translate((width() - natural.width() * scale) / 2.0, (height() - natural.height() * scale) / 2.0);
    painter.scale(scale, scale);
    painter.setFont(_hudFont);
    PaintEffectMeters(painter, QRect(QPoint(0, 0), natural), readings, Look(), Saved().panel, _outline);
}

void EffectMetersView::SetHudStyle(const QFont& font, bool outline, int heightPx) {
    _hudFont = font;
    _hudFont.setPointSizeF(9.0);   // the size follows the HUD: the whole drawing is scaled
    _outline = outline;
    _hudHeight = heightPx;
    FitHeight();
    update();
}

void EffectMetersView::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    if (event->size().width() != event->oldSize().width()) FitHeight();
}

void EffectMetersView::FitHeight() {
    if (!_onHud || _hudHeight <= 0) return;
    const QSize natural = NaturalSize();
    double scale = _hudHeight / static_cast<double>(kEffectMetersHudHeight);
    if (testAttribute(Qt::WA_Resized) && width() > 0) scale = std::min(scale, width() / static_cast<double>(natural.width()));
    const int wanted = std::max(20, static_cast<int>(std::lround(natural.height() * scale)));
    if (minimumHeight() == wanted && maximumHeight() == wanted) return;
    setFixedHeight(wanted);
    if (_refit) _refit();
}

void EffectMetersView::Tick() {
    if (!isVisible()) return;
    FitHeight();   // the style or the meters may have been changed in the window
    for (std::size_t i = 0; i < _sources.size(); ++i) {
        const float now = _sources[i].read ? _sources[i].read() : _sources[i].low;
        _values[i] = now >= _values[i] ? now : std::max(now, _values[i] - (_sources[i].full - _sources[i].low) / 25.0f);   // full scale falls in a second
    }
    update();
}

EffectMetersWindow::EffectMetersWindow(std::vector<EffectMeterSource> sources, QWidget* parent) : QWidget(parent, Qt::Tool) {
    setWindowTitle("Effect meters");
    setToolTip("Right-click for the style, which meters are shown and the HUD");

    auto* layout = new QVBoxLayout(this);
    auto* row = new QHBoxLayout;
    row->addWidget(new QLabel("Meter style:", this));
    _style = new QComboBox(this);
    for (const char* name : kLookNames) _style->addItem(name);
    _style->setToolTip("How the effect meters are drawn.");
    row->addWidget(_style);
    row->addStretch();
    layout->addLayout(row);
    _view = new EffectMetersView(std::move(sources), /*onHud=*/false, this);
    layout->addWidget(_view, 1);
    _style->setCurrentIndex(static_cast<int>(_view->Look()));
    connect(_style, &QComboBox::currentIndexChanged, this, [this](int index) {
        _view->SetLook(static_cast<EffectMeterLook>(std::clamp(index, 0, 2)));
        Follow();
    });

    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this] { Follow(); });
    timer->start(100);
    Follow();
}

void EffectMetersWindow::Follow() {
    _style->setCurrentIndex(static_cast<int>(_view->Look()));
    const QSize size = _view->NaturalSize();
    if (size == _size) return;
    _size = size;
    _view->setMinimumSize(size);
    adjustSize();
    resize(sizeHint().expandedTo(minimumSizeHint()));
}

void EffectMetersWindow::contextMenuEvent(QContextMenuEvent* event) {
    QMenu menu(this);
    _view->FillMenu(menu);
    if (extraMenu) extraMenu(menu);
    menu.exec(event->globalPos());
}

} // namespace hl2::gui
