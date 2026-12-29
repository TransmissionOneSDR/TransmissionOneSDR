#include "touch_console_window.hpp"
#include "spectrum_widget.hpp"
#include "waterfall_widget.hpp"
#include "optional_hardware.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include <QCloseEvent>
#include <QDateTime>
#include <QDialog>
#include <QEvent>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QList>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QResizeEvent>
#include <QScreen>
#include <QSettings>
#include <QShowEvent>
#include <QSlider>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QWidget>

#include "hl2/hardware/antenna_switch_controller.hpp"
#include "hl2/hardware/juma_controller.hpp"
#include "main_window.hpp"
#include "meter_widget.hpp"
#include "receiver_panel.hpp"
#include "theme.hpp"
#include "touch_console_icons.hpp"
#include "touch_console_tiles.hpp"
#include "radio_link.hpp"
#include "tuning_dial_window.hpp"
#include "button_icons.hpp"
#include "window_placement.hpp"

using namespace hl2::wdsp;

namespace hl2::gui {

namespace {
// See TouchConsoleWindow.hpp's own remarks on why this is a reduced set
// (not every RxMode) and why CW/DIG map to the upper-sideband variant.
constexpr std::array<std::pair<const char*, RxMode>, 10> kTouchModes = {{
    {"USB", RxMode::Usb},
    {"LSB", RxMode::Lsb},
    {"AM", RxMode::Am},
    {"FM", RxMode::Fm},
    {"CW", RxMode::CwU},
    {"DIG", RxMode::DigU},
    // Switched off until chosen in Console menu > Choose buttons.
    {"CWL", RxMode::CwL},
    {"DIGL", RxMode::DigL},
    {"SAM", RxMode::Sam},
    {"DSB", RxMode::Dsb},
}};

constexpr int kLatchedTransmitLimitMs = 3 * 60 * 1000;
// The least the console shrinks to. Fixed here, not left to the tiles: a stacked (portrait) layout asked for more height than a
// 2560x1440 screen has, and the window then could not leave that shape (2026-11-28, scaling audit).
constexpr int kLeastWidth = 960;
constexpr int kLeastHeight = 680;

// 1.0 on a full 2560x1440 landscape screen or a full 1080x1920 portrait one. Both sides count, so the tiles always suit the room there is.
double ConsoleScale(bool portrait, int width, int height) {
    const double fit = portrait ? std::min(width / 1080.0, height / 1920.0) : std::min(width / 2560.0, height / 1440.0);
    return std::clamp(fit, 0.5, 2.0);
}
constexpr int kTuneColumns = 3;
constexpr int kFavoriteColumns = 4;
constexpr int kFavoriteTileCount = 8;

void ClearGrid(QGridLayout* grid) {
    for (int r = 0; r < grid->rowCount(); ++r) grid->setRowStretch(r, 0);
    for (int c = 0; c < grid->columnCount(); ++c) grid->setColumnStretch(c, 0);
    while (grid->count() > 0) delete grid->takeAt(0); // removes the layout item only; the widget stays alive
}

void Reflow(QGridLayout* grid, const QList<QWidget*>& items, int columns) {
    ClearGrid(grid);
    columns = std::max(1, columns);
    for (int i = 0; i < items.size(); ++i) grid->addWidget(items[i], i / columns, i % columns);
    const int rows = (static_cast<int>(items.size()) + columns - 1) / columns;
    for (int r = 0; r < rows; ++r) grid->setRowStretch(r, 1);
    for (int c = 0; c < columns; ++c) grid->setColumnStretch(c, 1);
}

const char* PanelDisplayName(TcPanel panel, bool modern) {
    switch (panel) {
        case TcPanel::Freq: return "Frequency";
        case TcPanel::Signal: return modern ? "Console" : "Signal";
        case TcPanel::Mode: return "Mode";
        case TcPanel::Band: return "Band";
        case TcPanel::Fav: return "Favourites";
        case TcPanel::Tune: return "Tuning";
        case TcPanel::Audio: return modern ? "Receiver" : "Audio";
        case TcPanel::Dial: return "Tuning dial";
        case TcPanel::Volume: return "Volume";
        case TcPanel::Antenna: return "Antenna";
        case TcPanel::Amp: return "Amplifier";
        case TcPanel::Rx2: return "RX2";
        case TcPanel::Tx: return "Transmit";
        case TcPanel::Spectrum: return "Spectrum";
        case TcPanel::Hw: return "Hardware";
        case TcPanel::Ptt: return "PTT";
        case TcPanel::Count: break;
    }
    return "";
}

// What the favourite tiles show, so they are rebuilt only when that changes.
template <class Slots>
QString FavoriteSignature(const Slots& favorites) {
    QString signature;
    for (const auto& favorite : favorites) signature += QString::number(favorite.FrequencyMhz, 'f', 6) + "|" + favorite.Notes + "|" + QString::number(favorite.ToMhz, 'f', 6) + ";";
    return signature;
}

// "7.146.000" - MHz, kHz, Hz, the way a rig's display groups them.
QString FormatFrequency(double mhz) {
    const long long hz = std::llround(std::max(0.0, mhz) * 1'000'000.0);
    return QString("%1.%2.%3")
        .arg(hz / 1'000'000)
        .arg((hz / 1000) % 1000, 3, 10, QChar('0'))
        .arg(hz % 1000, 3, 10, QChar('0'));
}

const char* AgcName(AgcMode mode) {
    switch (mode) {
        case AgcMode::Off: return "Off";
        case AgcMode::Long: return "Long";
        case AgcMode::Slow: return "Slow";
        case AgcMode::Medium: return "Med";
        case AgcMode::Fast: return "Fast";
        case AgcMode::Custom: return "Custom";
    }
    return "";
}

// Big on-screen number pad. Returns the entered frequency in MHz, or a negative value when cancelled. A value of
// 1000 or more is taken as kHz (so "7146" means 7.146 MHz).
double AskFrequencyMhz(QWidget* parent, double scale) {
    QDialog dialog(parent);
    dialog.setWindowTitle("Enter frequency");
    dialog.setModal(true);
    const int key = std::max(70, static_cast<int>(110 * scale));
    dialog.setStyleSheet(QString("QDialog { background: %6; }"
                                 "QLabel#tcDisplay { color: #e8e8ea; font-size: %1px; font-weight: 600; }"
                                 "QLabel#tcHint { color: #9a9a9e; font-size: %2px; }"
                                 "QPushButton { background: #1a1c21; color: #e8e8ea; border: 2px solid #26282d; border-radius: 14px;"
                                 " font-size: %3px; font-weight: 600; min-width: %4px; min-height: %4px; }"
                                 "QPushButton:pressed { background: %5; }"
                                 "QPushButton#tcGo { background: %5; border-color: %5; color: #1a0f08; }")
                              .arg(static_cast<int>(64 * scale))
                              .arg(static_cast<int>(20 * scale))
                              .arg(static_cast<int>(34 * scale))
                              .arg(key)
                              .arg(AccentColor(PanelAccentPresetName()).name())
                              .arg(PanelGradientCss().isEmpty() ? InterfaceStyleBackground() : PanelGradientCss()));

    auto* layout = new QVBoxLayout(&dialog);
    layout->setSpacing(10);
    auto* hint = new QLabel("MHz (or kHz, e.g. 7146)", &dialog);
    hint->setObjectName("tcHint");
    hint->setAlignment(Qt::AlignCenter);
    layout->addWidget(hint);
    auto* display = new QLabel("", &dialog);
    display->setObjectName("tcDisplay");
    display->setAlignment(Qt::AlignCenter);
    display->setMinimumHeight(static_cast<int>(90 * scale));
    layout->addWidget(display);

    QString text;
    auto refresh = [&] { display->setText(text.isEmpty() ? QString("-") : text); };
    refresh();

    auto* grid = new QGridLayout();
    grid->setSpacing(10);
    static const char* kKeys[12] = {"7", "8", "9", "4", "5", "6", "1", "2", "3", ".", "0", "<"};
    for (int i = 0; i < 12; ++i) {
        auto* button = new QPushButton(QString::fromLatin1(kKeys[i]), &dialog);
        button->setFocusPolicy(Qt::NoFocus);
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        const QString k = QString::fromLatin1(kKeys[i]);
        QObject::connect(button, &QPushButton::clicked, &dialog, [&text, &refresh, k] {
            if (k == "<") {
                text.chop(1);
            } else if (k == ".") {
                if (!text.contains('.') && text.size() < 12) text += ".";
            } else if (text.size() < 12) {
                text += k;
            }
            refresh();
        });
        grid->addWidget(button, i / 3, i % 3);
    }
    layout->addLayout(grid);

    auto* bottom = new QHBoxLayout();
    bottom->setSpacing(10);
    auto* cancel = new QPushButton("Cancel", &dialog);
    auto* clear = new QPushButton("Clear", &dialog);
    auto* go = new QPushButton("Go", &dialog);
    go->setObjectName("tcGo");
    for (auto* b : {cancel, clear, go}) {
        b->setFocusPolicy(Qt::NoFocus);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        bottom->addWidget(b);
    }
    QObject::connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    QObject::connect(clear, &QPushButton::clicked, &dialog, [&text, &refresh] { text.clear(); refresh(); });
    QObject::connect(go, &QPushButton::clicked, &dialog, &QDialog::accept);
    layout->addLayout(bottom);

    dialog.resize(static_cast<int>(560 * scale), static_cast<int>(820 * scale));
    if (dialog.exec() != QDialog::Accepted) return -1.0;
    bool ok = false;
    double value = text.toDouble(&ok);
    if (!ok || value <= 0.0) return -1.0;
    if (value >= 1000.0) value /= 1000.0;
    return value;
}
} // namespace

// The drag/resize edit-mode surface (2026-10-01) - see TcLayoutCell's own
// header remarks. One instance, raised over the whole central widget only
// while editing; it swallows every mouse event while shown so a drag can't
// also hit a real button underneath. A plain QWidget (no Q_OBJECT - no
// signals/slots needed, it calls straight back into TouchConsoleWindow),
// so unlike the Q_OBJECT hardware controllers this project's own AUTOMOC
// gotcha doesn't apply here - nothing to list as an extra CMake source.
//
// Deliberately NOT wired into the live grid during a drag: moving the real
// widgets on every mouse-move would mean reflowing the whole QGridLayout
// dozens of times a second, which is both wasteful and visually jittery.
// Instead this paints a "ghost" rectangle for the panel being manipulated
// and only commits (TouchConsoleWindow::CommitPanelCell, which saves and
// really rebuilds the grid) on release - the real panels don't move until
// the finger lifts.
class TcLayoutOverlay : public QWidget {
public:
    TcLayoutOverlay(TouchConsoleWindow* owner, QWidget* parent) : QWidget(parent), _owner(owner) {
        setAttribute(Qt::WA_OpaquePaintEvent, false);
        setFocusPolicy(Qt::NoFocus);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(rect(), QColor(10, 12, 16, 180));

        // Faint reference grid - helps judge where a drag will snap to.
        p.setPen(QPen(QColor(255, 255, 255, 30), 1));
        const double colW = width() / double(kTcCols);
        const double rowH = height() / double(_owner->GridRows());
        for (int c = 1; c < kTcCols; ++c) p.drawLine(QPointF(c * colW, 0), QPointF(c * colW, height()));
        for (int r = 1; r < _owner->GridRows(); ++r) p.drawLine(QPointF(0, r * rowH), QPointF(width(), r * rowH));

        // Drawn in REVERSE panel order - live-verified bug (2026-10-01): when
        // one panel's cell ends up a strict subset of another's (e.g. right
        // after a drag drops a small panel inside a larger one it now
        // overlaps, sharing its top-left corner), Qt's dashed-rect rendering
        // for the SECOND box drawn over the first visibly wipes the first
        // one's border/text/grip entirely - not a transparency issue
        // (NoBrush is used throughout), a genuine Qt rendering quirk with no
        // root cause found despite real instrumentation (confirmed the cell
        // data, the computed QRect, and the DrawPanelBox call were all
        // correct every time via direct logging; the paint output was still
        // wrong). Empirically verified fix, reproduced twice: draw forward
        // order's LAST panel first and its FIRST panel (Signal's own index)
        // last, so whichever of this app's two actually-reachable default-
        // layout overlaps (Signal dragged down into Tuning's area) occurs,
        // the one that matters ends up as the second ("outer") pass instead
        // of the first. This is a draw-order heuristic tied to this app's
        // own fixed TcPanel index order, not a general overlap resolver -
        // see TcPanel's own header remarks for the full limitation.
        const QColor accent = AccentColor();
        for (int i = kTcPanelCount - 1; i >= 0; --i) {
            const auto panel = static_cast<TcPanel>(i);
            if (_dragActive && panel == _dragPanel) continue; // drawn separately, below, as the ghost
            if (!_owner->PanelUsed(panel) || _owner->PanelHidden(panel)) continue; // not in this look, or removed: no box
            DrawPanelBox(p, CellToPixelRect(_owner->PanelCell(panel)), PanelDisplayName(panel, _owner->IsModern()), accent, false);
        }
        if (_dragActive) DrawPanelBox(p, CellToPixelRect(_ghostCell), PanelDisplayName(_dragPanel, _owner->IsModern()), accent, true);

        p.setPen(QColor(232, 234, 237));
        p.drawText(QRect(0, 8, width(), 30), Qt::AlignHCenter, "Drag a panel to move it, onto another to swap them - drag its corner to resize");
        // Always-visible exit (user, 2026-10-15: no way out of edit mode): a big Done button that belongs to the overlay itself, so it
        // works wherever the panels have been dragged to.
        p.setPen(QPen(QColor(255, 255, 255), 2));
        p.setBrush(accent);
        p.drawRoundedRect(DoneButtonRect(), 14, 14);
        QFont doneFont = p.font();
        doneFont.setPixelSize(30);
        doneFont.setBold(true);
        p.setFont(doneFont);
        p.setPen(QColor(26, 15, 8));
        p.drawText(DoneButtonRect(), Qt::AlignCenter, "Done editing");
        // Panel chips: filled = shown, outline = removed. Tap one to add or remove that panel. Signal is fixed (it holds Edit Layout).
        QFont chipFont = p.font();
        chipFont.setPixelSize(22);
        chipFont.setBold(false);
        p.setFont(chipFont);
        int chip = 0;
        for (int i = 0; i < kTcPanelCount; ++i) {
            const auto chipPanel = static_cast<TcPanel>(i);
            if (!_owner->PanelUsed(chipPanel)) continue;
            const bool shown = !_owner->PanelHidden(chipPanel);
            const bool fixed = chipPanel == TcPanel::Signal;
            p.setPen(QPen(shown ? accent : QColor(150, 152, 158), 2));
            p.setBrush(shown ? QColor(accent.red(), accent.green(), accent.blue(), fixed ? 110 : 200) : QColor(20, 22, 26, 220));
            p.drawRoundedRect(ChipRect(chip), 10, 10);
            p.setPen(shown ? QColor(26, 15, 8) : QColor(190, 192, 198));
            const QString label = QString::fromLatin1(PanelDisplayName(chipPanel, _owner->IsModern())) + (fixed ? " (fixed)" : (shown ? "  on" : "  off"));
            p.drawText(ChipRect(chip++), Qt::AlignCenter, label);
        }
    }

    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton) return;
        // Edit Layout/Reset Layout live inside the Signal panel, which this
        // overlay also covers (so a drag can start from anywhere) - without
        // this check there would be no way to ever leave edit mode again,
        // since the overlay would swallow the very click meant for its own
        // exit button. Checked before any panel hit-test.
        int chip = 0;
        for (int i = 0; i < kTcPanelCount; ++i) {
            const auto chipPanel = static_cast<TcPanel>(i);
            if (!_owner->PanelUsed(chipPanel)) continue;
            if (ChipRect(chip++).contains(event->pos())) {
                if (chipPanel != TcPanel::Signal) _owner->SetPanelHidden(chipPanel, !_owner->PanelHidden(chipPanel));
                update();
                return;
            }
        }
        if (DoneButtonRect().contains(event->pos()) || _owner->EditButtonRect().contains(event->pos())) {
            _owner->ToggleEditLayout();
            return;
        }
        if (_owner->ResetButtonRect().contains(event->pos())) {
            _owner->ResetCurrentLayout();
            update();
            return;
        }
        bool onHandle = false;
        const TcPanel panel = HitTestPanel(event->pos(), &onHandle);
        if (panel == TcPanel::Count) return;
        _dragActive = true;
        _resizing = onHandle;
        _dragPanel = panel;
        _pressPos = event->pos();
        _dragStartCell = _owner->PanelCell(panel);
        _ghostCell = _dragStartCell;
        update();
    }

    void mouseMoveEvent(QMouseEvent* event) override {
        if (!_dragActive) return;
        const QPoint delta = event->pos() - _pressPos;
        const int colDelta = qRound(delta.x() * kTcCols / double(width()));
        const int rowDelta = qRound(delta.y() * _owner->GridRows() / double(height()));
        if (_resizing) {
            const int maxColSpan = kTcCols - _dragStartCell.col;
            const int maxRowSpan = _owner->GridRows() - _dragStartCell.row;
            _ghostCell.col = _dragStartCell.col;
            _ghostCell.row = _dragStartCell.row;
            _ghostCell.colSpan = std::clamp(_dragStartCell.colSpan + colDelta, 1, maxColSpan);
            _ghostCell.rowSpan = std::clamp(_dragStartCell.rowSpan + rowDelta, 1, maxRowSpan);
        } else {
            _ghostCell.colSpan = _dragStartCell.colSpan;
            _ghostCell.rowSpan = _dragStartCell.rowSpan;
            _ghostCell.col = std::clamp(_dragStartCell.col + colDelta, 0, kTcCols - _dragStartCell.colSpan);
            _ghostCell.row = std::clamp(_dragStartCell.row + rowDelta, 0, _owner->GridRows() - _dragStartCell.rowSpan);
        }
        update();
    }

    void mouseReleaseEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton || !_dragActive) return;
        _owner->CommitPanelCell(_dragPanel, _ghostCell, _resizing);
        _dragActive = false;
        _dragPanel = TcPanel::Count;
        update();
    }

private:
    static constexpr int kHandlePx = 36; // bottom-right resize-grip hit zone, finger-sized

    [[nodiscard]] QRect DoneButtonRect() const { return QRect(width() / 2 - 160, 44, 320, 76); }

    // Panel chips (user, 2026-10-15: pick which panels the console shows): one per panel, in rows under the Done button.
    [[nodiscard]] QRect ChipRect(int index) const {
        const int chipW = 200, chipH = 54, gap = 10;
        const int perRow = std::max(1, (width() - 20) / (chipW + gap));
        const int row = index / perRow;
        const int inRow = std::min(perRow, UsedCount() - row * perRow);
        const int rowW = inRow * chipW + (inRow - 1) * gap;
        return QRect((width() - rowW) / 2 + (index % perRow) * (chipW + gap), 134 + row * (chipH + gap), chipW, chipH);
    }

    [[nodiscard]] int UsedCount() const {
        int count = 0;
        for (int i = 0; i < kTcPanelCount; ++i) count += _owner->PanelUsed(static_cast<TcPanel>(i)) ? 1 : 0;
        return count;
    }

    [[nodiscard]] QRect CellToPixelRect(const TcLayoutCell& cell) const {
        const double colW = width() / double(kTcCols);
        const double rowH = height() / double(_owner->GridRows());
        return QRect(qRound(cell.col * colW), qRound(cell.row * rowH), qRound(cell.colSpan * colW), qRound(cell.rowSpan * rowH));
    }

    [[nodiscard]] TcPanel HitTestPanel(QPoint pos, bool* onHandle) const {
        for (int i = kTcPanelCount - 1; i >= 0; --i) {
            const auto panel = static_cast<TcPanel>(i);
            if (!_owner->PanelUsed(panel) || _owner->PanelHidden(panel)) continue;
            const QRect r = CellToPixelRect(_owner->PanelCell(panel));
            if (!r.contains(pos)) continue;
            const QRect handle(r.right() - kHandlePx, r.bottom() - kHandlePx, kHandlePx, kHandlePx);
            *onHandle = handle.contains(pos);
            return panel;
        }
        return TcPanel::Count;
    }

    static void DrawPanelBox(QPainter& p, const QRect& r, const char* name, const QColor& accent, bool ghost) {
        p.setPen(QPen(ghost ? QColor(255, 255, 255) : accent, ghost ? 3 : 2, ghost ? Qt::SolidLine : Qt::DashLine));
        p.setBrush(ghost ? QColor(accent.red(), accent.green(), accent.blue(), 90) : Qt::NoBrush);
        p.drawRect(r.adjusted(3, 3, -3, -3));
        p.setPen(QColor(232, 234, 237));
        p.drawText(r, Qt::AlignCenter, QString::fromLatin1(name));
        // Resize grip - two short diagonal strokes in the bottom-right corner.
        p.setPen(QPen(QColor(232, 234, 237), 2));
        const int x2 = r.right() - 6, y2 = r.bottom() - 6;
        p.drawLine(x2 - 18, y2, x2, y2 - 18);
        p.drawLine(x2 - 10, y2, x2, y2 - 10);
    }

    TouchConsoleWindow* _owner;
    bool _dragActive = false;
    bool _resizing = false;
    TcPanel _dragPanel = TcPanel::Count;
    QPoint _pressPos;
    TcLayoutCell _dragStartCell;
    TcLayoutCell _ghostCell;
};

TouchConsoleWindow::TouchConsoleWindow(MainWindow* mainWindow, QWidget* parent)
    : QMainWindow(parent), _mainWindow(mainWindow) {
    BuildUi();
    ApplyOptionalHardware();

    QSettings settings;
    if (settings.contains("touchConsoleWindow/geometry")) restoreGeometry(settings.value("touchConsoleWindow/geometry").toByteArray());
    hl2::gui::KeepOnAScreen(this); // 2026-11-22: stays on the screen it was on, see window_placement.hpp

    _refreshTimer = new QTimer(this);
    _refreshTimer->setInterval(200); // coarser than MainWindow's own 100ms _meterTimer - this window has no DSP-rate meters
    connect(_refreshTimer, &QTimer::timeout, this, &TouchConsoleWindow::OnRefreshTimerTick);
    _refreshTimer->start();

    _latchTimer = new QTimer(this);
    _latchTimer->setSingleShot(true);
    connect(_latchTimer, &QTimer::timeout, this, &TouchConsoleWindow::EndLatchedTransmit);

    if (auto* ant = _mainWindow->AntennaSwitch()) {
        connect(ant, &hl2::hardware::AntennaSwitchController::stateUpdated, this,
                &TouchConsoleWindow::OnAntennaSwitchUpdated);
        connect(ant, &hl2::hardware::AntennaSwitchController::connectionStateChanged, this,
                &TouchConsoleWindow::OnAntennaSwitchConnectionChanged);
    }
    if (auto* amp = _mainWindow->Amplifier()) {
        connect(amp, &hl2::hardware::JumaController::statusUpdated, this, &TouchConsoleWindow::OnAmplifierUpdated);
        connect(amp, &hl2::hardware::JumaController::connectionStateChanged, this,
                &TouchConsoleWindow::OnAmplifierConnectionChanged);
    }

    RefreshFavoriteTiles();
    OnAntennaSwitchConnectionChanged(_mainWindow->AntennaSwitch() && _mainWindow->AntennaSwitch()->IsConnected());
    OnAmplifierConnectionChanged(_mainWindow->Amplifier() && _mainWindow->Amplifier()->IsConnected());
}

TouchConsoleWindow::~TouchConsoleWindow() = default;

void TouchConsoleWindow::BuildUi() {
    setWindowTitle("Transmission One SDR Touch Console");
    _hasDial = hl2::gui::LoupedeckInstalled();
    resize(1000, 700);
    MarkAsPanel(this);   // floating panels follow RX1's accent colour (see theme.hpp)
    setStyleSheet(PanelStyleSheet());

    auto* central = new QWidget(this);
    central->setObjectName("touchConsole");
    central->setMinimumSize(kLeastWidth, kLeastHeight);
    _rootGrid = new QGridLayout(central);
    _rootGrid->setSpacing(14);
    _rootGrid->setContentsMargins(18, 18, 18, 18);

    QWidget* body = nullptr;

    // Frequency: one big tile - tap it for the number pad. The clock sits to its
    // right (this PC's own configured timezone, same "OS's own configured
    // timezone" convention as LogbookWindow::UpdateLocalTimeLabel and the old
    // Rx1Window header clock - see that label's own remarks for why that beat
    // a longitude-based approximation; for this user that's UK local time,
    // BST/GMT included, with no hardcoded Europe/London). The signal meter
    // lives in its own panel below (see "Signal" panel further down) - user
    // asked (2026-10-01) to combine them, then asked straight back out of it.
    _freqPanel = MakePanel("", central, &body);
    {
        auto* h = new QHBoxLayout(body);
        h->setContentsMargins(0, 0, 0, 0);
        auto* v = new QVBoxLayout();
        _freqColumn = v;
        _frequencyButton = MakeTile("0.000.000", body);
        _frequencyButton->setToolTip("The frequency you are tuned to. Press it to type a new one.");
        _frequencyButton->setObjectName("tcFrequency");
        connect(_frequencyButton, &QPushButton::clicked, this, [this] { EditFrequency(0); });
        v->addWidget(_frequencyButton);
        _bandLabel = new QLabel("Tap the frequency to type one", body);
        _bandLabel->setObjectName("tcCaption");
        _bandLabel->setAlignment(Qt::AlignCenter);
        v->addWidget(_bandLabel);
        h->addLayout(v, 1);

        auto* clockBox = new QVBoxLayout();
        _clockLabel = new QLabel("00:00", body);
        _clockLabel->setObjectName("tcClock");
        _clockLabel->setAlignment(Qt::AlignCenter);
        clockBox->addWidget(_clockLabel);
        _clockDateLabel = new QLabel(body);
        _clockDateLabel->setObjectName("tcCaption");
        _clockDateLabel->setAlignment(Qt::AlignCenter);
        clockBox->addWidget(_clockDateLabel);
        h->addLayout(clockBox);
    }

    // Modes.
    _modePanel = MakePanel("Mode", central, &body);
    _modeGrid = new QGridLayout(body);
    _modeGrid->setContentsMargins(0, 0, 0, 0);
    _modeGrid->setSpacing(10);
    {
        for (size_t i = 0; i < kTouchModes.size(); i++) {
            auto* btn = MakeTile(kTouchModes[i].first, body, true);
            RxMode mode = kTouchModes[i].second;
            connect(btn, &QPushButton::clicked, this, [this, mode] { _mainWindow->TouchSetRxMode(mode); });
            _modeButtons[i] = btn;
        }
    }

    // Bands.
    _bandPanel = MakePanel("Band", central, &body);
    _bandGrid = new QGridLayout(body);
    _bandGrid->setContentsMargins(0, 0, 0, 0);
    _bandGrid->setSpacing(10);
    {
        const auto snap = _mainWindow->TouchSnapshotNow();
        for (int i = 0; i < snap.bandNames.size(); ++i) {
            auto* btn = MakeTile(snap.bandNames[i], body, true);
            btn->setObjectName("tcBand");
            connect(btn, &QPushButton::clicked, this, [this, i] { _mainWindow->TouchSelectBandIndex(i); });
            _bandButtons.push_back(btn);
        }
    }

    // Favourites (filled by RefreshFavoriteTiles).
    _favPanel = MakePanel("Favourites", central, &_favoritesContainer);

    // Tuning: step down/up, the step size, RIT, split.
    _tunePanel = MakePanel("Tune", central, &body);
    _tuneGrid = new QGridLayout(body);
    _tuneGrid->setContentsMargins(0, 0, 0, 0);
    _tuneGrid->setSpacing(10);
    {
        _stepDownButton = MakeTile("- step", body);
        connect(_stepDownButton, &QPushButton::clicked, this, [this] { _mainWindow->TouchStepFrequency(-1); });
        _stepUpButton = MakeTile("+ step", body);
        connect(_stepUpButton, &QPushButton::clicked, this, [this] { _mainWindow->TouchStepFrequency(1); });
        _stepSizeButton = MakeTile("Step", body);
        _stepSizeButton->setToolTip("How far each tuning step moves. Press it to change the step.");
        connect(_stepSizeButton, &QPushButton::clicked, this, [this] {
            const auto snap = _mainWindow->TouchSnapshotNow();
            if (snap.stepNames.isEmpty()) return;
            _mainWindow->TouchSelectTuneStepIndex((snap.stepIndex + 1) % static_cast<int>(snap.stepNames.size()));
        });
        _ritButton = MakeTile("RIT", body, true);
        connect(_ritButton, &QPushButton::clicked, this, [this] { _mainWindow->TouchSetRitEnabled(!_mainWindow->TouchSnapshotNow().rit); });
        _splitButton = MakeTile("Split", body, true);
        connect(_splitButton, &QPushButton::clicked, this, [this] { _mainWindow->TouchSetSplitEnabled(!_mainWindow->TouchSnapshotNow().split); });
        Reflow(_tuneGrid, {_stepDownButton, _stepSizeButton, _stepUpButton, _ritButton, _splitButton}, kTuneColumns);
    }

    // Audio: volume slider + receiver toggles.
    _audioPanel = MakePanel("", central, &body);
    _audioGrid = new QGridLayout(body);
    _audioGrid->setContentsMargins(0, 0, 0, 0);
    _audioGrid->setSpacing(14);
    {
        QWidget* volumeBody = nullptr;
        _volumeBox = MakePanel("Volume", body, &volumeBody, &_volumeCaption);
        auto* vl = new QVBoxLayout(volumeBody);
        vl->setContentsMargins(0, 0, 0, 0);
        _volumeSlider = new QSlider(Qt::Horizontal, volumeBody);
        _volumeSlider->setRange(0, 100);
        _volumeSlider->setToolTip("The speaker volume.");
        _volumeSlider->setFocusPolicy(Qt::NoFocus);
        _volumeSlider->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        connect(_volumeSlider, &QSlider::valueChanged, this, [this](int v) { _mainWindow->TouchSetVolume(v); });
        vl->addWidget(_volumeSlider);

        QWidget* togglesBody = nullptr;
        _togglesBox = MakePanel("Receiver", body, &togglesBody);
        _togglesGrid = new QGridLayout(togglesBody);
        _togglesGrid->setContentsMargins(0, 0, 0, 0);
        _togglesGrid->setSpacing(10);
        _nrButton = MakeTile("NR", togglesBody, true);
        connect(_nrButton, &QPushButton::clicked, this,
                [this] { _mainWindow->TouchSetNoiseReductionEnabled(!_mainWindow->TouchSnapshotNow().noiseReduction); });
        _nbButton = MakeTile("NB", togglesBody, true);
        connect(_nbButton, &QPushButton::clicked, this,
                [this] { _mainWindow->TouchSetNb1Enabled(!_mainWindow->TouchSnapshotNow().noiseBlanker); });
        _notchButton = MakeTile("Notch", togglesBody, true);
        connect(_notchButton, &QPushButton::clicked, this,
                [this] { _mainWindow->TouchSetAnfEnabled(!_mainWindow->TouchSnapshotNow().notch); });
        _agcButton = MakeTile("AGC", togglesBody, true);
        connect(_agcButton, &QPushButton::clicked, this, [this] { _mainWindow->TouchToggleAgc(); });
        _squelchButton = MakeTile("Squelch", togglesBody, true);
        connect(_squelchButton, &QPushButton::clicked, this,
                [this] { _mainWindow->TouchSetSquelchEnabled(!_mainWindow->TouchSnapshotNow().squelch); });
        Reflow(_togglesGrid, {_nrButton, _nbButton, _notchButton, _agcButton, _squelchButton}, 5);
    }

    // Hardware: antenna switch + amplifier.
    _hwPanel = MakePanel("", central, &body);
    {
        auto* v = new QVBoxLayout(body);
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(6);

        _hwBodyLayout = v;
        _antennaBox = new QWidget(body);
        auto* antLayout = new QVBoxLayout(_antennaBox);
        antLayout->setContentsMargins(0, 0, 0, 0);
        antLayout->setSpacing(6);
        v->addWidget(_antennaBox, 3);
        _ampBox = new QWidget(body);
        auto* ampLayout = new QVBoxLayout(_ampBox);
        ampLayout->setContentsMargins(0, 0, 0, 0);
        ampLayout->setSpacing(6);
        v->addWidget(_ampBox, 2);

        auto* antHeader = new QHBoxLayout();
        _antCaption = new QLabel("Antenna switch", body);
        _antCaption->setObjectName("tcCaption");
        antHeader->addWidget(_antCaption);
        _antennaDot = new QLabel("", body);
        _antennaDot->setObjectName("tcCaption");
        antHeader->addWidget(_antennaDot);
        antHeader->addStretch();
        antLayout->addLayout(antHeader);
        _antennaTilesContainer = new QWidget(body);
        antLayout->addWidget(_antennaTilesContainer, 1);

        auto* ampHeader = new QHBoxLayout();
        _ampCaption = new QLabel("Amplifier", body);
        _ampCaption->setObjectName("tcCaption");
        ampHeader->addWidget(_ampCaption);
        _ampDot = new QLabel("", body);
        _ampDot->setObjectName("tcCaption");
        ampHeader->addWidget(_ampDot);
        ampHeader->addStretch();
        ampLayout->addLayout(ampHeader);
        auto* ampRow = new QHBoxLayout();
        _ampOperateButton = MakeTile("OPERATE", body, true);
        _ampOperateButton->setObjectName("tcLow");   // may go lower than other tiles in the stacked layout
        connect(_ampOperateButton, &QPushButton::clicked, this, [this] {
            if (auto* amp = _mainWindow->Amplifier()) _mainWindow->ShowAmplifierResult(amp->SetOperate(!amp->Current().Operate));
        });
        ampRow->addWidget(_ampOperateButton, 1);
        _ampMetersLabel = new QLabel("Fwd: - W   SWR: -", body);
        _ampMetersLabel->setObjectName("tcMeters");
        _ampMetersLabel->setAlignment(Qt::AlignCenter);
        ampRow->addWidget(_ampMetersLabel, 1);
        ampLayout->addLayout(ampRow, 1);
        _antCaption->setProperty("heading", true);
        _ampCaption->setProperty("heading", true);
    }

    // Tuning dial (Modern look): the same round screen as View > Tuning Dial, turned with a finger.
    _dialPanel = MakePanel("Tuning dial", central, &body);
    {
        auto* v = new QVBoxLayout(body);
        v->setContentsMargins(0, 0, 0, 0);
        _dial = new TuningDialWindow(DialAloneHost(), body, DialView::Rx1);
        for (auto* screen : _dial->findChildren<QWidget*>()) {
            if (auto* round = dynamic_cast<DialScreenWidget*>(screen)) {
                round->leaveCtrlPresses = false;
                round->setToolTip("Drag round the dial to tune RX1; tap it to change the step. Tap the small spot at the foot for the next look.");
            }
        }
        v->addWidget(_dial);
    }

    BuildExtraPanels(central);

    // Signal + full screen.
    _statusPanel = MakePanel("Signal", central, &body, &_statusCaption);
    {
        auto* v = new QVBoxLayout(body);
        _statusColumn = v;
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(10);

        // Real reference S-meter scale (-133..-13 dBm, S9 fixed at -73dBm) -
        // same range/formatter as RX1/RX2's own S-meter (receiver_panel.cpp),
        // so the reading here means the same thing it does on the main window.
        // A real MeterWidget (not a plain QProgressBar), 2026-10-01 - follows
        // whichever meter style is chosen in Settings, same as every other
        // meter in the app, and RX1's own accent preset (see
        // Rx1AccentPresetName's own remarks) rather than the app-wide one.
        _signalMeter = new MeterWidget(body);
        _signalMeter->SetLabel("Signal");
        _signalMeter->SetKind(MeterKind::Signal);
        _signalMeter->SetRange(-133.0, -13.0);
        {
            MainWindow* mainWindow = _mainWindow;
            _signalMeter->SetValueFormatter([mainWindow](double dbm) {
                const bool aboveS9Frequency = mainWindow->CurrentFrequencyMhz() >= 30.0;
                return FormatSMeterReading(dbm, aboveS9Frequency);
            });
        }
        _signalMeter->SetValue(-133.0);
        _lastAccentPreset = _mainWindow->Rx1AccentPresetName();
        _signalMeter->SetAccentPresetOverride(_lastAccentPreset);
        v->addWidget(_signalMeter, 1);

        _signalButtonGrid = new QGridLayout();   // filled by ApplyLook
        _signalButtonGrid->setSpacing(8);
        _fullScreenButton = MakeTile("Full screen", body, true);
        connect(_fullScreenButton, &QPushButton::clicked, this, [this] { SetFullScreen(!isFullScreen()); });
        _displayModeButton = MakeTile("Display mode", body, true);
        connect(_displayModeButton, &QPushButton::clicked, this,
                [this] { _mainWindow->SetDisplayMonitorMode(!_mainWindow->IsDisplayMonitorMode()); });
        // Layout editor (2026-10-01, user: "the full drag-and-drop editor") - same panel, so it is always within reach.
        _editLayoutButton = MakeTile("Edit Layout", body, true);
        connect(_editLayoutButton, &QPushButton::clicked, this, &TouchConsoleWindow::ToggleEditLayout);
        _resetLayoutButton = MakeTile("Reset Layout", body);
        connect(_resetLayoutButton, &QPushButton::clicked, this, &TouchConsoleWindow::ResetCurrentLayout);
        _lookButton = MakeTile("Modern look", body);
        connect(_lookButton, &QPushButton::clicked, this, [this] { SetModernLook(true); });
        _consoleMenuButton = MakeTile("Console menu", body);
        connect(_consoleMenuButton, &QPushButton::clicked, this, &TouchConsoleWindow::ShowConsoleMenu);
        for (QPushButton* small : {_fullScreenButton, _displayModeButton, _editLayoutButton, _resetLayoutButton, _lookButton, _consoleMenuButton})
            small->setObjectName("tcSmall");
        v->addLayout(_signalButtonGrid, 2);
        // Short button labels on purpose (2026-10-01) - the Signal panel is
        // only 2/12 columns wide, and a button's own text forces a minimum
        // width Qt's layout can't shrink below, so a long label like "Edit
        // Layout (2560x1440 landscape)" was overflowing into the Tune
        // panel's own columns. The resolution/orientation goes in this
        // small caption underneath instead.
        _layoutResolutionLabel = new QLabel(body);
        _layoutResolutionLabel->setObjectName("tcCaption");
        _layoutResolutionLabel->setAlignment(Qt::AlignCenter);
        v->addWidget(_layoutResolutionLabel);
    }

    // PTT: hold to talk, with an explicit Latch TX opt-in.
    _pttPanel = MakePanel("", central, &body);
    {
        auto* v = new QVBoxLayout(body);
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(10);
        _pttButton = MakeTile("PTT - hold to talk", body);
        _pttButton->setObjectName("pttTile");
        connect(_pttButton, &QPushButton::pressed, this, &TouchConsoleWindow::PttPressed);
        connect(_pttButton, &QPushButton::released, this, &TouchConsoleWindow::PttReleased);
        v->addWidget(_pttButton, 4);
        _latchButton = MakeTile("Latch TX (tap to hold)", body, true);
        _latchButton->setObjectName("tcLow");   // may go lower than other tiles in the stacked layout
        v->addWidget(_latchButton, 1);
    }

    setCentralWidget(central);
    // Built after `central` exists (it parents to it) but before the first
    // ApplyLayout(), which ends in SyncEditOverlay() - that call is a no-op
    // until this exists, so building it here (rather than after ApplyLayout)
    // just means the very first call does real work instead of two.
    _layoutOverlay = new TcLayoutOverlay(this, central);
    _layoutOverlay->hide();
    _modern = QSettings().value("touchConsole/look", 0).toInt() == 1;
    ApplyLayout(false);
    ApplyScale();
}

void TouchConsoleWindow::ApplyOptionalHardware() {
    const bool antenna = hl2::gui::OptionalDeviceEnabled(hl2::gui::OptionalDevice::AntennaSwitch);
    const bool amplifier = hl2::gui::OptionalDeviceEnabled(hl2::gui::OptionalDevice::Amplifier);
    if (_antennaBox) _antennaBox->setVisible(antenna && !(_modern && PanelHidden(TcPanel::Antenna)));
    if (_ampBox) _ampBox->setVisible(amplifier && !_receiverOnly && !(_modern && PanelHidden(TcPanel::Amp)));
    if (_hwPanel) _hwPanel->setVisible(!_modern && (antenna || amplifier) && !PanelHidden(TcPanel::Hw));
    // Modern look: hardware added or taken away changes who gets its space.
    const int fitted = (antenna ? 1 : 0) | (amplifier ? 2 : 0);
    if (fitted != _fittedHardware) {
        _fittedHardware = fitted;
        if (_modern && _layoutBuilt) ApplyLayoutFromCells();
    }
}

// Settings > External Devices can take the antenna switch or amplifier away: in the Modern look their space then goes to the others.
unsigned TouchConsoleWindow::ShownPanels() const {
    unsigned shown = 0;
    for (int i = 0; i < kTcPanelCount; ++i) {
        const auto panel = static_cast<TcPanel>(i);
        if (!PanelUsed(panel) || PanelHidden(panel)) continue;
        if (panel == TcPanel::Antenna && !hl2::gui::OptionalDeviceEnabled(hl2::gui::OptionalDevice::AntennaSwitch)) continue;
        if (panel == TcPanel::Amp && !hl2::gui::OptionalDeviceEnabled(hl2::gui::OptionalDevice::Amplifier)) continue;
        shown |= 1u << i;
    }
    return shown;
}

void TouchConsoleWindow::ApplyLook() {
    // Taken out of wherever they are, then put where this look keeps them.
    for (QWidget* box : {_volumeBox, _togglesBox, _antennaBox, _ampBox}) {
        if (auto* parent = box->parentWidget(); parent && parent->layout()) parent->layout()->removeWidget(box);
    }
    ClearGrid(_rootGrid);
    ClearGrid(_audioGrid);
    if (_modern) {
        _audioGrid->addWidget(_togglesBox, 0, 0);
        _volumeBox->setParent(centralWidget());
        _antennaBox->setParent(centralWidget());
        _ampBox->setParent(centralWidget());
    } else {
        // Volume and the receiver toggles: side by side on landscape, stacked on portrait.
        _audioGrid->addWidget(_volumeBox, 0, 0);
        _audioGrid->addWidget(_togglesBox, _portrait ? 1 : 0, _portrait ? 0 : 1);
        _audioGrid->setRowStretch(0, 1);
        if (_portrait) _audioGrid->setRowStretch(1, 1);
        _audioGrid->setColumnStretch(0, _portrait ? 1 : 2);
        if (!_portrait) _audioGrid->setColumnStretch(1, 3);
        auto* hw = static_cast<QVBoxLayout*>(_hwBodyLayout);
        hw->addWidget(_antennaBox, 3);
        hw->addWidget(_ampBox, 2);
        _volumeBox->show();
        _togglesBox->show();
    }

    // Cards, with room inside their edge.
    for (QWidget* card : {_freqPanel, _statusPanel, _modePanel, _bandPanel, _favPanel, _tunePanel, _audioPanel, _dialPanel, _volumeBox,
                          _antennaBox, _ampBox, _rx2Panel, _txPanel, _spectrumPanel}) {
        card->setProperty("tcCard", _modern);
        card->setAttribute(Qt::WA_StyledBackground, _modern);
        card->layout()->setContentsMargins(_modern ? 10 : 0, _modern ? 8 : 0, _modern ? 10 : 0, _modern ? 10 : 0);
    }
    _dialPanel->setVisible(PanelUsed(TcPanel::Dial));
    // The signal meter: above the frequency in the Modern look, in its own panel in Classic.
    _freqColumn->removeWidget(_signalMeter);
    _statusColumn->removeWidget(_signalMeter);
    if (_modern) _freqColumn->insertWidget(0, _signalMeter);
    else _statusColumn->insertWidget(0, _signalMeter, 1);
    _signalMeter->show();
    _statusCaption->setText(_modern ? "Console" : "Signal");
    _antCaption->setText(_modern ? "Antenna" : "Antenna switch");
    _volumeCaption->setText("Volume");

    while (_signalButtonGrid->count() > 0) delete _signalButtonGrid->takeAt(0);
    for (QPushButton* tile : {_fullScreenButton, _displayModeButton, _editLayoutButton, _resetLayoutButton, _lookButton}) tile->setVisible(!_modern);
    _consoleMenuButton->setVisible(_modern);
    if (_modern) Reflow(_signalButtonGrid, {_consoleMenuButton}, 1);
    else Reflow(_signalButtonGrid, {_fullScreenButton, _displayModeButton, _editLayoutButton, _resetLayoutButton, _lookButton}, _portrait ? 5 : 3);
    _layoutResolutionLabel->setVisible(!_modern);

    _freqScope->setVisible(_modern && QSettings().value("touchConsole/frequencySpectrum", false).toBool());

    ApplyButtonChoice();
    _pttButton->setIcon(_modern ? ButtonIcon("mic", _pttButton->palette()) : QIcon());
    UpdateAmplifierMeters();
}

void TouchConsoleWindow::SetModernLook(bool modern) {
    if (!modern) _mainWindow->SetConsolePerformanceMode(false);   // Classic has no Console menu to turn it off with
    QSettings().setValue("touchConsole/look", modern ? 1 : 0);
    if (modern == _modern) return;
    if (_editingLayout) ToggleEditLayout();
    _modern = modern;
    ApplyLayout(_portrait);
    centralWidget()->setStyleSheet(QString());   // so the rules for cards are read afresh
    ApplyScale();
}

void TouchConsoleWindow::ShowConsoleMenu() {
    QMenu menu(this);
    const int px = std::max(15, static_cast<int>(std::lround(24 * ConsoleScale(_portrait, width(), height()))));
    menu.setStyleSheet(QString("QMenu { font-size: %1px; } QMenu::item { padding: %2px %1px; }").arg(px).arg(px * 3 / 4));
    QAction* full = menu.addAction("Full screen", this, [this] { SetFullScreen(!isFullScreen()); });
    full->setCheckable(true);
    full->setChecked(isFullScreen());
    QAction* display = menu.addAction("Display mode", this, [this] { _mainWindow->SetDisplayMonitorMode(!_mainWindow->IsDisplayMonitorMode()); });
    display->setCheckable(true);
    display->setChecked(_mainWindow->IsDisplayMonitorMode());
    QAction* performance = menu.addAction("Performance mode (console and control bar)", this, [this](bool on) { _mainWindow->SetConsolePerformanceMode(on); });
    performance->setCheckable(true);
    performance->setChecked(_mainWindow->IsConsolePerformanceMode());
    menu.addSeparator();
    menu.addAction("Edit layout", this, &TouchConsoleWindow::ToggleEditLayout);
    menu.addAction("Reset layout", this, &TouchConsoleWindow::ResetCurrentLayout);
    AddLayoutMenu(menu);
    menu.addAction("Choose buttons...", this, &TouchConsoleWindow::ChooseButtons);
    QAction* backdrop = menu.addAction("Spectrum behind the frequency", this, [this](bool on) {
        QSettings().setValue("touchConsole/frequencySpectrum", on);
        _freqScope->setVisible(on);
    });
    backdrop->setCheckable(true);
    backdrop->setChecked(!_freqScope->isHidden());
    menu.addSeparator();
    menu.addAction("Classic look", this, [this] { SetModernLook(false); });
    menu.exec(_consoleMenuButton->mapToGlobal(QPoint(0, _consoleMenuButton->height())));
}

void TouchConsoleWindow::ApplyLayout(bool portrait) {
    _portrait = portrait;
    _layoutBuilt = true;

    ClearGrid(_rootGrid);
    // Zero every row up to the larger of the two orientations' own row count, so none keeps a stretch from before.
    for (int r = 0; r < std::max(kTcLandscapeRows, kTcPortraitRows); ++r) _rootGrid->setRowStretch(r, 0);
    for (int c = 0; c < kTcCols; ++c) _rootGrid->setColumnStretch(c, 0);
    _bandColumns = 0;   // the band tiles are wrapped again for the new layout
    ApplyLook();

    // Panel placement itself is now fully data-driven (2026-10-01 - see
    // TcLayoutCell's own remarks in the header) so the drag/resize editor
    // can rewrite it live: load whichever layout is saved for this screen
    // resolution + orientation (or the built-in default, which reproduces
    // the hand-tuned arrangement above exactly), then place all 9 panels
    // from it.
    LoadCustomLayout();
    ApplyLayoutFromCells();

    RefreshFavoriteTiles();
    RebuildAntennaTiles();
    SyncEditOverlay();
}

namespace {
// When panels have been removed, the panels that remain grow into the space they freed (user, 2026-10-16). Only cells that
// a removed panel occupied are taken - empty cells the saved layout already had stay empty. Panels take one step at a time
// in turn (right, down, left, up) so the space is shared rather than going to whichever panel comes first. The stored
// layout is never changed; this is only what gets placed on screen.
TcCells ExpandIntoFreedSpace(const TcCells& cells, unsigned hiddenMask, int rows) {
    auto result = cells;
    if (hiddenMask == 0) return result;
    std::vector<int> owner(static_cast<size_t>(rows * kTcCols), -1);
    std::vector<char> freed(owner.size(), 0);
    auto inside = [rows](int r, int c) { return r >= 0 && r < rows && c >= 0 && c < kTcCols; };
    auto at = [](int r, int c) { return static_cast<size_t>(r * kTcCols + c); };
    for (int i = 0; i < kTcPanelCount; ++i) {
        const bool hidden = (hiddenMask & (1u << i)) != 0;
        for (int r = cells[i].row; r < cells[i].row + cells[i].rowSpan; ++r) {
            for (int c = cells[i].col; c < cells[i].col + cells[i].colSpan; ++c) {
                if (!inside(r, c)) continue;
                if (hidden) freed[at(r, c)] = 1;
                else owner[at(r, c)] = i;
            }
        }
    }
    auto isFree = [&](int r, int c) { return inside(r, c) && freed[at(r, c)] && owner[at(r, c)] < 0; };
    auto take = [&](int i, int r, int c) { owner[at(r, c)] = i; };
    bool changed = true;
    while (changed) {
        changed = false;
        for (int i = 0; i < kTcPanelCount; ++i) {
            if (hiddenMask & (1u << i)) continue;
            TcLayoutCell& cell = result[i];
            const auto tryGrow = [&](int dir) { // 0 right, 1 down, 2 left, 3 up
                if (dir == 0 || dir == 2) {
                    const int c = dir == 0 ? cell.col + cell.colSpan : cell.col - 1;
                    for (int r = cell.row; r < cell.row + cell.rowSpan; ++r) if (!isFree(r, c)) return false;
                    for (int r = cell.row; r < cell.row + cell.rowSpan; ++r) take(i, r, c);
                    if (dir == 2) cell.col -= 1;
                    cell.colSpan += 1;
                } else {
                    const int r = dir == 1 ? cell.row + cell.rowSpan : cell.row - 1;
                    for (int c = cell.col; c < cell.col + cell.colSpan; ++c) if (!isFree(r, c)) return false;
                    for (int c = cell.col; c < cell.col + cell.colSpan; ++c) take(i, r, c);
                    if (dir == 3) cell.row -= 1;
                    cell.rowSpan += 1;
                }
                return true;
            };
            for (int dir = 0; dir < 4; ++dir) if (tryGrow(dir)) changed = true;
        }
    }
    return result;
}
} // namespace

void TouchConsoleWindow::ApplyLayoutFromCells() {
    // Must clear first (2026-10-01 fix - found live: dragging a panel in the
    // editor made it vanish) - CommitPanelCell/ResetCurrentLayout call this
    // directly, without going through ApplyLayout()'s own ClearGrid() call,
    // so every single drag commit was addWidget()-ing all 9 panels back into
    // a grid that still held their OLD QLayoutItems from the last call -
    // QGridLayout does not replace an item just because the same widget gets
    // added again at a new cell. The now-doubled (tripled, ...) stale items
    // per panel were enough to make at least one panel's real geometry stop
    // matching what this function (and the edit overlay, which computes
    // purely from _currentLayout) both believed it should be.
    ClearGrid(_rootGrid);
    for (int r = 0; r < GridRows(); ++r) _rootGrid->setRowStretch(r, 1);
    for (int c = 0; c < kTcCols; ++c) _rootGrid->setColumnStretch(c, 1);
    // While editing, panels are shown exactly where the editor draws them; otherwise the rest grow into removed panels' space.
    unsigned gone = _hiddenPanels;
    if (_modern) gone = ~ShownPanels();
    for (int i = 0; i < kTcPanelCount; ++i)
        if (!PanelUsed(static_cast<TcPanel>(i))) gone |= 1u << i;
    // RX2, transmit and spectrum still on their starting cells have never had a place, so they leave no space behind.
    TcCells forSpace = _currentLayout;
    const TcCells starting = TcDefaultCells(_portrait, _modern);
    for (int i = 0; i < kTcPanelCount; ++i)
        if (PanelHidden(static_cast<TcPanel>(i)) && (TcDefaultHidden(_modern) >> i & 1u) && forSpace[i] == starting[i]) forSpace[i] = {};
    const auto placed = _editingLayout ? _currentLayout : ExpandIntoFreedSpace(forSpace, gone & ((1u << kTcPanelCount) - 1), GridRows());
    for (int i = 0; i < kTcPanelCount; ++i) {
        const auto panel = static_cast<TcPanel>(i);
        const TcLayoutCell& cell = placed[i];
        if (!PanelUsed(panel)) {
            // The Classic look keeps volume, antenna and amplifier inside other panels; those are not to be hidden here.
            if (panel != TcPanel::Volume && panel != TcPanel::Antenna && panel != TcPanel::Amp) PanelWidget(panel)->hide();
            continue;
        }
        if (PanelHidden(panel)) {
            PanelWidget(panel)->hide(); // removed by the user in edit mode: not placed, not shown
            continue;
        }
        _rootGrid->addWidget(PanelWidget(panel), cell.row, cell.col, cell.rowSpan, cell.colSpan);
        if (panel != TcPanel::Hw) PanelWidget(panel)->show(); // Hardware shows only while an antenna switch/amplifier is fitted (ApplyOptionalHardware)
    }
    ApplyOptionalHardware();
    ReflowBandTiles();   // the band panel's width may have changed
}

QWidget* TouchConsoleWindow::PanelWidget(TcPanel panel) const {
    switch (panel) {
        case TcPanel::Freq: return _freqPanel;
        case TcPanel::Signal: return _statusPanel;
        case TcPanel::Mode: return _modePanel;
        case TcPanel::Band: return _bandPanel;
        case TcPanel::Fav: return _favPanel;
        case TcPanel::Tune: return _tunePanel;
        case TcPanel::Audio: return _audioPanel;
        case TcPanel::Hw: return _hwPanel;
        case TcPanel::Ptt: return _pttPanel;
        case TcPanel::Dial: return _dialPanel;
        case TcPanel::Volume: return _volumeBox;
        case TcPanel::Antenna: return _antennaBox;
        case TcPanel::Amp: return _ampBox;
        case TcPanel::Rx2: return _rx2Panel;
        case TcPanel::Tx: return _txPanel;
        case TcPanel::Spectrum: return _spectrumPanel;
        case TcPanel::Count: break;
    }
    return nullptr;
}

// "3840x2160" - the screen this window is currently shown on (falls back to
// the primary screen before the window has one, e.g. the very first
// ApplyLayout() call from inside BuildUi). Used as part of the QSettings key
// so each physical monitor's custom layout is remembered independently (user:
// "include different resolutions as some people will have 2k, 4k, 5k, 6k
// screens they may want to use").
QString TouchConsoleWindow::ResolutionKey() const {
    QScreen* s = screen();
    if (!s) s = QGuiApplication::primaryScreen();
    const QSize sz = s ? s->size() : QSize(0, 0);
    return QString("%1x%2").arg(sz.width()).arg(sz.height());
}

namespace {
// Classic and Modern keep separate layouts. Classic's key and nine-cell form are the ones it has always had.
QString LayoutKey(const QString& resolution, bool portrait, bool modern) {
    return QString("touchConsole/%1/%2/%3").arg(modern ? "layoutModern" : "layout", resolution, portrait ? "portrait" : "landscape");
}
} // namespace

void TouchConsoleWindow::LoadCustomLayout() {
    _activeResolutionKey = ResolutionKey();
    _currentLayout = TcDefaultCells(_portrait, _modern);

    const QString key = LayoutKey(_activeResolutionKey, _portrait, _modern);
    _hiddenPanels = QSettings().value(key + "Hidden", TcDefaultHidden(_modern)).toUInt() & ~(1u << static_cast<int>(TcPanel::Signal));
    const QString saved = QSettings().value(key).toString();
    if (saved.isEmpty()) return; // never customized for this resolution/orientation - keep the default just set above

    const int count = _modern ? kTcPanelCount : kTcClassicPanelCount;
    const QStringList groups = saved.split(';', Qt::SkipEmptyParts);
    const bool older = _modern && groups.size() == kTcFirstModernCount;
    if (!older && groups.size() != count) return; // malformed - ignore, keep default
    if (older) _hiddenPanels |= TcDefaultHidden(true);
    TcCells parsed = _currentLayout;
    for (int i = 0; i < static_cast<int>(groups.size()); ++i) {
        const QStringList parts = groups[i].split(',');
        bool ok0 = false, ok1 = false, ok2 = false, ok3 = false;
        const int col = parts.value(0).toInt(&ok0);
        const int row = parts.value(1).toInt(&ok1);
        const int colSpan = parts.value(2).toInt(&ok2);
        const int rowSpan = parts.value(3).toInt(&ok3);
        if (parts.size() != 4 || !ok0 || !ok1 || !ok2 || !ok3) return; // keep default
        if (PanelUsed(static_cast<TcPanel>(i)) && (colSpan < 1 || rowSpan < 1)) return;
        parsed[i] = {col, row, colSpan, rowSpan};
    }
    if (TcFits(parsed, _hiddenPanels, GridRows())) _currentLayout = parsed;   // off the grid or no size: keep the default
}

void TouchConsoleWindow::SaveCustomLayout() {
    _activeResolutionKey = ResolutionKey(); // save under the screen the console is on NOW (it can be moved without a resize, which would leave a stale key)
    QStringList groups;
    const int count = _modern ? kTcPanelCount : kTcClassicPanelCount;
    for (int i = 0; i < count; ++i) {
        const TcLayoutCell& cell = _currentLayout[i];
        groups << QString("%1,%2,%3,%4").arg(cell.col).arg(cell.row).arg(cell.colSpan).arg(cell.rowSpan);
    }
    const QString key = LayoutKey(_activeResolutionKey, _portrait, _modern);
    QSettings().setValue(key, groups.join(';'));
    QSettings().setValue(key + "Hidden", _hiddenPanels);
}

void TouchConsoleWindow::CommitPanelCell(TcPanel panel, TcLayoutCell cell, bool resizing) {
    unsigned shown = 0;
    for (int i = 0; i < kTcPanelCount; ++i)
        if (PanelUsed(static_cast<TcPanel>(i)) && !PanelHidden(static_cast<TcPanel>(i))) shown |= 1u << i;
    if (!TcDrop(_currentLayout, shown, panel, cell, resizing)) return;
    SaveCustomLayout();
    ApplyLayoutFromCells();
    // Moving the Edit/Reset Layout tiles' OWN panel (Signal) relocates them
    // along with it - the overlay's own geometry and the real
    // _editLayoutButton pointer it hit-tests against both still need to
    // reflect wherever that panel just landed, not just the grid itself.
    SyncEditOverlay();
}

void TouchConsoleWindow::SetPanelHidden(TcPanel panel, bool hidden) {
    if (panel == TcPanel::Signal || panel == TcPanel::Count) return; // Signal holds the Edit Layout button
    const unsigned bit = 1u << static_cast<int>(panel);
    _hiddenPanels = hidden ? (_hiddenPanels | bit) : (_hiddenPanels & ~bit);
    if (!hidden) {   // its old place may have been taken meanwhile
        unsigned shown = 0;
        for (int i = 0; i < kTcPanelCount; ++i)
            if (PanelUsed(static_cast<TcPanel>(i)) && !PanelHidden(static_cast<TcPanel>(i))) shown |= 1u << i;
        TcPlaceShownPanel(_currentLayout, shown, panel, GridRows());
    }
    SaveCustomLayout();
    ApplyLayoutFromCells();
    ApplyOptionalHardware();
    SyncEditOverlay();
}

void TouchConsoleWindow::ResetCurrentLayout() {
    const QString key = LayoutKey(_activeResolutionKey, _portrait, _modern);
    QSettings().remove(key);
    QSettings().remove(key + "Hidden");
    _hiddenPanels = TcDefaultHidden(_modern);
    _currentLayout = TcDefaultCells(_portrait, _modern);
    ApplyLayoutFromCells();
    SyncEditOverlay();
}

QString TouchConsoleWindow::ActiveLayoutLabel() const { return _activeResolutionKey + (_portrait ? " portrait" : " landscape"); }

namespace {
QRect WidgetRectInCentral(QPushButton* button, QWidget* central) {
    if (!button || !central || button->isHidden()) return QRect();
    return QRect(button->mapTo(central, QPoint(0, 0)), button->size());
}
} // namespace

QRect TouchConsoleWindow::EditButtonRect() const { return WidgetRectInCentral(_editLayoutButton, centralWidget()); }
QRect TouchConsoleWindow::ResetButtonRect() const { return WidgetRectInCentral(_resetLayoutButton, centralWidget()); }

void TouchConsoleWindow::ToggleEditLayout() {
    const bool leaving = _editingLayout;
    _editingLayout = !_editingLayout;
    if (_editingLayout) {   // the editor covers PTT, TUNE and the voice buttons
        ReleaseTransmitIfHeld();
        EndConsoleTransmitExtras();
    }
    if (leaving) {
        // Done editing (user, 2026-10-15): write the layout and the removed-panel list now and flush to the registry, rather than
        // relying on the per-drag saves and a normal quit.
        SaveCustomLayout();
        QSettings().sync();
    }
    ApplyLayoutFromCells(); // editing shows the stored cells; leaving lets the panels grow into removed panels' space
    SyncEditOverlay();
}

void TouchConsoleWindow::SyncEditOverlay() {
    if (!_layoutOverlay) return; // not built yet - the very first ApplyLayout() call from BuildUi
    _layoutOverlay->setGeometry(centralWidget()->rect());
    if (_editingLayout) {
        _layoutOverlay->show();
        _layoutOverlay->raise(); // AFTER show() - a just-committed drag re-adds the real panel widgets to the
                                  // grid, which can re-raise them above this overlay; raising last wins
    } else {
        _layoutOverlay->hide();
    }
    _layoutOverlay->update();
    if (_editLayoutButton) {
        _editLayoutButton->setChecked(_editingLayout);
        _editLayoutButton->setText(_editingLayout ? "Done editing" : "Edit Layout");
    }
    if (_layoutResolutionLabel) _layoutResolutionLabel->setText(ActiveLayoutLabel());
}

// As many band tiles to a row as can each show the longest band name, so the row wraps when the panel is narrow.
void TouchConsoleWindow::ReflowBandTiles() {
    if (!_bandGrid || _bandButtons.empty()) return;
    QFont tileFont = font();
    tileFont.setPixelSize(std::max(1, static_cast<int>(std::lround(26 * ConsoleScale(_portrait, width(), height())))));
    tileFont.setWeight(QFont::DemiBold);
    const QFontMetrics metrics(tileFont);
    QList<QWidget*> tiles;   // the ones chosen in Console menu > Choose buttons
    int longest = 0;
    for (QPushButton* tile : _bandButtons) {
        if (tile->isHidden()) continue;
        tiles << tile;
        longest = std::max(longest, metrics.horizontalAdvance(tile->text()));
    }
    if (tiles.isEmpty()) {
        ClearGrid(_bandGrid);
        return;
    }
    const int least = longest + 14;   // the border, the padding and a little air
    const TcLayoutCell cell = _currentLayout[static_cast<int>(TcPanel::Band)];
    const int room = width() * cell.colSpan / kTcCols - (_modern ? 58 : 36);
    const int spacing = _bandGrid->horizontalSpacing();
    const int columns = std::clamp((room + spacing) / (least + spacing), 1, static_cast<int>(tiles.size()));
    if (columns == _bandColumns) return;
    _bandColumns = columns;
    Reflow(_bandGrid, tiles, columns);
}

void TouchConsoleWindow::ApplyScale() {
    // At 1.0 the tiles are roughly 20 mm on a 27" 1440p panel.
    const double s = ConsoleScale(_portrait, width(), height());
    // Follows RX1's own accent preset (user: "have the accent colours that
    // is set for rx1 used for the console"), not the app-wide one - see
    // Rx1AccentPresetName's own remarks.
    const QString rx1Preset = _mainWindow->Rx1AccentPresetName();
    const QString accent = AccentColor(rx1Preset).name();
    const QString accentLight = AccentLightColor(rx1Preset).name();
    auto px = [s](double v) { return static_cast<int>(std::lround(v * s)); };

    // Colours are the rest of the app's own (theme.hpp BuildFluentStyleSheet): same window, button, border and text colours, and the
    // floating-panel gradient (Settings > Display > Floating Panel Background) when that option is on (user, 2026-10-13: "the touchscreen
    // console needs to follow the rest of the apps colours").
    auto themed = [](const QString& gradient, const char* plain) { return gradient.isEmpty() ? QString::fromLatin1(plain) : gradient; };
    const QString windowBg = PanelGradientCss().isEmpty() ? InterfaceStyleBackground() : QStringLiteral("transparent");
    const QString buttonBg = themed(PanelGradientCss(0x1a, 0x1c, 0x21), "#1a1c21");
    const QString hoverBg = themed(PanelGradientCss(0x21, 0x23, 0x28), "#212328");
    const QString disabledBg = themed(PanelGradientCss(0x13, 0x14, 0x17), "#131417");
    const QString fieldBg = themed(PanelGradientCss(0x10, 0x11, 0x14), "#101114");
    const QString sheet =
        QString("QWidget#touchConsole { background: %14; }"
                "QLabel { color: #e8e8ea; background: transparent; }"
                "QLabel#tcCaption { color: #9a9a9e; font-size: %1px; }"
                "QLabel#tcMeters { color: #e8e8ea; font-size: %2px; font-weight: 600; }"
                "QPushButton { background: %15; color: #e8e8ea; border: 2px solid #26282d; border-radius: %3px;"
                " font-size: %4px; font-weight: 600; padding: 4px; min-height: %5px; }"
                "QPushButton:hover { background: %16; }"
                "QPushButton:checked { background: %6; border-color: %6; color: #1a0f08; }"
                "QPushButton:pressed { background: %6; border-color: %7; color: #1a0f08; }"
                "QPushButton:disabled { color: #5a5a5e; background: %17; border-color: #1e2025; }"
                "QPushButton[antennaPort=\"true\"]:checked:disabled { color: %7; border-color: %6; }"
                "QPushButton#tcBand { min-height: %20px; padding: 0px 2px; }"
                "QPushButton#tcLow { min-height: %20px; padding: 1px 4px; }"
                "QPushButton#tcSmall { min-height: %20px; padding: 2px 2px; font-size: %21px; }"
                "QPushButton#tcFrequency { font-size: %8px; letter-spacing: 2px; background: %18; min-height: %19px; }"
                "QLabel#tcClock { color: #e8e8ea; font-size: %13px; font-weight: 600; }"
                "QPushButton#pttTile { background: #8f2f26; border-color: #ff6b57; color: #e8e8ea; font-size: %9px; }"
                "QPushButton#pttTile[tx=\"true\"] { background: #d94f3f; border-color: #ff6b57; color: #ffffff; }"
                "QPushButton#pttTile:disabled { background: %17; border-color: #1e2025; color: #5a5a5e; }"
                "QSlider::groove:horizontal { height: %10px; border-radius: %3px; background: %18; border: 2px solid #26282d; }"
                "QSlider::sub-page:horizontal { background: %6; border-radius: %3px; }"
                "QSlider::handle:horizontal { width: %11px; margin: -%12px 0; border-radius: %3px; background: %7; }"
                )
            .arg(px(17))              // 1 caption font
            .arg(px(26))              // 2 meters font
            .arg(px(14))              // 3 corner radius
            .arg(px(26))              // 4 tile font
            .arg(px(64))              // 5 tile minimum height
            .arg(accent)              // 6 checked/filled colour
            .arg(accentLight)         // 7 checked border / signal chunk
            .arg(px(_portrait ? 46 : 64)) // 8 frequency font
            .arg(px(44))              // 9 PTT font
            .arg(px(64))              // 10 volume groove height
            .arg(px(84))              // 11 volume handle width
            .arg(px(8))               // 12 handle overhang
            .arg(px(_portrait ? 36 : 44)) // 13 clock font
            .arg(windowBg)            // 14 console background
            .arg(buttonBg)            // 15 tile
            .arg(hoverBg)             // 16 tile under the finger/pointer
            .arg(disabledBg)          // 17 disabled tile
            .arg(fieldBg)             // 18 frequency tile and slider track
            .arg(px(_portrait ? 112 : 128)) // 19 frequency tile minimum height: room for the whole digit height (was clipped on a 1080x1920 portrait screen)
            .arg(px(40))              // 20 band and layout tile minimum height
            .arg(px(23));             // 21 layout tile font
    QString looks = sheet;
    if (_modern) {
        const QColor lit = AccentColor(rx1Preset);
        const QString litBack = QColor(lit.red() * 28 / 100, lit.green() * 28 / 100, lit.blue() * 28 / 100).name();
        const QString card = themed(PanelGradientCss(0x18, 0x18, 0x1c), "#18181c");
        looks += QString("QWidget[tcCard=\"true\"] { background: %1; border: 1px solid #3c3c44; border-radius: %2px; }"
                         "QWidget[tcCard=\"true\"] QWidget { background: transparent; }"
                         "QWidget[tcCard=\"true\"] QPushButton { background: #212328; border: 2px solid #3c3c44; border-radius: %3px; }"
                         "QWidget[tcCard=\"true\"] QPushButton:checked { background: %4; border-color: %5; color: %6; }"
                         "QWidget[tcCard=\"true\"] QPushButton:pressed { background: %5; color: #101010; }"
                         "QWidget[tcCard=\"true\"] QPushButton:disabled { color: #5a5a5e; border-color: #26282d; }"
                         "QWidget[tcCard=\"true\"] QPushButton#tcFrequency { background: transparent; border: none; color: %6; font-size: %7px; }"
                         "QLabel[heading=\"true\"] { color: #ffb000; font-weight: 600; }")
                     .arg(card).arg(px(12)).arg(px(10)).arg(litBack, accent, accentLight).arg(px(_portrait ? 54 : 74));
        const QColor off(154, 154, 162), on = AccentLightColor(rx1Preset);
        const std::pair<QPushButton*, TcIcon> icons[] = {{_nrButton, TcIcon::Nr},     {_nbButton, TcIcon::Nb},   {_notchButton, TcIcon::Notch},
                                                         {_agcButton, TcIcon::Agc},   {_squelchButton, TcIcon::Squelch},
                                                         {_ritButton, TcIcon::Rit},   {_splitButton, TcIcon::Split}};
        for (const auto& [tile, icon] : icons) {
            tile->setIcon(TcTileIcon(icon, off, on));
            tile->setIconSize(QSize(px(36), px(36)));
        }
        _pttButton->setIconSize(QSize(px(56), px(56)));
    } else {
        for (QPushButton* tile : {_nrButton, _nbButton, _notchButton, _agcButton, _squelchButton, _ritButton, _splitButton}) tile->setIcon(QIcon());
    }
    looks += QString("QPushButton#tcTune:checked { background: #d94f3f; border-color: #ff6b57; color: #ffffff; }"
                     "QLabel#tcValue { font-size: %1px; font-weight: 600; }").arg(px(30));
    if (_modern) looks += QString("QWidget[tcCard=\"true\"] QPushButton#tcTune:checked { background: #d94f3f; border-color: #ff6b57; color: #ffffff; }"
                                  "QWidget[tcCard=\"true\"] QPushButton#tcRx2Frequency { font-size: %1px; color: %2; background: transparent; border: none; }")
                              .arg(px(64)).arg(accentLight);
    centralWidget()->setStyleSheet(looks);
    _volumeSlider->setMinimumHeight(px(76)); // the groove and handle need room even when the panel is squeezed

    _rootGrid->setSpacing(px(14));
    _rootGrid->setContentsMargins(px(18), px(18), px(18), px(18));
}

void TouchConsoleWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    const bool portrait = height() > width();
    // Also re-check resolution even when orientation didn't flip - dragging
    // this window to a differently-sized monitor without changing its own
    // aspect ratio (e.g. two landscape monitors of different resolutions)
    // still needs the right monitor's saved custom layout loaded.
    if (!_layoutBuilt || portrait != _portrait || ResolutionKey() != _activeResolutionKey) ApplyLayout(portrait);
    ApplyScale();
    ReflowBandTiles();
    SyncEditOverlay();
}

void TouchConsoleWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    SetModernLook(QSettings().value("touchConsole/look", 0).toInt() == 1); // "All Modern/Classic" may have been used meanwhile
    ApplyScale(); // picks up an accent colour change made while the console was hidden
    SyncEditOverlay();
    if (QSettings().value("touchConsoleWindow/fullscreen", false).toBool() && !isFullScreen()) {
        QTimer::singleShot(0, this, [this] { SetFullScreen(true); });
    }
}

void TouchConsoleWindow::hideEvent(QHideEvent* event) {
    QMainWindow::hideEvent(event);
    if (!event->spontaneous()) _mainWindow->SetConsolePerformanceMode(false);   // console closed (not just minimised): bring the program back
    ReleaseTransmitIfHeld();
    EndConsoleTransmitExtras();   // TUNE or a voice clip started here; losing focus alone leaves them running
}

void TouchConsoleWindow::changeEvent(QEvent* event) {
    QMainWindow::changeEvent(event);
    // Another window took focus (or a notification opened over the kiosk): a held transmission ends. A latched one is
    // deliberate and ends by tapping PTT again or after the time limit.
    if (event->type() == QEvent::ActivationChange && !isActiveWindow() && !_latched) ReleaseTransmitIfHeld();
}

void TouchConsoleWindow::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape && _editingLayout) { // Esc leaves layout editing first
        ToggleEditLayout();
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Escape && isFullScreen()) {
        SetFullScreen(false);
        event->accept();
        return;
    }
    QMainWindow::keyPressEvent(event);
}

void TouchConsoleWindow::SetFullScreen(bool on) {
    if (on == isFullScreen()) {
        if (_fullScreenButton) _fullScreenButton->setChecked(on);
        return;
    }
    QSettings settings;
    if (on) {
        settings.setValue("touchConsoleWindow/geometry", saveGeometry()); // so leaving full screen comes back to this size
        showFullScreen();
    } else {
        showNormal();
    }
    settings.setValue("touchConsoleWindow/fullscreen", on);
    if (_fullScreenButton) _fullScreenButton->setChecked(on);
}

void TouchConsoleWindow::EditFrequency(int receiver) {
    const double scale = ConsoleScale(_portrait, width(), height());
    const double mhz = AskFrequencyMhz(this, scale);
    if (mhz <= 0.0) return;
    if (receiver == 1) _mainWindow->TouchTuneRx2ToFrequencyMhz(mhz);
    else _mainWindow->TouchTuneToFrequencyMhz(mhz);
}

void TouchConsoleWindow::RefreshFavoriteTiles() {
    // Everything in the container (tiles and the empty-state hint) goes; it is rebuilt from the current favourites.
    for (auto* child : _favoritesContainer->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly)) {
        child->hide();   // deleteLater waits for the event loop: until then the old one must not show through the new
        child->deleteLater();
    }
    _favoriteTiles.clear();
    delete _favoritesContainer->layout();
    auto* layout = new QGridLayout(_favoritesContainer);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);

    // NOT named "slots" - see vfo_favorites.cpp's own remarks: Qt
    // #defines that as a keyword-like macro (Q_SLOTS) whenever
    // QT_NO_KEYWORDS isn't set, silently breaking member access.
    const auto& favorites = _mainWindow->VfoFavoritesSlots();
    _favoriteSignature = FavoriteSignature(favorites);
    const int columns = _modern && !_portrait ? kFavoriteTileCount : kFavoriteColumns;
    int shown = 0;
    for (size_t i = 0; i < favorites.size() && shown < kFavoriteTileCount; i++) {
        if (favorites[i].FrequencyMhz <= 0.0) continue; // empty slot - nothing useful to show on a touch tile
        // MHz only, mode omitted - keeps the tile text short/tappable.
        const QString mhzText = QString::number(favorites[i].FrequencyMhz, 'f', 3) +
                                (favorites[i].ToMhz > 0.0 ? "-" + QString::number(favorites[i].ToMhz, 'f', 3) : QString());
        // Long notes are shortened so they stay inside the tile; the tooltip has them in full.
        const QString notes = favorites[i].Notes.size() > 24 ? favorites[i].Notes.left(22).trimmed() + QChar(0x2026) : favorites[i].Notes;
        auto* tile = MakeTile(notes.isEmpty() ? mhzText : notes + QChar('\n') + mhzText, _favoritesContainer);   // a favourite with notes shows them above the frequency
        const QString note = favorites[i].Notes.isEmpty() ? QString() : favorites[i].Notes.toHtmlEscaped() + "<br>";
        tile->setToolTip(QString("<qt>%1Tunes to this favourite, %2 MHz.</qt>").arg(note, mhzText));
        int slot = static_cast<int>(i);
        connect(tile, &QPushButton::clicked, this, [this, slot] { _mainWindow->TouchTuneVfoFavorite(slot); });
        layout->addWidget(tile, shown / columns, shown % columns);
        tile->show(); // added after the window was shown, so it is not visible by itself
        _favoriteTiles.push_back(tile);
        shown++;
    }
    if (shown == 0) {
        auto* hint = new QLabel("No favourites saved yet.\nSave some in View > VFO Favorites and they show up here.", _favoritesContainer);
        hint->setObjectName("tcCaption");
        hint->setAlignment(Qt::AlignCenter);
        layout->addWidget(hint, 0, 0, 1, columns);
        hint->show();
    }
    for (int r = 0; r < kFavoriteTileCount / columns; ++r) layout->setRowStretch(r, 1);
    for (int c = 0; c < columns; ++c) layout->setColumnStretch(c, 1);
}

void TouchConsoleWindow::RebuildAntennaTiles() {
    for (auto* tile : _antennaTiles) tile->deleteLater();
    _antennaTiles.clear();

    delete _antennaTilesContainer->layout();
    auto* layout = new QGridLayout(_antennaTilesContainer);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);

    auto* ant = _mainWindow->AntennaSwitch();
    if (!ant) return;
    const auto& s = ant->Current();
    for (size_t i = 0; i < s.States.size(); i++) {
        const QString name = i < s.Names.size() && !s.Names[i].isEmpty() ? s.Names[i] : QString::number(i + 1);
        auto* tile = MakeTile(_modern && name != QString::number(i + 1) ? QString("%1  %2").arg(i + 1).arg(name) : name, _antennaTilesContainer, true);
        tile->setObjectName("tcLow");
        tile->setProperty("antennaPort", true);
        // Set here, not in the tooltip catalogue: the frequency keypad has buttons with the same numbers.
        tile->setToolTip(QString("<qt>Selects antenna %1. Locked while T1 is transmitting.</qt>").arg(i + 1));
        tile->setChecked(s.States[i]);
        tile->setEnabled(ant->IsConnected() && !_mainWindow->AnyTransmitActive());
        int index = static_cast<int>(i);
        connect(tile, &QPushButton::clicked, this, [this, index] {
            if (auto* a = _mainWindow->AntennaSwitch(); a && !a->SelectAntenna(index)) {
                _mainWindow->ShowAntennaLockedMessage();
                OnAntennaSwitchUpdated();   // the tap ticked the tile: put back what the switch really has
            }
        });
        const int across = _modern ? 2 : 4;
        layout->addWidget(tile, static_cast<int>(i) / across, static_cast<int>(i) % across);
        tile->show();
        _antennaTiles.push_back(tile);
    }
    for (int c = 0; c < (_modern ? 2 : 4); ++c) layout->setColumnStretch(c, 1);
}

void TouchConsoleWindow::wheelEvent(QWheelEvent* event) {
    // Same step-size/modifier convention as SpectrumWidget/WaterfallWidget's
    // own wheelEvent overrides in MainWindow - see those for the original
    // sourcing. Goes through TouchTuneToFrequencyMhz (the same public API
    // TuneVfoFavorite-via-tile already uses) rather than reaching into
    // MainWindow's private frequency-edit/session internals directly -
    // this window owns none of that state itself, by design (see this
    // class's own header remarks).
    double notches = event->angleDelta().y() / 120.0;
    if (notches == 0.0) return;

    double stepHz = 1000.0;
    if (event->modifiers() & Qt::ShiftModifier) stepHz = 100.0;
    else if (event->modifiers() & Qt::ControlModifier) stepHz = 10000.0;

    double currentMhz = _mainWindow->CurrentFrequencyMhz();
    if (currentMhz <= 0.0) return;
    double targetMhz = std::max(0.0, currentMhz * 1'000'000.0 + notches * stepHz) / 1'000'000.0;
    _mainWindow->TouchTuneToFrequencyMhz(targetMhz);
    event->accept();
}

void TouchConsoleWindow::closeEvent(QCloseEvent* event) {
    if (!isFullScreen()) QSettings().setValue("touchConsoleWindow/geometry", saveGeometry());
    // "shown" persisted in MainWindow's own destructor, not here - see its
    // own remarks (this closeEvent also fires on whole-app quit, not just
    // a user closing this one window).
    event->ignore();
    hide();
}

// ---- PTT (hold to talk) ----------------------------------------------------------------------------------------

void TouchConsoleWindow::SetTransmit(bool on) {
    if (on) {
        if (_mainWindow->IsPttEngaged()) return; // already keyed by something else - not ours to end later
        _weKeyed = true;
        _mainWindow->TouchTogglePtt();
    } else {
        if (_weKeyed && _mainWindow->IsPttEngaged()) _mainWindow->TouchTogglePtt();
        _weKeyed = false;
    }
}

void TouchConsoleWindow::PttPressed() {
    if (_pttFingerDown) return;
    _pttFingerDown = true;
    if (_latched) {
        // This press ends a latched transmission; the lift that follows must not do anything more.
        _ignoreRelease = true;
        EndLatchedTransmit();
        return;
    }
    if (!_mainWindow->IsPttAvailable()) return;
    SetTransmit(true);
}

void TouchConsoleWindow::PttReleased() {
    if (!_pttFingerDown) return;
    _pttFingerDown = false;
    if (_ignoreRelease) {
        _ignoreRelease = false;
        return;
    }
    if (_latchButton->isChecked() && _weKeyed && _mainWindow->IsPttEngaged()) {
        _latched = true; // explicit opt-in: keep transmitting until PTT is tapped again or the limit passes
        _latchTimer->start(kLatchedTransmitLimitMs);
        return;
    }
    SetTransmit(false);
}

void TouchConsoleWindow::EndLatchedTransmit() {
    _latchTimer->stop();
    _latched = false;
    SetTransmit(false);
}

void TouchConsoleWindow::ReleaseTransmitIfHeld() {
    _latchTimer->stop();
    _latched = false;
    _pttFingerDown = false;
    _ignoreRelease = false;
    SetTransmit(false);
}

// ---- Refresh ---------------------------------------------------------------------------------------------------

void TouchConsoleWindow::OnRefreshTimerTick() {
    // No transmit panels while a receiver-only radio is chosen; only a change is applied, so hidden panels stay as the user left them.
    const bool receiver = IsReceiverRadioType(QSettings().value("radio/type", 0).toInt());
    if (receiver != _receiverOnly) {
        _receiverOnly = receiver;
        ApplyLayout(false);
        ApplyOptionalHardware();
        if (_splitButton) _splitButton->setVisible(!receiver);
    }
    // Something else ended our transmission (a safety trip, the main window): forget that we hold it, so a later latch timeout cannot
    // unkey a transmission that someone else started in the meantime.
    if (_weKeyed && !_mainWindow->IsPttEngaged()) {
        _weKeyed = false;
        if (_latched) {
            _latchTimer->stop();
            _latched = false;
        }
    }
    if (FavoriteSignature(_mainWindow->VfoFavoritesSlots()) != _favoriteSignature) RefreshFavoriteTiles();
    const bool antennaUsable = _mainWindow->AntennaSwitch() && _mainWindow->AntennaSwitch()->IsConnected() && !_mainWindow->AnyTransmitActive();
    for (auto* tile : _antennaTiles) tile->setEnabled(antennaUsable);
    const auto snap = _mainWindow->TouchSnapshotNow();
    UpdateExtraPanels();

    _frequencyButton->setText(FormatFrequency(_mainWindow->CurrentFrequencyMhz()));
    _bandLabel->setText(snap.bandIndex >= 0 && snap.bandIndex < snap.bandNames.size()
                            ? snap.bandNames[snap.bandIndex] + " band - tap the frequency to type one"
                            : QString("Tap the frequency to type one"));

    const auto now = QDateTime::currentDateTime();
    _clockLabel->setText(now.toString("HH:mm"));
    _clockDateLabel->setText(now.toString("ddd d MMM"));

    RxMode mode = _mainWindow->CurrentRxMode();
    for (size_t i = 0; i < kTouchModes.size(); i++) _modeButtons[i]->setChecked(kTouchModes[i].second == mode);
    for (size_t i = 0; i < _bandButtons.size(); i++) _bandButtons[i]->setChecked(static_cast<int>(i) == snap.bandIndex);

    if (snap.stepIndex >= 0 && snap.stepIndex < snap.stepNames.size()) _stepSizeButton->setText("Step: " + snap.stepNames[snap.stepIndex]);
    _ritButton->setChecked(snap.rit);
    _splitButton->setChecked(snap.split);
    _nrButton->setChecked(snap.noiseReduction);
    _nbButton->setChecked(snap.noiseBlanker);
    _notchButton->setChecked(snap.notch);
    _squelchButton->setChecked(snap.squelch);
    _agcButton->setChecked(snap.agc != AgcMode::Off);
    _agcButton->setText(QString("AGC ") + AgcName(snap.agc));

    if (!_volumeSlider->isSliderDown()) _volumeSlider->setValue(_mainWindow->CurrentVolumePercent());
    _volumeCaption->setText(_modern ? QString("Volume %1%").arg(_volumeSlider->value()) : QString("Volume"));
    if (++_lookTick >= 10) {   // "All Modern/Classic" in Settings changes the saved look
        _lookTick = 0;
        const bool wanted = QSettings().value("touchConsole/look", 0).toInt() == 1;
        if (wanted != _modern) SetModernLook(wanted);
    }
    _signalMeter->SetValue(_mainWindow->CurrentSignalDbm());
    _signalMeter->update();
    _displayModeButton->setChecked(_mainWindow->IsDisplayMonitorMode());

    // RX1's accent preset has no change-signal of its own (same reasoning
    // as SyncModeButtonsFromCombo's own poll elsewhere in this app) - pick
    // up a change made in Settings while this console is open or hidden.
    const QString accentPreset = _mainWindow->Rx1AccentPresetName();
    if (accentPreset != _lastAccentPreset) {
        _lastAccentPreset = accentPreset;
        _signalMeter->SetAccentPresetOverride(accentPreset);
        _signalMeter->update();
        ApplyScale();
    }

    const bool engaged = _mainWindow->IsPttEngaged();
    // Safety net for a missed release (a cancelled touch, a lost event): nothing here holds the transmission any more.
    if (_weKeyed && engaged && !_pttFingerDown && !_latched) SetTransmit(false);
    // The radio stopped transmitting on its own (a limit tripped, or the main window's PTT): forget our claim.
    if (_weKeyed && !engaged && !_pttFingerDown && !_latched) _weKeyed = false;
    if (_latched && !engaged) {
        _latched = false;
        _weKeyed = false;
        _latchTimer->stop();
    }
    _pttButton->setEnabled(_mainWindow->IsPttAvailable() || engaged);
    if (_pttButton->property("tx").toBool() != engaged) {
        _pttButton->setProperty("tx", engaged);
        _pttButton->style()->unpolish(_pttButton);
        _pttButton->style()->polish(_pttButton);
    }
    _pttButton->setText(engaged ? (_latched ? "TRANSMITTING - tap to stop" : "TRANSMITTING") : "PTT - hold to talk");
}

void TouchConsoleWindow::OnAntennaSwitchUpdated() {
    auto* ant = _mainWindow->AntennaSwitch();
    if (!ant) return;
    if (_antennaTiles.size() != ant->Current().States.size()) RebuildAntennaTiles();
    const auto& s = ant->Current();
    for (size_t i = 0; i < _antennaTiles.size() && i < s.States.size(); i++) _antennaTiles[i]->setChecked(s.States[i]);
}

void TouchConsoleWindow::OnAntennaSwitchConnectionChanged(bool connected) {
    _antennaDot->setText(connected ? "- online" : "- offline");
    for (auto* tile : _antennaTiles) tile->setEnabled(connected && !_mainWindow->AnyTransmitActive());
}

void TouchConsoleWindow::OnAmplifierUpdated() {
    auto* amp = _mainWindow->Amplifier();
    if (!amp) return;
    const auto& s = amp->Current();
    _ampOperateButton->setChecked(s.Operate);
    _ampOperateButton->setText(s.Tx ? "TX" : (s.Operate ? "OPERATE" : "STANDBY"));
    UpdateAmplifierMeters();
}

void TouchConsoleWindow::UpdateAmplifierMeters() {
    auto* amp = _mainWindow->Amplifier();
    if (!amp || !_ampMetersLabel) return;
    const auto& s = amp->Current();
    const bool live = amp->IsConnected();
    const QString watts = live ? QString::number(s.ForwardPowerWatts, 'f', 0) : QString("-");
    const QString swr = live ? QString::number(s.Swr, 'f', 1) : QString("-");
    if (!_modern) {
        _ampMetersLabel->setText(QString("Fwd: %1 W   SWR: %2").arg(watts, swr));
        return;
    }
    const QString good = AccentLightColor(_mainWindow->Rx1AccentPresetName()).name();
    const QString colour = s.Swr >= 2.5 ? "#ff3c3c" : s.Swr >= 1.7 ? "#ffb000" : good;
    const int big = std::max(18, static_cast<int>(std::lround(44 * ConsoleScale(_portrait, width(), height()))));
    _ampMetersLabel->setText(QString("<span style='font-size:%1px; color:%2'>%3 W</span>&nbsp;&nbsp;&nbsp;"
                                     "<span style='font-size:%1px; color:%4'>%5:1</span><br>power &nbsp;&nbsp; SWR")
                                 .arg(big).arg(good, watts, colour, swr));
}

void TouchConsoleWindow::OnAmplifierConnectionChanged(bool connected) {
    _ampDot->setText(connected ? "- online" : "- offline");
    _ampOperateButton->setEnabled(connected);
    UpdateAmplifierMeters();   // dashes again when it goes
}

} // namespace hl2::gui
