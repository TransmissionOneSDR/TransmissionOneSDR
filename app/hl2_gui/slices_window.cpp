#include "slices_window.hpp"
#include "look_preview.hpp"
#include "window_options_menu.hpp"
#include "meter_widget.hpp"
#include "receiver_panel.hpp"

#include <QCheckBox>
#include <QActionGroup>
#include <QCloseEvent>
#include <QContextMenuEvent>
#include <QComboBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygonF>
#include <QWheelEvent>
#include <QPushButton>
#include <QSettings>
#include <QShortcut>
#include <QShowEvent>
#include <QSlider>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>

#include "hl2/wdsp/wdsp_channel.hpp"
#include "slice_overlay.hpp"
#include "theme.hpp"
#include "window_placement.hpp"

namespace hl2::gui {

namespace {
struct ModeChoice {
    const char* name;
    hl2::wdsp::RxMode mode;
};
constexpr ModeChoice kModes[] = {{"USB", hl2::wdsp::RxMode::Usb},      {"LSB", hl2::wdsp::RxMode::Lsb},         {"CW (upper)", hl2::wdsp::RxMode::CwU},
                                 {"CW (lower)", hl2::wdsp::RxMode::CwL}, {"AM", hl2::wdsp::RxMode::Am},          {"SAM", hl2::wdsp::RxMode::Sam},
                                 {"FM", hl2::wdsp::RxMode::Fm},          {"Digital (upper)", hl2::wdsp::RxMode::DigU}, {"Digital (lower)", hl2::wdsp::RxMode::DigL}};
}  // namespace


// The drawn looks of the Slices window (2026-12-09): cards, a strip of the band, a compact list. They show the same slices as the
// Classic form and work the same: click selects, double-click mutes, the wheel retunes, right-click has mute, mode, width, volume, swap and remove.
class SliceBoard : public QWidget {
public:
    std::function<void(int, const SliceState&)> edit;
    std::function<void(int)> swap, remove, select;
    std::function<void()> add;
    std::function<void(QMenu&)> addLookMenu;

    explicit SliceBoard(QWidget* parent) : QWidget(parent) {
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        setMinimumHeight(200);
    }

    void Set(const std::array<SliceState, kSliceCount>& states, double mainHz, double maxOffsetHz, int look) {
        _states = states;
        _mainHz = mainHz;
        _maxOffset = std::max(1000.0, maxOffsetHz);
        _look = look;
        int rows = 0;
        for (const SliceState& s : states) rows += s.enabled ? 1 : 0;
        const bool free = rows < kSliceCount;
        setMinimumHeight(look == 1 ? 40 + (1 + rows + (free ? 1 : 0)) * 80 : look == 2 ? 150 + (rows + (free ? 1 : 0)) * 30 : 20 + (1 + rows + (free ? 1 : 0)) * 32);
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        _hits.clear();
        const QColor panel(24, 24, 28), dim(154, 154, 162), white(240, 240, 240), green(0, 255, 120);
        const auto text = [&](const QRectF& box, int flags, const QString& s, const QColor& c, double scale = 1.0, bool bold = false) {
            QFont f = font();
            f.setPointSizeF(f.pointSizeF() * scale);
            f.setBold(bold);
            p.setFont(f);
            p.setPen(c);
            const bool wraps = flags & Qt::TextWordWrap;
            p.drawText(box, flags, wraps ? s : QFontMetricsF(f).elidedText(s, Qt::ElideRight, box.width()));   // one-line text is shortened, never cut off
        };
        const auto status = [&](int i) {
            const SliceState& s = _states[static_cast<size_t>(i)];
            const double offset = std::abs(s.frequencyHz - _mainHz);
            if (s.muted) return QString("MUTED (double-click to hear it)");
            return offset <= _maxOffset ? QString("%1 kHz %2 RX1").arg(offset / 1000.0, 0, 'f', 1).arg(s.frequencyHz >= _mainHz ? "above" : "below")
                                        : QString("outside the span: quiet until RX1 is tuned nearer");
        };
        std::vector<int> on;
        for (int i = 0; i < kSliceCount; ++i) if (_states[static_cast<size_t>(i)].enabled) on.push_back(i);
        const bool free = static_cast<int>(on.size()) < kSliceCount;

        if (_look == 1) {   // cards
            double y = 6;
            const auto card = [&](const QColor& edge) {
                const QRectF r(8, y, width() - 16, 72);
                p.setPen(QPen(edge, 1.5));
                p.setBrush(panel);
                p.drawRoundedRect(r, 8, 8);
                y += 80;
                return r;
            };
            const QRectF main = card(green);
            text(main.adjusted(12, 6, -12, 0), Qt::AlignLeft | Qt::AlignTop, "RX1 (main)", green, 1.0, true);
            text(main.adjusted(12, 0, -12, -6), Qt::AlignLeft | Qt::AlignBottom, FrequencyText(_mainHz), white, 1.9, true);
            for (int i : on) {
                const SliceState& s = _states[static_cast<size_t>(i)];
                const QColor colour = SliceOverlay::ColourFor(i);
                const QRectF r = card(colour);
                _hits.push_back({r, i});
                text(r.adjusted(12, 6, -12, 0), Qt::AlignLeft | Qt::AlignTop, QString("Slice %1").arg(SliceOverlay::Letter(i)), colour, 1.0, true);
                text(r.adjusted(12, 6, -12, 0), Qt::AlignRight | Qt::AlignTop, QString("%1  %2 Hz").arg(SlicesWindow::ModeName(s.mode)).arg(s.widthHz), dim);
                text(r.adjusted(12, 0, -12, -6), Qt::AlignLeft | Qt::AlignBottom, FrequencyText(s.frequencyHz), white, 1.9, true);
                const QRectF bar(r.right() - 150, r.bottom() - 22, 138, 6);
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(60, 60, 60));
                p.drawRoundedRect(bar, 3, 3);
                p.setBrush(colour);
                p.drawRoundedRect(QRectF(bar.left(), bar.top(), bar.width() * std::clamp(s.volumePercent / 150.0, 0.0, 1.0), bar.height()), 3, 3);
                const double statusW = std::max(0.0, std::min(318.0, r.width() - 24 - 130));   // leaves room for the frequency on the left
                text(QRectF(r.right() - 12 - statusW, r.bottom() - 42, statusW, 16), Qt::AlignRight | Qt::AlignVCenter, status(i), dim, 0.85);
            }
            if (free) {
                const QRectF r(8, y, width() - 16, 72);
                p.setPen(QPen(QColor(90, 90, 96), 1.5, Qt::DashLine));
                p.setBrush(Qt::NoBrush);
                p.drawRoundedRect(r, 8, 8);
                text(r, Qt::AlignCenter, "+ Add slice", dim);
                _hits.push_back({r, -2});
            }
        } else if (_look == 2) {   // band strip
            const double left = 24, right = width() - 24, axisY = 70;
            const auto xOf = [&](double hz) { return left + (hz - (_mainHz - _maxOffset)) / (2 * _maxOffset) * (right - left); };
            p.setPen(QPen(QColor(110, 110, 118), 2));
            p.drawLine(QPointF(left, axisY), QPointF(right, axisY));
            const double wanted = 2 * _maxOffset / 8.0;
            double step = 10000;
            for (double candidate : {10000.0, 20000.0, 50000.0, 100000.0, 200000.0, 500000.0, 1000000.0}) { step = candidate; if (candidate >= wanted) break; }
            for (double hz = std::ceil((_mainHz - _maxOffset) / step) * step; hz <= _mainHz + _maxOffset; hz += step) {
                p.setPen(QPen(QColor(136, 136, 136), 1));
                p.drawLine(QPointF(xOf(hz), axisY - 5), QPointF(xOf(hz), axisY + 5));
                text(QRectF(xOf(hz) - 40, axisY + 8, 80, 16), Qt::AlignCenter, QString::number(hz / 1e6, 'f', 3), dim, 0.85);
            }
            const double mx = xOf(_mainHz);
            p.setPen(Qt::NoPen);
            p.setBrush(green);
            p.drawPolygon(QPolygonF{QPointF(mx, axisY - 6), QPointF(mx - 6, axisY - 18), QPointF(mx + 6, axisY - 18)});
            text(QRectF(mx - 30, axisY - 40, 60, 16), Qt::AlignCenter, "RX1", green, 1.0, true);
            for (int i : on) {
                const SliceState& s = _states[static_cast<size_t>(i)];
                if (std::abs(s.frequencyHz - _mainHz) > _maxOffset) continue;
                const QColor colour = SliceOverlay::ColourFor(i);
                const double w = std::max(8.0, s.widthHz / (2 * _maxOffset) * (right - left));
                const QRectF r(xOf(s.frequencyHz) - w / 2, axisY - 14, w, 28);
                QColor fill = colour;
                fill.setAlpha(100);
                p.setPen(QPen(colour, 1.5));
                p.setBrush(fill);
                p.drawRect(r);
                text(QRectF(r.center().x() - 20, axisY - 40, 40, 16), Qt::AlignCenter, SliceOverlay::Letter(i), colour, 1.0, true);
                _hits.push_back({r.adjusted(-4, -26, 4, 8), i});
            }
            double y = axisY + 36;
            for (int i : on) {
                const SliceState& s = _states[static_cast<size_t>(i)];
                const QColor colour = SliceOverlay::ColourFor(i);
                const QRectF r(left, y, right - left, 26);
                text(r, Qt::AlignLeft | Qt::AlignVCenter,
                     QString("%1   %2   %3 %4 Hz   volume %5%   %6").arg(SliceOverlay::Letter(i), FrequencyText(s.frequencyHz), SlicesWindow::ModeName(s.mode)).arg(s.widthHz).arg(s.volumePercent).arg(status(i)),
                     colour);
                _hits.push_back({r, i});
                y += 30;
            }
            if (free) {
                const QRectF r(left, y, right - left, 26);
                text(r, Qt::AlignLeft | Qt::AlignVCenter, "+ Add slice", dim);
                _hits.push_back({r, -2});
            }
        } else {   // compact list
            double y = 8;
            const auto row = [&](const QColor& colour, const QString& name, const QString& freq, const QString& mode, double volume, int index) {
                const QRectF r(8, y, width() - 16, 28);
                p.setPen(Qt::NoPen);
                p.setBrush(colour);
                p.drawEllipse(QPointF(r.left() + 8, r.center().y()), 5, 5);
                text(QRectF(r.left() + 22, r.top(), 70, r.height()), Qt::AlignLeft | Qt::AlignVCenter, name, colour, 1.0, true);
                text(QRectF(r.left() + 96, r.top(), 150, r.height()), Qt::AlignLeft | Qt::AlignVCenter, freq, white, 1.15);
                text(QRectF(r.left() + 250, r.top(), std::max(0.0, std::min(190.0, r.right() - 76 - (r.left() + 250))), r.height()), Qt::AlignLeft | Qt::AlignVCenter, mode, dim);
                if (volume >= 0) {
                    for (int k = 0; k < 5; ++k) {
                        p.setPen(Qt::NoPen);
                        p.setBrush(volume * 5 > k * 150.0 ? colour : QColor(60, 60, 60));
                        p.drawRect(QRectF(r.right() - 70 + k * 13, r.center().y() - 6, 10, 12));
                    }
                }
                p.setPen(QPen(QColor(50, 50, 54), 1));
                p.drawLine(QPointF(r.left(), r.bottom() + 1), QPointF(r.right(), r.bottom() + 1));
                if (index != -1) _hits.push_back({r, index});
                y += 32;
            };
            row(green, "RX1", FrequencyText(_mainHz), "main", -1.0, -1);
            for (int i : on) {
                const SliceState& s = _states[static_cast<size_t>(i)];
                row(SliceOverlay::ColourFor(i), QString("Slice %1").arg(SliceOverlay::Letter(i)), FrequencyText(s.frequencyHz),
                    QString(s.muted ? "%1  %2 Hz  muted" : "%1  %2 Hz").arg(SlicesWindow::ModeName(s.mode)).arg(s.widthHz), s.muted ? 0 : s.volumePercent, i);
            }
            if (free) row(dim, "+", "Add slice", QString(), -1.0, -2);
        }
        if (_look != 3) {
            text(QRectF(8, height() - 22, width() - 16, 18), Qt::AlignLeft | Qt::AlignVCenter,
                 "Click selects, double-click mutes, wheel retunes (Shift 1 kHz, Ctrl 10 Hz), right-click for more.", dim, 0.85);
        }
    }

    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton) return;
        const int hit = HitAt(event->position());
        if (hit == -2 && add) add();
        else if (hit >= 0 && select) select(hit);
    }
    void mouseDoubleClickEvent(QMouseEvent* event) override {
        const int hit = HitAt(event->position());
        if (hit >= 0) ToggleMute(hit);
    }
    void wheelEvent(QWheelEvent* event) override {
        const int hit = HitAt(event->position());
        if (hit < 0 || !edit) return;
        if (hit != _wheelHit) { _wheel = 0; _wheelHit = hit; }   // a half notch over one slice is not carried to the next
        _wheel += event->angleDelta().y();
        const int clicks = _wheel / 120;
        _wheel -= clicks * 120;
        if (clicks == 0) return;
        const double step = event->modifiers() & Qt::ShiftModifier ? 1000.0 : event->modifiers() & Qt::ControlModifier ? 10.0 : 100.0;
        SliceState s = _states[static_cast<size_t>(hit)];
        s.frequencyHz = std::max(10000.0, s.frequencyHz + clicks * step);
        edit(hit, s);
        event->accept();
    }
    void contextMenuEvent(QContextMenuEvent* event) override {
        QMenu menu(this);
        const int hit = HitAt(event->pos());
        if (hit >= 0) {
            const SliceState state = _states[static_cast<size_t>(hit)];
            menu.addSection(QString("Slice %1").arg(SliceOverlay::Letter(hit)));
            QAction* mute = menu.addAction("Mute", this, [this, hit] { ToggleMute(hit); });
            mute->setCheckable(true);
            mute->setChecked(state.muted);
            menu.addAction("Swap with RX1", this, [this, hit] { if (swap) swap(hit); });
            menu.addAction("Remove", this, [this, hit] { if (remove) remove(hit); });
            QMenu* modes = menu.addMenu("Mode");
            for (const auto& m : kModes) {
                const int value = static_cast<int>(m.mode);
                QAction* a = modes->addAction(m.name, this, [this, hit, value] {
                    SliceState s = _states[static_cast<size_t>(hit)];
                    s.mode = value;
                    s.widthHz = SlicesWindow::DefaultWidthHz(value);   // a new mode brings its usual width, as on RX1
                    if (edit) edit(hit, s);
                });
                a->setCheckable(true);
                a->setChecked(value == state.mode);
            }
            QMenu* widths = menu.addMenu("Filter width");
            for (int w : {200, 500, 1000, 1800, 2400, 2700, 3000, 6000, 12000}) {
                QAction* a = widths->addAction(QString("%1 Hz").arg(w), this, [this, hit, w] {
                    SliceState s = _states[static_cast<size_t>(hit)];
                    s.widthHz = w;
                    if (edit) edit(hit, s);
                });
                a->setCheckable(true);
                a->setChecked(w == state.widthHz);
            }
            QMenu* volumes = menu.addMenu("Volume");
            for (int v : {0, 25, 50, 75, 100, 125, 150}) {
                QAction* a = volumes->addAction(QString("%1%").arg(v), this, [this, hit, v] {
                    SliceState s = _states[static_cast<size_t>(hit)];
                    s.volumePercent = v;
                    if (edit) edit(hit, s);
                });
                a->setCheckable(true);
                a->setChecked(v == state.volumePercent);
            }
            menu.addSeparator();
        }
        if (addLookMenu) addLookMenu(menu);
        menu.exec(event->globalPos());
    }

private:
    [[nodiscard]] static QString FrequencyText(double hz) {
        const long long v = std::llround(hz);
        return QString("%1.%2.%3").arg(v / 1'000'000).arg(v / 1000 % 1000, 3, 10, QChar('0')).arg(v % 1000, 3, 10, QChar('0'));
    }
    void ToggleMute(int index) {
        if (!edit) return;
        SliceState s = _states[static_cast<size_t>(index)];
        s.muted = !s.muted;
        edit(index, s);
    }
    [[nodiscard]] int HitAt(const QPointF& at) const {
        for (auto it = _hits.rbegin(); it != _hits.rend(); ++it) if (it->first.contains(at)) return it->second;
        return -1;
    }
    std::array<SliceState, kSliceCount> _states{};
    double _mainHz = 0.0, _maxOffset = 24000.0;
    int _look = 1;
    int _wheel = 0;
    int _wheelHit = -1;
    std::vector<std::pair<QRectF, int>> _hits;   // index >= 0 a slice, -2 the add tile
};

void SlicesWindow::AddLookMenu(QMenu& menu) {
    QMenu* sub = menu.addMenu("Slice look");
    auto* group = new QActionGroup(sub);
    const char* names[] = {"Classic form", "Cards", "Band strip", "Compact list"};
    for (int i = 0; i < 4; ++i) {
        QAction* a = sub->addAction(names[i], this, [this, i] {
            _look = i;
            QSettings().setValue("slicesWindow/look", i);
            ApplyLook();
        });
        a->setCheckable(true);
        a->setChecked(i == _look);
        group->addAction(a);
    }
    AttachLookPreviews(sub, {LookSketch::SliceForm, LookSketch::SliceCards, LookSketch::SliceBandStrip, LookSketch::SliceCompact});
}

void SlicesWindow::ApplyLook() {
    const bool classic = _look == 0;
    for (QWidget* w : _classicParts) w->setVisible(classic);
    _board->setVisible(!classic);
    _board->Set(_states, _mainHz, _maxOffsetHz, _look);
}

QString SlicesWindow::ModeName(int mode) {
    for (const auto& m : kModes) {
        if (static_cast<int>(m.mode) == mode) return QString::fromLatin1(m.name);
    }
    return QStringLiteral("?");
}

int SlicesWindow::DefaultWidthHz(int mode) {
    switch (static_cast<hl2::wdsp::RxMode>(mode)) {
    case hl2::wdsp::RxMode::CwU:
    case hl2::wdsp::RxMode::CwL: return 500;
    case hl2::wdsp::RxMode::Am:
    case hl2::wdsp::RxMode::Sam: return 6000;
    case hl2::wdsp::RxMode::Fm: return 12000;
    case hl2::wdsp::RxMode::DigU:
    case hl2::wdsp::RxMode::DigL: return 3000;
    default: return 2700;
    }
}

SlicesWindow::SlicesWindow(QWidget* parent) : QMainWindow(parent) {
    EnableWindowOptionsMenu(this, {true, {}, {}, true, {}, {}, [this](QMenu& menu) { AddLookMenu(menu); }});   // right-click: this window's tick boxes and drop-downs, and the look
    OfferHudInOptionsMenu(this, "slices");
    setToolTip("Your slice receivers. Click selects, double-click mutes or unmutes, the wheel retunes. Right-click to choose the look: cards, band strip or compact list.");
    qRegisterMetaType<hl2::gui::SliceState>("hl2::gui::SliceState");
    setWindowTitle("Transmission One SDR - Slices");
    MarkAsPanel(this);
    setStyleSheet(PanelStyleSheet());

    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);

    auto* hint = new QLabel(
        "Slices are extra receivers listened to at the same time as RX1, anywhere inside the span of RX1's spectrum (no extra hardware). "
        "Shift + click on the spectrum places one there. On the spectrum: drag a band to tune it, wheel to fine tune (Ctrl 10 Hz, Shift 1 kHz), "
        "double-click to mute or unmute it, right-click for its menu (swap with RX1 is there).",
        central);
    hint->setWordWrap(true);
    layout->addWidget(hint);
    _classicParts.push_back(hint);

    // One press to move from slice to slice, whatever the look.
    auto* jumps = new QHBoxLayout();
    jumps->addWidget(new QLabel("Listen to:", central));
    const auto jumpButton = [this, central, jumps](const QString& text, const QString& colour, const QString& tip, int index) {
        auto* button = new QPushButton(text, central);
        button->setCheckable(true);
        button->setMinimumSize(48, 30);
        button->setStyleSheet(QString("QPushButton { border: 1px solid %1; border-radius: 4px; padding: 2px 8px; } QPushButton:checked { background: %1; color: #0a0a0a; font-weight: bold; }").arg(colour));
        button->setToolTip(tip);
        KeepOutOfOptionsMenu(button);
        connect(button, &QPushButton::clicked, this, [this, index] { Jump(index); });
        jumps->addWidget(button);
        return button;
    };
    for (int i = 0; i < kSliceCount; ++i) {
        _jump[static_cast<size_t>(i)] = jumpButton(SliceOverlay::Letter(i), SliceOverlay::ColourFor(i).name(),
                                                   QString("Hear slice %1 and mute the other slices. Key %2.").arg(SliceOverlay::Letter(i)).arg(i + 1), i);
        connect(new QShortcut(QKeySequence(Qt::Key_1 + i), this), &QShortcut::activated, this, [this, i] { Jump(i); });
    }
    _jumpAll = jumpButton("All", "#9aa6b4", "Hear every slice together. Key 0.", -1);
    connect(new QShortcut(QKeySequence(Qt::Key_0), this), &QShortcut::activated, this, [this] { Jump(-1); });
    jumps->addStretch(1);
    layout->addLayout(jumps);

    _addButton = new QPushButton("Add slice", central);
    connect(_addButton, &QPushButton::clicked, this, [this] { emit AddRequested(); });
    auto* top = new QHBoxLayout();
    top->addWidget(_addButton);
    top->addStretch(1);
    layout->addLayout(top);
    _classicParts.push_back(_addButton);

    for (int i = 0; i < kSliceCount; ++i) {
        Row& row = _rows[static_cast<size_t>(i)];
        auto* box = new QGroupBox(QString("Slice %1").arg(SliceOverlay::Letter(i)), central);
        row.box = box;
        const QColor colour = SliceOverlay::ColourFor(i);
        box->setStyleSheet(QString("QGroupBox { border: 1px solid %1; border-radius: 4px; margin-top: 8px; } QGroupBox::title { color: %1; subcontrol-origin: margin; left: 8px; }").arg(colour.name()));
        auto* grid = new QGridLayout(box);

        row.on = new QCheckBox("On", box);
        row.frequency = new QLineEdit(box);
        row.frequency->setPlaceholderText("MHz");
        row.frequency->setMaximumWidth(110);
        row.mode = new QComboBox(box);
        row.mode->setProperty("optionsMenuText", "Mode");
        for (const auto& m : kModes) row.mode->addItem(m.name, static_cast<int>(m.mode));
        row.width = new QSpinBox(box);
        row.width->setRange(50, 20000);
        row.width->setSingleStep(50);
        row.width->setSuffix(" Hz");
        row.volume = new QSlider(Qt::Horizontal, box);
        row.volume->setRange(0, 150);
        row.volume->setMinimumWidth(110);
        row.status = new QLabel(box);
        row.mute = new QCheckBox("Mute", box);
        box->installEventFilter(this);
        row.swap = new QPushButton("Swap with RX1", box);
        auto* remove = new QPushButton("Remove", box);
        row.swap->setMinimumHeight(30);   // the bottoms of letters were clipped
        remove->setMinimumHeight(30);
        row.swap->setStyleSheet("padding-top: 1px; padding-bottom: 3px;");

        grid->addWidget(row.on, 0, 0);
        grid->addWidget(new QLabel("MHz", box), 0, 1);
        grid->addWidget(row.frequency, 0, 2);
        grid->addWidget(row.mode, 0, 3);
        grid->addWidget(row.width, 0, 4);
        grid->addWidget(row.mute, 0, 5);
        grid->addWidget(new QLabel("Volume", box), 1, 0);
        grid->addWidget(row.volume, 1, 1, 1, 3);
        grid->addWidget(row.swap, 1, 4);
        grid->addWidget(remove, 1, 5);
        grid->addWidget(row.status, 2, 0, 1, 6);
        layout->addWidget(box);
        _classicParts.push_back(box);

        connect(row.on, &QCheckBox::toggled, this, [this, i] { EmitEdited(i); });
        connect(row.mute, &QCheckBox::toggled, this, [this, i] { EmitEdited(i); });
        connect(row.frequency, &QLineEdit::editingFinished, this, [this, i] { EmitEdited(i); });
        connect(row.mode, QOverload<int>::of(&QComboBox::activated), this, [this, i](int) {
            // A new mode brings its usual width, as it does on RX1.
            _rows[static_cast<size_t>(i)].width->setValue(DefaultWidthHz(_rows[static_cast<size_t>(i)].mode->currentData().toInt()));
            EmitEdited(i);
        });
        connect(row.width, &QSpinBox::editingFinished, this, [this, i] { EmitEdited(i); });
        connect(row.volume, &QSlider::valueChanged, this, [this, i](int) { if (!_updating) EmitEdited(i); });
        connect(row.swap, &QPushButton::clicked, this, [this, i] { emit MakeMainRequested(i); });
        connect(remove, &QPushButton::clicked, this, [this, i] { emit CloseRequested(i); });
    }
    _board = new SliceBoard(central);
    _board->edit = [this](int index, const SliceState& state) { emit StateEdited(index, state); };
    _board->swap = [this](int index) { emit MakeMainRequested(index); };
    _board->remove = [this](int index) { emit CloseRequested(index); };
    _board->select = [this](int index) { emit Selected(index); };
    _board->add = [this] { emit AddRequested(); };
    _board->addLookMenu = [this](QMenu& menu) { AddLookMenu(menu); };
    layout->addWidget(_board);

    auto* extras = new QGroupBox("Noise reduction and signal", central);
    _extras = extras;
    auto* extraGrid = new QGridLayout(extras);
    extraGrid->setColumnStretch(4, 1);
    for (int i = 0; i < kSliceCount; ++i) {
        Extra& extra = _extra[static_cast<size_t>(i)];
        const QString letter = SliceOverlay::Letter(i);
        const auto tick = [&](const QString& name, const QString& tip, int column) {
            auto* box = new QCheckBox(name, extras);
            box->setProperty("optionsMenuText", QString("%1 (slice %2)").arg(name, letter));
            box->setToolTip(tip);
            extraGrid->addWidget(box, i, column);
            connect(box, &QCheckBox::toggled, this, [this, i] {
                if (_updating) return;
                const Extra& e = _extra[static_cast<size_t>(i)];
                SliceState s = _states[static_cast<size_t>(i)];
                s.nr = e.nr->isChecked();
                s.nr2 = e.nr2->isChecked();
                s.nnr = e.nnr->isChecked();
                emit StateEdited(i, s);
            });
            return box;
        };
        auto* name = new QLabel(letter, extras);
        name->setStyleSheet(QString("color: %1; font-weight: bold;").arg(SliceOverlay::ColourFor(i).name()));
        extraGrid->addWidget(name, i, 0);
        extra.nr = tick("NR", "Noise reduction on this slice only: the classic kind.", 1);
        extra.nr2 = tick("NR2", "Noise reduction on this slice only: the spectral kind, stronger on steady hiss.", 2);
        extra.nnr = tick("NNR", "Neural noise reduction on this slice only, for speech.", 3);
        extra.meter = new MeterWidget(extras);
        extra.meter->SetLabel(QString("Signal %1").arg(letter));
        extra.meter->SetKind(MeterKind::Signal);
        extra.meter->SetRange(-133.0, -13.0);   // as RX1's S-meter
        extra.meter->SetValueFormatter([this, i](double dbm) { return FormatSMeterReading(dbm, _states[static_cast<size_t>(i)].frequencyHz >= 30e6); });
        extra.meter->SetValue(-133.0);
        extra.meter->setToolTip("The strength of the signal inside this slice's filter, in S units.");
        extraGrid->addWidget(extra.meter, i, 4);
    }
    extras->hide();
    layout->addWidget(extras);
    layout->addStretch(1);
    setCentralWidget(central);
    resize(640, 520);
    _look = std::clamp(QSettings().value("slicesWindow/look", 0).toInt(), 0, 3);
    ApplyLook();

    QSettings settings;
    if (settings.contains("slicesWindow/geometry")) restoreGeometry(settings.value("slicesWindow/geometry").toByteArray());
    KeepOnAScreen(this);
}

void SlicesWindow::EmitEdited(int index) {
    if (_updating || index < 0 || index >= kSliceCount) return;
    const Row& row = _rows[static_cast<size_t>(index)];
    SliceState state = _states[static_cast<size_t>(index)];
    state.enabled = row.on->isChecked();
    bool ok = false;
    const double mhz = row.frequency->text().toDouble(&ok);
    if (ok && mhz > 0.0) state.frequencyHz = std::round(mhz * 1e6);
    state.mode = row.mode->currentData().toInt();
    state.widthHz = row.width->value();
    state.volumePercent = row.volume->value();
    state.muted = row.mute->isChecked();
    emit StateEdited(index, state);
}

void SlicesWindow::SetStates(const std::array<SliceState, kSliceCount>& states, double mainHz, double maxOffsetHz, int selected) {
    _states = states;
    _mainHz = mainHz;
    _maxOffsetHz = maxOffsetHz;
    if (_board && _look != 0) _board->Set(states, mainHz, maxOffsetHz, _look);
    _updating = true;
    for (int i = 0; i < kSliceCount; ++i) {
        Row& row = _rows[static_cast<size_t>(i)];
        const SliceState& s = states[static_cast<size_t>(i)];
        if (row.on->isChecked() != s.enabled) row.on->setChecked(s.enabled);
        if (!row.frequency->hasFocus()) {
            const QString text = s.frequencyHz > 0.0 ? QString::number(s.frequencyHz / 1e6, 'f', 6) : QString();
            if (row.frequency->text() != text) row.frequency->setText(text);
        }
        if (row.mute->isChecked() != s.muted) row.mute->setChecked(s.muted);
        const int modeIndex = row.mode->findData(s.mode);
        if (modeIndex >= 0 && row.mode->currentIndex() != modeIndex && !row.mode->hasFocus()) row.mode->setCurrentIndex(modeIndex);
        if (!row.width->hasFocus() && row.width->value() != s.widthHz) row.width->setValue(s.widthHz);
        if (!row.volume->isSliderDown() && row.volume->value() != s.volumePercent) row.volume->setValue(s.volumePercent);
        const bool inRange = std::abs(s.frequencyHz - mainHz) <= maxOffsetHz;
        row.status->setText(!s.enabled ? QString("Off")
                            : s.muted  ? QString("Muted")
                            : inRange  ? QString("%1 kHz %2 RX1").arg(std::abs(s.frequencyHz - mainHz) / 1000.0, 0, 'f', 1).arg(s.frequencyHz >= mainHz ? "above" : "below")
                                       : QString("Outside the span the radio sends (more than %1 kHz from RX1): quiet until RX1 is tuned nearer.").arg(maxOffsetHz / 1000.0, 0, 'f', 0));
        for (QWidget* w : {static_cast<QWidget*>(row.frequency), static_cast<QWidget*>(row.mode), static_cast<QWidget*>(row.width), static_cast<QWidget*>(row.volume), static_cast<QWidget*>(row.swap), static_cast<QWidget*>(row.mute)}) w->setEnabled(s.enabled);
        row.box->setStyleSheet(row.box->styleSheet());   // (no change; keeps the colour border as built)
        (void)selected;
    }
    for (int i = 0; i < kSliceCount; ++i) {
        const Extra& extra = _extra[static_cast<size_t>(i)];
        const SliceState& s = states[static_cast<size_t>(i)];
        extra.nr->setChecked(s.nr);
        extra.nr2->setChecked(s.nr2);
        extra.nnr->setChecked(s.nnr);
        for (QWidget* w : std::initializer_list<QWidget*>{extra.nr, extra.nr2, extra.nnr}) w->setEnabled(s.enabled);
    }
    const bool anyFree = std::any_of(states.begin(), states.end(), [](const SliceState& s) { return !s.enabled; });
    _addButton->setEnabled(anyFree);
    ShowJump();
    _updating = false;
}

void SlicesWindow::SetSdrPlayExtras(bool on) {
    if (_extras) _extras->setVisible(on);
}

void SlicesWindow::SetSignal(int index, double dbm) {
    if (index >= 0 && index < kSliceCount) _extra[static_cast<size_t>(index)].meter->SetValue(dbm);
}

void SlicesWindow::Jump(int index) {
    if (index >= 0 && !_states[static_cast<size_t>(index)].enabled) {
        ShowJump();   // nothing there: leave the others as they are
        return;
    }
    for (int i = 0; i < kSliceCount; ++i) {
        SliceState s = _states[static_cast<size_t>(i)];
        const bool muted = index >= 0 && i != index;
        if (!s.enabled || s.muted == muted) continue;
        s.muted = muted;
        _states[static_cast<size_t>(i)] = s;
        emit StateEdited(i, s);
    }
    if (index >= 0) emit Selected(index);
    ShowJump();
}

// A letter is lit while its slice is the one heard alone, "All" while nothing is muted.
void SlicesWindow::ShowJump() {
    int on = 0, muted = 0;
    for (const SliceState& s : _states) {
        on += s.enabled ? 1 : 0;
        muted += s.enabled && s.muted ? 1 : 0;
    }
    for (int i = 0; i < kSliceCount; ++i) {
        const SliceState& s = _states[static_cast<size_t>(i)];
        _jump[static_cast<size_t>(i)]->setEnabled(s.enabled);
        _jump[static_cast<size_t>(i)]->setChecked(s.enabled && !s.muted && muted > 0 && muted == on - 1);
    }
    _jumpAll->setEnabled(on > 0);
    _jumpAll->setChecked(on > 0 && muted == 0);
}

bool SlicesWindow::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::MouseButtonDblClick && static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton) {
        for (const Row& row : _rows) {
            if (watched == row.box && row.mute && row.mute->isEnabled()) {
                row.mute->toggle();
                return true;
            }
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void SlicesWindow::showEvent(QShowEvent* event) { QMainWindow::showEvent(event); }

void SlicesWindow::closeEvent(QCloseEvent* event) {
    QSettings().setValue("slicesWindow/geometry", saveGeometry());
    event->ignore();
    hide();
}

} // namespace hl2::gui
