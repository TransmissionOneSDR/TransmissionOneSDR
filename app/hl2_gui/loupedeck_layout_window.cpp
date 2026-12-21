#include "loupedeck_layout_window.hpp"

#include <algorithm>

#include <QComboBox>
#include <QFileInfo>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QHideEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QTimer>
#include <QToolTip>
#include <QVBoxLayout>

#include "window_options_menu.hpp"
#include "window_placement.hpp"

namespace hl2::gui {

namespace {
// Everything is placed on a 640 x 640 drawing and scaled to the window.
constexpr double kSide = 640.0;
constexpr int kKnobSpots = 6;       // the first spots are the knobs, in layout order
constexpr int kTouchSpots = 12;
constexpr int kRoundSpots = 8;
constexpr int kSquareSpots = 12;
constexpr int kWatchMs = 2000;

const char* const kSquareCaps[kSquareSpots] = {"○", "↵", "Undo", "Save", "⌨", "Fn",
                                               "▲ A", "▼ B", "◀ C", "▶ D", "Fn", "E"};

// A saved 0xAARRGGBB colour, or `otherwise` when none was saved.
QColor Saved(quint32 argb, const QColor& otherwise) { return argb == 0 ? otherwise : QColor::fromRgba(argb); }
// Black, or as good as, is how a button with no colour of its own is saved.
bool Coloured(quint32 argb) {
    return argb != 0 && std::max({(argb >> 16) & 0xFF, (argb >> 8) & 0xFF, argb & 0xFF}) > 24;
}
// The ring the CT puts round an assigned round button. It is not in the saved files: this is the blue the Loupedeck software
// draws it in.
const QColor kRoundRing(48, 44, 190);

QString Tip(const QString& what, const CtControl& control) {
    if (!control.Assigned()) return what + QStringLiteral(": nothing assigned");
    return what + QStringLiteral(": ") + control.name + (control.detail.isEmpty() ? QString() : QStringLiteral("\n") + control.detail);
}

// The largest size, from `largest` down, at which the wrapped text fits; text that still does not fit is cut off.
void FitText(QPainter& painter, const QRectF& area, const QString& text, int largest, const QColor& color, bool edged = false) {
    if (text.isEmpty()) return;
    QFont font = painter.font();
    const int flags = Qt::AlignCenter | Qt::TextWordWrap;
    for (int size = largest; size >= 7; --size) {
        font.setPixelSize(size);
        const QRectF need = QFontMetricsF(font).boundingRect(area, flags, text);
        if (size == 7 || (need.width() <= area.width() && need.height() <= area.height())) break;
    }
    painter.save();
    painter.setClipRect(area);
    painter.setFont(font);
    if (edged) {   // a dark edge all round, so the text reads over a spectrum
        painter.setPen(QColor(0, 0, 0, 220));
        for (const QPointF& by : {QPointF(-1.2, 0), QPointF(1.2, 0), QPointF(0, -1.2), QPointF(0, 1.2)}) {
            painter.drawText(area.translated(by), flags, text);
        }
    }
    painter.setPen(color);
    painter.drawText(area, flags, text);
    painter.restore();
}
} // namespace

CtLayoutWidget::CtLayoutWidget(QWidget* parent) : QWidget(parent) {
    _clock.start();
    _unlight = new QTimer(this);
    _unlight->setInterval(100);
    connect(_unlight, &QTimer::timeout, this, [this] {
        std::erase_if(_lit, [this](const auto& entry) { return entry.second <= _clock.elapsed(); });
        if (_lit.empty()) _unlight->stop();
        Changed();
    });
    setMinimumSize(520, 520);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMouseTracking(true);
}

void CtLayoutWidget::Changed() {
    ++_revision;
    update();
}

void CtLayoutWidget::SetSeeThrough(bool on) {
    _seeThrough = on;
    setAttribute(Qt::WA_TranslucentBackground, on);
    update();
}

void CtLayoutWidget::Mirror(const CtLayoutWidget& source) {
    if (source._revision == _mirrored) return;
    _mirrored = source._revision;
    _layout = source._layout;
    _have = source._have;
    _message = source._message;
    _touchPage = source._touchPage;
    _knobPage = source._knobPage;
    _wheelPage = source._wheelPage;
    _liveScreen = source._liveScreen;
    _liveFace = source._liveFace;
    _lit.clear();
    for (const auto& [spot, until] : source._lit) _lit[spot] = _clock.elapsed() + (until - source._clock.elapsed());
    update();
}

void CtLayoutWidget::SetLayoutData(const CtLayout& layout) {
    _layout = layout;
    _have = true;
    SetPages(_touchPage, _knobPage, _wheelPage);
}

void CtLayoutWidget::Clear(const QString& message) {
    _layout = {};
    _have = false;
    _message = message;
    SetPages(0, 0, 0);
}

void CtLayoutWidget::SetLiveDial(const QString& screen, const DialFace& face) {
    if (screen == _liveScreen && face == _liveFace) return;
    _liveScreen = screen;
    _liveFace = face;
    Changed();
}

bool CtLayoutWidget::ShowingLiveDial() const {
    return _have && !_liveScreen.isEmpty() && _wheelPage < static_cast<int>(_layout.wheelPages.size()) &&
           _layout.wheelPages[static_cast<size_t>(_wheelPage)].screen == _liveScreen;
}

void CtLayoutWidget::Light(int spot, int forMs) {
    _lit[spot] = _clock.elapsed() + forMs;
    _unlight->start();
    Changed();
}

bool CtLayoutWidget::IsLit(int spot) const {
    const auto found = _lit.find(spot);
    return found != _lit.end() && found->second > _clock.elapsed();
}

int CtLayoutWidget::SpotFor(const CtUse& use) {
    switch (use.area) {
        case CtUse::Area::Knob: return use.index;
        case CtUse::Area::Touch: return kKnobSpots + use.index;
        case CtUse::Area::Round: return kKnobSpots + kTouchSpots + use.index;
        case CtUse::Area::Square: return kKnobSpots + kTouchSpots + kRoundSpots + use.index;
        case CtUse::Area::Dial: return kKnobSpots + kTouchSpots + kRoundSpots + kSquareSpots;
    }
    return -1;
}

void CtLayoutWidget::SetPages(int touch, int knobs, int wheel) {
    // A light belongs to what was on the page it was lit on.
    if (!_lit.empty()) _lit.clear();
    const auto within = [](int value, size_t count) { return std::clamp(value, 0, std::max(0, static_cast<int>(count) - 1)); };
    _touchPage = within(touch, _layout.touchPages.size());
    _knobPage = within(knobs, _layout.knobPages.size());
    _wheelPage = within(wheel, _layout.wheelPages.size());
    Changed();
}

std::vector<CtLayoutWidget::Spot> CtLayoutWidget::Spots() const {
    std::vector<Spot> spots;
    if (!_have) return spots;
    const auto colours = [](Spot& spot, const CtControl& control) {
        spot.backColor = control.backColor;
        spot.textColor = control.textColor;
        spot.iconText = control.iconText;
    };

    const CtKnobPage knobs = _layout.knobPages.empty() ? CtKnobPage{} : _layout.knobPages[static_cast<size_t>(_knobPage)];
    for (int i = 0; i < kKnobSpots; ++i) {
        const bool right = i >= 3;
        const CtKnob& knob = knobs.knobs[static_cast<size_t>(i)];
        const QString what = QStringLiteral("%1 knob %2").arg(right ? "Right" : "Left").arg(i % 3 + 1);
        QString text = knob.turn.name;
        if (knob.press.Assigned()) text += QStringLiteral("\npress: ") + knob.press.name;
        spots.push_back({QRectF(right ? 478 : 66, 30 + (i % 3) * 87.0, 96, 84), {}, text,
                         Tip(what + " turn", knob.turn) + "\n" + Tip(what + " press", knob.press)});
        colours(spots.back(), knob.turn.Assigned() ? knob.turn : knob.press);
    }

    const CtTouchPage touch = _layout.touchPages.empty() ? CtTouchPage{} : _layout.touchPages[static_cast<size_t>(_touchPage)];
    for (int i = 0; i < kTouchSpots; ++i) {
        const CtControl& button = touch.buttons[static_cast<size_t>(i)];
        spots.push_back({QRectF(168 + (i % 4) * 77.0, 30 + (i / 4) * 87.0, 73, 84), {}, button.name,
                         Tip(QStringLiteral("Touch button %1").arg(i + 1), button), button.touchPage});
        colours(spots.back(), button);
    }

    for (int i = 0; i < kRoundSpots; ++i) {
        const CtControl& button = _layout.roundButtons[static_cast<size_t>(i)];
        spots.push_back({QRectF(28 + i * 74.0, 316, 66, 66), QString::number(i + 1), button.name,
                         Tip(QStringLiteral("Round button %1").arg(i + 1), button), button.touchPage});
        colours(spots.back(), button);
    }

    for (int i = 0; i < kSquareSpots; ++i) {
        const CtControl& button = _layout.squareButtons[static_cast<size_t>(i)];
        const bool right = i >= 6;
        const int cell = i % 6;
        spots.push_back({QRectF((right ? 468 : 12) + (cell % 2) * 82.0, 404 + (cell / 2) * 74.0, 78, 70),
                         QString::fromUtf8(kSquareCaps[i]), button.name,
                         Tip(QStringLiteral("%1 button %2").arg(right ? "Right" : "Left", QString::fromUtf8(kSquareCaps[i])), button), button.touchPage});
        colours(spots.back(), button);
    }

    const CtWheelPage wheel = _layout.wheelPages.empty() ? CtWheelPage{} : _layout.wheelPages[static_cast<size_t>(_wheelPage)];
    QStringList lines{wheel.name};
    if (wheel.screen != wheel.name) lines << wheel.screen;
    if (wheel.turn.Assigned()) lines << QStringLiteral("turn: ") + wheel.turn.name;
    if (wheel.press.Assigned()) lines << QStringLiteral("press: ") + wheel.press.name;
    lines.removeAll(QString());
    spots.push_back({QRectF(188, 398, 264, 232), {}, lines.join('\n'),
                     QStringLiteral("Dial: ") + lines.join('\n') +
                         (wheel.screen.startsWith("T1 ") ? QStringLiteral("\nWhat turning and tapping do here is set by the T1 dial screen itself.") : QString())});
    return spots;
}

double CtLayoutWidget::Scale() const { return std::max(0.1, std::min(width(), height()) / kSide); }

QPointF CtLayoutWidget::ToDrawing(const QPointF& point) const {
    const double scale = Scale();
    return {(point.x() - (width() - kSide * scale) / 2.0) / scale, (point.y() - (height() - kSide * scale) / 2.0) / scale};
}

const CtLayoutWidget::Spot* CtLayoutWidget::SpotAt(const std::vector<Spot>& spots, const QPointF& point) const {
    const QPointF at = ToDrawing(point);
    for (const Spot& spot : spots) {
        if (spot.area.contains(at)) return &spot;
    }
    return nullptr;
}

bool CtLayoutWidget::event(QEvent* event) {
    if (event->type() == QEvent::ToolTip) {
        const auto* help = static_cast<QHelpEvent*>(event);
        const auto spots = Spots();
        if (const Spot* spot = SpotAt(spots, help->pos())) QToolTip::showText(help->globalPos(), spot->tip, this);
        else QToolTip::hideText();
        return true;
    }
    if (event->type() == QEvent::MouseMove) {
        const auto spots = Spots();
        const Spot* spot = SpotAt(spots, static_cast<QMouseEvent*>(event)->position());
        setCursor(spot && spot->touchPage >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
    }
    return QWidget::event(event);
}

void CtLayoutWidget::mouseReleaseEvent(QMouseEvent* event) {
    const auto spots = Spots();
    const Spot* spot = SpotAt(spots, event->position());
    if (event->button() == Qt::LeftButton && spot && spot->touchPage >= 0 && touchPageClicked) touchPageClicked(spot->touchPage);
}

void CtLayoutWidget::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    if (!_have) {
        painter.setPen(palette().color(QPalette::WindowText));
        painter.drawText(rect().adjusted(20, 20, -20, -20), Qt::AlignCenter | Qt::TextWordWrap, _message);
        return;
    }
    const double scale = Scale();
    painter.translate((width() - kSide * scale) / 2.0, (height() - kSide * scale) / 2.0);
    painter.scale(scale, scale);

    const QColor body(34, 34, 38), edge(78, 78, 86), assignedEdge(0, 200, 120), faint(120, 120, 128), white(Qt::white);
    const bool through = _seeThrough;
    const auto fill = [through](const QColor& color) { return through ? QBrush(Qt::NoBrush) : QBrush(color); };
    painter.setPen(QPen(edge, 2));
    painter.setBrush(fill(body));
    painter.drawRoundedRect(QRectF(1, 1, kSide - 2, kSide - 2), 26, 26);
    painter.setBrush(fill(Qt::black));
    painter.drawRoundedRect(QRectF(62, 24, 516, 270), 10, 10);   // the touch screen

    const auto spots = Spots();
    // The knobs themselves, beside their names on the screen.
    for (int i = 0; i < kKnobSpots; ++i) {
        painter.setPen(QPen(spots[static_cast<size_t>(i)].text.trimmed().isEmpty() ? edge : assignedEdge, 3));
        painter.setBrush(fill(QColor(18, 18, 20)));
        painter.drawEllipse(QPointF(i >= 3 ? 608 : 32, 72 + (i % 3) * 87.0), 23, 23);
    }

    int index = 0;
    for (const Spot& spot : spots) {
        const int i = index++;
        const bool assigned = !spot.text.trimmed().isEmpty();
        // The CT's own colour for this control, where one is saved. On a HUD nothing is filled: the colour goes to the outline.
        const bool coloured = Coloured(spot.backColor);
        const QColor own = Saved(spot.backColor, assignedEdge);
        if (i < kKnobSpots) {
            if (coloured && !through) {
                painter.setPen(Qt::NoPen);
                painter.setBrush(own);
                painter.drawRoundedRect(spot.area, 8, 8);
            }
            FitText(painter, spot.area.adjusted(2, 2, -2, -2), spot.text, 15, Saved(spot.textColor, white), through);
        } else if (i < kKnobSpots + kTouchSpots) {
            // As on the CT: its colour, with what it writes on the button. Without a saved icon, the action's name.
            const bool iconed = spot.backColor != 0;
            const QColor tile = iconed ? own : assigned ? QColor(0, 110, 66) : QColor(26, 26, 30);
            painter.setPen(through ? QPen(coloured ? own : assigned ? assignedEdge : edge, coloured ? 4 : 2) : QPen(Qt::NoPen));
            painter.setBrush(fill(tile));
            painter.drawRoundedRect(spot.area.adjusted(2, 2, -2, -2), 8, 8);
            const bool written = !spot.iconText.isEmpty();
            // Text saved for a coloured button may not read over a spectrum without its fill: white there.
            FitText(painter, spot.area.adjusted(5, 5, -5, -5), written ? spot.iconText : spot.text, written ? 30 : 17,
                    through ? white : Saved(spot.textColor, white), through);
        } else if (i < kKnobSpots + kTouchSpots + kRoundSpots) {
            const QRectF circle(spot.area.center().x() - 24, spot.area.top(), 48, 48);
            painter.setPen(QPen(assigned ? kRoundRing : edge, 4));
            painter.setBrush(fill(QColor(22, 22, 25)));
            painter.drawEllipse(circle);
            FitText(painter, circle, spot.cap, 16, assigned ? white : faint, through);
            // The name under the button; a page button for the page on show is lit.
            const bool shown = spot.touchPage >= 0 && spot.touchPage == _touchPage;
            FitText(painter, QRectF(spot.area.left(), spot.area.top() + 50, spot.area.width(), 26), spot.text, 11,
                    shown ? assignedEdge : white, through);
        } else if (i < kKnobSpots + kTouchSpots + kRoundSpots + kSquareSpots) {
            painter.setPen(QPen(coloured ? own : assigned ? assignedEdge : edge, coloured ? 4 : 2));
            painter.setBrush(fill(QColor(22, 22, 25)));
            painter.drawRoundedRect(spot.area, 9, 9);
            if (assigned) {
                FitText(painter, QRectF(spot.area.left() + 3, spot.area.top() + 2, spot.area.width() - 6, 20), spot.cap, 13, faint, through);
                FitText(painter, spot.area.adjusted(4, 22, -4, -3), spot.text, 16, white, through);
            } else {
                FitText(painter, spot.area.adjusted(4, 4, -4, -4), spot.cap, 18, faint, through);
            }
        } else if (ShowingLiveDial()) {
            PaintDialFace(painter, QRectF(spot.area.center() - QPointF(126, 126), QSizeF(252, 252)), _liveFace, through);
        } else {
            const QPointF centre = spot.area.center();
            painter.setPen(QPen(edge, through ? 5 : 12));
            painter.setBrush(fill(Qt::black));
            painter.drawEllipse(centre, 120, 120);
            FitText(painter, QRectF(centre.x() - 84, centre.y() - 80, 168, 160), spot.text, 19, white, through);
        }
    }

    // Controls just used: an amber ring over whatever is drawn there.
    const QColor amber(255, 176, 0);
    for (int i = 0; i < static_cast<int>(spots.size()); ++i) {
        if (!IsLit(i)) continue;
        const QRectF area = spots[static_cast<size_t>(i)].area;
        painter.setPen(QPen(amber, 5));
        painter.setBrush(QColor(255, 176, 0, 60));
        if (i < kKnobSpots) {
            painter.drawRoundedRect(area, 8, 8);
            painter.drawEllipse(QPointF(i >= 3 ? 608 : 32, 72 + (i % 3) * 87.0), 25, 25);
        } else if (i < kKnobSpots + kTouchSpots) {
            painter.drawRoundedRect(area.adjusted(2, 2, -2, -2), 8, 8);
        } else if (i < kKnobSpots + kTouchSpots + kRoundSpots) {
            painter.drawEllipse(QRectF(area.center().x() - 24, area.top(), 48, 48));
        } else if (i < kKnobSpots + kTouchSpots + kRoundSpots + kSquareSpots) {
            painter.drawRoundedRect(area, 9, 9);
        } else {
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(area.center(), 120, 120);
        }
    }
}

LoupedeckLayoutWindow::LoupedeckLayoutWindow(QString profileFolder, QWidget* parent)
    : QMainWindow(parent), _folder(std::move(profileFolder)) {
    setWindowTitle(QStringLiteral("Loupedeck CT Layout"));
    EnableWindowOptionsMenu(this, {true, {}, {}, true});   // right-click: this window's tick boxes and drop-downs
    OfferHudInOptionsMenu(this, "ctlayout");
    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);

    const auto box = [central](QHBoxLayout* row, const QString& label, const QString& tip) {
        auto* caption = new QLabel(label, central);
        auto* combo = new QComboBox(central);
        combo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
        combo->setToolTip(tip);
        combo->setAccessibleName(label);
        caption->setBuddy(combo);
        row->addWidget(caption);
        row->addWidget(combo);
        return combo;
    };
    auto* first = new QHBoxLayout;
    _profileBox = box(first, QStringLiteral("Profile"),
                      QStringLiteral("The Loupedeck CT profiles saved on this PC. This window only reads them: change them in the Loupedeck software."));
    auto* reload = new QPushButton(QStringLiteral("Reload"), central);
    reload->setToolTip(QStringLiteral("Looks for the profiles again and re-reads the one shown. Changes saved by the Loupedeck software are also picked up by themselves."));
    first->addWidget(reload);
    first->addStretch(1);
    layout->addLayout(first);

    auto* second = new QHBoxLayout;
    _touchBox = box(second, QStringLiteral("Touch buttons"), QStringLiteral("Which page of touch buttons is drawn. Clicking a round button that switches page does the same."));
    _knobBox = box(second, QStringLiteral("Knobs"), QStringLiteral("Which page of the six side knobs is drawn."));
    _wheelBox = box(second, QStringLiteral("Dial"), QStringLiteral("Which page of the big dial is drawn."));
    second->addStretch(1);
    layout->addLayout(second);

    _drawing = new CtLayoutWidget(central);
    _drawing->touchPageClicked = [this](int page) { _touchBox->setCurrentIndex(page); };
    layout->addWidget(_drawing, 1);
    _lastUsed = new QLabel(QStringLiteral("Nothing heard from the CT yet. A control lights when T1 receives its MIDI, so the CT's MIDI port "
                                          "must be switched on in T1's MIDI settings."),
                           central);
    _lastUsed->setWordWrap(true);
    layout->addWidget(_lastUsed);
    _status = new QLabel(central);
    _status->setWordWrap(true);
    layout->addWidget(_status);
    setCentralWidget(central);

    connect(reload, &QPushButton::clicked, this, [this] { Rescan(); });
    connect(_profileBox, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (index >= 0 && index < static_cast<int>(_profiles.size())) {
            QSettings().setValue("ctLayoutWindow/profile", _profiles[static_cast<size_t>(index)].path);
        }
        LoadSelected();
    });
    for (QComboBox* combo : {_touchBox, _knobBox, _wheelBox}) {
        connect(combo, &QComboBox::currentIndexChanged, this, [this] { PagesChosen(); });
    }
    _watch = new QTimer(this);
    _watch->setInterval(kWatchMs);
    connect(_watch, &QTimer::timeout, this, [this] { CheckForChanges(); });

    resize(760, 880);
    Rescan();
    RememberPlacement(this, "ctLayoutWindow/geometry");
}

void LoupedeckLayoutWindow::Rescan() {
    _profiles = FindCtProfiles(_folder);
    // The profile chosen before, if it is still there; otherwise the one saved most recently.
    const QString wanted = QSettings().value("ctLayoutWindow/profile").toString();
    {
        const QSignalBlocker quiet(_profileBox);
        _profileBox->clear();
        int select = 0;
        for (size_t i = 0; i < _profiles.size(); ++i) {
            const CtProfileFile& profile = _profiles[i];
            _profileBox->addItem(QStringLiteral("%1  (saved %2)").arg(profile.name, profile.modified.toString("d MMM yyyy HH:mm")));
            if (profile.path == wanted) select = static_cast<int>(i);
        }
        if (!_profiles.empty()) _profileBox->setCurrentIndex(select);
    }
    LoadSelected();
}

void LoupedeckLayoutWindow::LoadSelected() {
    const int index = _profileBox->currentIndex();
    if (index < 0 || index >= static_cast<int>(_profiles.size())) {
        _loadedPath.clear();
        FillPageBoxes({});
        _drawing->Clear(QStringLiteral("No Loupedeck CT profile was found on this PC."));
        _status->setText(QStringLiteral("Looked in %1").arg(_folder));
        return;
    }
    const QString path = _profiles[static_cast<size_t>(index)].path;
    const QDateTime modified = QFileInfo(path).lastModified();
    const auto loaded = LoadCtProfile(path);
    if (!loaded) {
        // It may be half way through being saved: keep what is drawn and try again on the next look.
        _status->setText(QStringLiteral("The profile could not be read just now."));
        if (path != _loadedPath) _drawing->Clear(QStringLiteral("This profile could not be read."));
        return;
    }
    _loadedPath = path;
    _loadedModified = modified;
    const bool firstRead = _drawing->LayoutData().wheelPages.empty();
    _drawing->SetLayoutData(*loaded);
    FillPageBoxes(*loaded);
    if (firstRead) FollowLiveScreen();
    _status->setText(QStringLiteral("As saved by the Loupedeck software. Controls that send MIDI light when used, and the page turns to match; other "
                                    "controls cannot be seen from here. Hover over a control for details."));
}

void LoupedeckLayoutWindow::FillPageBoxes(const CtLayout& layout) {
    const auto fill = [](QComboBox* combo, const auto& pages, int current) {
        const QSignalBlocker quiet(combo);
        combo->clear();
        for (const auto& page : pages) combo->addItem(page.name);
        if (combo->count() > 0) combo->setCurrentIndex(std::min(current, combo->count() - 1));
    };
    fill(_touchBox, layout.touchPages, _drawing->TouchPage());
    fill(_knobBox, layout.knobPages, _drawing->KnobPage());
    fill(_wheelBox, layout.wheelPages, _drawing->WheelPage());
}

void LoupedeckLayoutWindow::PagesChosen() {
    _drawing->SetPages(_touchBox->currentIndex(), _knobBox->currentIndex(), _wheelBox->currentIndex());
}

void LoupedeckLayoutWindow::LiveDial(const QString& screen, const DialFace& face) {
    _drawing->SetLiveDial(screen, face);
    if (screen != _followedScreen) {   // only when the CT changes screen, so the operator can still look at other pages
        _followedScreen = screen;
        FollowLiveScreen();
    }
}

void LoupedeckLayoutWindow::SelectTouchPage(int page) {
    if (page >= 0 && page < _touchBox->count()) _touchBox->setCurrentIndex(page);
}

void LoupedeckLayoutWindow::FollowLiveScreen() {
    if (_followedScreen.isEmpty()) return;
    const auto& pages = _drawing->LayoutData().wheelPages;
    for (size_t i = 0; i < pages.size(); ++i) {
        if (pages[i].screen == _followedScreen) {
            _wheelBox->setCurrentIndex(static_cast<int>(i));
            return;
        }
    }
}

void LoupedeckLayoutWindow::MidiHeard(int status, int number, int value) {
    const int kind = status & 0xF0;
    const bool note = kind == 0x90 || kind == 0x80;
    if (!note && kind != 0xB0) return;
    if (note && (kind == 0x80 || value == 0)) return;
    const CtMidi message{status & 0x0F, note, number};
    const auto use = FindCtMidi(_drawing->LayoutData(), message, _drawing->TouchPage(), _drawing->KnobPage(), _drawing->WheelPage());
    if (!use) {
        _lastUsed->setText(QStringLiteral("Heard MIDI %1 %2 (channel %3), which nothing in this profile sends.")
                               .arg(note ? "note" : "CC").arg(number).arg(message.channel + 1));
        return;
    }
    // Turning to the page first: changing page puts out the lights.
    QComboBox* pageBox = use->area == CtUse::Area::Touch ? _touchBox : use->area == CtUse::Area::Knob ? _knobBox
                         : use->area == CtUse::Area::Dial ? _wheelBox : nullptr;
    if (pageBox && pageBox->currentIndex() != use->page) pageBox->setCurrentIndex(use->page);
    _drawing->Light(CtLayoutWidget::SpotFor(*use));
    _lastUsed->setText(QStringLiteral("Last used: %1 \u2014 %2").arg(use->where, use->name));
}

QString LoupedeckLayoutWindow::LastUsedText() const { return _lastUsed->text(); }

void LoupedeckLayoutWindow::CheckForChanges() {
    if (!_loadedPath.isEmpty() && QFileInfo(_loadedPath).lastModified() != _loadedModified) LoadSelected();
}

void LoupedeckLayoutWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    CheckForChanges();
    _watch->start();
}

void LoupedeckLayoutWindow::hideEvent(QHideEvent* event) {
    _watch->stop();
    QMainWindow::hideEvent(event);
}

} // namespace hl2::gui
