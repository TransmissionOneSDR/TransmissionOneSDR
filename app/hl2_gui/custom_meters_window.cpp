#include "world_clock.hpp"
#include "dab_view.hpp"
#include "dab_eq_panel.hpp"
#include "custom_meters_window.hpp"
#include "quick_swr_state.hpp"
#include "swr_sweep_chart_widget.hpp"
#include "hud_spot_layer.hpp"
#include "loupedeck_layout_window.hpp"
#include "optional_hardware.hpp"
#include "hud_options_menu.hpp"
#include "settings_window.hpp"
#include "hud_suspend.hpp"
#include "hud_tab_row.hpp"
#include "table_data.hpp"
#include "psk_map_window.hpp"
#ifdef HL2_ENABLE_LIVE_MAP
#include <QTimeZone>
#include <QWebEnginePage>
#include <QWebEngineView>
#endif
#include "ps_badge.hpp"
#include "ps_graphs.hpp"
#include "caption_board.hpp"
#include "tuning_dial_window.hpp"
#include "tx_board.hpp"
#include "rx_board.hpp"
#include "amp_board.hpp"
#include "decode_board.hpp"
#include "dx_board.hpp"
#include "system_monitor_window.hpp"
#include "cross_needle_meter.hpp"

#include <algorithm>
#include <cmath>
#include <map>

#include <QCheckBox>
#include <QDateTime>
#include <QCloseEvent>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include "sstv_rx_controller.hpp"
#include <QTextStream>
#include <QFontComboBox>
#include <QFormLayout>
#include <QGuiApplication>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QApplication>
#include <QTabWidget>
#include <QStackedWidget>
#include <QFontDatabase>
#include <QContextMenuEvent>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QHelpEvent>
#include <QToolTip>
#include "tooltip_catalog.hpp"
#include <QSlider>
#include <QScreen>
#include <QShortcut>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTimer>
#include <QToolButton>
#include <QUuid>
#include <QVBoxLayout>
#include <QWidget>

#include "coverage_map_widget.hpp"
#include "qsl_cards.hpp"
#include "dx_cluster_panel.hpp"
#include "eq_style_widget.hpp"
#include "globe_3d_widget.hpp"
#include "beacon_map_widget.hpp"
#include "beacon_window.hpp"
#include "hl2/beacon/ncdxf.hpp"
#ifdef HL2_ENABLE_LIVE_MAP
#include "live_map_widget.hpp"
#endif
#include "spectrum_widget.hpp"
#include "rotator_dial_widget.hpp"
#include "main_window.hpp"
#include "receiver_panel.hpp"
#include "meter_widget.hpp"
#include "theme.hpp"
#include "window_placement.hpp"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace hl2::gui {

namespace {
std::function<void(QMenu&)>& HudFreeDvMenu() {
    static std::function<void(QMenu&)> fill;
    return fill;
}
}
void SetHudFreeDvMenu(std::function<void(QMenu&)> fill) { HudFreeDvMenu() = std::move(fill); }

namespace {
constexpr const char* kLayoutKey = "customMeters/layout";

// True while the Settings window is the active window: the HUDs then stay behind it (user, 2026-10-31: they covered the settings). They are not raised over it, and a HUD
// set to stay in front of every program is hidden meanwhile, because nothing can put another window above that.
bool SettingsInFront() { return dynamic_cast<SettingsWindow*>(QApplication::activeWindow()) != nullptr; }

// Undo for layout edits (user, 2026-10-31): each change to the saved layout (a HUD added, removed, reordered, an item moved out, resized...) or to where a
// HUD sits keeps the state it replaced. View > Undo HUD Change steps back one. Changes of the same kind made within a moment of each other (a slider being
// dragged, or the HUDs of a link moving together) count as one. Kept for this run only.
struct HudUndoEntry {
    bool layout = true;     // true: the whole saved layout; false: one HUD's position
    QString layoutJson;
    QString groupId;
    QPointF pos;
    bool hadPos = false;
    qint64 ms = 0;
};
std::vector<HudUndoEntry>& HudUndoStack() {
    static std::vector<HudUndoEntry> stack;
    return stack;
}
bool& HudUndoBusy() {   // true while an undo is writing its restored state, which must not be recorded as a new edit
    static bool busy = false;
    return busy;
}
constexpr qint64 kUndoJoinMs = 1500;
void PushHudUndo(HudUndoEntry entry) {
    if (HudUndoBusy()) return;
    auto& stack = HudUndoStack();
    entry.ms = QDateTime::currentMSecsSinceEpoch();
    for (auto it = stack.rbegin(); it != stack.rend() && entry.ms - it->ms < kUndoJoinMs; ++it) {
        if (it->layout == entry.layout && (entry.layout || it->groupId == entry.groupId)) return;   // part of the same edit: the first state is the one to return to
    }
    stack.push_back(std::move(entry));
    if (stack.size() > 40) stack.erase(stack.begin());
}
void RememberHudPosition(const QString& groupId) {
    QSettings settings;
    HudUndoEntry e;
    e.layout = false;
    e.groupId = groupId;
    e.hadPos = settings.contains("customMeters/groupHudPos/" + groupId);
    e.pos = settings.value("customMeters/groupHudPos/" + groupId, QPointF(0.02, 0.05)).toPointF();
    PushHudUndo(std::move(e));
}

QString GroupGeometryKey(const QString& id) { return "customMeters/groupGeometry/" + id; }
QString GroupStartupKey(const QString& id) { return "customMeters/groupStartup/" + id; }

// The main window, found once (the group windows are top-level windows of their own).
MainWindow* FindMainWindow() {
    static QPointer<MainWindow> cached;
    if (!cached) {
        for (QWidget* w : QApplication::topLevelWidgets()) {
            if (auto* mw = qobject_cast<MainWindow*>(w)) { cached = mw; break; }
        }
    }
    return cached;
}

// One meter widget for one layout entry, set up the same way wherever it is shown.
MeterWidget* MakeCustomMeter(const CustomMeterItem& item, QWidget* parent, bool sourceMissing) {
    auto* meter = new MeterWidget(parent);
    meter->SetStyleOverride(item.style);
    if (item.ownFont) {
        meter->SetFontFamily(item.fontFamily);
        meter->SetFontBold(kHudBoldText);
        meter->SetUiScale(item.sizePercent / 100.0);
    }
    meter->SetLabel(item.title);
    meter->SetRange(item.min, item.max);
    QString unit = item.unit;
    unit.replace("%", "%%");   // the format is a printf string
    meter->SetValueFormat(QString("%.%1f%2").arg(item.decimals).arg(unit.isEmpty() ? QString() : " " + unit));
    if (item.source == "rx1.smeter" || item.source == "rx2.smeter") {
        // The receivers' signal meters read in S-units (S7, S9+10 ...) exactly like the normal Signal meter, not in raw dBm: the same formatter, S9 at
        // -73 dBm below 30 MHz (-93 dBm above), the frequency taken from the receiver the meter follows.
        const bool rx2 = item.source == "rx2.smeter";
        meter->SetValueFormatter([rx2](double dbm) {
            const MainWindow* mw = FindMainWindow();
            const double mhz = mw ? (rx2 ? mw->CurrentFrequency2Mhz() : mw->CurrentFrequencyMhz()) : 0.0;
            return FormatSMeterReading(dbm, mhz >= 30.0);
        });
    }
    if (item.peakHold) meter->SetPeakHoldMarker(true, 1500);
    if (item.stickyPeak) meter->SetStickyPeakMarker(true);
    meter->SetZones(item.warnOn ? item.warnAbove : std::numeric_limits<double>::quiet_NaN(), item.alarmOn ? item.alarmAbove : std::numeric_limits<double>::quiet_NaN());
    if (sourceMissing) meter->setToolTip("This reading is not available (the source no longer exists).");
    return meter;
}

// How a button row's grid reads in the list (", 3 columns, 4 rows, fills down").
QString GridText(const CustomMeterItem& item) {
    QStringList parts;
    if (item.columns > 0) parts << QString("%1 column%2").arg(item.columns).arg(item.columns == 1 ? "" : "s");
    if (item.rows > 0) parts << QString("%1 row%2").arg(item.rows).arg(item.rows == 1 ? "" : "s");
    if (item.fillDown) parts << "fills down";
    return parts.isEmpty() ? QString(", automatic layout") : ", " + parts.join(", ");
}

void FeedMeter(MeterWidget* meter, const CustomMeterItem& item, const CustomMeterSource* source) {
    const MeterWidget* from = (source && source->widget) ? source->widget() : nullptr;
    const double value = from ? from->Value() : item.min;
    if (from) meter->SetKind(from->Kind());   // the colours of the reading it follows
    meter->SetValue(value);
    if (item.stickyPeak && from) meter->FeedStickyPeak(value);
}
// Test value for preview mode: a slow wave between the meter's minimum and maximum, a different phase for each meter.
void FeedPreviewMeter(MeterWidget* meter, const CustomMeterItem& item, size_t index) {
    const double t = static_cast<double>(QDateTime::currentMSecsSinceEpoch() % 1000000) / 1000.0;
    const double fraction = 0.5 + 0.5 * std::sin(t * 0.9 + static_cast<double>(index) * 1.3);
    const double value = item.min + fraction * (item.max - item.min);
    meter->SetValue(value);
    if (item.stickyPeak) meter->FeedStickyPeak(value);
}
} // namespace

// ---- Band / mode buttons for a HUD ---------------------------------------------------------------------------------------------

// Text with the same dark outline the meters use (Settings > Display > Custom Meters, "Text outline"), so a HUD's buttons and titles stay as
// readable as its meters over a bright spectrum.
static void DrawHudText(QPainter& p, const QRect& rect, int flags, const QString& text, bool outline) {
    if (outline) {
        p.save();
        p.setPen(QColor(0, 0, 0, 210));
        for (int dx = -1; dx <= 1; ++dx) {
            for (int dy = -1; dy <= 1; ++dy) {
                if (dx != 0 || dy != 0) p.drawText(rect.translated(dx, dy), flags, text);
            }
        }
        p.restore();
    }
    p.drawText(rect, flags, text);
}

// A HUD button painted by hand so it follows the group's Backing slider exactly like the meters do (0 = no panel behind it) and its text can be
// outlined; the group's Opacity (the whole window) fades it together with the meters.
class HudButton : public QPushButton {
public:
    HudButton(const QString& text, QWidget* parent) : QPushButton(text, parent) { setAttribute(Qt::WA_Hover); }
    // No fill at all (the amplifier HUD item): an outline and text only; the lit button is drawn in the accent colour instead of being filled with it.
    void SetNoFill(bool on) {
        _noFill = on;
        update();
    }
    void SetLook(int backingPercent, bool outline) {
        _backing = backingPercent;
        _outline = outline;
        updateGeometry();
        update();
    }
    // The font is the button's own, not the widget's: the application style sheet sets a font size that would change the text after the size was worked out.
    void SetHudFont(const QFont& f) {
        _font = f;
        updateGeometry();
        update();
    }
    // The text size to paint with, when a row of tabs has had to shrink it (HudTabRow). The size hint keeps the HUD's own size.
    void SetDrawPoints(double points) {
        _drawPoints = points;
        update();
    }
    QSize sizeHint() const override {
        const QFontMetrics fm(_font);
        return QSize(fm.horizontalAdvance(text()) + 20, fm.height() + 8);
    }
    QSize minimumSizeHint() const override { return _fitText ? QSize(20, sizeHint().height()) : sizeHint(); }
    // A button with long text (the antenna switch ports): it may be narrower than its text, which is then drawn smaller to fit instead of running off both sides.
    void SetFitText(bool on) {
        _fitText = on;
        updateGeometry();
        update();
    }

protected:
    void mousePressEvent(QMouseEvent* e) override {
        if (e->modifiers() & Qt::ControlModifier) {   // Ctrl + drag moves the item: leave it to the HUD window
            e->ignore();
            return;
        }
        QPushButton::mousePressEvent(e);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (!isEnabled()) p.setOpacity(0.4);
        const QColor accent = AccentColor();
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const bool lit = isChecked();
        QColor fill(0, 0, 0, std::clamp(_backing, 0, 80) * 255 / 100);
        if (lit) fill = accent;
        p.setBrush(_noFill ? QBrush(Qt::NoBrush) : QBrush(fill));
        p.setPen(QPen(lit || underMouse() ? accent : QColor(255, 255, 255, 90), _noFill && lit ? 2 : 1));
        p.drawRoundedRect(r, 4, 4);
        QFont font = _font;
        if (_drawPoints > 0.0) font.setPointSizeF(_drawPoints);
        QString label = text();
        if (_fitText) {
            const int room = std::max(8, width() - 10);
            while (font.pointSizeF() > 6.0 && QFontMetrics(font).horizontalAdvance(label) > room) font.setPointSizeF(font.pointSizeF() - 0.5);
            label = QFontMetrics(font).elidedText(label, Qt::ElideRight, room);   // still too long at the smallest size
        }
        p.setFont(font);
        p.setPen(lit && !_noFill ? QColor("#06101c") : lit ? accent : QColor("#e8f4ff"));
        DrawHudText(p, rect(), Qt::AlignCenter, label, _outline && (!lit || _noFill));
    }

private:
    bool _fitText = false;
    double _drawPoints = 0.0;
    QFont _font;
    bool _noFill = false;
    int _backing = 35;
    bool _outline = false;
};

// The accent colour a HUD uses for its headings (2026-10-26, user): RX1's accent on a HUD over RX1, RX2's on a HUD over RX2. The group window carries the preset name
// as a property; outside a HUD it is the usual accent of the widget's window.
static QColor HudAccentFor(const QWidget* widget) {
    const QWidget* top = widget ? widget->window() : nullptr;
    const QString name = top ? top->property("HudAccentPreset").toString() : QString();
    return name.isEmpty() ? AccentColorFor(widget) : AccentColor(name);
}

class HudTitle : public QLabel {
public:
    // heading = a title above an item: drawn in the HUD accent colour instead of the plain HUD text colour.
    HudTitle(const QString& text, QWidget* parent, bool heading = false) : QLabel(text, parent), _heading(heading) { KeepTitleSize(); }
    // A heading keeps the shared title size (the group's "Title size"), whatever font the item around it is given.
    void KeepTitleSize() {
        if (!_heading || _sizing) return;
        int percent = 100;
        for (const QWidget* w = this; w; w = w->parentWidget()) {
            const QVariant set = w->property("hudTitlePercent");
            if (set.isValid()) {
                percent = set.toInt();
                break;
            }
        }
        const double points = 9.0 * percent / 100.0;
        if (std::abs(font().pointSizeF() - points) < 0.01) return;
        QFont sized = font();
        sized.setPointSizeF(points);
        _sizing = true;
        setFont(sized);
        _sizing = false;
        updateGeometry();
    }
    void SetOutline(bool on) {
        _outline = on;
        update();
    }
    void SetTextAlignment(Qt::Alignment align) {
        _align = align;
        update();
    }

protected:
    void changeEvent(QEvent* event) override {
        QLabel::changeEvent(event);
        if (event->type() == QEvent::FontChange) KeepTitleSize();
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setFont(font());
        p.setPen(_heading ? HudAccentFor(this) : QColor("#e8f4ff"));
        DrawHudText(p, rect(), static_cast<int>(_align) | (wordWrap() ? static_cast<int>(Qt::TextWordWrap) : 0), text(), _outline);
    }

private:
    bool _heading = false;
    bool _sizing = false;
    bool _outline = false;
    Qt::Alignment _align = Qt::AlignLeft | Qt::AlignVCenter;
};

// A row of buttons (kind 1 = bands, kind 2 = modes) for a HUD group: the current band or mode is lit, a click selects another. The names, the
// current choice and the selection all go through HudChoiceHooks, so this widget knows nothing about the radio.
class HudChoiceStrip : public QWidget {
public:
    HudChoiceStrip(int kind, const QString& title, std::function<const HudChoiceHooks*()> hooks, QWidget* parent)
        : QWidget(parent), _kind(kind), _hooks(std::move(hooks)) {
        _outer = new QVBoxLayout(this);
        _outer->setContentsMargins(0, 0, 0, 0);
        _outer->setSpacing(2);
        if (!title.isEmpty()) {
            _title = new HudTitle(title, this, true);
            _outer->addWidget(_title);
        }
        _grid = new QGridLayout();
        _grid->setSpacing(3);
        _outer->addLayout(_grid);
        setAttribute(Qt::WA_TranslucentBackground);
        setAutoFillBackground(false);   // nothing is drawn behind the buttons but their own Backing
    }

    void SetRx(int rx) { _rx = rx == 2 ? 2 : 1; }
    void SetToggles(QStringList ids) { _toggleIds = std::move(ids); }
    void SetChangedHandler(std::function<void()> handler) { _changed = std::move(handler); }
    // The width the HUD is meant to be (0 = not known): automatic columns are chosen to fit it.
    void SetTargetWidth(int px) {
        if (px == _targetWidth) return;
        _targetWidth = px;
        Layout();
    }

    // The user's layout: columns and/or rows (0 = automatic) and the fill direction. A grid too small for the buttons gets more rows; none is ever hidden.
    void SetGrid(int columns, int rows, bool fillDown) {
        if (columns == _columns && rows == _rows && fillDown == _fillDown) return;
        _columns = columns;
        _rows = rows;
        _fillDown = fillDown;
        _names.clear();   // the next refresh rebuilds the grid
    }

    void Style(const QString& family, bool bold, double scale, int backingPercent, bool outline) {
        _outline = outline;
        _family = family;
        _bold = bold;
        _scale = scale;
        _backing = backingPercent;
        ApplyStyle();
    }

    // Called from the group's 100 ms tick. In preview the lit button walks along the row so the look can be judged without the radio.
    void Refresh(bool preview, size_t tick) {
        const HudChoiceHooks* hooks = _hooks ? _hooks() : nullptr;
        QStringList names;
        if (_kind == 9) {
            _toggleShown = tabledata::ResolveToggles(_rx, _toggleIds);
            for (int t : _toggleShown) names << tabledata::Toggles()[static_cast<size_t>(t)].title;
        } else if (hooks) {
            if (_kind == 1) {
                names = hooks->bandNames ? hooks->bandNames(_rx) : QStringList();
                _hamCount = static_cast<int>(names.size());
                _swl = hooks->shortwaveNames ? hooks->shortwaveNames(_rx) : QStringList();
                if (!_swl.isEmpty()) names << "SW";   // one button with a menu of the broadcast bands, as on the receiver panel
                _vhf = hooks->vhfNames && !_swl.isEmpty() ? hooks->vhfNames(_rx) : QStringList();
                if (!_vhf.isEmpty()) names << "V/UHF";
            } else {
                names = hooks->modeNames ? hooks->modeNames(_rx) : QStringList();
            }
        }
        if (names != _names) Rebuild(names);
        int current = -1;
        if (preview && !names.isEmpty()) current = static_cast<int>((tick / 10) % static_cast<size_t>(names.size()));
        else if (hooks && _kind != 9) current = _kind == 1 ? (hooks->bandCurrent ? hooks->bandCurrent(_rx) : -1) : (hooks->modeCurrent ? hooks->modeCurrent(_rx) : -1);
        if (!preview && _kind == 1 && !_swl.isEmpty() && current >= _hamCount)   // inside a shortwave or VHF/UHF band: its menu button is lit
            current = !_vhf.isEmpty() && current >= _hamCount + static_cast<int>(_swl.size()) ? _hamCount + 1 : _hamCount;
        for (int i = 0; i < static_cast<int>(_buttons.size()); ++i) {
            const QSignalBlocker blocker(_buttons[static_cast<size_t>(i)]);
            // Toggles are each lit on their own (in preview the lit one walks along, like the other rows).
            const bool lit = _kind == 9 && !preview ? (hooks && hooks->toggleState && hooks->toggleState(_rx, ToggleId(i))) : i == current;
            _buttons[static_cast<size_t>(i)]->setChecked(lit);
        }
    }

private:
    void Rebuild(const QStringList& names) {
        _toggleSnapshot = _toggleShown;
        for (QPushButton* b : _buttons) {
            _grid->removeWidget(b);
            b->deleteLater();
        }
        _buttons.clear();
        _names = names;
        for (int i = 0; i < names.size(); ++i) {
            auto* b = new HudButton(names[i], this);
            b->setCheckable(true);
            b->setFocusPolicy(Qt::NoFocus);
            b->setCursor(Qt::PointingHandCursor);
            connect(b, &QPushButton::clicked, this, [this, i](bool checked) {
                const HudChoiceHooks* hooks = _hooks ? _hooks() : nullptr;
                if (!hooks) return;
                if (_kind == 1 && !_vhf.isEmpty() && i == _hamCount + 1) {   // the VHF button
                    QMenu menu(this);
                    for (int k = 0; k < _vhf.size(); ++k) {
                        menu.addAction(_vhf[k], this, [this, k] {
                            const HudChoiceHooks* h = _hooks ? _hooks() : nullptr;
                            if (h && h->bandSelect) h->bandSelect(_rx, _hamCount + static_cast<int>(_swl.size()) + k);
                        });
                    }
                    menu.exec(QCursor::pos());
                    Refresh(false, 0);
                    return;
                }
                if (_kind == 1 && !_swl.isEmpty() && i == _hamCount) {   // the SW button: pick a broadcast band from its menu
                    QMenu menu(this);
                    for (int j = 0; j < _swl.size(); ++j) {
                        menu.addAction(_swl[j], this, [this, j] {
                            const HudChoiceHooks* h = _hooks ? _hooks() : nullptr;
                            if (h && h->bandSelect) h->bandSelect(_rx, _hamCount + j);
                        });
                    }
                    menu.exec(QCursor::pos());
                    Refresh(false, 0);
                    return;
                }
                if (_kind == 9 && hooks->toggleSet) hooks->toggleSet(_rx, ToggleId(i), checked);
                if (_kind == 1 && hooks->bandSelect) hooks->bandSelect(_rx, i);
                if (_kind == 2 && hooks->modeSelect) hooks->modeSelect(_rx, i);
                Refresh(false, 0);
            });
            _buttons.push_back(b);
        }
        ApplyStyle();
    }

    void ApplyStyle() {
        QFont font = _family.isEmpty() ? QFont("Segoe UI") : QFont(_family);
        font.setPointSizeF(9.0 * _scale);
        font.setBold(_bold);
        int widest = 0;
        for (HudButton* b : _buttons) {
            b->setFont(font);
            b->SetHudFont(font);
            b->SetLook(_backing, _outline);
            widest = std::max(widest, b->sizeHint().width());
        }
        for (HudButton* b : _buttons) b->setMinimumWidth(widest);   // every button as wide as the widest, so they line up and none is squeezed
        _buttonW = widest;
        if (_title) {
            _title->setFont(font);
            _title->SetOutline(_outline);
        }
        Layout();
    }

    // Places the buttons in the grid. Automatic columns: as many as fit the HUD's width, so a long row of bands wraps instead of being squeezed.
    // The gap between buttons grows with the HUD's size.
    void Layout() {
        const int count = static_cast<int>(_buttons.size());
        if (count == 0) return;
        const int spacing = std::max(4, static_cast<int>(std::lround(6.0 * _scale)));
        _grid->setSpacing(spacing);
        int columns = _columns > 0 ? _columns : (_rows > 0 ? (count + _rows - 1) / _rows : 0);
        if (columns == 0) {
            columns = _targetWidth > 0 ? (_targetWidth + spacing) / std::max(1, _buttonW + spacing) : (_kind == 1 ? 6 : 5);
        }
        columns = std::clamp(columns, 1, count);
        const int rows = std::max(_rows, (count + columns - 1) / columns);
        for (HudButton* b : _buttons) _grid->removeWidget(b);
        for (int i = 0; i < count; ++i) {
            if (_fillDown) _grid->addWidget(_buttons[static_cast<size_t>(i)], i % rows, i / rows);
            else _grid->addWidget(_buttons[static_cast<size_t>(i)], i / columns, i % columns);
        }
        if (_changed) _changed();
    }

    // The id of toggle button i as it was built (the shown list can change before a click is handled).
    QString ToggleId(int i) const {
        return i >= 0 && i < static_cast<int>(_toggleSnapshot.size()) ? tabledata::Toggles()[static_cast<size_t>(_toggleSnapshot[static_cast<size_t>(i)])].id : QString();
    }
    QStringList _toggleIds;
    std::vector<int> _toggleShown, _toggleSnapshot;
    std::function<void()> _changed;   // the grid was laid out again: the HUD window may need a new size
    int _kind;
    int _targetWidth = 0;
    int _buttonW = 60;
    int _hamCount = 0;      // band row: number of ham-band buttons (the SW menu button follows them)
    QStringList _swl;       // shortwave band names for the SW menu (empty = none)
    QStringList _vhf;       // VHF/UHF band names for the VHF menu
    int _columns = 0, _rows = 0;
    bool _fillDown = false;
    int _rx = 1;
    std::function<const HudChoiceHooks*()> _hooks;
    QVBoxLayout* _outer = nullptr;
    QGridLayout* _grid = nullptr;
    HudTitle* _title = nullptr;
    std::vector<HudButton*> _buttons;
    bool _outline = false;
    QStringList _names;
    QString _family;
    bool _bold = true;
    double _scale = 1.0;
    int _backing = 35;
};

// ---- A list on a HUD (Digital Decodes, VFO Favorites, DX spots) ------------------------------------------------------------------

// A see-through table painted by hand, like the meters: backing panel and outlined text that follow the group's settings. What it lists comes
// from HudListHooks (the same shared table code as the real panel: same columns, same formats, same filters, same row colours) and is refreshed
// from the group's 100 ms tick. Like the panel: click a column heading to sort (again to reverse), a click can tune, a double-click does what
// the panel's double-click does, newest rows show in the accent colour for a few seconds.
class HudListWidget : public QWidget {
public:
    HudListWidget(const CustomMeterItem& item, std::function<const HudListHooks*()> hooks, QWidget* parent)
        : QWidget(parent), _kind(item.kind), _title(item.title), _maxRows(std::clamp(item.maxRows, 1, 50)), _showHeader(item.showHeader),
          _clickToTune(item.clickToTune), _hooks(std::move(hooks)) {
        _query.kind = item.kind;
        _query.maxRows = _maxRows;
        _query.columns = item.listColumns;
        _query.band = item.filterBand;
        if (item.kind == 8) _query.spotRx = QSettings().value("hud/dxSpotsRx", 1).toInt() == 2 ? 2 : 1;   // the tab last chosen
        _query.mode = item.filterMode;
        _query.call = item.filterCall;
        _query.ft8 = item.decFt8;
        _query.ft4 = item.decFt4;
        _query.wspr = item.decWspr;
        _query.jtty = item.decJtty;
        _query.cw = item.decCw;
        _query.swlOnAir = item.swlOnAir;
        _query.swlRx = item.swlRx;
        setAttribute(Qt::WA_TranslucentBackground);
        setAutoFillBackground(false);
        setMouseTracking(true);
        if (_clickToTune) setCursor(Qt::PointingHandCursor);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);   // the width follows the HUD's own width
        ApplySize();
    }

    void Style(const QString& family, bool bold, double scale, int backingPercent, bool outline, bool hudMode) {
        _family = family;
        _bold = bold;
        _scale = scale;
        _backing = backingPercent;
        _outline = outline;
        _hudMode = hudMode;
        ApplySize();
        update();
    }

    void SetTitlePercent(int percent) {
        if (percent == _titlePercent) return;
        _titlePercent = percent;
        ApplySize();
        update();
    }

    // From the group's tick: re-reads the rows and repaints only when something changed (or a fresh row is fading).
    void Refresh() {
        const HudListHooks* hooks = _hooks ? _hooks() : nullptr;
        HudListData fresh;
        if (hooks && hooks->data) fresh = hooks->data(_query);
        _query.scroll = fresh.scroll;   // the wheel cannot run past either end of the list
        QStringList labels;
        if (hooks && hooks->actions) labels = hooks->actions(_kind);
        labels = fresh.tabs + labels;   // the tabs come first on the title row
        _tabCount = static_cast<int>(fresh.tabs.size());
        if (labels != _actionLabels) {
            _actionLabels = labels;
            update();
        }
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (Flashes()) {   // every arrival flashes the list, whatever the filters hide. Each list keeps its own count, so two lists both flash
            if (_primed && fresh.arrived > _arrivedSeen) _flashMs = now;
            _arrivedSeen = fresh.arrived;
        }
        // New rows (never seen before) are lit for a few seconds. The first pass only learns what is already there.
        bool anyFresh = false;
        for (const auto& row : fresh.rows) {
            const QString& key = row.key;
            auto it = _firstSeen.find(key);
            if (it == _firstSeen.end()) _firstSeen.emplace(key, _primed ? now : 0);
            else if (it->second > 0 && now - it->second <= kFreshMs) anyFresh = true;
            if (it == _firstSeen.end() && _primed) {
                anyFresh = true;
            }
        }
        const bool restart = _firstSeen.size() > 600;   // a bound on what is remembered: forget it all and relearn (nothing lit meanwhile)
        if (restart) _firstSeen.clear();
        _primed = !restart;
        if (restart) anyFresh = false;
        bool same = fresh.headers == _data.headers && fresh.rows.size() == _data.rows.size() && fresh.footer == _data.footer;
        for (size_t i = 0; same && i < fresh.rows.size(); ++i) same = fresh.rows[i].cells == _data.rows[i].cells && fresh.rows[i].id == _data.rows[i].id && fresh.rows[i].tint == _data.rows[i].tint;
        const bool flashing = Flashes() && _flashMs > 0 && now - _flashMs < kFlashMs;
        if (same && !anyFresh && !_wasFresh && !flashing) return;
        _wasFresh = anyFresh;
        _data = std::move(fresh);
        ApplySort();
        update();
    }

    QSize sizeHint() const override { return QSize(320, Height()); }
    QSize minimumSizeHint() const override { return QSize(160, Height()); }

    // This list's own options for the HUD's right-click menu (nothing for a list that keeps its title-row buttons).
    void FillMenu(QMenu& menu) {
        const HudListHooks* hooks = _hooks ? _hooks() : nullptr;
        if (hooks && hooks->fillMenu) hooks->fillMenu(_kind, menu);
    }

protected:
    // The tabs and title-row buttons are painted, not widgets, so their tooltips are shown from here.
    bool event(QEvent* e) override {
        if (e->type() == QEvent::ToolTip && TooltipCatalogEnabled()) {
            auto* help = static_cast<QHelpEvent*>(e);
            // VFO Favorites: the note is often wider than its column, so hovering over a row shows all of it.
            if (const int over = RowAt(help->pos()); Editable() && over >= 0) {
                const auto& cells = _data.rows[static_cast<size_t>(over)].cells;
                if (!cells.isEmpty() && !cells.back().isEmpty()) {
                    QToolTip::showText(help->globalPos(), cells.back().toHtmlEscaped(), this);
                    return true;
                }
            }
            const auto rects = ActionRects();
            for (int i = 0; i < static_cast<int>(rects.size()) && i < _actionLabels.size(); ++i) {
                if (!rects[static_cast<size_t>(i)].contains(help->pos())) continue;
                const QString key = i < _tabCount ? QString("DX spots HUD/RX%1 tab").arg(i + 1) : "HUD button/" + _actionLabels[i];
                const QString tip = CatalogTooltipForKey(NormalizeTooltipKey(key));
                if (tip.isEmpty()) break;
                QToolTip::showText(help->globalPos(), tip, this, rects[static_cast<size_t>(i)]);
                return true;
            }
        }
        return QWidget::event(e);
    }
    // A row that used the right button for its own menu keeps the HUD's menu from opening on top of it.
    void contextMenuEvent(QContextMenuEvent* e) override {
        e->setAccepted(_usedRightClick);
        _usedRightClick = false;
    }
    void mousePressEvent(QMouseEvent* e) override {
        if (e->modifiers() & Qt::ControlModifier) {   // Ctrl + drag moves the item: leave it to the HUD window
            e->ignore();
            return;
        }
        const QPoint pos = e->position().toPoint();
        const HudListHooks* editHooks = _hooks ? _hooks() : nullptr;
        if (e->button() == Qt::LeftButton && editHooks) {   // a button on the title row
            const auto rects = ActionRects();
            for (int i = 0; i < static_cast<int>(rects.size()); ++i) {
                if (!rects[static_cast<size_t>(i)].contains(pos)) continue;
                if (i < _tabCount) SelectTab(i + 1);
                else if (editHooks->runAction) editHooks->runAction(_kind, i - _tabCount);
                e->accept();
                return;
            }
        }
        if ((_kind == 14 || _kind == 24) && editHooks && e->button() == Qt::RightButton) {   // a row menu: shortwave stations (tune RX1 or RX2), slices (swap, switch off)
            const int row = RowAt(pos);
            if (row >= 0 && editHooks->rowMenu) {
                _usedRightClick = true;
                editHooks->rowMenu(_kind, _data.rows[static_cast<size_t>(row)].id, e->globalPosition().toPoint());
                e->accept();
                return;
            }
        }
        if (Editable() && editHooks) {
            if (e->button() == Qt::LeftButton) {   // the cross at the end of a row deletes it
                const int row = RowAt(pos);
                if (row >= 0 && !_data.rows[static_cast<size_t>(row)].placeholder && pos.x() >= _deleteX && pos.x() < _deleteX + DeleteReserve()) {
                    if (editHooks->remove) editHooks->remove(_kind, _data.rows[static_cast<size_t>(row)].id);
                    e->accept();
                    return;
                }
            }
            if (e->button() == Qt::RightButton) {
                const int row = RowAt(pos);
                if (row >= 0 && !_data.rows[static_cast<size_t>(row)].placeholder && editHooks->rowMenu) {
                    _usedRightClick = true;
                    editHooks->rowMenu(_kind, _data.rows[static_cast<size_t>(row)].id, e->globalPosition().toPoint());
                    e->accept();
                    return;
                }
            }
        }
        if (e->button() == Qt::LeftButton && AlertLine() && !_data.footer.isEmpty() && editHooks && editHooks->activate
            && QRect(0, height() - RowHeight() - 3, width(), RowHeight() + 3).contains(pos)) {   // the alert line: tune to the spot it names
            editHooks->activate(_kind, -2);
            e->accept();
            return;
        }
        if (e->button() == Qt::LeftButton && _showHeader && HeaderRect().contains(pos)) {   // a column heading: sort by it, again to reverse
            const int column = ColumnAt(pos.x());
            if (column >= 0) {
                _sortDescending = (column == _sortColumn && !_sortDescending);
                _sortColumn = column;
                ApplySort();
                update();
                e->accept();
                return;
            }
        }
        if (e->button() == Qt::LeftButton && (_clickToTune || Editable())) {
            const int row = RowAt(pos);
            // The blank "new" row of an editable list always answers a click, even when click-to-tune is off.
            if (row >= 0 && (_clickToTune || _data.rows[static_cast<size_t>(row)].placeholder)) {
                if (editHooks && editHooks->activate) editHooks->activate(_kind, _data.rows[static_cast<size_t>(row)].id);
                e->accept();
                return;
            }
        }
        e->ignore();   // anywhere else a drag moves the whole HUD, as everywhere on it
    }

    // Shortwave stations and DX spots: the mouse wheel scrolls the list up and down (three rows a notch).
    void wheelEvent(QWheelEvent* e) override {
        if (!tabledata::IsListKind(_kind)) {
            e->ignore();
            return;
        }
        _wheelRemainder += e->angleDelta().y();
        const int notches = _wheelRemainder / 120;
        _wheelRemainder -= notches * 120;
        if (notches != 0) {
            _query.scroll -= notches * 3;
            Refresh();
        }
        e->accept();
    }

    void mouseDoubleClickEvent(QMouseEvent* e) override {
        if (e->modifiers() & Qt::ControlModifier || e->button() != Qt::LeftButton || !_clickToTune) {   // a double-click tunes only where a click does
            e->ignore();
            return;
        }
        const int row = RowAt(e->position().toPoint());
        const HudListHooks* hooks = _hooks ? _hooks() : nullptr;
        if (row >= 0 && hooks && hooks->activateDouble) {
            hooks->activateDouble(_kind, _data.rows[static_cast<size_t>(row)].id);
            e->accept();
            return;
        }
        e->ignore();
    }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        if (!(_hudMode && _kind == 6)) {   // the Digital Decodes HUD has no backing panel at all (user, 2026-10-28)
            p.setBrush(QColor(0, 0, 0, std::clamp(_backing, 0, 80) * 255 / 100));
            p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
        }
        const int rowH = RowHeight();
        const int pad = 6;
        const int columns = static_cast<int>(_data.headers.size());
        // Every HUD text is the same size (user, 2026-10-29): a list too wide for the HUD trims its widest columns (below) instead of shrinking the text.
        const QFont f = MakeFont();
        p.setFont(f);
        const QFontMetrics fm(f);
        if (AlertLine() && !_data.footer.isEmpty()) {   // the alert line at the bottom (drawn first so an empty list still shows it)
            p.setPen(HudTextColour());
            DrawHudText(p, QRect(pad, height() - rowH - 3, width() - 2 * pad, rowH), Qt::AlignLeft | Qt::AlignVCenter, fm.elidedText(_data.footer, Qt::ElideRight, width() - 2 * pad), _outline);
        }
        int y = 3;
        if (TitleRowShown()) {   // what the list is (DX spots, VFO Favorites...), like the title above a meter
            p.setPen(_hudMode ? HudAccentFor(this) : QColor("#e8f4ff"));
            p.setFont(TitleFont());
            DrawHudText(p, QRect(pad, y, width() - 2 * pad, TitleHeight()), Qt::AlignLeft | Qt::AlignVCenter, _title, _outline);
            p.setFont(f);
            p.setPen(HudTextColour());
            const auto rects = ActionRects();
            for (int i = 0; i < static_cast<int>(rects.size()); ++i) {
                const bool chosenTab = i < _tabCount && i + 1 == _query.spotRx;
                if (chosenTab) {   // the chosen tab: accent-coloured text with a bar under it (no fill, as for every HUD)
                    const QRect r = rects[static_cast<size_t>(i)];
                    p.fillRect(QRect(r.left() + 3, r.bottom() - 1, r.width() - 6, 2), HudAccentFor(this));
                    p.setPen(HudAccentFor(this));
                } else {
                    QColor colour = HudTextColour();
                    if (i < _tabCount) colour.setAlphaF(colour.alphaF() * 0.6f);
                    p.setPen(colour);
                }
                DrawHudText(p, rects[static_cast<size_t>(i)], Qt::AlignCenter, _actionLabels[i], _outline);
            }
            p.setPen(HudTextColour());
            y += TitleSpace();
        }
        if (columns == 0) {
            p.setPen(QColor("#e8f4ff"));
            DrawHudText(p, QRect(pad, y, width() - 2 * pad, rowH), Qt::AlignLeft | Qt::AlignVCenter, "(nothing yet)", _outline);
            return;
        }
        // Column widths: what the text needs, the last column taking whatever is left (and being cut with an ellipsis if it still does not fit).
        _widths.assign(static_cast<size_t>(columns), 0);
        for (int c = 0; c < columns; ++c) {
            int w = fm.horizontalAdvance(_data.headers[c]) + 14;
            for (const auto& row : _data.rows) {
                if (c < row.cells.size()) w = std::max(w, fm.horizontalAdvance(row.cells[c]));
            }
            _widths[static_cast<size_t>(c)] = w + 10;
            // DX spots: a wider gap between the call and the frequency that follows it (user, 2026-10-30); the trim below gives it back when the HUD is narrow.
            if (_kind == 8 && c + 1 < columns && c + 1 < static_cast<int>(_data.alignRight.size()) && _data.alignRight[static_cast<size_t>(c + 1)] && !_data.alignRight[static_cast<size_t>(c)])
                _widths[static_cast<size_t>(c)] += 24;
        }
        // Too wide for the HUD at the one text size: cut the widest columns back (their text gets an ellipsis) until everything fits, so no column runs off the edge.
        const int available = width() - 2 * pad - DeleteReserve();
        for (int guard = 0; guard < 400; ++guard) {
            int total = 0;
            size_t widest = 0;
            for (size_t c = 0; c < _widths.size(); ++c) {
                total += _widths[c];
                if (_widths[c] > _widths[widest]) widest = c;
            }
            if (total <= available || _widths[widest] <= 40) break;
            _widths[widest] = std::max(40, std::max(_widths[widest] - (total - available), _widths[widest] - 8));
        }
        int used = 0;
        for (int c = 0; c < columns - 1; ++c) used += _widths[static_cast<size_t>(c)];
        _widths[static_cast<size_t>(columns - 1)] = std::max(40, available - used);
        _deleteX = pad + used;   // the delete cross sits at the start of the last column (Notes), whose text then starts after it
        auto alignment = [&](int c) { return (c < static_cast<int>(_data.alignRight.size()) && _data.alignRight[static_cast<size_t>(c)] ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter; };
        // A right-aligned column keeps its padding on the right, so its text does not run into the next column's text.
        auto cellRect = [&](int x, int y, int c) {
            QRect r(x, y, _widths[static_cast<size_t>(c)], rowH);
            return (alignment(c) & Qt::AlignRight) ? r.adjusted(0, 0, -10, 0) : r;
        };
        _headerY = y;
        if (_showHeader) {
            p.setPen(_hudMode ? HudAccentFor(this) : AccentColor());
            int x = pad;
            for (int c = 0; c < columns; ++c) {
                QString text = _data.headers[c];
                if (c == _sortColumn) text += _sortDescending ? QString::fromUtf8(" \xE2\x96\xBC") : QString::fromUtf8(" \xE2\x96\xB2");
                DrawHudText(p, cellRect(x, y, c), alignment(c), fm.elidedText(text, Qt::ElideRight, cellRect(x, y, c).width()), _outline);
                x += _widths[static_cast<size_t>(c)];
            }
            y += rowH;
        }
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        for (const auto& row : _data.rows) {
            // The DX panel's worked-before colouring: a coloured row in an own window, but on a HUD no fill at all (the colour goes to the text instead).
            if (!row.tint.isEmpty() && !_hudMode) {
                QColor tint(row.tint);
                tint.setAlpha(60);
                p.setPen(Qt::NoPen);
                p.setBrush(tint);
                p.drawRoundedRect(QRectF(2, y, width() - 4, rowH), 3, 3);
            }
            const auto seen = _firstSeen.find(row.key);
            const bool fresh = seen != _firstSeen.end() && seen->second > 0 && now - seen->second <= kFreshMs;
            const QColor textColour("#e8f4ff");   // a HUD list uses the same text colour as every other HUD item (no worked-before tint, no accent)
            p.setPen(fresh && !_hudMode ? AccentColor() : FlashedText(textColour, now));
            int x = pad;
            for (int c = 0; c < columns && c < row.cells.size(); ++c) {
                QRect cell = cellRect(x, y, c);
                if (Editable() && c == columns - 1) cell.translate(DeleteReserve(), 0);
                DrawHudText(p, cell, alignment(c), fm.elidedText(row.cells[c], Qt::ElideRight, cell.width()), _outline);
                x += _widths[static_cast<size_t>(c)];
            }
            if (Editable() && !row.placeholder) {   // the delete cross
                p.setPen(HudTextColour());
                DrawHudText(p, DeleteRect(y, rowH), Qt::AlignCenter, QString::fromUtf8("\xC3\x97"), _outline);
            }
            y += rowH;
        }
        if (_data.rows.empty()) {
            p.setPen(QColor("#e8f4ff"));
            DrawHudText(p, QRect(pad, y, width() - 2 * pad, rowH), Qt::AlignLeft | Qt::AlignVCenter, "(nothing yet)", _outline);
        }
    }

private:
    static constexpr qint64 kFreshMs = 4000;
    static constexpr qint64 kFlashMs = 1500;

    // The lists that flash: Digital Decodes, DX spots and the FreeDV Reporter.
    bool Flashes() const { return _kind == 6 || _kind == 8 || _kind == 17; }
    // Their HUDs flash when something new arrives: the text goes to the accent colour and fades back to normal over kFlashMs (no fill, as for every HUD).
    QColor FlashedText(const QColor& base, qint64 now) const {
        if (!_hudMode || !Flashes() || _flashMs <= 0 || now - _flashMs >= kFlashMs) return base;
        const double k = 1.0 - static_cast<double>(now - _flashMs) / kFlashMs;
        const QColor accent = HudAccentFor(this);
        return QColor(static_cast<int>(base.red() + (accent.red() - base.red()) * k), static_cast<int>(base.green() + (accent.green() - base.green()) * k),
                      static_cast<int>(base.blue() + (accent.blue() - base.blue()) * k));
    }
    QColor HudTextColour() const { return _hudMode ? QColor("#e8f4ff") : AccentColor(); }

    QFont MakeFont() const {
        QFont f = _family.isEmpty() ? QFont("Segoe UI") : QFont(_family);
        f.setPointSizeF(9.0 * _scale);
        f.setBold(_bold);
        return f;
    }
    int RowHeight() const { return QFontMetrics(MakeFont()).height() + 3; }
    bool AlertLine() const { return _kind == 8 || _kind == 14 || _kind == 17 || _kind >= 22; }   // DX spots and Shortwave stations end with a line for alerts and reminders (the FreeDV Reporter list, for its connection note)
    QFont TitleFont() const {
        QFont f = MakeFont();
        f.setPointSizeF(9.0 * _titlePercent / 100.0);   // the shared title size, whatever the HUD's own Size is
        return f;
    }
    int TitleHeight() const { return QFontMetrics(TitleFont()).height() + 3; }
    int _titlePercent = 100;
    // The title row and what is under it. DX spots have a gap there, so the RX1 / RX2 tabs do not sit on the column headings (user, 2026-11-30).
    int TitleSpace() const { return TitleRowShown() ? TitleHeight() + (_kind == 8 ? RowHeight() / 2 : 0) : 0; }
    int Height() const { return RowHeight() * (_maxRows + (_showHeader ? 1 : 0) + (AlertLine() ? 1 : 0)) + TitleSpace() + 6; }   // DX spots reserve a last line for the needed-spot alert (and the Shortwave stations list, for its reminders)
    bool Editable() const { return _kind == 7; }   // VFO Favorites: "+ Add" on the title row and a right-click menu on the rows
    bool TitleRowShown() const { return !_title.isEmpty() || _kind == 6 || _kind == 7 || _kind == 8 || _kind >= 22; }   // decodes, favourites and DX spots carry action buttons on it
    int DeleteReserve() const { return Editable() ? 22 : 0; }   // room at the end of each row for the delete cross
    QRect DeleteRect(int y, int rowH) const { return QRect(_deleteX, y, DeleteReserve(), rowH); }
    int _deleteX = 0;   // left edge of the delete cross column, set while painting
    bool _usedRightClick = false;   // set when a row opened a menu of its own
    // DX spots: shows the other receiver's list. What is in it is not news, so nothing in it lights up as new.
    void SelectTab(int rx) {
        if (rx == _query.spotRx) return;
        _query.spotRx = rx;
        _query.scroll = 0;
        QSettings().setValue("hud/dxSpotsRx", rx);
        _firstSeen.clear();
        _primed = false;
        Refresh();
        update();
    }

    // The title-row buttons laid out in the order of _actionLabels: just after the title when they fit, else from the right edge.
    std::vector<QRect> ActionRects() const {
        std::vector<QRect> rects(static_cast<size_t>(_actionLabels.size()));
        const QFontMetrics fm(MakeFont());
        int total = 0;
        for (const QString& label : _actionLabels) total += fm.horizontalAdvance(label) + 14 + 4;
        const int afterTitle = 6 + QFontMetrics(TitleFont()).horizontalAdvance(_title) + 16;
        if (afterTitle + total - 4 <= width() - 6) {
            int left = afterTitle;
            for (int i = 0; i < _actionLabels.size(); ++i) {
                const int w = fm.horizontalAdvance(_actionLabels[i]) + 14;
                rects[static_cast<size_t>(i)] = QRect(left, 3, w, RowHeight());
                left += w + 4;
            }
            return rects;
        }
        int right = width() - 6;
        for (int i = _actionLabels.size() - 1; i >= 0; --i) {
            const int w = fm.horizontalAdvance(_actionLabels[i]) + 14;
            rects[static_cast<size_t>(i)] = QRect(right - w, 3, w, RowHeight());
            right -= w + 4;
        }
        return rects;
    }
    QRect HeaderRect() const { return QRect(0, 3 + TitleSpace(), width(), RowHeight()); }
    void ApplySize() {
        setFixedHeight(Height());   // constant: the HUD does not jump about as rows come and go
        updateGeometry();
    }
    int RowAt(const QPoint& pos) const {
        const int top = 3 + TitleSpace() + (_showHeader ? RowHeight() : 0);
        const int row = (pos.y() - top) / std::max(1, RowHeight());
        return (pos.y() >= top && row >= 0 && row < static_cast<int>(_data.rows.size())) ? row : -1;
    }
    int ColumnAt(int x) const {
        int left = 6;
        for (size_t c = 0; c < _widths.size(); ++c) {
            if (x < left + _widths[c]) return static_cast<int>(c);
            left += _widths[c];
        }
        return -1;
    }
    // Sorts the rows by the chosen heading (numbers by value, text alphabetically); no choice = the order the source gave (newest first).
    void ApplySort() {
        if (_sortColumn < 0 || _sortColumn >= _data.headers.size()) return;
        const size_t col = static_cast<size_t>(_sortColumn);
        std::stable_sort(_data.rows.begin(), _data.rows.end(), [&](const HudListRow& a, const HudListRow& b) {
            const double ka = col < a.sortKeys.size() ? a.sortKeys[col] : std::nan("");
            const double kb = col < b.sortKeys.size() ? b.sortKeys[col] : std::nan("");
            int cmp;
            if (!std::isnan(ka) && !std::isnan(kb)) cmp = ka < kb ? -1 : (ka > kb ? 1 : 0);
            else {
                const QString ta = col < static_cast<size_t>(a.cells.size()) ? a.cells[static_cast<int>(col)] : QString();
                const QString tb = col < static_cast<size_t>(b.cells.size()) ? b.cells[static_cast<int>(col)] : QString();
                cmp = QString::compare(ta, tb, Qt::CaseInsensitive);
            }
            return _sortDescending ? cmp > 0 : cmp < 0;
        });
        std::stable_partition(_data.rows.begin(), _data.rows.end(), [](const HudListRow& r) { return !r.placeholder; });   // the "new" row stays last
    }

    int _kind;
    int _wheelRemainder = 0;
    QString _title;
    int _maxRows;
    bool _showHeader;
    bool _clickToTune;
    std::function<const HudListHooks*()> _hooks;
    HudListQuery _query;
    HudListData _data;
    int _tabCount = 0;           // how many of _actionLabels, from the first, are tabs
    QStringList _actionLabels;   // the title-row buttons, from HudListHooks::actions
    std::vector<int> _widths;   // the column widths of the last paint, for finding the heading that was clicked
    int _headerY = 0;
    int _sortColumn = -1;
    bool _sortDescending = false;
    std::map<QString, qint64> _firstSeen;   // when each row was first listed (0 = it was already there at the start)
    bool _primed = false;
    bool _wasFresh = false;
    qint64 _flashMs = 0;   // when the last arrival was seen
    quint64 _arrivedSeen = 0;   // the panel's arrival count at this list's last read
    QString _family;
    bool _bold = true;
    double _scale = 1.0;
    int _backing = 35;
    bool _hudMode = false;   // shown on a HUD: no row fills
    bool _outline = false;
};

// The TX spectrum on a HUD (kind 10): not a copy but the real TX spectrum window content (spectrum, Display Grid and width text), taken into the HUD while it
// is on screen and handed back when the HUD hides or is rebuilt, so it behaves exactly like the original: same feed, backgrounds, bandwidth-edge drag and grid.
class HudSpectrumItem : public QWidget {
public:
    HudSpectrumItem(const QString& title, std::function<const HudSpectrumHooks*()> hooks, QWidget* parent) : QWidget(parent), _hooks(std::move(hooks)) {
        setAttribute(Qt::WA_TranslucentBackground);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);   // the width follows the HUD's own width
        _layout = new QVBoxLayout(this);
        _layout->setContentsMargins(0, 0, 0, 0);
        _layout->setSpacing(16);
        if (!title.isEmpty()) {
            _title = new HudTitle(title, this, true);
            _title->SetTextAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
            _layout->addWidget(_title);
        }
    }
    ~HudSpectrumItem() override { Release(); }

    void Acquire() {
        if (_host) return;
        const HudSpectrumHooks* hooks = _hooks ? _hooks() : nullptr;
        QWidget* host = hooks && hooks->acquire ? hooks->acquire(this) : nullptr;
        if (!host) {   // another HUD has it
            if (!_note) {
                _note = new QLabel("The TX spectrum is already shown in another HUD.", this);
                _note->setStyleSheet("color: #e8f4ff;");
                _layout->addWidget(_note);
            }
            return;
        }
        delete _note;
        _note = nullptr;
        _host = host;
        if (auto* spectrum = host->findChild<SpectrumWidget*>()) spectrum->SetTxMenuFromHost(true);   // right-click: this window's menu
        host->setStyleSheet("QCheckBox, QLabel { color: #e8f4ff; }");   // readable on the see-through HUD
        _layout->addWidget(host, 1);
        host->show();
        ApplyHud();
        FitHeight();
    }
    void Release() {
        if (!_host) return;
        if (auto* spectrum = _host->findChild<SpectrumWidget*>()) {
            spectrum->SetHudMode(false, 35);   // the original window gets all its fills back
            spectrum->SetTxMenuFromHost(false);
        }
        _host->setStyleSheet(QString());
        _host = nullptr;
        FitHeight();
        const HudSpectrumHooks* hooks = _hooks ? _hooks() : nullptr;
        if (hooks && hooks->release) hooks->release();
    }
    void Style(const QString& family, bool bold, double scale, bool outline, int heightPx, bool hudMode, int backingPercent) {
        _hudMode = hudMode;
        _backing = backingPercent;
        ApplyHud();
        if (_title) {
            QFont font = family.isEmpty() ? QFont("Segoe UI") : QFont(family);
            font.setPointSizeF(9.0 * scale);
            font.setBold(bold);
            _title->setFont(font);
            _title->SetOutline(outline);
        }
        _requestedHeight = heightPx;
        FitHeight();
    }
    [[nodiscard]] bool HasHost() const { return !_host.isNull(); }

private:
    // On a HUD the spectrum drops its custom fills (background gradient/picture/video, fill under the trace) and uses the group's Backing; in an own window it keeps them.
    void ApplyHud() {
        if (!_host) return;
        if (auto* spectrum = _host->findChild<SpectrumWidget*>()) spectrum->SetHudMode(_hudMode, _backing);
    }
    bool _hudMode = false;
    int _backing = 35;
    // The asked-for height, but never less than the spectrum and its Display Grid line need (a HUD dragged smaller would clip them).
    void FitHeight() {
        const int needed = _host ? _host->minimumSizeHint().height() : 0;
        setFixedHeight(std::max(_requestedHeight, needed) + (_title ? _title->sizeHint().height() + 2 : 0));
    }
    int _requestedHeight = 200;
    std::function<const HudSpectrumHooks*()> _hooks;
    QVBoxLayout* _layout = nullptr;
    HudTitle* _title = nullptr;
    QLabel* _note = nullptr;
    QPointer<QWidget> _host;   // guarded: the TX Meters window can go first when the program closes
};

// The antenna switch on a HUD (kind 12): the status line, the Auto (band-follow) button, one button per antenna port (the active one lit) and the WiFi line of the
// Antenna Switch window, reading and commanding the same controller through HudAntennaHooks. Right-click a port to rename it, as in the window.
class HudAntennaItem : public QWidget {
public:
    HudAntennaItem(const CustomMeterItem& item, std::function<const HudAntennaHooks*()> hooks, QWidget* parent)
        : QWidget(parent), _hooks(std::move(hooks)), _columns(std::max(1, item.columns)) {
        setAttribute(Qt::WA_TranslucentBackground);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);   // the width follows the HUD's own width
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(3);
        if (!item.title.isEmpty()) {
            _title = new HudTitle(item.title, this, true);
            _title->SetTextAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
            layout->addWidget(_title);
        }
        _status = new HudTitle("Not connected", this);
        layout->addWidget(_status);
        if (item.antAuto) {
            _auto = new HudButton("Auto (band-follow)", this);
            _auto->setCheckable(true);
            _auto->setFocusPolicy(Qt::NoFocus);
            _auto->setCursor(Qt::PointingHandCursor);
            _auto->setEnabled(false);
            _auto->installEventFilter(this);
            connect(_auto, &QPushButton::clicked, this, [this](bool checked) {
                if (const HudAntennaHooks* hooks = _hooks ? _hooks() : nullptr) {
                    if (hooks->setAuto) hooks->setAuto(checked);
                }
            });
            layout->addWidget(_auto);
        }
        _grid = new QGridLayout();
        _grid->setSpacing(3);
        layout->addLayout(_grid);
        if (item.antWifi) {
            _wifi = new HudTitle("WiFi: not reported", this);
            layout->addWidget(_wifi);
        }
    }

    void Style(const QString& family, bool bold, double scale, int backingPercent, bool outline, bool hud) {
        _hud = hud;
        _family = family;
        _bold = bold;
        _scale = scale;
        _backing = backingPercent;
        _outline = outline;
        ApplyStyle();
    }

    // From the group's 100 ms tick: re-reads the controller and repaints only what changed.
    void Refresh() {
        const HudAntennaHooks* hooks = _hooks ? _hooks() : nullptr;
        const HudAntennaState s = hooks && hooks->state ? hooks->state() : HudAntennaState{};
        if (_primed && s.connected == _last.connected && s.autoMode == _last.autoMode && s.locked == _last.locked && s.labels == _last.labels && s.active == _last.active && s.wifi == _last.wifi) return;
        const bool countChanged = s.labels.size() != static_cast<int>(_ports.size());
        _last = s;
        _primed = true;
        if (countChanged) RebuildPorts(s.labels.size());
        _status->setText(!s.connected ? "Not connected" : s.locked ? "Locked (transmitting)" : "Connected");
        if (_auto) {
            const QSignalBlocker blocker(_auto);
            _auto->setChecked(s.autoMode);
            _auto->setEnabled(s.connected && !s.locked);
        }
        for (int i = 0; i < static_cast<int>(_ports.size()); ++i) {
            HudButton* b = _ports[static_cast<size_t>(i)];
            const QSignalBlocker blocker(b);
            b->setText(s.labels[i]);
            b->setChecked(i < static_cast<int>(s.active.size()) && s.active[static_cast<size_t>(i)]);
            b->setEnabled(s.connected && !s.locked);
        }
        if (_wifi) _wifi->setText(s.wifi);
        ApplyStyle();   // new texts: the buttons are sized again
    }

protected:
    // Nothing done on a dimmed (not connected) control may reach anything else: it is swallowed here so it can neither start dragging the HUD nor fall through to the
    // spectrum underneath. A working button handles its own click. Ctrl + drag still moves the item.
    bool eventFilter(QObject* watched, QEvent* event) override {
        bool ctrl = false;
        switch (event->type()) {
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonRelease:
        case QEvent::MouseButtonDblClick:
        case QEvent::MouseMove:
            ctrl = static_cast<QMouseEvent*>(event)->modifiers() & Qt::ControlModifier;
            break;
        default:
            return QWidget::eventFilter(watched, event);
        }
        if (ctrl) return false;
        const auto* widget = qobject_cast<QWidget*>(watched);
        if (widget && !widget->isEnabled()) {
            event->accept();
            return true;
        }
        return false;
    }

private:
    void RebuildPorts(int count) {
        for (HudButton* b : _ports) {
            _grid->removeWidget(b);
            b->deleteLater();
        }
        _ports.clear();
        for (int i = 0; i < count; ++i) {
            auto* b = new HudButton(QString(), this);
            b->setCheckable(true);
            b->setFocusPolicy(Qt::NoFocus);
            b->setCursor(Qt::PointingHandCursor);
            b->setEnabled(false);
            b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            b->installEventFilter(this);
            connect(b, &QPushButton::clicked, this, [this, i] {
                if (const HudAntennaHooks* hooks = _hooks ? _hooks() : nullptr) {
                    if (hooks->select) hooks->select(i);
                }
            });
            b->setContextMenuPolicy(Qt::CustomContextMenu);
            connect(b, &QWidget::customContextMenuRequested, this, [this, i, b](const QPoint& pos) {
                QMenu menu(b);
                QAction* rename = menu.addAction("Rename...");
                if (menu.exec(b->mapToGlobal(pos)) != rename) return;
                QTimer::singleShot(0, this, [this, i] {   // after the menu is gone: the rename dialog is modal
                    if (const HudAntennaHooks* hooks = _hooks ? _hooks() : nullptr) {
                        if (hooks->rename) hooks->rename(i);
                    }
                });
            });
            _grid->addWidget(b, i / _columns, i % _columns);
            _ports.push_back(b);
        }
    }

    void ApplyStyle() {
        QFont font = _family.isEmpty() ? QFont("Segoe UI") : QFont(_family);
        font.setPointSizeF(9.0 * _scale);
        font.setBold(_bold);
        for (HudTitle* t : {_title, _status, _wifi}) {
            if (!t) continue;
            t->setFont(font);
            t->SetOutline(_outline);
        }
        std::vector<HudButton*> buttons = _ports;
        if (_auto) buttons.push_back(_auto);
        for (HudButton* b : buttons) {
            b->setFont(font);
            b->SetHudFont(font);
            b->SetFitText(true);   // long port names shrink to the HUD's width
            b->SetNoFill(_hud);   // on a HUD: outline only, no fills
            b->SetLook(_backing, _outline);
        }
    }

    std::function<const HudAntennaHooks*()> _hooks;
    int _columns;
    HudTitle* _title = nullptr;
    HudTitle* _status = nullptr;
    HudTitle* _wifi = nullptr;
    HudButton* _auto = nullptr;
    QGridLayout* _grid = nullptr;
    std::vector<HudButton*> _ports;
    HudAntennaState _last;
    bool _primed = false;
    bool _hud = false;
    QString _family;
    bool _bold = true;
    double _scale = 1.0;
    int _backing = 35;
    bool _outline = false;
};

// The Beacon Monitor on a HUD (kind 16): which NCDXF/IARU beacon is on air now on each of the five frequencies and which is next (worked out from the clock, as in the
// Beacon Monitor window), one button per frequency that tunes the chosen receiver there in CW, and a Listen button that is the window's "Listen automatically" tick.
// The receiver (RX1 or RX2) and the listening itself are the window's, through HudBeaconHooks.
class HudBeaconItem : public QWidget {
public:
    HudBeaconItem(const CustomMeterItem& item, std::function<const HudBeaconHooks*()> hooks, QWidget* parent) : QWidget(parent), _hooks(std::move(hooks)) {
        setAttribute(Qt::WA_TranslucentBackground);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);   // the width follows the HUD's own width
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(3);
        if (!item.title.isEmpty()) {
            _title = new HudTitle(item.title, this, true);
            _title->SetTextAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
            layout->addWidget(_title);
        }
        _clock = new HudTitle(QString(), this);
        _clock->SetTextAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
        layout->addWidget(_clock);
        _receiver = new HudButton("Receiver: RX1", this);
        _receiver->setFocusPolicy(Qt::NoFocus);
        _receiver->setCursor(Qt::PointingHandCursor);
        _receiver->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        connect(_receiver, &QPushButton::clicked, this, [this] {
            const HudBeaconHooks* hooks = _hooks ? _hooks() : nullptr;
            if (!hooks || !hooks->setReceiver || !hooks->state) return;
            hooks->setReceiver(hooks->state().receiver == "RX2" ? 1 : 2);
        });
        layout->addWidget(_receiver);
        for (int f = 0; f < 5; ++f) {
            auto* b = new HudButton(QString(), this);
            b->setFocusPolicy(Qt::NoFocus);
            b->setCursor(Qt::PointingHandCursor);
            b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            connect(b, &QPushButton::clicked, this, [this, f] {
                if (const HudBeaconHooks* hooks = _hooks ? _hooks() : nullptr) {
                    if (hooks->tune) hooks->tune(f);
                }
            });
            layout->addWidget(b);
            _rows[static_cast<size_t>(f)] = b;
        }
        _listen = new HudButton("Listen automatically", this);
        _listen->setCheckable(true);
        _listen->setFocusPolicy(Qt::NoFocus);
        _listen->setCursor(Qt::PointingHandCursor);
        _listen->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        connect(_listen, &QPushButton::clicked, this, [this](bool checked) {
            if (const HudBeaconHooks* hooks = _hooks ? _hooks() : nullptr) {
                if (hooks->setListening) hooks->setListening(checked);
            }
        });
        layout->addWidget(_listen);
        if (item.beaconMap) {
            _map = new BeaconMapWidget(this);
            _map->SetHudLook(true);
            _map->SetHome(HomeFromSettings());
            _map->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);   // the width follows the HUD's own width
            _map->setFixedHeight(std::max(60, item.heightPx));
            layout->addWidget(_map);
        }
        if (item.beaconLog) {
            for (int i = 0; i < std::clamp(item.maxRows, 1, 30); ++i) {
                auto* row = new HudTitle(QString(), this);
                layout->addWidget(row);
                _logRows.push_back(row);
            }
        }
    }

    void Style(const QString& family, bool bold, double scale, int backingPercent, bool outline, bool hud, int mapHeightPx) {
        _hud = hud;
        _family = family;
        _bold = bold;
        _scale = scale;
        _backing = backingPercent;
        _outline = outline;
        if (_map) _map->setFixedHeight(std::max(60, mapHeightPx));
        ApplyStyle();
    }

    // From the group's 100 ms tick; only what changed is set.
    void Refresh() {
        const double now = QDateTime::currentMSecsSinceEpoch() / 1000.0;
        const int slot = hl2::beacon::SlotAt(now);
        const int secondsLeft = static_cast<int>(std::ceil(hl2::beacon::kSlotSeconds - hl2::beacon::SecondsIntoSlot(now)));
        SetText(_clock, QString("%1 UTC   next change in %2 s").arg(QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(now * 1000.0), QTimeZone::UTC).toString("HH:mm:ss")).arg(secondsLeft));
        const HudBeaconHooks* hooks = _hooks ? _hooks() : nullptr;
        const HudBeaconState state = hooks && hooks->state ? hooks->state() : HudBeaconState{};
        const QString rx = state.receiver.isEmpty() ? QString("RX1") : state.receiver;
        bool changed = false;
        for (int f = 0; f < 5; ++f) {
            const auto& onAir = hl2::beacon::kBeacons[static_cast<size_t>(hl2::beacon::BeaconOnAir(f, slot))];
            const auto& next = hl2::beacon::kBeacons[static_cast<size_t>(hl2::beacon::BeaconOnAir(f, (slot + 1) % hl2::beacon::kSlotsPerCycle))];
            const QString text = QString("%1  %2  %3   >  %4")
                                     .arg(hl2::beacon::kFrequenciesHz[static_cast<size_t>(f)] / 1e6, 0, 'f', 3)
                                     .arg(QString::fromUtf8(onAir.call.data(), static_cast<int>(onAir.call.size())), QString::fromUtf8(onAir.place.data(), static_cast<int>(onAir.place.size())),
                                          QString::fromUtf8(next.call.data(), static_cast<int>(next.call.size())));
            HudButton* b = _rows[static_cast<size_t>(f)];
            if (b->text() != text) {
                b->setText(text);
                changed = true;
            }
            const QString& heard = state.lastHeard[static_cast<size_t>(f)];
            const QString tip = QString("Tunes %1 to %2 MHz in CW (it stays there; the beacon changes every 10 seconds). On air now, then the next one after the arrow.%3")
                                    .arg(rx).arg(hl2::beacon::kFrequenciesHz[static_cast<size_t>(f)] / 1e6, 0, 'f', 3).arg(heard.isEmpty() ? QString() : "\nLast heard here: " + heard);
        }
        const QString receiverText = QString("Receiver: %1").arg(rx);
        if (_receiver->text() != receiverText) {
            _receiver->setText(receiverText);
            changed = true;
        }
        const QString listenText = QString("Listen automatically (%1)").arg(rx);
        if (_listen->text() != listenText) {
            _listen->setText(listenText);
            changed = true;
        }
        if (_listen->isChecked() != state.listening) {
            const QSignalBlocker blocker(_listen);
            _listen->setChecked(state.listening);
        }
        if (changed) ApplyStyle();   // new texts: the buttons are sized again
        if (_map || !_logRows.empty()) FollowResults(hooks);
    }

private:
    static std::optional<std::pair<double, double>> HomeFromSettings() {
        QSettings settings;
        if (settings.contains("stats/homeLat") && settings.contains("stats/homeLon")) return std::make_pair(settings.value("stats/homeLat").toDouble(), settings.value("stats/homeLon").toDouble());
        return std::nullopt;
    }

    // The map and the log follow the Beacon Monitor window's listener: connected once to the window (made when first asked), given what it already has, and then
    // told of each new result.
    void FollowResults(const HudBeaconHooks* hooks) {
        BeaconWindow* window = hooks && hooks->window ? hooks->window() : nullptr;
        if (window && window != _window) {
            _window = window;
            connect(window, &BeaconWindow::ResultAdded, this, [this](const hl2::beacon::BeaconResult& result) {
                if (_map) _map->NoteResult(result);
                _logDirty = true;
            });
            if (_map) {
                const auto& results = window->Results();   // newest first: walked oldest first here, so the newest wins on the map
                for (auto it = results.rbegin(); it != results.rend(); ++it) _map->NoteResult(*it);
            }
            _logDirty = true;
        }
        if (_map && ++_homeTick % 50 == 1) _map->SetHome(HomeFromSettings());   // about every 5 s: a home position set after this item was built
        if (!_window || !_logDirty) return;
        _logDirty = false;
        const auto& results = _window->Results();
        for (size_t i = 0; i < _logRows.size(); ++i) {
            QString text;
            if (i < results.size()) {
                const auto& r = results[i];
                const auto& b = hl2::beacon::kBeacons[static_cast<size_t>(r.beaconIndex)];
                text = QString("%1  %2  %3 %4  +%5 dB  %6")
                           .arg(QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(r.timeUnix * 1000.0), QTimeZone::UTC).toString("HH:mm:ss"))
                           .arg(hl2::beacon::kFrequenciesHz[static_cast<size_t>(r.frequencyIndex)] / 1e6, 0, 'f', 3)
                           .arg(QString::fromUtf8(b.call.data(), static_cast<int>(b.call.size())), QString::fromUtf8(b.place.data(), static_cast<int>(b.place.size())))
                           .arg(std::llround(r.riseDb))
                           .arg(r.heard ? QString("Heard") : QString("-"));
            } else if (i == 0) {
                text = "No results yet: press Listen automatically";
            }
            SetText(_logRows[i], text);
        }
    }

    static void SetText(HudTitle* label, const QString& text) {
        if (label->text() != text) label->setText(text);
    }

    void ApplyStyle() {
        QFont font = _family.isEmpty() ? QFont("Segoe UI") : QFont(_family);
        font.setPointSizeF(9.0 * _scale);
        font.setBold(_bold);
        for (HudTitle* t : {_title, _clock}) {
            if (!t) continue;
            t->setFont(font);
            t->SetOutline(_outline);
        }
        for (HudTitle* t : _logRows) {
            t->setFont(font);
            t->SetOutline(_outline);
        }
        std::vector<HudButton*> buttons(_rows.begin(), _rows.end());
        buttons.push_back(_listen);
        buttons.push_back(_receiver);
        for (HudButton* b : buttons) {
            b->setFont(font);
            b->SetHudFont(font);
            b->SetFitText(true);   // long call + place lines shrink to the HUD's width
            b->SetNoFill(_hud);    // on a HUD: outline only, no fills
            b->SetLook(_backing, _outline);
        }
    }

    std::function<const HudBeaconHooks*()> _hooks;
    HudTitle* _title = nullptr;
    HudTitle* _clock = nullptr;
    std::array<HudButton*, 5> _rows{};
    HudButton* _receiver = nullptr;
    HudButton* _listen = nullptr;
    BeaconMapWidget* _map = nullptr;
    std::vector<HudTitle*> _logRows;
    QPointer<BeaconWindow> _window;
    bool _logDirty = false;
    int _homeTick = 0;
    QString _family;
    bool _bold = true;
    double _scale = 1.0;
    int _backing = 35;
    bool _outline = false;
    bool _hud = true;
};

// The picture of the QSL Cards HUD item: the card fitted into the item's rectangle (on a HUD with nothing behind it, so only the card shows), or a message.
class HudQslPicture : public QWidget {
public:
    explicit HudQslPicture(QWidget* parent) : QWidget(parent) {
        setAttribute(Qt::WA_TranslucentBackground);
        setCursor(Qt::PointingHandCursor);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);   // the width follows the HUD's own width
    }
    void SetCard(const QImage& image, const QString& message) {
        _image = image;
        _message = message;
        _cache = QImage();
        FitHeight();
        update();
    }
    /// The most room the picture may take. With HugPicture it takes only what the card needs, so a name under it sits right below it.
    void SetMaxHeight(int heightPx) {
        _maxHeight = heightPx;
        FitHeight();
    }
    void SetHugPicture(bool on) {
        _hug = on;
        FitHeight();
    }
    void SetHud(bool hud) {
        if (_hud == hud) return;
        _hud = hud;
        update();
    }
    std::function<void()> onClick;

protected:
    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        FitHeight();
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        if (!_hud) p.fillRect(rect(), Qt::black);   // in a plain window the card sits on black, as in the QSL Cards window; on a HUD nothing is filled
        if (_image.isNull()) {
            const QRect box = rect().adjusted(6, 6, -6, -6);
            p.setPen(QColor(0, 0, 0, 200));
            p.drawText(box.translated(1, 1), Qt::AlignCenter | Qt::TextWordWrap, _message);
            p.setPen(QColor(235, 238, 245));
            p.drawText(box, Qt::AlignCenter | Qt::TextWordWrap, _message);
            return;
        }
        const qreal ratio = devicePixelRatioF();
        if (_cache.isNull() || _cacheSize != size()) {   // scaled once for this size, not on every paint
            _cache = _image.scaled(QSizeF(size() * ratio).toSize(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
            _cache.setDevicePixelRatio(ratio);
            _cacheSize = size();
        }
        const QSizeF shown = QSizeF(_cache.size()) / ratio;
        p.drawImage(QPointF((width() - shown.width()) / 2.0, (height() - shown.height()) / 2.0), _cache);
    }
    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton && onClick) onClick();
    }

private:
    void FitHeight() {
        if (_maxHeight <= 0) return;
        int wanted = _maxHeight;
        if (_hug && !_image.isNull() && width() > 0 && _image.width() > 0)
            wanted = std::min(_maxHeight, std::max(20, static_cast<int>(std::lround(static_cast<double>(width()) * _image.height() / _image.width()))));
        if (height() != wanted || minimumHeight() != wanted) setFixedHeight(wanted);
    }
    QImage _image;
    QImage _cache;
    QSize _cacheSize;
    QString _message;
    bool _hud = true;
    bool _hug = false;
    int _maxHeight = 0;
};

// The QSL Cards slide show on a HUD (kind 19): the pictures in the folder chosen in View > QSL Cards (its folder, subfolders and order are used), changing by themselves
// every few seconds (the item's setting), the card's name under the picture if wanted, and a click on the picture moves on to the next card. The folder is read here, so
// no hooks are needed; it is looked at again about every half minute, so cards added later appear.
class HudQslItem : public QWidget {
public:
    HudQslItem(const CustomMeterItem& item, QWidget* parent) : QWidget(parent), _seconds(std::clamp(item.qslSeconds, 2, 120)) {
        setAttribute(Qt::WA_TranslucentBackground);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);   // the width follows the HUD's own width
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(1);
        if (!item.title.isEmpty()) {
            _title = new HudTitle(item.title, this, true);
            _title->SetTextAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
            layout->addWidget(_title);
        }
        _picture = new HudQslPicture(this);
        _picture->SetHugPicture(true);   // no empty band between the card and its name
        _picture->SetMaxHeight(std::max(60, item.heightPx));
        _picture->onClick = [this] { Advance(1); };
        layout->addWidget(_picture);
        if (item.showHeader) {
            _name = new HudTitle(QString(), this);
            _name->SetTextAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
            layout->addWidget(_name);
        }
        Reload(true);
    }

    void Style(const QString& family, bool bold, double scale, bool outline, bool hud, int heightPx) {
        _picture->SetHud(hud);
        _picture->SetMaxHeight(std::max(60, heightPx));
        QFont font = family.isEmpty() ? QFont("Segoe UI") : QFont(family);
        font.setPointSizeF(9.0 * scale);
        font.setBold(bold);
        _picture->setFont(font);
        for (HudTitle* t : {_title, _name}) {
            if (!t) continue;
            t->setFont(font);
            t->SetOutline(outline);
        }
    }

    // From the group's 100 ms tick.
    void Refresh() {
        if (++_tick % 300 == 0) Reload(false);   // about every 30 s
        if (_files.isEmpty()) return;
        if (++_held >= _seconds * 10) Advance(1);
    }

private:
    void Reload(bool first) {
        const QSettings settings;
        const QString folder = settings.value("qslViewer/folder").toString();
        const QStringList fresh = qsl::ListCards(folder, settings.value("qslViewer/subfolders", true).toBool(), settings.value("qslViewer/order", 0).toInt());
        if (!first && folder == _folder && QSet<QString>(fresh.begin(), fresh.end()) == QSet<QString>(_files.begin(), _files.end())) return;   // nothing new: the order and the card on show stay
        const QString current = (_index >= 0 && _index < _files.size()) ? _files[_index] : QString();
        _folder = folder;
        _files = fresh;
        const int where = current.isEmpty() ? -1 : static_cast<int>(_files.indexOf(current));
        _index = where >= 0 ? where : 0;
        Show();
    }

    void Advance(int delta) {
        if (_files.isEmpty()) return;
        const int n = static_cast<int>(_files.size());
        _index = ((_index + delta) % n + n) % n;
        Show();
    }

    void Show() {
        _held = 0;
        if (_files.isEmpty()) {
            _picture->SetCard(QImage(), _folder.isEmpty() ? "Choose the folder of your QSL card pictures in View > Logs and Reminders > QSL Cards" : "No pictures in the QSL card folder");
            if (_name) _name->setText(QString());
            return;
        }
        const QString path = _files[_index];
        const QImage image = qsl::LoadCard(path);
        _picture->SetCard(image, image.isNull() ? "This picture could not be read:\n" + QFileInfo(path).fileName() : QString());
        if (_name) _name->setText(QFileInfo(path).completeBaseName());
    }

    int _seconds;
    HudTitle* _title = nullptr;
    HudTitle* _name = nullptr;
    HudQslPicture* _picture = nullptr;
    QString _folder;
    QStringList _files;
    int _index = 0;
    int _held = 0;
    int _tick = 0;
};

// The SSTV picture on a HUD (kind 20): the picture that is arriving (it builds up line by line) or the last one that finished, from the SSTV receiver of the
// SSTV tab (Settings > Digital Services). It shows what that receiver has, so SSTV receive has to be ticked there; with it off the item says so. The mode and
// progress can be shown under the picture. The picture is fitted into the item's rectangle (nothing is filled behind it on a HUD), and a click does nothing, so a
// click never reaches the spectrum by mistake and never changes the radio.
class HudSstvItem : public QWidget {
public:
    HudSstvItem(const CustomMeterItem& item, QWidget* parent) : QWidget(parent) {
        setAttribute(Qt::WA_TranslucentBackground);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);   // the width follows the HUD's own width
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(3);
        if (!item.title.isEmpty()) {
            _title = new HudTitle(item.title, this, true);
            _title->SetTextAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
            layout->addWidget(_title);
        }
        _picture = new HudQslPicture(this);
        _picture->setFixedHeight(std::max(60, item.heightPx));
        _picture->setCursor(Qt::ArrowCursor);
        layout->addWidget(_picture);
        if (item.showHeader) {
            _status = new HudTitle(QString(), this);
            _status->SetTextAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
            layout->addWidget(_status);
        }
        Update(true);
    }

    void Style(const QString& family, bool bold, double scale, bool outline, bool hud, int heightPx) {
        _picture->SetHud(hud);
        _picture->setFixedHeight(std::max(60, heightPx));
        QFont font = family.isEmpty() ? QFont("Segoe UI") : QFont(family);
        font.setPointSizeF(9.0 * scale);
        font.setBold(bold);
        _picture->setFont(font);
        for (HudTitle* t : {_title, _status}) {
            if (!t) continue;
            t->setFont(font);
            t->SetOutline(outline);
        }
    }

    // From the group's 100 ms tick: looked at about three times a second.
    void Refresh() {
        if (++_tick % 3 == 0) Update(false);
    }

private:
    void Update(bool force) {
        const auto& bridge = hl2::gui::SstvHudBridge::Instance();
        if (!bridge.snapshot) {
            _picture->SetCard(QImage(), "SSTV is not available");
            return;
        }
        const auto s = bridge.snapshot();
        const bool on = bridge.enabled ? bridge.enabled() : s.haveImage;
        // What the decoder hears while it waits (is audio arriving, how loud, which tone, is a header starting).
        QString hearing;
        long long diagKey = 0;
        if (on && !s.receiving && bridge.diagnostics) {
            const auto d = bridge.diagnostics();
            if (d.chunks == 0) {
                hearing = "No audio is reaching the decoder yet";
            } else {
                hearing = QString("Hearing %1 dB, tone %2 Hz, header %3%").arg(qRound(d.levelDb)).arg(qRound(d.toneHz / 10.0f) * 10).arg(d.leaderMs * 100 / 300);
                if (d.rejectedHeaders > 0)
                    hearing += d.lastRejectedCode == -2 ? QString(", %1 refused (bad check bit)").arg(d.rejectedHeaders)
                                                         : QString(", %1 refused (unknown mode code %2)").arg(d.rejectedHeaders).arg(d.lastRejectedCode);
            }
            diagKey = static_cast<long long>(qHash(hearing) & 0x7FFFFFFFu) + 1;
        }
        const long long key = s.linesDone + 1000LL * s.picturesStarted + (s.receiving ? 1000000000LL : 0LL) + (on ? 10000000000LL : 0LL);
        if (!force && key == _key && diagKey == _diagKey) return;
        _key = key;
        _diagKey = diagKey;
        const QString name = s.haveImage ? QString::fromLatin1(hl2::textmodes::SstvModeName(s.mode)) : QString();
        if (s.haveImage && !s.rgb.empty() && s.width > 0 && s.height > 0) {
            const QImage view(s.rgb.data(), s.width, s.height, s.width * 3, QImage::Format_RGB888);
            _picture->SetCard(view.copy(), QString());
        } else {
            _picture->SetCard(QImage(), on ? QString("Listening for an SSTV picture...") + (hearing.isEmpty() ? QString() : "\n" + hearing)
                                           : QString("SSTV receive is off\nTick Receive SSTV in Settings > Digital Services > SSTV"));
        }
        if (_status) {
            if (s.receiving) _status->setText(QString("Receiving %1: line %2 of %3").arg(name).arg(s.linesDone).arg(s.height));
            else if (s.haveImage) _status->setText(hearing.isEmpty() ? QString("%1, last picture").arg(name) : QString("%1, last picture. %2").arg(name, hearing));
            else _status->setText(on ? QString("Listening") : QString("Off"));
        }
    }

    HudTitle* _title = nullptr;
    HudTitle* _status = nullptr;
    HudQslPicture* _picture = nullptr;
    long long _key = -1;
    long long _diagKey = 0;
    int _tick = 0;
};

// The PureSignal badge of a HUD (2026-11-08, user request): the same small pill as on the TX meters (ps_badge.hpp) - off / ready / learning / corrected /
// adjusting / over-drive / paused - reading the state MainWindow::PureSignalTick shares. See-through like the other HUD items; the optional title sits above it.
class HudPsItem : public QWidget {
public:
    HudPsItem(const CustomMeterItem& item, QWidget* parent) : QWidget(parent) {
        setAttribute(Qt::WA_TranslucentBackground);
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(2);
        if (!item.title.isEmpty()) {
            auto* title = new QLabel(item.title, this);
            title->setAttribute(Qt::WA_TranslucentBackground);
            layout->addWidget(title);
        }
        _badge = new PsBadge(this);
        layout->addWidget(_badge);
        auto* timer = new QTimer(this);
        timer->setInterval(200);
        QObject::connect(timer, &QTimer::timeout, this, [this] { _badge->SetState(SharedPsIndicator()); });
        timer->start();
        _badge->SetState(SharedPsIndicator());
    }

private:
    PsBadge* _badge = nullptr;
};

// The Voice Keyer on a HUD (kind 18): one button per recorded clip. A press TRANSMITS the clip, so by default the clip buttons only work after the Arm button has been
// pressed: Arm stays on for a few seconds (the item's setting), is used up by one clip (or runs out), and is never remembered. Stopping a clip that is playing needs no
// arming: its button reads Stop. The play itself is the Voice Keyer window's Play button through HudVoiceKeyerHooks, so every one of its interlocks (radio connected,
// FreeDV off, not already transmitting...) still applies.
class HudVoiceKeyerItem : public QWidget {
public:
    HudVoiceKeyerItem(const CustomMeterItem& item, std::function<const HudVoiceKeyerHooks*()> hooks, QWidget* parent)
        : QWidget(parent), _hooks(std::move(hooks)), _columns(std::max(1, item.columns)), _requireArm(item.vkRequireArm), _armSecs(std::clamp(item.vkArmSecs, 3, 60)) {
        setAttribute(Qt::WA_TranslucentBackground);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);   // the width follows the HUD's own width
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(3);
        if (!item.title.isEmpty()) {
            _title = new HudTitle(item.title, this, true);
            _title->SetTextAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
            layout->addWidget(_title);
        }
        if (_requireArm) {
            _arm = new HudButton("Arm to transmit", this);
            _arm->setCheckable(true);
            _arm->setFocusPolicy(Qt::NoFocus);
            _arm->setCursor(Qt::PointingHandCursor);
            _arm->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            connect(_arm, &QPushButton::clicked, this, [this] { ToggleArm(); });
            layout->addWidget(_arm);
        }
        _grid = new QGridLayout();
        _grid->setSpacing(3);
        layout->addLayout(_grid);
        _status = new HudTitle(QString(), this);
        _status->SetTextAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
        layout->addWidget(_status);
    }

    void Style(const QString& family, bool bold, double scale, int backingPercent, bool outline, bool hud) {
        _hud = hud;
        _family = family;
        _bold = bold;
        _scale = scale;
        _backing = backingPercent;
        _outline = outline;
        ApplyStyle();
    }

    // From the group's 100 ms tick; only what changed is set.
    void Refresh() {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (_armed && now >= _armedUntilMs) _armed = false;   // ran out
        const HudVoiceKeyerHooks* hooks = _hooks ? _hooks() : nullptr;
        const HudVoiceKeyerState state = hooks && hooks->state ? hooks->state() : HudVoiceKeyerState{};
        if (state.playingSlot >= 0 || !state.connected) _armed = false;   // sending, or no radio: arming is used up
        bool changed = false;
        if (state.clipSlots != _slots || state.names != _names) {
            Rebuild(state);
            changed = true;
        }
        for (size_t i = 0; i < _buttons.size(); ++i) {
            const bool playing = state.playingSlot == _slots[i];
            const QString text = playing ? QString("Stop: %1").arg(_names[static_cast<int>(i)]) : _names[static_cast<int>(i)];
            if (_buttons[i]->text() != text) {
                _buttons[i]->setText(text);
                changed = true;
            }
            if (_buttons[i]->isChecked() != playing) {
                const QSignalBlocker blocker(_buttons[i]);
                _buttons[i]->setChecked(playing);
            }
        }
        if (_arm) {
            const QString text = _armed ? QString("ARMED - press a clip (%1 s)").arg(static_cast<int>(std::ceil((_armedUntilMs - now) / 1000.0))) : QString("Arm to transmit");
            if (_arm->text() != text) {
                _arm->setText(text);
                changed = true;
            }
            if (_arm->isChecked() != _armed) {
                const QSignalBlocker blocker(_arm);
                _arm->setChecked(_armed);
            }
        }
        QString status;
        if (!state.connected) status = "Not connected";
        else if (state.playingSlot >= 0) status = "TRANSMITTING";
        else if (_buttons.empty()) status = "No clips recorded: record them in the Voice Keyer window";
        else if (_requireArm && !_armed) status = "Press Arm, then a clip";
        if (_status->text() != status) _status->setText(status);
        if (changed) ApplyStyle();   // new texts: the buttons are sized again
    }

private:
    void ToggleArm() {
        const HudVoiceKeyerHooks* hooks = _hooks ? _hooks() : nullptr;
        const HudVoiceKeyerState state = hooks && hooks->state ? hooks->state() : HudVoiceKeyerState{};
        if (_armed || !state.connected || state.playingSlot >= 0) {   // a second press disarms; nothing to arm when there is no radio or a clip is already going out
            _armed = false;
        } else {
            _armed = true;
            _armedUntilMs = QDateTime::currentMSecsSinceEpoch() + static_cast<qint64>(_armSecs) * 1000;
        }
        Refresh();
    }

    void ClipClicked(int slot) {
        const HudVoiceKeyerHooks* hooks = _hooks ? _hooks() : nullptr;
        if (!hooks) return;
        const HudVoiceKeyerState state = hooks->state ? hooks->state() : HudVoiceKeyerState{};
        if (state.playingSlot >= 0) {   // something is going out: its own button stops it (never needs arming), the others do nothing
            if (state.playingSlot == slot && hooks->stop) hooks->stop();
            return;
        }
        if (_requireArm && !_armed) return;   // the safeguard: not armed, nothing is sent
        _armed = false;   // one clip per arming
        if (hooks->play) hooks->play(slot);
        Refresh();
    }

    void Rebuild(const HudVoiceKeyerState& state) {
        for (HudButton* b : _buttons) {
            _grid->removeWidget(b);
            b->deleteLater();
        }
        _buttons.clear();
        _slots = state.clipSlots;
        _names = state.names;
        for (size_t i = 0; i < _slots.size(); ++i) {
            auto* b = new HudButton(QString(), this);
            b->setCheckable(true);
            b->setFocusPolicy(Qt::NoFocus);
            b->setCursor(Qt::PointingHandCursor);
            b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            const int slot = _slots[i];
            connect(b, &QPushButton::clicked, this, [this, slot] { ClipClicked(slot); });
            _grid->addWidget(b, static_cast<int>(i) / _columns, static_cast<int>(i) % _columns);
            b->show();
            _buttons.push_back(b);
        }
    }

    void ApplyStyle() {
        QFont font = _family.isEmpty() ? QFont("Segoe UI") : QFont(_family);
        font.setPointSizeF(9.0 * _scale);
        font.setBold(_bold);
        for (HudTitle* t : {_title, _status}) {
            if (!t) continue;
            t->setFont(font);
            t->SetOutline(_outline);
        }
        std::vector<HudButton*> buttons = _buttons;
        if (_arm) buttons.push_back(_arm);
        for (HudButton* b : buttons) {
            b->setFont(font);
            b->SetHudFont(font);
            b->SetFitText(true);   // long clip names shrink to the button
            b->SetNoFill(_hud);    // on a HUD: outline only, no fills
            b->SetLook(_backing, _outline);
        }
    }

    std::function<const HudVoiceKeyerHooks*()> _hooks;
    int _columns;
    bool _requireArm;
    int _armSecs;
    HudTitle* _title = nullptr;
    HudTitle* _status = nullptr;
    HudButton* _arm = nullptr;
    QGridLayout* _grid = nullptr;
    std::vector<HudButton*> _buttons;
    std::vector<int> _slots;
    QStringList _names;
    bool _armed = false;
    qint64 _armedUntilMs = 0;
    QString _family;
    bool _bold = true;
    double _scale = 1.0;
    int _backing = 35;
    bool _outline = false;
    bool _hud = true;
};

// The map of a HUD's live map item: the Coverage map, except that a Ctrl + drag is left to the HUD window (it moves the item, as on every other HUD item).
class HudMapView : public CoverageMapWidget {
public:
    using CoverageMapWidget::CoverageMapWidget;

protected:
    void mousePressEvent(QMouseEvent* event) override {
        if (event->modifiers() & Qt::ControlModifier) {
            event->ignore();
            return;
        }
        CoverageMapWidget::mousePressEvent(event);
    }
};

// The globe of a HUD's live map item (map type 3): the Maps window's 3D globe, with a Ctrl + drag left to the HUD window as for HudMapView.
class HudGlobeView : public Globe3DWidget {
public:
    using Globe3DWidget::Globe3DWidget;

protected:
    void mousePressEvent(QMouseEvent* event) override {
        if (event->modifiers() & Qt::ControlModifier) {
            event->ignore();
            return;
        }
        Globe3DWidget::mousePressEvent(event);
    }
};

// The live map on a HUD (kind 15): a world map as one HUD item - the Coverage map (terrain, your home, the grey line, the live DX spots with their pulse and tracking
// lines), the web Live Map or Propagation Map of the Maps window, or the 3D globe. A row of buttons on the item switches between them (the choice is saved with the
// layout, see the typeChosen callback). Drag pans, the wheel zooms, a click on a spot tunes RX1 on the Coverage map and the globe. The spots come from the DX cluster the
// logbook window connects; the map shows none until then (the item asks for the cluster on every refresh).
class HudMapItem : public QWidget {
public:
    HudMapItem(const CustomMeterItem& item, std::function<const HudMapHooks*()> hooks, std::function<void(int)> typeChosen, QWidget* parent)
        : QWidget(parent), _hooks(std::move(hooks)), _typeChosen(std::move(typeChosen)), _height(item.heightPx), _globeSpin(item.globeSpin) {
        setAttribute(Qt::WA_TranslucentBackground);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);   // the width follows the HUD's own width
        _layout = new QVBoxLayout(this);
        _layout->setContentsMargins(0, 0, 0, 0);
        _layout->setSpacing(16);
        if (!item.title.isEmpty()) {
            _title = new HudTitle(item.title, this, true);
            _title->SetTextAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
            _layout->addWidget(_title);
        }
        if (item.mapChoice) {
            auto* row = new HudTabRow(this);   // centred above the map; the titles shrink together when the HUD is too narrow for them
            row->setAttribute(Qt::WA_TranslucentBackground);
            _tabRow = row;
            // One row of tabs. The Coverage map is the default view and has no tab of its own: none lit means the map, and a lit tab clicked again goes back to it.
            // Street / Satellite / Topo / Space are the web Live Map with that base map, so the Live Map needs no click of its own first.
            _baseMap = QSettings().value("liveMapHud/baseMap", "osm").toString();
            auto addTab = [this, row](const QString& text, int type, const QString& baseMap) {
                auto* button = new HudButton(text, row);
                button->setCheckable(true);
                button->SetNoFill(true);   // no custom fills on a HUD
                button->SetFitText(true);
                connect(button, &QPushButton::clicked, this, [this, type, baseMap] {
                    const bool lit = type == _type && (baseMap.isEmpty() || baseMap == _baseMap);
                    if (!baseMap.isEmpty() && !lit) {
                        _baseMap = baseMap;
                        QSettings().setValue("liveMapHud/baseMap", baseMap);   // read again when the HUD is rebuilt for the Live Map
#ifdef HL2_ENABLE_LIVE_MAP
                        if (_web && _type == 1) {   // already on the Live Map: only its base map changes, in place
                            _web->SetBaseMap(baseMap);
                            ShowChosen();
                            return;
                        }
#endif
                    }
                    // Not swapped in place: a 3D globe added to a HUD that is already on screen draws nothing (it does when the HUD is built with it), so the
                    // choice is saved and the HUD rebuilt, as after the edit dialog.
                    const int target = lit ? 0 : type;   // the lit one again: back to the map
                    if (target != _type && _typeChosen) _typeChosen(target);
                    ShowChosen();
                });
                const QString tip = baseMap == "osm"         ? QStringLiteral("Shows the live map as a street map.")
                                    : baseMap == "satellite" ? QStringLiteral("Shows the live map as satellite pictures.")
                                    : baseMap == "topo"      ? QStringLiteral("Shows the live map with hills and contours.")
                                    : baseMap == "space"     ? QStringLiteral("Shows the live map as the earth seen from space.")
                                    : type == 2              ? QStringLiteral("Shows the propagation map. Press again to go back to the map.")
                                                             : QStringLiteral("Shows the 3D globe. Press again to go back to the map.");
                button->setToolTip("<qt>" + tip + "</qt>");
                row->Add(button, [button](double points) { button->SetDrawPoints(points); });
                if (baseMap.isEmpty()) _buttons.push_back({button, type});
                else _styleButtons.push_back({button, baseMap});
            };
#ifdef HL2_ENABLE_LIVE_MAP
            addTab("Street", 1, "osm");
            addTab("Satellite", 1, "satellite");
            addTab("Topo", 1, "topo");
            addTab("Space", 1, "space");
            addTab("Prop", 2, QString());
#endif
            addTab("Globe", 3, QString());
            _fullButton = new HudButton("Full screen", row);   // the same map in a window over the whole screen; Esc or its Exit button closes it
            _fullButton->setToolTip("<qt>Shows this map over the whole screen. Press Esc or its Exit button to close it.</qt>");
            _fullButton->SetNoFill(true);
            _fullButton->SetFitText(true);
            connect(_fullButton, &QPushButton::clicked, this, [this] { OpenFullScreen(); });
            row->Add(_fullButton, [full = _fullButton](double points) { full->SetDrawPoints(points); });
            _layout->addWidget(row);
        }
        BuildView(item.mapType);
    }

    ~HudMapItem() override {
        if (_full) {   // a top-level window of its own: not left on screen without the item
            if (_full->isVisible()) SetHudsHiddenByUser(_hudsWereHidden);
            _full->removeEventFilter(this);
            delete _full;
        }
#ifdef HL2_ENABLE_LIVE_MAP
        delete _web;   // a window of its own, owned by the HUD window: it must not stay on screen without its item
#endif
    }

    void Style(const QString& family, bool bold, double scale, bool outline, int heightPx) {
        QFont font = family.isEmpty() ? QFont("Segoe UI") : QFont(family);
        font.setPointSizeF(9.0 * scale);
        font.setBold(bold);
        if (_title) {
            _title->setFont(font);
            _title->SetOutline(outline);
        }
        for (const auto& [button, type] : _buttons) {
            button->SetHudFont(font);
            button->SetLook(0, outline);
        }
        for (const auto& [button, value] : _styleButtons) {
            button->SetHudFont(font);
            button->SetLook(0, outline);
        }
        if (_fullButton) {
            _fullButton->SetHudFont(font);
            _fullButton->SetLook(0, outline);
        }
        if (_tabRow) _tabRow->SetTabFont(font);
        _height = heightPx;
        if (_view) _view->setFixedHeight(heightPx);
    }
    void Refresh() {
        if (++_homeTick % 50 == 1) {   // about every 5 s: a home position set or changed after this item was built (the lines start from it)
            QSettings settings;
            const QPointF home = settings.contains("stats/homeLat") && settings.contains("stats/homeLon")
                                     ? QPointF(settings.value("stats/homeLat").toDouble(), settings.value("stats/homeLon").toDouble())
                                     : QPointF(1000.0, 1000.0);
            if (home != _home) {
                _home = home;
                if (_map) _map->Refresh();
                if (_globe) _globe->Refresh();
            }
        }
        const HudMapHooks* hooks = _hooks ? _hooks() : nullptr;
        DxClusterPanel* panel = hooks && hooks->panel ? hooks->panel() : nullptr;
        if (panel && panel != _panel) {   // the logbook window made its cluster panel since this view was built: plot its spots
            _panel = panel;
            if (_map) _map->SetDxClusterPanel(panel);
            if (_globe) _globe->SetDxClusterPanel(panel);
#ifdef HL2_ENABLE_LIVE_MAP
            if (_web) _web->SetDxClusterPanel(panel);
#endif
            // The coverage map and globe show the spots of the log chosen in the DX panel (Ham or 11m CB), now and whenever it is switched.
            auto followLog = [this](const QString& logKey) {
                const std::string key = logKey.toStdString();
                if (_map) _map->SetLogKey(key);
                if (_globe) _globe->SetLogKey(key);
            };
            followLog(QString::fromStdString(panel->ActiveLog()));
            QObject::disconnect(_logConn);
            _logConn = connect(panel, &DxClusterPanel::ActiveLogChanged, this, followLog);
        }
    }

protected:
    // The full-screen window showing or hiding: the other HUDs are put away while it is up (they raise themselves about once a second while the program is active,
    // which made the globe come and go) and brought back as they were; its Exit button and Esc key follow it.
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched == _full) {
            if (event->type() == QEvent::Show) {
                _hudsWereHidden = HudsHiddenByUserFlag();
                SetHudsHiddenByUser(true);
                if (_fullEscape) _fullEscape->setEnabled(true);
                if (_fullExit) {
                    _fullExit->show();
                    _fullExit->raise();
                }
            } else if (event->type() == QEvent::Hide) {
                SetHudsHiddenByUser(_hudsWereHidden);
                if (_fullEscape) _fullEscape->setEnabled(false);
                if (_fullExit) _fullExit->hide();
            }
        }
        return QWidget::eventFilter(watched, event);
    }

private:
    // The same map as a window over the whole screen this HUD is on, built fresh rather than moved: a web view or a 3D globe re-parented into another window draws
    // nothing. It is built the first time and then only shown and hidden, so going in and out is quick; it is built again if the map type or base map has changed.
    // Esc, or the small Exit button above it, hides it; the HUD underneath is untouched. The tab again while it is open hides it too. Plain show(), not
    // showFullScreen(): a full-screen OpenGL window flickers on Windows.
    void OpenFullScreen() {
        if (_full && _full->isVisible()) {
            _full->hide();
            return;
        }
        const QString key = QString("%1/%2").arg(_type).arg(_baseMap);
        if (_full && _fullKey != key) {
            _full->deleteLater();
            _full = nullptr;
        }
        if (!_full) BuildFullScreen(key);
        if (!_full) return;
        QScreen* screen = window() && window()->screen() ? window()->screen() : QGuiApplication::primaryScreen();
        _full->setGeometry(screen->geometry());
        if (_fullExit) {
            _fullExit->adjustSize();
            _fullExit->move(screen->geometry().right() - _fullExit->width() - 12, screen->geometry().top() + 12);
        }
        if (auto* globe = qobject_cast<Globe3DWidget*>(_full.data())) globe->Refresh();   // home may have changed since it was built
        else if (auto* map = qobject_cast<CoverageMapWidget*>(_full.data())) map->Refresh();
        _full->show();
        _full->raise();
        _full->activateWindow();
    }

    void BuildFullScreen(const QString& key) {
        const HudMapHooks* hooks = _hooks ? _hooks() : nullptr;
        DxClusterPanel* panel = hooks && hooks->panel ? hooks->panel() : nullptr;
        auto tune = [this](double freqKhz, const QString& mode) {
            if (const HudMapHooks* h = _hooks ? _hooks() : nullptr) {
                if (h->tune) h->tune(freqKhz, mode);
            }
        };
        QWidget* big = nullptr;
#ifdef HL2_ENABLE_LIVE_MAP
        if (_type == 1 || _type == 2) {
            auto* web = new LiveMapWidget(nullptr, _type == 2 ? LiveMapWidget::Mode::Propagation : LiveMapWidget::Mode::SpotMap);
            if (_type == 1) web->SetBaseMap(_baseMap);
            if (panel) web->SetDxClusterPanel(panel);
            big = web;
        } else
#endif
        if (_type == 3) {
            auto* globe = new HudGlobeView(nullptr);
            globe->SetAutoRotateSpeed(static_cast<float>(_globeSpin) / 100.0f * 0.4f);
            if (panel) {
                globe->SetDxClusterPanel(panel);
                globe->SetLogKey(panel->ActiveLog());
            }
            connect(globe, &Globe3DWidget::SpotClicked, this, tune);
            big = globe;
        } else {
            auto* map = new HudMapView(nullptr);
            map->SetLiveOnly(true);
            map->SetShowGreyline(true);
            if (panel) {
                map->SetDxClusterPanel(panel);
                map->SetLogKey(panel->ActiveLog());
            }
            connect(map, &CoverageMapWidget::SpotClicked, this, tune);
            big = map;
        }
        big->setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
        _fullEscape = new QShortcut(QKeySequence(Qt::Key_Escape), big);
        _fullEscape->setContext(Qt::ApplicationShortcut);
        _fullEscape->setEnabled(false);   // only while the window is up: Esc means other things in the program
        connect(_fullEscape, &QShortcut::activated, big, &QWidget::hide);
        // Its own small window above the map: a button inside a web view's window would be hidden by the page.
        _fullExit = new QPushButton("Exit full screen", big);
        _fullExit->setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus);
        _fullExit->setAttribute(Qt::WA_ShowWithoutActivating);
        _fullExit->setCursor(Qt::PointingHandCursor);
        _fullExit->setStyleSheet("QPushButton { background: rgba(0,0,0,170); color: #e8f4ff; border: 1px solid rgba(255,255,255,120); border-radius: 4px; padding: 6px 14px; }"
                                 "QPushButton:hover { border-color: #ff8a3d; color: #ffb27a; }");
        connect(_fullExit, &QPushButton::clicked, big, &QWidget::hide);
        big->installEventFilter(this);
        _full = big;
        _fullKey = key;
    }

    void ShowChosen() {
        for (const auto& [button, type] : _buttons) button->setChecked(type == _type);
        for (const auto& [button, value] : _styleButtons) button->setChecked(_type == 1 && value == _baseMap);
    }
#ifdef HL2_ENABLE_LIVE_MAP
    // Keeps the web map's own window on this item's place: the same spot, the same size, and shown only while the item is.
    void SyncWeb() {
        if (!_web || !_view) return;
        const bool show = isVisible() && window()->isVisible() && _view->isVisible() && _web->PageStyled();
        if (!show) {
            if (_web->isVisible()) _web->hide();
            return;
        }
        const QRect place(_view->mapToGlobal(QPoint(0, 0)), _view->size());
        if (_web->geometry() != place) _web->setGeometry(place);
        if (!_web->isVisible()) _web->show();
    }
#endif
    // Takes the current view out; the next BuildView puts the chosen one in its place.
    void DropView() {
        if (_view) {
            _layout->removeWidget(_view);
            _view->hide();
            _view->deleteLater();
        }
        _view = nullptr;
        _map = nullptr;
        _globe = nullptr;
#ifdef HL2_ENABLE_LIVE_MAP
        if (_webTimer) _webTimer->stop();
        if (_web) {
            _web->hide();
            _web->deleteLater();
        }
        _web = nullptr;
#endif
        _panel = nullptr;   // the new view asks for the cluster panel again on the next refresh
    }
    // A HUD that has been hidden for five minutes gives back its web page or 3D globe (a web map is a whole Chromium process); a blank
    // of the same height stands in so the HUD does not change size, and the view is made again when the HUD is shown.
    void ReleaseView() {
        if (isVisible() || _placeholder || !_view || (_type != 1 && _type != 2 && _type != 3)) return;
        _releasedType = _type;
        DropView();
        _view = new QWidget(this);
        _view->setAttribute(Qt::WA_TranslucentBackground);
        _view->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        _view->setFixedHeight(_height);
        _layout->addWidget(_view);
        _view->show();
        _placeholder = true;
    }

protected:
    void hideEvent(QHideEvent* event) override {
        QWidget::hideEvent(event);
        if (_placeholder || !_view || (_type != 1 && _type != 2 && _type != 3)) return;
        if (!_releaseTimer) {
            _releaseTimer = new QTimer(this);
            _releaseTimer->setSingleShot(true);
            connect(_releaseTimer, &QTimer::timeout, this, [this] { ReleaseView(); });
        }
        _releaseTimer->start(5 * 60 * 1000);
    }
    void showEvent(QShowEvent* event) override {
        QWidget::showEvent(event);
        if (_releaseTimer) _releaseTimer->stop();
        if (_placeholder) {
            _placeholder = false;
            BuildView(_releasedType);
        }
    }

public:
    /// The actions of the map showing now, for the HUD's right-click menu.
    void FillContentMenu(QMenu& menu) {
#ifdef HL2_ENABLE_LIVE_MAP
        if (_type == 2 && _web) _web->FillPropagationMenu(menu);
#else
        (void)menu;
#endif
    }

private:
    void BuildView(int type) {
        _placeholder = false;   // a view made now is the real one, whatever stood in for the last
        DropView();
        _type = type;
        auto tune = [this](double freqKhz, const QString& mode) {
            if (const HudMapHooks* hooks = _hooks ? _hooks() : nullptr) {
                if (hooks->tune) hooks->tune(freqKhz, mode);
            }
        };
#ifdef HL2_ENABLE_LIVE_MAP
        if (type == 1 || type == 2) {   // the web maps of the Logbook > Maps > Live Map and View > Propagation Map windows
            // Only built when chosen: a web view starts Chromium, which must not exist for a HUD that does not use one (see MapsWindow::EnsureLiveTab).
            // In a window of its own, laid over this item's place (SyncWeb): a web view inside the HUD window makes Windows draw that whole window in a way
            // that leaves the 3D globe empty (see MapsWindow::BuildUi), and the HUD window itself must stay free of it. Owned by the HUD window, so it goes
            // away with it.
            _web = new LiveMapWidget(window(), type == 2 ? LiveMapWidget::Mode::Propagation : LiveMapWidget::Mode::SpotMap);
            _web->setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus);
            _web->setAttribute(Qt::WA_ShowWithoutActivating);
            _web->SetTransparentLook();   // no backdrop: the map floats over the spectrum like the globe
            // The web map is a window of its own, so a right-click on it is handed to this item and from there reaches the HUD's menu.
            _web->SetContextMenuHandler([this](const QPoint& globalPos) {
                QContextMenuEvent event(QContextMenuEvent::Mouse, mapFromGlobal(globalPos), globalPos);
                QApplication::sendEvent(this, &event);
            });
            if (type == 1) {   // the base map is chosen with the row's buttons, so the page's own drop-down goes
                _web->HideBaseMapSelect();
                _web->SetBaseMap(_baseMap.isEmpty() ? QSettings().value("liveMapHud/baseMap", "osm").toString() : _baseMap);
            }
            _view = new QWidget(this);   // the place the web window is laid over
            _view->setAttribute(Qt::WA_TranslucentBackground);
            if (!_webTimer) {
                _webTimer = new QTimer(this);
                _webTimer->setInterval(40);
                connect(_webTimer, &QTimer::timeout, this, [this] { SyncWeb(); });
            }
            _webTimer->start();
        } else
#endif
        if (type == 3) {   // the 3D globe (the same spots, home and tracking lines as the Maps window's Globe tab)
            _globe = new HudGlobeView(this);
            _globe->SetTransparentBackground(true);   // no dark box or stars behind the globe
            _globe->SetMinFrameIntervalMs(33);   // shares the HUD window with the spectrum: 30 frames a second at most
            _globe->SetAutoRotateSpeed(static_cast<float>(_globeSpin) / 100.0f * 0.4f);   // the Maps window's scale: 100 is 0.4 degrees a tick, five times the globe's own default
            _globe->Refresh();   // reads where home is
            connect(_globe, &Globe3DWidget::SpotClicked, this, tune);
            _view = _globe;
        } else {
            _type = 0;
            _map = new HudMapView(this);
            _map->SetLiveOnly(true);
            _map->SetTransparentBackground(true);   // coastline outlines only, no terrain picture
            _map->SetShowGreyline(true);
            _map->Refresh();   // reads where home is
            connect(_map, &CoverageMapWidget::SpotClicked, this, tune);
            _view = _map;
        }
        _view->setMinimumSize(80, 60);   // the Maps window's own minimum (360 x 180) is wider than a HUD
        _view->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        _view->setFixedHeight(_height);
        _layout->addWidget(_view);
        _view->show();
        ShowChosen();
    }

    std::function<const HudMapHooks*()> _hooks;
    std::function<void(int)> _typeChosen;
    int _height = 180;
    int _globeSpin = 60;   // the 3D globe's own turning speed, 0-100
    int _type = 0;
    int _releasedType = 0;         // the map type given back by ReleaseView, made again on the next show
    bool _placeholder = false;     // a blank stands where the view was
    QTimer* _releaseTimer = nullptr;
    QVBoxLayout* _layout = nullptr;
    HudTitle* _title = nullptr;
    std::vector<std::pair<HudButton*, int>> _buttons;   // the switcher row: the button and the map type it chooses
    std::vector<std::pair<HudButton*, QString>> _styleButtons;   // the Live Map's base-map buttons and the page's value each sets
    QString _baseMap;   // the base map in use ("osm", "satellite", "topo" or "space")
    QPointer<QWidget> _full;      // the full-screen window, kept (hidden) once built
    QPointer<QShortcut> _fullEscape;
    QPointer<QPushButton> _fullExit;
    QString _fullKey;             // the map type and base map it was built for
    bool _hudsWereHidden = false;   // the Hide All HUDs state before the full-screen window took over
    HudButton* _fullButton = nullptr;
    HudTabRow* _tabRow = nullptr;
    QWidget* _view = nullptr;     // the map shown now (one of the three below)
    HudMapView* _map = nullptr;   // the native map (map type 0)
    HudGlobeView* _globe = nullptr;   // the 3D globe (map type 3)
    int _homeTick = 0;
    QPointF _home{-1000.0, -1000.0};   // the saved home position last seen (1000, 1000 = none saved)
#ifdef HL2_ENABLE_LIVE_MAP
    QMetaObject::Connection _logConn;   // the DX panel's log switch, followed by the coverage map and globe
    LiveMapWidget* _web = nullptr;   // the web maps (types 1 and 2), a window of its own (see BuildView)
    QTimer* _webTimer = nullptr;
#endif
    QPointer<DxClusterPanel> _panel;
};

// The camera, YouTube chat and PSK Reporter map on a HUD (kinds 29-31): a title, a row of buttons and the picture or page.
class HudViewItem : public QWidget {
public:
    HudViewItem(const CustomMeterItem& item, std::function<const HudViewHooks*()> hooks, QWidget* parent)
        : QWidget(parent), _hooks(std::move(hooks)), _kind(item.kind) {
        setAttribute(Qt::WA_TranslucentBackground);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);   // the width follows the HUD's own width
        _layout = new QVBoxLayout(this);
        _layout->setContentsMargins(0, 0, 0, 0);
        _layout->setSpacing(6);
        if (!item.title.isEmpty()) {
            _title = new HudTitle(item.title, this, true);
            _title->SetTextAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
            _layout->addWidget(_title);
        }
        auto* row = new QWidget(this);
        row->setAttribute(Qt::WA_TranslucentBackground);
        _buttonRow = new QHBoxLayout(row);
        _buttonRow->setContentsMargins(0, 0, 0, 0);
        _buttonRow->setSpacing(3);
        _buttonRow->addStretch(1);
        _buttonRow->addStretch(1);
        _layout->addWidget(row);
    }
    virtual void Style(const QString& family, bool bold, double scale, bool outline, int heightPx) {
        QFont font = family.isEmpty() ? QFont("Segoe UI") : QFont(family);
        font.setPointSizeF(9.0 * scale);
        font.setBold(bold);
        if (_title) {
            _title->setFont(font);
            _title->SetOutline(outline);
        }
        for (HudButton* button : _buttons) {
            button->SetHudFont(font);
            button->SetLook(0, outline);
        }
        _font = font;
        _height = heightPx;
        if (_view) _view->setFixedHeight(heightPx);
        updateGeometry();
    }

protected:
    HudButton* AddButton(const QString& text, std::function<void()> clicked) {
        auto* button = new HudButton(text, this);
        button->SetNoFill(true);   // no custom fills on a HUD
        connect(button, &QPushButton::clicked, this, std::move(clicked));
        _buttonRow->insertWidget(_buttonRow->count() - 1, button);
        _buttons.push_back(button);
        return button;
    }
    void SetView(QWidget* view) {
        _view = view;
        _view->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        _view->setFixedHeight(_height);
        _layout->addWidget(_view);
    }
    [[nodiscard]] const HudViewHooks* Hooks() const { return _hooks ? _hooks() : nullptr; }

    std::function<const HudViewHooks*()> _hooks;
    int _kind;
    int _height = 240;
    QFont _font;
    QWidget* _view = nullptr;

private:
    QVBoxLayout* _layout = nullptr;
    QHBoxLayout* _buttonRow = nullptr;
    HudTitle* _title = nullptr;
    std::vector<HudButton*> _buttons;
};

// The TX meters as one picture (kind 33), in the layout chosen for the TX meters (tx_board.hpp).
class HudTxBoardItem : public HudViewItem {
public:
    HudTxBoardItem(const CustomMeterItem& item, std::function<const HudViewHooks*()> hooks, QWidget* parent)
        : HudViewItem(item, std::move(hooks), parent) {
        _board = new TxBoard(this);
        SetView(_board);
    }
    // The saved height is for the tallest layout: a shorter one takes less, at the same size of lettering.
    void Style(const QString& family, bool bold, double scale, bool outline, int heightPx) override {
        HudViewItem::Style(family, bold, scale, outline, heightPx);
        _board->SetHudHeight(heightPx);
    }
    void SetRefitHandler(std::function<void()> refit) { _board->SetRefitHandler(std::move(refit)); }

private:
    TxBoard* _board = nullptr;
};

// The digital decodes in a drawn layout (kind 35), see decode_board.hpp.
class HudDecodeBoardItem : public HudViewItem {
public:
    HudDecodeBoardItem(const CustomMeterItem& item, std::function<const HudViewHooks*()> hooks, QWidget* parent)
        : HudViewItem(item, std::move(hooks), parent) {
        SetView(new DecodeBoard(this));
    }
};

// The DX spots in a drawn layout (kind 36), see dx_board.hpp.
class HudDxBoardItem : public HudViewItem {
public:
    HudDxBoardItem(const CustomMeterItem& item, std::function<const HudViewHooks*()> hooks, QWidget* parent)
        : HudViewItem(item, std::move(hooks), parent) {
        SetView(new DxBoard(0, this));
    }
};

// The RX meters as one picture (kind 34), see rx_board.hpp.
class HudRxBoardItem : public HudViewItem {
public:
    HudRxBoardItem(const CustomMeterItem& item, std::function<const HudViewHooks*()> hooks, QWidget* parent)
        : HudViewItem(item, std::move(hooks), parent) {
        _board = new RxBoard(this);
        SetView(_board);
    }
    // The saved height is for the tallest layout: a shorter one takes less, at the same size of lettering.
    void Style(const QString& family, bool bold, double scale, bool outline, int heightPx) override {
        HudViewItem::Style(family, bold, scale, outline, heightPx);
        _board->SetHudHeight(heightPx);
    }
    void SetRefitHandler(std::function<void()> refit) { _board->SetRefitHandler(std::move(refit)); }

private:
    RxBoard* _board = nullptr;
};

// The PureSignal feedback meter on a HUD (kind 37): the meter of the PureSignal window with the look chosen there (bar, health card, gauge, before and
// after), no solid background. It reads the figures MainWindow::PureSignalTick shares (ps_badge.hpp).
class HudPsBoardItem : public HudViewItem {
public:
    HudPsBoardItem(const CustomMeterItem& item, std::function<const HudViewHooks*()> hooks, QWidget* parent) : HudViewItem(item, std::move(hooks), parent) {
        _meter = new PsFeedbackMeter(this);
        _meter->SetHudMode(true);
        SetView(_meter);
        auto* timer = new QTimer(this);
        timer->setInterval(200);
        QObject::connect(timer, &QTimer::timeout, this, [this] { Refresh(); });
        timer->start();
        Refresh();
    }
    void Style(const QString& family, bool bold, double scale, bool outline, int heightPx) override {
        HudViewItem::Style(family, bold, scale, outline, heightPx);
        _meter->setFont(_font);
        _meter->setFixedHeight(_meter->HudHeight());   // the look decides the height
        updateGeometry();
    }

private:
    void Refresh() {
        if (++_tick >= 5 || _tick == 1) {   // the look is read from the settings once a second, not on every tick
            if (_tick >= 5) _tick = 1;
            if (_meter->SyncLook()) updateGeometry();
        }
        const SharedPsDetails& d = SharedPsDetailsRef();
        _meter->SetState(d.on, d.transmitting, d.level, d.applied, d.paused);
        _meter->SetDetails(d.attenuationDb, d.calibrations, d.bands, d.currentBand);
    }
    PsFeedbackMeter* _meter = nullptr;
    int _tick = 0;
};

// The live captions on a HUD (kind 38): the caption board with no panel, in the look chosen in the Live Captions window (the captionHud/* options).
class HudCaptionsItem : public HudViewItem {
public:
    HudCaptionsItem(const CustomMeterItem& item, std::function<const HudViewHooks*()> hooks, QWidget* parent) : HudViewItem(item, std::move(hooks), parent) {
        _board = new CaptionBoard(this);
        _board->SetHudMode(true);
        SetView(_board);
    }
    void Style(const QString& family, bool bold, double scale, bool outline, int heightPx) override {
        HudViewItem::Style(family, bold, scale, outline, heightPx);
        updateGeometry();
    }

private:
    CaptionBoard* _board = nullptr;
};

// One screen of the Tuning Dial as a round dial of its own (kind 39). The item's source says which screen ("dial:9").
class HudDialItem : public HudViewItem {
public:
    HudDialItem(const CustomMeterItem& item, std::function<const HudViewHooks*()> hooks, QWidget* parent) : HudViewItem(item, std::move(hooks), parent) {
        const int view = std::clamp(item.source.section(':', 1).toInt(), 0, kDialViewCount - 1);
        SetView(new TuningDialWindow(DialAloneHost(), this, static_cast<DialView>(view)));
    }
};

// The world clocks (kind 40), see world_clock.hpp. The right button is left to the HUD, whose menu holds the clocks' entries.
class HudWorldClockItem : public HudViewItem {
public:
    HudWorldClockItem(const CustomMeterItem& item, std::function<const HudViewHooks*()> hooks, QWidget* parent) : HudViewItem(item, std::move(hooks), parent) {
        auto* clocks = new WorldClockWidget(this);
        clocks->setMinimumSize(40, 40);   // the HUD decides the size
        clocks->setContextMenuPolicy(Qt::NoContextMenu);
        clocks->setToolTip("The time in your places, and where the station last logged or picked from a spot is.\nTap the small spot at the foot of a clock for the next look; right-click for a digital list, your places and the layout.\nWhile the Loupedeck CT shows its world clock, tap the middle of a clock to put it there.");
        SetView(clocks);
        _clocks = clocks;
    }
    void Style(const QString& family, bool bold, double scale, bool outline, int heightPx) override {
        HudViewItem::Style(family, bold, scale, outline, heightPx);
        FitClocks();
    }
    void SetRefitHandler(std::function<void()> refit) {
        _refit = std::move(refit);
        _clocks->layoutChanged = [this] { FitClocks(); };
    }

protected:
    void resizeEvent(QResizeEvent* event) override {
        HudViewItem::resizeEvent(event);
        FitClocks();
    }

private:
    // A layout of set rows or columns takes only the height it needs, so the HUD has no empty band under the clocks.
    void FitClocks() {
        const int wanted = _clocks->HeightFor(width(), _height);
        if (_clocks->minimumHeight() != wanted || _clocks->maximumHeight() != wanted) {
            _clocks->setFixedHeight(wanted);
            updateGeometry();
        }
        // Only a new height asks the HUD to fit again: restyling puts the full height back for a moment, and must not loop.
        if (wanted == _fitted) return;
        _fitted = wanted;
        if (_refit) _refit();
    }
    int _fitted = 0;
    WorldClockWidget* _clocks = nullptr;
    std::function<void()> _refit;
};

// The CPU and network monitor (kind 44), see system_monitor_window.hpp. The right button is left to the HUD, whose menu holds its entries.
class HudSystemMonitorItem : public HudViewItem {
public:
    HudSystemMonitorItem(const CustomMeterItem& item, std::function<const HudViewHooks*()> hooks, QWidget* parent) : HudViewItem(item, std::move(hooks), parent) {
        _monitor = new SystemMonitorView(this);
        _monitor->SetHud(true);
        _monitor->setContextMenuPolicy(Qt::NoContextMenu);
        SetView(_monitor);
    }
    void Style(const QString& family, bool bold, double scale, bool outline, int heightPx) override {
        HudViewItem::Style(family, bold, scale, outline, heightPx);
        _monitor->setFont(_font);
        _monitor->setFixedHeight(_monitor->PreferredHeight());   // what is shown decides the height
        updateGeometry();
    }
    void SetRefitHandler(std::function<void()> refit) {
        _monitor->layoutChanged = [this, refit = std::move(refit)] {
            _monitor->setFixedHeight(_monitor->PreferredHeight());
            updateGeometry();
            refit();
        };
    }

private:
    SystemMonitorView* _monitor = nullptr;
};

// The cross-needle power and SWR meter (kind 45), see cross_needle_meter.hpp. Its height follows the width, and the right button is left to the HUD.
class HudCrossNeedleItem : public HudViewItem {
public:
    HudCrossNeedleItem(const CustomMeterItem& item, std::function<const HudViewHooks*()> hooks, QWidget* parent) : HudViewItem(item, std::move(hooks), parent) {
        _meter = new CrossNeedleMeter(this, /*hud=*/true);
        _meter->setContextMenuPolicy(Qt::NoContextMenu);
        SetView(_meter);
    }
    void Style(const QString& family, bool bold, double scale, bool outline, int heightPx) override {
        HudViewItem::Style(family, bold, scale, outline, heightPx);
        _meter->setFont(_font);
        Fit();
    }
    void SetRefitHandler(std::function<void()> refit) { _refit = std::move(refit); }

protected:
    void resizeEvent(QResizeEvent* event) override {
        HudViewItem::resizeEvent(event);
        Fit();
    }

private:
    void Fit() {
        const int wanted = std::clamp(width() * 82 / 100, 180, 700);
        if (_meter->minimumHeight() != wanted || _meter->maximumHeight() != wanted) {
            _meter->setFixedHeight(wanted);
            updateGeometry();
        }
        if (wanted == _fitted) return;
        _fitted = wanted;
        if (_refit) _refit();
    }
    CrossNeedleMeter* _meter = nullptr;
    std::function<void()> _refit;
    int _fitted = 0;
};

// The quick SWR sweep chart (kind 46): the chart of the small window the main window's SWR button opens, filled from the same figures
// (quick_swr_state.hpp). The right button is left to the HUD, whose menu offers the normal window.
class HudQuickSwrItem : public HudViewItem {
public:
    HudQuickSwrItem(const CustomMeterItem& item, std::function<const HudViewHooks*()> hooks, QWidget* parent) : HudViewItem(item, std::move(hooks), parent) {
        _chart = new SwrSweepChartWidget(this);
        _chart->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);   // follows the width the HUD has
        _chart->setContextMenuPolicy(Qt::NoContextMenu);
        SetView(_chart);
        _timer = new QTimer(this);
        _timer->setInterval(300);
        QObject::connect(_timer, &QTimer::timeout, this, [this] { Refresh(); });
        if (isVisible()) _timer->start();
        Refresh();
    }

protected:
    // Only polls while the HUD is on screen.
    void showEvent(QShowEvent* event) override {
        HudViewItem::showEvent(event);
        Refresh();
        _timer->start();
    }
    void hideEvent(QHideEvent* event) override {
        _timer->stop();
        HudViewItem::hideEvent(event);
    }

private:
    void Refresh() {
        const auto& source = QuickSwrSource();
        if (!source || !isVisible()) return;
        const QuickSwrState state = source();
        if (state.generation != _generation) {   // a new sweep: start the chart again
            _generation = state.generation;
            _count = 0;
            _chart->SetFrequencyRangeMhz(state.startMhz, state.stopMhz);
            _chart->ClearPoints();
            _chart->SetReferenceCurve(state.reference, state.referenceLabel);
            if (state.markerMhz > 0.0) _chart->SetMarkerMhz(state.markerMhz);
        }
        for (; _count < state.points.size(); ++_count) _chart->AddPoint(state.points[_count].first, state.points[_count].second);
    }
    SwrSweepChartWidget* _chart = nullptr;
    QTimer* _timer = nullptr;
    int _generation = -1;
    size_t _count = 0;
};

// The effect meters (kind 41), see effect_meters.hpp. The right button is left to the HUD, whose menu holds their entries.
class HudEffectMetersItem : public HudViewItem {
public:
    HudEffectMetersItem(const CustomMeterItem& item, std::function<const HudViewHooks*()> hooks, QWidget* parent) : HudViewItem(item, std::move(hooks), parent) {
        const HudViewHooks* h = Hooks();
        auto* meters = new EffectMetersView(h && h->effectMeters ? h->effectMeters() : std::vector<EffectMeterSource>{}, /*onHud=*/true, this);
        meters->setContextMenuPolicy(Qt::NoContextMenu);
        meters->setToolTip("What the sound effects are doing. Right-click for the style and which meters are shown.");
        SetView(meters);
        _meters = meters;
    }
    void Style(const QString& family, bool bold, double scale, bool outline, int heightPx) override {
        HudViewItem::Style(family, bold, scale, outline, heightPx);
        _meters->SetHudStyle(_font, outline, heightPx);
    }
    void SetRefitHandler(std::function<void()> refit) { _meters->SetRefitHandler(std::move(refit)); }

private:
    EffectMetersView* _meters = nullptr;
};

// The audio interface panel (kind 42 with the screen, 43 the Solo style), see interface_panel.hpp.
class HudInterfaceItem : public HudViewItem {
public:
    HudInterfaceItem(const CustomMeterItem& item, std::function<const HudViewHooks*()> hooks, std::function<int()> receiver, QWidget* parent)
        : HudViewItem(item, std::move(hooks), parent) {
        const HudViewHooks* h = Hooks();
        const PanelStyle style = item.kind == 43 ? PanelStyle::Solo : PanelStyle::Screen;
        _panel = new InterfacePanel(h && h->interfacePanel ? h->interfacePanel(style, std::move(receiver)) : InterfacePanelHooks{}, this, style);
        SetView(_panel);
    }
    void Style(const QString& family, bool bold, double scale, bool outline, int heightPx) override {
        HudViewItem::Style(family, bold, scale, outline, heightPx);
        FitPanel();
    }
    void SetRefitHandler(std::function<void()> refit) { _refit = std::move(refit); }

protected:
    void resizeEvent(QResizeEvent* event) override {
        HudViewItem::resizeEvent(event);
        FitPanel();
    }

private:
    // The panel keeps its shape, so a narrow HUD makes it shorter as well: no empty band above or below it.
    void FitPanel() {
        const int wanted = width() > 0 ? std::clamp(width() * InterfacePanel::kHeight / _panel->DesignWidth(), 40, std::max(40, _height)) : _height;
        if (_panel->minimumHeight() != wanted || _panel->maximumHeight() != wanted) {
            _panel->setFixedHeight(wanted);
            updateGeometry();
        }
        if (wanted == _fitted) return;
        _fitted = wanted;
        if (_refit) _refit();
    }
    int _fitted = 0;
    InterfacePanel* _panel = nullptr;
    std::function<void()> _refit;
};

class HudCameraPicture : public QWidget {
public:
    using QWidget::QWidget;
    void Set(const QImage& frame, bool mirrored, const QString& message) {
        _frame = frame;
        _mirrored = mirrored;
        _message = message;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        if (_frame.isNull()) {
            p.setFont(font());
            p.setPen(QColor("#e8f4ff"));
            DrawHudText(p, rect(), Qt::AlignCenter | Qt::TextWordWrap, _message.isEmpty() ? QString("The camera is off. Press Start.") : _message, kHudTextOutline);
            return;
        }
        const QSize size = _frame.size().scaled(this->size(), Qt::KeepAspectRatio);
        const QRect target((width() - size.width()) / 2, (height() - size.height()) / 2, size.width(), size.height());
        p.drawImage(target, _mirrored ? _frame.flipped(Qt::Horizontal) : _frame);
    }

private:
    QImage _frame;
    bool _mirrored = false;
    QString _message;
};

class HudCameraItem : public HudViewItem {
public:
    HudCameraItem(const CustomMeterItem& item, std::function<const HudViewHooks*()> hooks, QWidget* parent) : HudViewItem(item, std::move(hooks), parent) {
        _height = item.heightPx;
        _start = AddButton("Start", [this] {
            if (const HudViewHooks* h = Hooks(); h && h->cameraStartStop) h->cameraStartStop();
        });
        AddButton("Mirror", [this] {
            if (const HudViewHooks* h = Hooks(); h && h->cameraMirror) h->cameraMirror();
        });
        AddButton("Open window", [this] {
            if (const HudViewHooks* h = Hooks(); h && h->openWindow) h->openWindow(_kind);
        });
        _picture = new HudCameraPicture(this);
        SetView(_picture);
        auto* timer = new QTimer(this);
        timer->setInterval(66);
        connect(timer, &QTimer::timeout, this, [this] {
            if (!isVisible()) return;   // a hidden HUD does not keep the camera on
            const HudViewHooks* h = Hooks();
            if (!h || !h->camera) return;
            const HudCameraState state = h->camera();
            _picture->Set(state.frame, state.mirrored, state.running ? state.message : QString());
            const QString label = state.running ? "Stop" : "Start";
            if (_start->text() != label) {
                _start->setText(label);
                _start->updateGeometry();
            }
        });
        timer->start();
    }

private:
    HudButton* _start = nullptr;
    HudCameraPicture* _picture = nullptr;
};

// The Loupedeck CT layout on a HUD (kind 32): a see-through copy of the View > Loupedeck CT Layout drawing, lights and live dial
// included. Clicks other than on a page button are left to the HUD, so it drags like any other.
// DAB Radio on a HUD (kind 47): the same board as the window, with its stations clickable.
class HudDabItem : public HudViewItem {
public:
    HudDabItem(const CustomMeterItem& item, std::function<const HudViewHooks*()> hooks, QWidget* parent) : HudViewItem(item, std::move(hooks), parent) {
        _height = item.heightPx;
        AddButton("Look", [] { SetDabLook((DabLook() + 1) % DabLookNames().size()); });
        AddButton("Equaliser", [this] {
            QSettings().setValue("dab/hudEq", !EqShown());
            Fit();
            if (_refit) _refit();
        });
        AddButton("EQ look", [] { DabEqPanel::NextStyle(); });
        AddButton("Start / stop", [] { if (DabBoardLink().startStop) DabBoardLink().startStop(); });
        AddButton("Open window", [] { if (DabBoardLink().openWindow) DabBoardLink().openWindow(); });
        auto* both = new QWidget(this);
        both->setAttribute(Qt::WA_TranslucentBackground);
        auto* column = new QVBoxLayout(both);
        column->setContentsMargins(0, 0, 0, 0);
        column->setSpacing(4);
        _board = new DabBoard(both);
        _board->setMinimumSize(160, 120);
        column->addWidget(_board);
        _equaliser = new DabEqPanel(true, both);   // along the bottom, as in the window
        column->addWidget(_equaliser);
        SetView(both);
        Fit();
    }
    void Style(const QString& family, bool bold, double scale, bool outline, int heightPx) override {
        HudViewItem::Style(family, bold, scale, outline, heightPx);
        Fit();
    }
    void SetRefitHandler(std::function<void()> refit) { _refit = std::move(refit); }

private:
    static bool EqShown() { return QSettings().value("dab/hudEq", true).toBool(); }
    void Fit() {
        _board->setFixedHeight(_height);
        _equaliser->setVisible(EqShown());
        _view->setFixedHeight(_height + (EqShown() ? DabEqPanel::kHudHeight + 4 : 0));
        updateGeometry();
    }
    DabBoard* _board = nullptr;
    DabEqPanel* _equaliser = nullptr;
    std::function<void()> _refit;
};

class HudCtItem : public HudViewItem {
public:
    HudCtItem(const CustomMeterItem& item, std::function<const HudViewHooks*()> hooks, QWidget* parent) : HudViewItem(item, std::move(hooks), parent) {
        if (!hl2::gui::LoupedeckInstalled()) hide();   // one saved earlier stays saved, but is not shown
        _height = item.heightPx;
        AddButton("Open window", [this] {
            if (const HudViewHooks* h = Hooks(); h && h->openWindow) h->openWindow(_kind);
        });
        _drawing = new CtLayoutWidget(this);
        _drawing->SetSeeThrough(true);
        _drawing->setMinimumSize(160, 160);
        _drawing->touchPageClicked = [this](int page) {
            if (const HudViewHooks* h = Hooks(); h && h->ctTouchPage) h->ctTouchPage(page);
        };
        SetView(_drawing);
        auto* timer = new QTimer(this);
        timer->setInterval(100);
        connect(timer, &QTimer::timeout, this, [this] {
            if (!isVisible()) return;
            const HudViewHooks* h = Hooks();
            if (const CtLayoutWidget* source = h && h->ctDrawing ? h->ctDrawing() : nullptr) _drawing->Mirror(*source);
        });
        timer->start();
    }

private:
    CtLayoutWidget* _drawing = nullptr;
};

// A web page on a HUD. As the web maps: the page is in a window of its own laid over the item's place, because a web view inside the HUD
// window changes how Windows draws that whole window. It is only made once there is an address to show.
class HudPageItem : public HudViewItem {
public:
    HudPageItem(const CustomMeterItem& item, std::function<const HudViewHooks*()> hooks, QWidget* parent) : HudViewItem(item, std::move(hooks), parent) {
        _height = item.heightPx;
        AddButton("Reload", [this] { _url = QUrl(); });   // the next tick loads it again
        AddButton("Open window", [this] {
            if (const HudViewHooks* h = Hooks(); h && h->openWindow) h->openWindow(_kind);
        });
        _place = new QLabel(this);
        _place->setAlignment(Qt::AlignCenter);
        _place->setWordWrap(true);
        _place->setStyleSheet("QLabel { color: #e8f4ff; background: transparent; }");
        SetView(_place);
        auto* timer = new QTimer(this);
        timer->setInterval(100);
        connect(timer, &QTimer::timeout, this, [this] { Sync(); });
        timer->start();
    }
    ~HudPageItem() override {
        delete _holder;   // a window of its own: it must not stay on screen without its item
    }

private:
    void Sync() {
        const bool shown = isVisible() && window()->isVisible() && _place->isVisible();
        if (!shown) {
            if (_holder && _holder->isVisible()) _holder->hide();
            return;
        }
        const HudViewHooks* h = Hooks();
        const QUrl wanted = h && h->pageUrl ? h->pageUrl(_kind) : QUrl();
#ifdef HL2_ENABLE_LIVE_MAP
        if (wanted.isEmpty()) {
            _place->setText(_kind == 30 ? "Press Open window and load your stream's chat once: the HUD then shows it." : "Nothing to show yet.");
            if (_holder) _holder->hide();
            return;
        }
        if (!_holder) Build();
        if (wanted != _url) {
            _url = wanted;
            _loaded = false;
            _page->setUrl(wanted);
            _place->setText("Loading...");
        }
        if (!_loaded) {
            if (_holder->isVisible()) _holder->hide();
            return;
        }
        _place->setText({});
        const QRect place(_place->mapToGlobal(QPoint(0, 0)), _place->size());
        if (_holder->geometry() != place) _holder->setGeometry(place);
        if (!qFuzzyCompare(_holder->windowOpacity(), window()->windowOpacity())) _holder->setWindowOpacity(window()->windowOpacity());
        if (!_holder->isVisible()) _holder->show();
#else
        (void)wanted;
        _place->setText("This build of the program has no web view: use Open window.");
#endif
    }
#ifdef HL2_ENABLE_LIVE_MAP
    void Build() {
        _holder = new QWidget(window(), Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus);
        _holder->setAttribute(Qt::WA_ShowWithoutActivating);
        auto* layout = new QVBoxLayout(_holder);
        layout->setContentsMargins(0, 0, 0, 0);
        _page = new QWebEngineView(_holder);
        layout->addWidget(_page);
        // A right-click on the page reaches the HUD's menu, as everywhere else on a HUD.
        _page->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(_page, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
            const QPoint global = _page->mapToGlobal(pos);
            QContextMenuEvent event(QContextMenuEvent::Mouse, mapFromGlobal(global), global);
            QApplication::sendEvent(this, &event);
        });
        connect(_page, &QWebEngineView::loadFinished, this, [this](bool ok) {
            _loaded = true;
            if (ok && _kind == 31) _page->page()->runJavaScript(PskMapWindow::ColourScript());
        });
    }
    QWebEngineView* _page = nullptr;
#endif
    QPointer<QWidget> _holder;
    QLabel* _place = nullptr;
    QUrl _url;
    bool _loaded = false;
};

// The amplifier on a HUD (kind 13): the status line, the live frequency, the Operate / Standby button, the band and gain buttons, Clear Alarms and the readings of
// the Amplifier window, reading and commanding the same controller through HudAmplifierHooks.
class HudAmplifierItem : public QWidget {
public:
    HudAmplifierItem(const CustomMeterItem& item, std::function<const HudAmplifierHooks*()> hooks, QWidget* parent)
        : QWidget(parent), _hooks(std::move(hooks)), _columns(item.columns > 0 ? item.columns : 5) {
        setAttribute(Qt::WA_TranslucentBackground);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);   // the width follows the HUD's own width
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(3);
        if (!item.title.isEmpty()) {
            _title = new HudTitle(item.title, this, true);
            _title->SetTextAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
            layout->addWidget(_title);
        }
        _status = new HudTitle("Not connected", this);
        layout->addWidget(_status);
        _frequency = new HudTitle(QString(), this);
        layout->addWidget(_frequency);
        _operate = MakeButton("SET OPERATE");
        connect(_operate, &QPushButton::clicked, this, [this] {
            if (const HudAmplifierHooks* hooks = _hooks ? _hooks() : nullptr) {
                if (hooks->setOperate) hooks->setOperate(!_last.operate);
            }
        });
        layout->addWidget(_operate);
        if (item.ampControls) {
            constexpr std::array<const char*, 9> kAmpBands = {"160m", "80m", "40m", "30m", "20m", "17m", "15m", "12m", "10m"};
            auto* bandGrid = new QGridLayout();
            bandGrid->setSpacing(3);
            for (size_t i = 0; i < kAmpBands.size(); ++i) {
                HudButton* b = MakeButton(kAmpBands[i]);
                b->setCheckable(true);
                const int band = static_cast<int>(i) + 1;
                connect(b, &QPushButton::clicked, this, [this, band] {
                    if (const HudAmplifierHooks* hooks = _hooks ? _hooks() : nullptr) {
                        if (hooks->setBand) hooks->setBand(band);
                    }
                    _primed = false;   // the press ticked the button: show what the amplifier really says, even if it refused
                });
                bandGrid->addWidget(b, static_cast<int>(i) / _columns, static_cast<int>(i) % _columns);
                _bands.push_back(b);
            }
            layout->addLayout(bandGrid);
            _follow = MakeButton("Follow radio: off");
            _follow->setCheckable(true);
            connect(_follow, &QPushButton::clicked, this, [this] {
                if (const HudAmplifierHooks* hooks = _hooks ? _hooks() : nullptr) {
                    if (hooks->setFollow) hooks->setFollow(!_last.follow);
                }
                _primed = false;
            });
            layout->addWidget(_follow);
            auto* gainRow = new QHBoxLayout();
            gainRow->setSpacing(3);
            _gainLabel = new HudTitle("Gain:", this);
            gainRow->addWidget(_gainLabel);
            for (int i = 0; i < 4; ++i) {
                HudButton* b = MakeButton(QString::number(i + 1));
                b->setProperty("tooltipKey", "Amplifier Gain");   // a bare number: its tooltip is found by this key
                b->setCheckable(true);
                const int gain = i + 1;
                connect(b, &QPushButton::clicked, this, [this, gain] {
                    if (const HudAmplifierHooks* hooks = _hooks ? _hooks() : nullptr) {
                        if (hooks->setGain) hooks->setGain(gain);
                    }
                    _primed = false;
                });
                gainRow->addWidget(b, 1);
                _gains.push_back(b);
            }
            layout->addLayout(gainRow);
            _clear = MakeButton("Clear Alarms");
            connect(_clear, &QPushButton::clicked, this, [this] {
                if (const HudAmplifierHooks* hooks = _hooks ? _hooks() : nullptr) {
                    if (hooks->clearAlarms) hooks->clearAlarms();
                }
            });
            layout->addWidget(_clear);
        }
        _warning = new HudTitle(QString(), this);   // shown with or without the controls
        _warning->setWordWrap(true);
        _warning->setVisible(false);
        layout->addWidget(_warning);
        if (item.ampReadings) {
            _forward = new HudTitle(QString(), this);
            layout->addWidget(_forward);
            _supply = new HudTitle(QString(), this);
            layout->addWidget(_supply);
        }
    }

    void Style(const QString& family, bool bold, double scale, int backingPercent, bool outline) {
        _family = family;
        _bold = bold;
        _scale = scale;
        _backing = backingPercent;
        _outline = outline;
        ApplyStyle();
    }

    /// The Amplifier HUD (not an amplifier item in a group of the user's own) follows the chosen layout.
    void FollowLayout() { _followLayout = true; }
    /// True once after the layout has been changed: remembered, so that rebuilding the HUD does not undo a width set by hand.
    [[nodiscard]] bool TakeLayoutChange() {
        if (!_followLayout || (++_layoutAsks % 5) != 0) return false;   // the saved look is asked about twice a second, not every tick
        const int look = static_cast<int>(SavedAmpLook());
        if (QSettings().value("amplifier/hudSizedFor", 0).toInt() == look) return false;
        QSettings().setValue("amplifier/hudSizedFor", look);
        return true;
    }

    // From the group's 100 ms tick: re-reads the controller and repaints only what changed.
    void Refresh() {
        const bool drawn = _followLayout && SavedAmpLook() != AmpLook::Classic;
        if (drawn) {
            if (!_board) {
                _board = new AmpBoard([hooks = _hooks] {
                    const HudAmplifierHooks* h = hooks ? hooks() : nullptr;
                    return h ? *h : HudAmplifierHooks{};
                }, this);
                layout()->addWidget(_board);
            }
            for (QWidget* child : findChildren<QWidget*>(Qt::FindDirectChildrenOnly))
                if (child != _board) child->setVisible(false);
            _board->setVisible(true);
            return;
        }
        if (_board && !_board->isHidden()) {   // back to Classic
            _board->setVisible(false);
            for (QWidget* child : findChildren<QWidget*>(Qt::FindDirectChildrenOnly))
                if (child != _board) child->setVisible(true);
            _primed = false;
        }
        const HudAmplifierHooks* hooks = _hooks ? _hooks() : nullptr;
        const HudAmplifierState s = hooks && hooks->state ? hooks->state() : HudAmplifierState{};
        if (_primed && s.connected == _last.connected && s.operate == _last.operate && s.tx == _last.tx && s.band == _last.band && s.gain == _last.gain &&
            s.frequency == _last.frequency && s.forward == _last.forward && s.supply == _last.supply && s.follow == _last.follow &&
            s.followWarning == _last.followWarning) return;
        _last = s;
        _primed = true;
        _status->setText(!s.connected ? "Not connected" : s.tx ? "TX" : s.operate ? "OPERATE" : "STANDBY");
        _frequency->setText(s.frequency);
        _frequency->setVisible(!s.frequency.isEmpty());
        _operate->setText(s.operate ? "SET STANDBY" : "SET OPERATE");
        _operate->setEnabled(s.connected);
        for (size_t i = 0; i < _bands.size(); ++i) {
            const QSignalBlocker blocker(_bands[i]);
            _bands[i]->setChecked(s.band == static_cast<int>(i) + 1);
            _bands[i]->setEnabled(s.connected);
        }
        for (size_t i = 0; i < _gains.size(); ++i) {
            const QSignalBlocker blocker(_gains[i]);
            _gains[i]->setChecked(s.gain == static_cast<int>(i) + 1);
            _gains[i]->setEnabled(s.connected);
        }
        if (_clear) _clear->setEnabled(s.connected);
        if (_follow) {   // a setting, so it can be changed with no amplifier connected
            const QSignalBlocker blocker(_follow);
            _follow->setText(s.follow ? "Follow radio: on" : "Follow radio: off");
            _follow->setChecked(s.follow);
            _follow->setEnabled(true);
        }
        _warning->setText(s.followWarning);
        _warning->setVisible(!s.followWarning.isEmpty());
        if (_forward) _forward->setText(s.forward);
        if (_supply) _supply->setText(s.supply);
        ApplyStyle();   // new texts: the buttons are sized again
        SizeWarning();
    }

protected:
    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        SizeWarning();
    }

    // Nothing done on a dimmed (not connected) control may reach anything else: it is swallowed here so it can neither start dragging the HUD nor fall through to the
    // spectrum underneath. A working button handles its own click. Ctrl + drag still moves the item.
    bool eventFilter(QObject* watched, QEvent* event) override {
        bool ctrl = false;
        switch (event->type()) {
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonRelease:
        case QEvent::MouseButtonDblClick:
        case QEvent::MouseMove:
            ctrl = static_cast<QMouseEvent*>(event)->modifiers() & Qt::ControlModifier;
            break;
        default:
            return QWidget::eventFilter(watched, event);
        }
        if (ctrl) return false;
        const auto* widget = qobject_cast<QWidget*>(watched);
        if (widget && !widget->isEnabled()) {
            event->accept();
            return true;
        }
        return false;
    }

private:
    // The follow warning is a sentence: it wraps over as many lines as the HUD's width needs.
    void SizeWarning() {
        if (!_warning || _warning->text().isEmpty() || width() <= 0) return;
        const int height = QFontMetrics(_warning->font()).boundingRect(QRect(0, 0, width(), 2000), Qt::TextWordWrap, _warning->text()).height() + 4;
        if (_warning->minimumHeight() != height) _warning->setMinimumHeight(height);
    }

    HudButton* MakeButton(const QString& text) {
        auto* b = new HudButton(text, this);
        b->setFocusPolicy(Qt::NoFocus);
        b->setCursor(Qt::PointingHandCursor);
        b->setEnabled(false);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        b->SetNoFill(true);   // no fills on this HUD item
        b->installEventFilter(this);
        return b;
    }

    void ApplyStyle() {
        QFont font = _family.isEmpty() ? QFont("Segoe UI") : QFont(_family);
        font.setPointSizeF(9.0 * _scale);
        font.setBold(_bold);
        for (HudTitle* t : {_title, _status, _frequency, _gainLabel, _warning, _forward, _supply}) {
            if (!t) continue;
            t->setFont(font);
            t->SetOutline(_outline);
        }
        std::vector<HudButton*> buttons = _bands;
        buttons.insert(buttons.end(), _gains.begin(), _gains.end());
        buttons.push_back(_operate);
        if (_clear) buttons.push_back(_clear);
        if (_follow) buttons.push_back(_follow);
        for (HudButton* b : buttons) {
            b->setFont(font);
            b->SetHudFont(font);
            b->SetLook(_backing, _outline);
        }
    }

    std::function<const HudAmplifierHooks*()> _hooks;
    int _columns;
    HudTitle* _title = nullptr;
    HudTitle* _status = nullptr;
    HudTitle* _frequency = nullptr;
    HudTitle* _gainLabel = nullptr;
    HudTitle* _forward = nullptr;
    HudTitle* _supply = nullptr;
    HudButton* _operate = nullptr;
    HudButton* _clear = nullptr;
    HudButton* _follow = nullptr;
    HudTitle* _warning = nullptr;
    std::vector<HudButton*> _bands;
    std::vector<HudButton*> _gains;
    HudAmplifierState _last;
    AmpBoard* _board = nullptr;
    bool _followLayout = false;
    int _layoutAsks = 0;
    bool _primed = false;
    QString _family;
    bool _bold = true;
    double _scale = 1.0;
    int _backing = 35;
    bool _outline = false;
};

// The rotator on a HUD (kind 11): the compass dial, the big numeric azimuth, the status line and the Go / CCW / STOP / CW buttons of the Rotator window, reading
// and commanding the same controller through HudRotatorHooks. CCW and CW turn while held (and stop on release or when the HUD hides); Go asks for the azimuth in a
// small dialog, because a HUD never takes the keyboard focus.
class HudRotatorItem : public QWidget {
public:
    HudRotatorItem(const CustomMeterItem& item, std::function<const HudRotatorHooks*()> hooks, QWidget* parent)
        : QWidget(parent), _hooks(std::move(hooks)), _showDial(item.rotDial), _showNumeric(item.rotNumeric) {
        setAttribute(Qt::WA_TranslucentBackground);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);   // the width follows the HUD's own width
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(3);
        if (!item.title.isEmpty()) {
            _title = new HudTitle(item.title, this, true);
            _title->SetTextAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
            layout->addWidget(_title);
        }
        _dial = new RotatorDialWidget(this);
        _dial->setVisible(_showDial);
        _dial->installEventFilter(this);   // a click on the dial does nothing and goes no further (see eventFilter)
        _dial->SetStyle(item.rotStyle);
        _dial->SetClickToAim(true);   // a click on the dial turns the antenna to that bearing (the HUD's own addition to the window's display-only dial)
        connect(_dial, &RotatorDialWidget::AzimuthClicked, this, [this](int degrees) {
            if (const HudRotatorHooks* hooks = _hooks ? _hooks() : nullptr) {
                if (hooks->goTo) hooks->goTo(degrees);   // the hook only acts while the rotator is connected
            }
        });
        layout->addWidget(_dial, 0, Qt::AlignHCenter);
        _readout = new HudTitle(QString::fromUtf8("\xE2\x80\x94"), this);
        _readout->SetTextAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
        _readout->setVisible(_showNumeric);
        layout->addWidget(_readout);
        auto* row = new QHBoxLayout();
        row->setSpacing(4);
        _ccw = new HudButton(QString::fromUtf8("\xE2\x97\x80 CCW"), this);
        _stop = new HudButton("STOP", this);
        _cw = new HudButton(QString::fromUtf8("CW \xE2\x96\xB6"), this);
        _go = new HudButton("Go...", this);
        for (HudButton* b : {_ccw, _stop, _cw, _go}) {
            b->setFocusPolicy(Qt::NoFocus);
            b->setCursor(Qt::PointingHandCursor);
            b->installEventFilter(this);
            b->setEnabled(false);
            row->addWidget(b);
        }
        layout->addLayout(row);
        connect(_ccw, &QPushButton::pressed, this, [this] { Jog(false, true); });
        connect(_ccw, &QPushButton::released, this, [this] { Jog(false, false); });
        connect(_cw, &QPushButton::pressed, this, [this] { Jog(true, true); });
        connect(_cw, &QPushButton::released, this, [this] { Jog(true, false); });
        connect(_stop, &QPushButton::clicked, this, [this] {
            if (const HudRotatorHooks* hooks = _hooks ? _hooks() : nullptr) {
                if (hooks->stop) hooks->stop();
            }
        });
        connect(_go, &QPushButton::clicked, this, [this] { QTimer::singleShot(0, this, [this] { AskTarget(); }); });   // after the click, not inside it
    }

    ~HudRotatorItem() override { StopJog(); }   // an item rebuilt or deleted while CCW / CW is held must not leave the antenna turning

    void Style(const QString& family, bool bold, double scale, int backingPercent, bool outline, bool hudMode, int dialPx) {
        QFont font = family.isEmpty() ? QFont("Segoe UI") : QFont(family);
        font.setPointSizeF(9.0 * scale);
        font.setBold(bold);
        for (HudTitle* t : {_title, _status}) {
            if (!t) continue;
            t->setFont(font);
            t->SetOutline(outline);
        }
        QFont big("Consolas");
        big.setPointSizeF(9.0 * scale);   // same size as every other HUD text
        big.setBold(bold);
        _readout->setFont(big);
        _readout->SetOutline(outline);
        for (HudButton* b : {_ccw, _stop, _cw, _go}) {
            b->setFont(font);
            b->SetHudFont(font);
            b->SetLook(backingPercent, outline);
        }
        _dial->SetHudMode(hudMode, backingPercent);
        _dial->setFixedSize(dialPx, dialPx);
    }

    // From the group's 100 ms tick: re-reads the controller and repaints only what changed.
    void Refresh() {
        if (_jogging && QGuiApplication::mouseButtons() == Qt::NoButton) StopJog();   // the release was lost (focus change, popup): the antenna must not keep turning
        const HudRotatorHooks* hooks = _hooks ? _hooks() : nullptr;
        const HudRotatorState s = hooks && hooks->state ? hooks->state() : HudRotatorState{};
        if (_primed && s.connected == _last.connected && s.demo == _last.demo && s.azimuthKnown == _last.azimuthKnown && s.azimuthDeg == _last.azimuthDeg &&
            s.hasTarget == _last.hasTarget && s.targetDeg == _last.targetDeg) {
            return;
        }
        _last = s;
        _primed = true;
        _dial->SetAzimuth(s.azimuthKnown, s.azimuthDeg);
        _dial->SetTargetAzimuth(s.hasTarget, s.targetDeg);
        _readout->setText(s.azimuthKnown ? QString("%1\xC2\xB0").arg(s.azimuthDeg) : QString::fromUtf8("\xE2\x80\x94"));
        for (HudButton* b : {_ccw, _stop, _cw, _go}) b->setEnabled(s.connected);
        if (!s.connected) _jogging = false;
    }

protected:
    // Nothing done on a rotator control may reach anything else: a click or drag on the dial, or on a button that is dimmed (not connected), is swallowed here,
    // so it can neither start dragging the HUD nor fall through to the spectrum underneath. A working button handles its own click.
    // Ctrl + drag still moves the item.
    bool eventFilter(QObject* watched, QEvent* event) override {
        bool ctrl = false;
        switch (event->type()) {
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonRelease:
        case QEvent::MouseButtonDblClick:
        case QEvent::MouseMove:
            ctrl = static_cast<QMouseEvent*>(event)->modifiers() & Qt::ControlModifier;
            break;
        case QEvent::Wheel:
            ctrl = static_cast<QWheelEvent*>(event)->modifiers() & Qt::ControlModifier;
            break;
        default:
            return QWidget::eventFilter(watched, event);
        }
        if (ctrl) return false;
        const auto* widget = qobject_cast<QWidget*>(watched);
        if (watched == _dial && _last.connected && (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick)) return false;   // the dial takes the click itself (click to aim)
        if (watched == _dial || (widget && !widget->isEnabled())) {
            event->accept();
            return true;
        }
        return false;
    }

    void hideEvent(QHideEvent* event) override {
        QWidget::hideEvent(event);
        StopJog();   // a held CCW / CW must not keep the antenna turning when the HUD goes away
    }

private:
    void StopJog() {
        if (!_jogging) return;
        _jogging = false;
        if (const HudRotatorHooks* hooks = _hooks ? _hooks() : nullptr) {
            if (hooks->stop) hooks->stop();
        }
    }
    void Jog(bool clockwise, bool on) {
        _jogging = on;
        if (const HudRotatorHooks* hooks = _hooks ? _hooks() : nullptr) {
            if (hooks->rotate) hooks->rotate(clockwise, on);
        }
    }
    void AskTarget() {
        const HudRotatorHooks* hooks = _hooks ? _hooks() : nullptr;
        if (!hooks || !hooks->goTo) return;
        const int start = _last.hasTarget ? _last.targetDeg : (_last.azimuthKnown ? _last.azimuthDeg : 0);
        bool ok = false;
        const int degrees = QInputDialog::getInt(this, "Rotator", QString::fromUtf8("Go to azimuth (degrees, 0-359):"), std::clamp(start, 0, 359), 0, 359, 1, &ok);
        if (ok) hooks->goTo(degrees);
    }

    std::function<const HudRotatorHooks*()> _hooks;
    bool _showDial;
    bool _showNumeric;
    HudTitle* _title = nullptr;
    HudTitle* _status = nullptr;
    HudTitle* _readout = nullptr;
    RotatorDialWidget* _dial = nullptr;
    HudButton* _ccw = nullptr;
    HudButton* _stop = nullptr;
    HudButton* _cw = nullptr;
    HudButton* _go = nullptr;
    HudRotatorState _last;
    bool _primed = false;
    bool _jogging = false;
};

static bool EscapeHeld() {
#ifdef Q_OS_WIN
    return (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
#else
    return false;
#endif
}

// ---- Drag and drop in the Custom Meters list -----------------------------------------------------------------------------------

constexpr const char* kRowMime = "application/x-hl2-custom-meter-row";

// A row of the list that other rows can be dropped on (the item lands before it, or after it when dropped on its lower half).
class DropRow : public QWidget {
public:
    explicit DropRow(QWidget* parent) : QWidget(parent) { setAcceptDrops(true); }
    std::function<void(int source, bool after)> onDrop;

protected:
    void dragEnterEvent(QDragEnterEvent* e) override {
        if (!e->mimeData()->hasFormat(kRowMime)) return;
        e->acceptProposedAction();
        _hot = true;
        update();
    }
    void dragMoveEvent(QDragMoveEvent* e) override {
        _after = e->position().y() > height() / 2.0;
        update();
        e->acceptProposedAction();
    }
    void dragLeaveEvent(QDragLeaveEvent*) override {
        _hot = false;
        update();
    }
    void dropEvent(QDropEvent* e) override {
        _hot = false;
        update();
        bool ok = false;
        const int source = e->mimeData()->data(kRowMime).toInt(&ok);
        e->acceptProposedAction();
        if (ok && onDrop) onDrop(source, e->position().y() > height() / 2.0);
    }
    void paintEvent(QPaintEvent* e) override {
        QWidget::paintEvent(e);
        if (!_hot) return;
        QPainter p(this);
        p.setPen(QPen(AccentColor(), 2));
        const int y = _after ? height() - 1 : 1;
        p.drawLine(0, y, width(), y);
    }

private:
    bool _hot = false;
    bool _after = false;
};

// The grip at the left of an item row: drag it onto another row to move the item there.
class DragHandle : public QLabel {
public:
    DragHandle(int index, QWidget* row, QWidget* parent) : QLabel(QString::fromUtf8("\xE2\x89\xA1"), parent), _index(index), _row(row) {
        setCursor(Qt::SizeAllCursor);
        setFixedWidth(18);
        setAlignment(Qt::AlignCenter);
    }

protected:
    void mousePressEvent(QMouseEvent* e) override { _start = e->pos(); }
    void mouseMoveEvent(QMouseEvent* e) override {
        if (!(e->buttons() & Qt::LeftButton) || (e->pos() - _start).manhattanLength() < QApplication::startDragDistance()) return;
        auto* mime = new QMimeData();
        mime->setData(kRowMime, QByteArray::number(_index));
        auto* drag = new QDrag(this);
        drag->setMimeData(mime);
        if (_row) drag->setPixmap(_row->grab().scaledToWidth(std::min(_row->width(), 420)));
        drag->exec(Qt::MoveAction);
    }

private:
    int _index;
    QWidget* _row;
    QPoint _start;
};

namespace {

// The HUDs that stand in for a window ("Change to a HUD"): what each holds and the size it starts at.
struct Single {
    const char* key;
    const char* title;
    int kind;
    int heightPx;
    int widthPx;
};
const Single singles[] = {
    {"decodes", "Digital Decodes", 6, 200, 520},   {"favorites", "VFO Favorites", 7, 200, 420},
    {"dxspots", "DX spots", 8, 200, 700},          {"txspectrum", "TX spectrum", 10, 220, 520},
    {"rotator", "Rotator", 11, 200, 280},          {"antenna", "Antenna switch", 12, 200, 280},
    {"amplifier", "Amplifier", 13, 200, 420},      {"shortwave", "Shortwave stations", 14, 200, 520},
    {"map", "Live map", 15, 180, 420},             {"beacon", "Beacon monitor", 16, 150, 420},
    {"freedv", "FreeDV Reporter", 17, 200, 520},   {"voicekeyer", "Voice keyer", 18, 200, 340},
    {"propmap", "Propagation map", 15, 260, 520},
    {"cwskimmer", "CW Skimmer", 22, 200, 620},
    {"heard", "Where I'm Heard", 23, 200, 700},     {"slices", "Slices", 24, 200, 520},
    {"txlog", "TX Log", 25, 200, 640},             {"reminders", "Reminders and events", 26, 200, 620},
    {"stats", "Logbook stats", 27, 200, 340},      {"captions", "Live captions", 28, 200, 640},
    {"camera", "Camera", 29, 240, 420},            {"youtube", "YouTube chat", 30, 420, 340},
    {"pskmap", "PSK Reporter map", 31, 380, 700},  {"ctlayout", "Loupedeck CT layout", 32, 420, 420},
    {"qsl", "QSL cards", 19, 200, 340},            {"rxeq", "RX1 graphic EQ", 3, 200, 420},
    {"rx2eq", "RX2 graphic EQ", 4, 200, 420},      {"txeq", "TX graphic EQ", 5, 200, 420},
    {"puresignal", "PureSignal", 37, 120, 420},     {"livecaptions", "Live captions board", 38, 160, 520},
    {"worldclock", "World clocks", 40, 360, 640},
    {"effectmeters", "Effect meters", 41, 170, 460},
    {"sysmonitor", "CPU and network monitor", 44, 300, 220},
    {"crossneedle", "Cross-needle power and SWR", 45, 300, 360},
    {"swrsweep", "Quick SWR sweep", 46, 160, 420},
    {"dab", "DAB Radio", 47, 420, 600},
    {"interface", "Audio interface panel", 42, 220, 760},
    {"interfacesolo", "Audio interface panel (Solo)", 43, 220, 520},
};

// "dial9" = the Tuning Dial's screen 9 on its own; below 0 = not a dial key.
int DialKeyView(const QString& key) {
    if (!key.startsWith(QLatin1String("dial"))) return -1;
    bool ok = false;
    const int view = key.mid(4).toInt(&ok);
    return ok && view >= 0 && view < kDialViewCount ? view : -1;
}

}  // namespace

HudScale CustomMeterGroupWindow::DefaultHudScale(const QString& groupId, const QString& title) {
    // The suggested HUDs (AddSuggestedGroups) are known by their titles.
    if (title == QLatin1String("Band and mode")) return {100, 360, 1.0};
    if (title == QLatin1String("Overload watch") || title == QLatin1String("Mic and compression")) return {100, 260, 1.0};
    if (groupId.startsWith(QLatin1String("winhud."))) {
        const QString key = groupId.mid(7);
        if (DialKeyView(key) >= 0) return {100, 240, 1.0};
        if (key == QLatin1String("txmeters")) return {75, 260, 1.0};   // thirteen meters: small enough to fit a spectrum
        if (key == QLatin1String("rxmeters") || key == QLatin1String("atr1000")) return {100, 260, 1.0};
        for (const Single& s : singles) {
            if (key == QLatin1String(s.key)) return {100, s.widthPx, 1.0};
        }
    }
    return {100, 280, 1.0};
}

// ---- One group's floating window ---------------------------------------------------------------------------------------------

CustomMeterGroupDisplay CustomMeterGroupWindow::ReadDisplay(const QString& groupId) {
    QSettings settings;
    CustomMeterGroupDisplay d;
    d.mode = std::clamp(settings.value("customMeters/groupMode/" + groupId, 0).toInt(), 0, 4);
    if (d.mode >= 3) {   // 3 and 4: shown inside the RX / TX Meters window (an own-window group as far as everything else is concerned)
        d.dock = d.mode - 2;
        d.mode = 0;
    }
    d.opacityPercent = std::clamp(settings.value("customMeters/groupOpacity/" + groupId, 85).toInt(), 20, 100);
    d.clickThrough = settings.value("customMeters/groupClickThrough/" + groupId, false).toBool();
    d.widthPx = std::clamp(settings.value("customMeters/groupWidth/" + groupId, 280).toInt(), kHudMinWidthPx, kHudMaxWidthPx);
    d.fontFamily = settings.value("customMeters/groupFont/" + groupId, QString()).toString();
    d.sizePercent = std::clamp(settings.value("customMeters/groupSize/" + groupId, 100).toInt(), kHudMinSizePercent, kHudMaxSizePercent);
    d.ownScale = std::clamp(settings.value("customMeters/groupOwnScale/" + groupId, 1.0).toDouble(), 0.1, 10.0);
    d.titlePercent = 100;   // the "Title size" choice was removed (2026-12-08): an old saved value must not stay stuck
    d.meterStyle = settings.value("customMeters/groupStyle/" + groupId, QString()).toString();
    if (!MeterWidget::AvailableStyles().contains(d.meterStyle)) d.meterStyle.clear();   // a removed style: the app's
    d.backingPercent = std::clamp(settings.value("customMeters/groupBacking/" + groupId, 35).toInt(), 0, 80);
    d.onTopOfAll = settings.value("customMeters/groupTopMost/" + groupId, false).toBool();
    d.showWhen = std::clamp(settings.value("customMeters/groupShowWhen/" + groupId, 0).toInt(), 0, 2);
    d.lockItems = settings.value("customMeters/groupLockItems/" + groupId, false).toBool();
    d.lockPosition = settings.value("customMeters/groupLockPosition/" + groupId, false).toBool();
    d.freeDesktop = settings.value("customMeters/groupFreeDesktop/" + groupId, true).toBool();   // on unless switched off
    // Developer aid: HL2_HUD_PREVIEW=<meter style> shows every group as a HUD over RX1 in that style with test values (HL2_HUD_SIZE=<percent>
    // sets the size); nothing is written to the settings.
    if (qEnvironmentVariableIsSet("HL2_HUD_PREVIEW")) {
        d.mode = 1;
        d.showWhen = 0;
        d.opacityPercent = 100;
        d.meterStyle = qEnvironmentVariable("HL2_HUD_PREVIEW");
        if (qEnvironmentVariableIsSet("HL2_HUD_SIZE")) d.sizePercent = std::clamp(qEnvironmentVariableIntValue("HL2_HUD_SIZE"), 50, 400);
    }
    return d;
}

CustomMeterGroupWindow::CustomMeterGroupWindow(const QString& groupId, CustomMeterSourceLookup lookup, CustomMeterAnchorLookup anchors,
                                               CustomMeterTxLookup txActive, std::function<void()> onUserClosed, QWidget* parent)
    : QMainWindow(parent), _groupId(groupId), _lookup(std::move(lookup)), _anchors(std::move(anchors)), _txActive(std::move(txActive)),
      _onUserClosed(std::move(onUserClosed)) {
    _preview = qEnvironmentVariableIsSet("HL2_HUD_PREVIEW");
    MarkAsPanel(this);
    setProperty("HudStyle", true);
    setStyleSheet(PanelStyleSheet(true));
    resize(360, 120);
    _content = new QWidget(this);
    _contentGuard = _content;
    // The right-click menu is caught on the content, not the window: the content moves into the RX / TX Meters window when the group is docked there.
    // Items with a right-click menu of their own (band buttons, the rotator dial) take the click first, so theirs still opens.
    _content->installEventFilter(this);
    _layout = new QVBoxLayout(_content);
    setCentralWidget(_content);

    _timer = new QTimer(this);
    _timer->setInterval(100);
    connect(_timer, &QTimer::timeout, this, [this] { Tick(); });
    _timer->start();

    _grip = new HudResizeGrip({[this] { BeginResize(); }, [this](QPoint drag) { DragResize(drag); }, [this](bool moved) { EndResize(moved); },
                               [this] { QTimer::singleShot(0, this, [this] { ResetSize(); }); }},   // after the click: it rebuilds this window
                              this);
    _grip->hide();
    _resizeTimer = new QTimer(this);
    _resizeTimer->setInterval(40);
    connect(_resizeTimer, &QTimer::timeout, this, [this] {
        if (_resizePending) ApplyResize();
    });

    QSettings settings;
    if (settings.contains(GroupGeometryKey(_groupId))) restoreGeometry(settings.value(GroupGeometryKey(_groupId)).toByteArray());
    KeepOnAScreen(this);
    _display = ReadDisplay(_groupId);
    const QPointF saved = settings.value("customMeters/groupHudPos/" + _groupId, QPointF(0.02, 0.05)).toPointF();
    _hudX = saved.x();
    _hudY = saved.y();
    _hudPlaced = settings.contains("customMeters/groupHudPos/" + _groupId);
    _deskPlaced = settings.contains("customMeters/groupDesktopPos/" + _groupId);
    _deskPos = settings.value("customMeters/groupDesktopPos/" + _groupId).toPoint();
}

void CustomMeterGroupWindow::SetContent(const QString& title, const std::vector<CustomMeterItem>& meters) {
    setWindowTitle(title);
    _items = meters;
    _meters.clear();
    _strips.clear();
    _eqViews.clear();
    ReleaseSpectra();   // before the old items are deleted: the TX spectrum must not go down with them
    _spectra.clear();
    _rotators.clear();
    _antennas.clear();
    _amps.clear();
    _maps.clear();
    _beacons.clear();
    _keyers.clear();
    _views.clear();
    _qsls.clear();
    _sstvs.clear();
    _lists.clear();
    while (QLayoutItem* child = _layout->takeAt(0)) {
        if (QWidget* w = child->widget()) {
            w->hide();
            w->deleteLater();
        }
        delete child;
    }
    if (_items.empty()) {
        _layout->addWidget(new QLabel("No meters in this group yet. Add some in Settings > Display > Custom Meters.", _content));
        auto* deleteEmpty = new QPushButton("Delete this empty group", _content);   // a leftover empty window can be removed from here, without hunting for it in the list
        deleteEmpty->setCursor(Qt::PointingHandCursor);
        connect(deleteEmpty, &QPushButton::clicked, this, [this] {
            const QString id = _groupId;
            if (_onDeleteEmpty) QTimer::singleShot(0, this, [this, id] { if (_onDeleteEmpty) _onDeleteEmpty(id); });   // after the click: removing it closes this window
        });
        _layout->addWidget(deleteEmpty);
    }
    for (const auto& item : _items) {
        if (tabledata::IsQslKind(item.kind)) {   // the QSL card show
            auto* qsl = new HudQslItem(item, _content);
            _layout->addWidget(qsl);
            _qsls.resize(_meters.size(), nullptr);   // this item's slot is the next index
            _qsls.push_back(qsl);
            _meters.push_back(nullptr);
            _strips.push_back(nullptr);
            _eqViews.push_back(nullptr);
            _lists.push_back(nullptr);
            _spectra.push_back(nullptr);
            _rotators.push_back(nullptr);
            _antennas.push_back(nullptr);
            _amps.push_back(nullptr);
            continue;
        }
        if (tabledata::IsSstvKind(item.kind)) {   // the SSTV picture
            auto* sstv = new HudSstvItem(item, _content);
            _layout->addWidget(sstv);
            _sstvs.resize(_meters.size(), nullptr);   // this item's slot is the next index
            _sstvs.push_back(sstv);
            _meters.push_back(nullptr);
            _strips.push_back(nullptr);
            _eqViews.push_back(nullptr);
            _lists.push_back(nullptr);
            _spectra.push_back(nullptr);
            _rotators.push_back(nullptr);
            _antennas.push_back(nullptr);
            _amps.push_back(nullptr);
            continue;
        }
        if (tabledata::IsPureSignalKind(item.kind)) {   // the PureSignal badge
            auto* badge = new HudPsItem(item, _content);
            _layout->addWidget(badge);
            _meters.push_back(nullptr);
            _strips.push_back(nullptr);
            _eqViews.push_back(nullptr);
            _lists.push_back(nullptr);
            _spectra.push_back(nullptr);
            _rotators.push_back(nullptr);
            _antennas.push_back(nullptr);
            _amps.push_back(nullptr);
            continue;
        }
        if (tabledata::IsViewKind(item.kind)) {   // camera, YouTube chat, PSK Reporter map
            HudViewItem* view = item.kind == 42 || item.kind == 43 ? static_cast<HudViewItem*>(new HudInterfaceItem(item, _viewHooks, [this] { return _display.mode == 2 ? 2 : 1; }, _content))
                                : item.kind == 47 ? static_cast<HudViewItem*>(new HudDabItem(item, _viewHooks, _content))
                                : item.kind == 46 ? static_cast<HudViewItem*>(new HudQuickSwrItem(item, _viewHooks, _content))
                                : item.kind == 45 ? static_cast<HudViewItem*>(new HudCrossNeedleItem(item, _viewHooks, _content))
                                : item.kind == 44 ? static_cast<HudViewItem*>(new HudSystemMonitorItem(item, _viewHooks, _content))
                                : item.kind == 41 ? static_cast<HudViewItem*>(new HudEffectMetersItem(item, _viewHooks, _content))
                                : item.kind == 40 ? static_cast<HudViewItem*>(new HudWorldClockItem(item, _viewHooks, _content))
                                : item.kind == 39 ? static_cast<HudViewItem*>(new HudDialItem(item, _viewHooks, _content))
                                : item.kind == 38 ? static_cast<HudViewItem*>(new HudCaptionsItem(item, _viewHooks, _content))
                                : item.kind == 37 ? static_cast<HudViewItem*>(new HudPsBoardItem(item, _viewHooks, _content))
                                : item.kind == 36 ? static_cast<HudViewItem*>(new HudDxBoardItem(item, _viewHooks, _content))
                                : item.kind == 35 ? static_cast<HudViewItem*>(new HudDecodeBoardItem(item, _viewHooks, _content))
                                : item.kind == 34 ? static_cast<HudViewItem*>(new HudRxBoardItem(item, _viewHooks, _content))
                                : item.kind == 33 ? static_cast<HudViewItem*>(new HudTxBoardItem(item, _viewHooks, _content))
                                : item.kind == 29 ? static_cast<HudViewItem*>(new HudCameraItem(item, _viewHooks, _content))
                                : item.kind == 32 ? static_cast<HudViewItem*>(new HudCtItem(item, _viewHooks, _content))
                                                  : static_cast<HudViewItem*>(new HudPageItem(item, _viewHooks, _content));
            if (auto* dab = dynamic_cast<HudDabItem*>(view)) {
                dab->SetRefitHandler([this] {
                    if (_display.mode != 0) QTimer::singleShot(0, this, [this] { FitHud(); });   // the equaliser shown or put away
                });
            }
            if (auto* meters = dynamic_cast<HudEffectMetersItem*>(view)) {
                meters->SetRefitHandler([this] {
                    if (_display.mode != 0) QTimer::singleShot(0, this, [this] { FitHud(); });   // fewer or more meters: fit the HUD to them
                });
            }
            if (auto* panel = dynamic_cast<HudInterfaceItem*>(view)) {
                panel->SetRefitHandler([this] {
                    if (_display.mode != 0) QTimer::singleShot(0, this, [this] { FitHud(); });
                });
            }
            if (auto* tx = dynamic_cast<HudTxBoardItem*>(view)) {
                tx->SetRefitHandler([this] {
                    if (_display.mode != 0) QTimer::singleShot(0, this, [this] { FitHud(); });   // another meter layout: fit the HUD to its height
                });
            }
            if (auto* rx = dynamic_cast<HudRxBoardItem*>(view)) {
                rx->SetRefitHandler([this] {
                    if (_display.mode != 0) QTimer::singleShot(0, this, [this] { FitHud(); });
                });
            }
            if (auto* clocks = dynamic_cast<HudWorldClockItem*>(view)) {
                clocks->SetRefitHandler([this] {
                    if (_display.mode != 0) QTimer::singleShot(0, this, [this] { FitHud(); });
                });
            }
            if (auto* needles = dynamic_cast<HudCrossNeedleItem*>(view)) {
                needles->SetRefitHandler([this] {
                    if (_display.mode != 0) QTimer::singleShot(0, this, [this] { FitHud(); });
                });
            }
            if (auto* monitor = dynamic_cast<HudSystemMonitorItem*>(view)) {
                monitor->SetRefitHandler([this] {
                    if (_display.mode != 0) QTimer::singleShot(0, this, [this] { FitHud(); });
                });
            }
            _layout->addWidget(view);
            _views.resize(_meters.size(), nullptr);   // this item's slot is the next index
            _views.push_back(view);
            _meters.push_back(nullptr);
            _strips.push_back(nullptr);
            _eqViews.push_back(nullptr);
            _lists.push_back(nullptr);
            _spectra.push_back(nullptr);
            _rotators.push_back(nullptr);
            _antennas.push_back(nullptr);
            _amps.push_back(nullptr);
            continue;
        }
        if (tabledata::IsVoiceKeyerKind(item.kind)) {   // the voice keyer
            auto* keyer = new HudVoiceKeyerItem(item, _voiceKeyerHooks, _content);
            _layout->addWidget(keyer);
            _keyers.resize(_meters.size(), nullptr);   // this item's slot is the next index
            _keyers.push_back(keyer);
            _meters.push_back(nullptr);
            _strips.push_back(nullptr);
            _eqViews.push_back(nullptr);
            _lists.push_back(nullptr);
            _spectra.push_back(nullptr);
            _rotators.push_back(nullptr);
            _antennas.push_back(nullptr);
            _amps.push_back(nullptr);
            continue;
        }
        if (tabledata::IsBeaconKind(item.kind)) {   // the beacon monitor
            auto* beacon = new HudBeaconItem(item, _beaconHooks, _content);
            _layout->addWidget(beacon);
            _beacons.resize(_meters.size(), nullptr);   // this item's slot is the next index
            _beacons.push_back(beacon);
            _meters.push_back(nullptr);
            _strips.push_back(nullptr);
            _eqViews.push_back(nullptr);
            _lists.push_back(nullptr);
            _spectra.push_back(nullptr);
            _rotators.push_back(nullptr);
            _antennas.push_back(nullptr);
            _amps.push_back(nullptr);
            continue;
        }
        if (tabledata::IsMapKind(item.kind)) {   // the live map
            const int indexInGroup = static_cast<int>(_meters.size());   // this item's place in the group (the vectors are filled in step with the items)
            auto* map = new HudMapItem(item, _mapHooks, [this, indexInGroup](int type) { if (_onMapType) _onMapType(_groupId, indexInGroup, type); }, _content);
            _layout->addWidget(map);
            _maps.resize(_meters.size(), nullptr);   // this item's slot is the next index
            _maps.push_back(map);
            _meters.push_back(nullptr);
            _strips.push_back(nullptr);
            _eqViews.push_back(nullptr);
            _lists.push_back(nullptr);
            _spectra.push_back(nullptr);
            _rotators.push_back(nullptr);
            _antennas.push_back(nullptr);
            _amps.push_back(nullptr);
            continue;
        }
        if (tabledata::IsAmplifierKind(item.kind)) {   // the amplifier
            auto* amp = new HudAmplifierItem(item, _amplifierHooks, _content);
            if (_groupId == QLatin1String("winhud.amplifier")) amp->FollowLayout();
            _layout->addWidget(amp);
            _meters.push_back(nullptr);
            _strips.push_back(nullptr);
            _eqViews.push_back(nullptr);
            _lists.push_back(nullptr);
            _spectra.push_back(nullptr);
            _rotators.push_back(nullptr);
            _antennas.push_back(nullptr);
            _amps.push_back(amp);
            continue;
        }
        if (tabledata::IsAntennaKind(item.kind)) {   // the antenna switch
            auto* antenna = new HudAntennaItem(item, _antennaHooks, _content);
            _layout->addWidget(antenna);
            _meters.push_back(nullptr);
            _strips.push_back(nullptr);
            _eqViews.push_back(nullptr);
            _lists.push_back(nullptr);
            _spectra.push_back(nullptr);
            _rotators.push_back(nullptr);
            _antennas.push_back(antenna);
            _amps.push_back(nullptr);
            continue;
        }
        if (tabledata::IsRotatorKind(item.kind)) {   // the rotator
            auto* rotator = new HudRotatorItem(item, _rotatorHooks, _content);
            _layout->addWidget(rotator);
            _meters.push_back(nullptr);
            _strips.push_back(nullptr);
            _eqViews.push_back(nullptr);
            _lists.push_back(nullptr);
            _spectra.push_back(nullptr);
            _rotators.push_back(rotator);
            _antennas.push_back(nullptr);
            _amps.push_back(nullptr);
            continue;
        }
        if (tabledata::IsSpectrumKind(item.kind)) {   // the TX spectrum
            auto* spectrum = new HudSpectrumItem(item.title, _spectrumHooks, _content);
            _layout->addWidget(spectrum);
            _meters.push_back(nullptr);
            _strips.push_back(nullptr);
            _eqViews.push_back(nullptr);
            _lists.push_back(nullptr);
            _spectra.push_back(spectrum);
            _rotators.push_back(nullptr);
            _antennas.push_back(nullptr);
            _amps.push_back(nullptr);
            continue;
        }
        if (tabledata::IsListKind(item.kind)) {   // a list: Digital Decodes, VFO Favorites or DX spots
            auto* list = new HudListWidget(item, _listHooks, _content);
            _layout->addWidget(list);
            _meters.push_back(nullptr);
            _strips.push_back(nullptr);
            _eqViews.push_back(nullptr);
            _lists.push_back(list);
            _spectra.push_back(nullptr);
            _rotators.push_back(nullptr);
            _antennas.push_back(nullptr);
            _amps.push_back(nullptr);
            continue;
        }
        if (tabledata::IsEqKind(item.kind)) {   // a graphic EQ
            auto* view = new EqStyleWidget(_content);
            if (const HudEqHooks* hooks = _eqHooks ? _eqHooks() : nullptr) {
                if (hooks->bind) hooks->bind(view, item.kind);
            }
            view->SetStyle(static_cast<EqStyleWidget::Style>(std::clamp(item.eqStyle, 0, EqStyleWidget::kStyleCount - 1)));
            view->SetGradientFills(item.eqGradient);
            view->SetAnimate(item.eqAnimate);
            view->setMinimumSize(240, item.heightPx);
            view->setMaximumHeight(item.heightPx);
            view->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);   // the width follows the HUD's own width, not the EQ's own preferred 640 px
            // A title above the EQ says which one it is (RX1, RX2 or TX); it moves with the EQ as one item.
            auto* box = new QWidget(_content);
            box->setAttribute(Qt::WA_TranslucentBackground);
            auto* boxLayout = new QVBoxLayout(box);
            boxLayout->setContentsMargins(0, 0, 0, 0);
            boxLayout->setSpacing(16);
            view->setParent(box);
            if (!item.title.isEmpty()) {
                auto* eqTitle = new HudTitle(item.title, box, true);
                eqTitle->SetTextAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
                boxLayout->addWidget(eqTitle);
            }
            boxLayout->addWidget(view);
            _layout->addWidget(box);
            _meters.push_back(nullptr);
            _strips.push_back(nullptr);
            _eqViews.push_back(view);
            _lists.push_back(nullptr);
            _spectra.push_back(nullptr);
            _rotators.push_back(nullptr);
            _antennas.push_back(nullptr);
            _amps.push_back(nullptr);
            continue;
        }
        if (item.kind != 0) {   // a row of band or mode buttons
            auto* strip = new HudChoiceStrip(item.kind, item.title, _choiceHooks, _content);
            strip->SetChangedHandler([this] {
                if (_display.mode != 0) QTimer::singleShot(0, this, [this] { FitHud(); });   // the buttons wrapped differently: fit the HUD to them
            });
            strip->SetToggles(item.toggles);
            strip->SetGrid(item.columns, item.rows, item.fillDown);
            _layout->addWidget(strip);
            _meters.push_back(nullptr);
            _strips.push_back(strip);
            _eqViews.push_back(nullptr);
            _lists.push_back(nullptr);
            _spectra.push_back(nullptr);
            _rotators.push_back(nullptr);
            _antennas.push_back(nullptr);
            _amps.push_back(nullptr);
            continue;
        }
        MeterWidget* meter = MakeCustomMeter(item, _content, _lookup(item.source) == nullptr);
        _layout->addWidget(meter);
        _meters.push_back(meter);
        _strips.push_back(nullptr);
        _eqViews.push_back(nullptr);
        _lists.push_back(nullptr);
        _spectra.push_back(nullptr);
        _rotators.push_back(nullptr);
        _antennas.push_back(nullptr);
        _amps.push_back(nullptr);
    }
    _layout->addStretch(1);
    if (isVisible()) AcquireSpectra();
    // New widgets are only polished by the HUD's style sheet when they are first shown, which can undo the look just given to them: apply the
    // group's current look now and once more when the event loop has polished them, so a change to a group's contents follows Opacity/Backing at once.
    _display = ReadDisplay(_groupId);
    setWindowOpacity(_display.mode != 0 ? _display.opacityPercent / 100.0 : 1.0);
    StyleMeters();
    if (_display.mode != 0) FitHud();
    QTimer::singleShot(0, this, [this] {
        StyleMeters();
        if (_display.mode != 0) FitHud();
    });
}

// The accent preset a HUD's headings use: RX1's (the panels' accent) over RX1, RX2's over RX2; empty for an own window.
QString CustomMeterGroupWindow::HudAccentName() const {
    if (_display.mode == 1) return PanelAccentPresetName();
    if (_display.mode == 2) return QSettings().value("gui/accentColorPresetRx2", CurrentAccentPresetName()).toString();
    return QString();
}

void CustomMeterGroupWindow::StyleMeters() {
    if (_contentGuard) _content->setProperty("hudTitlePercent", _display.titlePercent);   // read by the headings; also marks the meters as a group's own
    const QString hudAccent = HudAccentName();
    if (property("HudAccentPreset").toString() != hudAccent) {
        setProperty("HudAccentPreset", hudAccent);
        for (QWidget* child : findChildren<QWidget*>()) child->update();
    }
    for (size_t i = 0; i < _meters.size() && i < _items.size(); ++i) {
        const CustomMeterItem& item = _items[i];   // a meter's own font and size win over the group's
        if (!_meters[i]) {   // band / mode buttons, a graphic EQ or a list
            if (i < _lists.size() && _lists[i]) _lists[i]->SetTitlePercent(_display.titlePercent);
            if (i < _lists.size() && _lists[i]) _lists[i]->Style(_display.fontFamily, kHudBoldText, _display.sizePercent / 100.0, _display.mode != 0 ? _display.backingPercent : 0, kHudTextOutline, _display.mode != 0);
            if (i < _rotators.size() && _rotators[i]) {
                const int dial = _display.mode != 0 ? std::min(std::max(100, static_cast<int>(std::lround(item.heightPx * _display.sizePercent / 100.0))), std::max(100, _display.widthPx - 8)) : item.heightPx;   // never wider than the HUD
                _rotators[i]->Style(_display.fontFamily, kHudBoldText, _display.sizePercent / 100.0, _display.mode != 0 ? _display.backingPercent : 0, kHudTextOutline, _display.mode != 0, dial);
            }
            if (i < _antennas.size() && _antennas[i]) _antennas[i]->Style(_display.fontFamily, kHudBoldText, _display.sizePercent / 100.0, _display.mode != 0 ? _display.backingPercent : 0, kHudTextOutline, _display.mode != 0);
            if (i < _amps.size() && _amps[i]) _amps[i]->Style(_display.fontFamily, kHudBoldText, _display.sizePercent / 100.0, _display.mode != 0 ? _display.backingPercent : 0, kHudTextOutline);
            if (i < _qsls.size() && _qsls[i]) _qsls[i]->Style(_display.fontFamily, kHudBoldText, _display.sizePercent / 100.0, kHudTextOutline, _display.mode != 0,
                                                  _display.mode != 0 ? std::max(60, static_cast<int>(std::lround(item.heightPx * _display.sizePercent / 100.0))) : item.heightPx);
            if (i < _sstvs.size() && _sstvs[i]) _sstvs[i]->Style(_display.fontFamily, kHudBoldText, _display.sizePercent / 100.0, kHudTextOutline, _display.mode != 0,
                                                  _display.mode != 0 ? std::max(60, static_cast<int>(std::lround(item.heightPx * _display.sizePercent / 100.0))) : item.heightPx);
            if (i < _keyers.size() && _keyers[i]) _keyers[i]->Style(_display.fontFamily, kHudBoldText, _display.sizePercent / 100.0, _display.mode != 0 ? _display.backingPercent : 0, kHudTextOutline, _display.mode != 0);
            if (i < _beacons.size() && _beacons[i]) _beacons[i]->Style(_display.fontFamily, kHudBoldText, _display.sizePercent / 100.0, _display.mode != 0 ? _display.backingPercent : 0, kHudTextOutline, _display.mode != 0,
                                                   _display.mode != 0 ? static_cast<int>(std::lround(item.heightPx * _display.sizePercent / 100.0)) : item.heightPx);
            if (i < _views.size() && _views[i]) _views[i]->Style(_display.fontFamily, kHudBoldText, _display.sizePercent / 100.0, kHudTextOutline,
                                                  _display.mode != 0 ? std::max(60, static_cast<int>(std::lround(item.heightPx * _display.sizePercent / 100.0))) : item.heightPx);
            if (i < _maps.size() && _maps[i]) {
                const int h = _display.mode != 0 ? std::max(60, static_cast<int>(std::lround(item.heightPx * _display.sizePercent / 100.0))) : item.heightPx;
                _maps[i]->Style(_display.fontFamily, kHudBoldText, _display.sizePercent / 100.0, kHudTextOutline, h);
            }
            if (i < _spectra.size() && _spectra[i]) {
                const int h = _display.mode != 0 ? std::max(80, static_cast<int>(std::lround(item.heightPx * _display.sizePercent / 100.0))) : item.heightPx;
                _spectra[i]->Style(_display.fontFamily, kHudBoldText, _display.sizePercent / 100.0, kHudTextOutline, h, _display.mode != 0, _display.backingPercent);
            }
            if (i < _eqViews.size() && _eqViews[i]) {
                _eqViews[i]->SetHudBacking(_display.mode != 0 ? _display.backingPercent : -1);
                if (_display.mode != 0) {   // the HUD's Size scales the EQ as a whole: its height and everything drawn in it (text, bars, margins)
                    const int h = std::max(60, static_cast<int>(std::lround(item.heightPx * _display.sizePercent / 100.0)));
                    _eqViews[i]->setMinimumHeight(h);
                    _eqViews[i]->setMaximumHeight(h);
                    _eqViews[i]->SetViewScale(h / 220.0);
                } else {
                    _eqViews[i]->setMinimumHeight(item.heightPx);
                    _eqViews[i]->setMaximumHeight(item.heightPx);
                    _eqViews[i]->SetViewScale(item.heightPx / 220.0);
                }
                HudTitle* title = nullptr;
                if (QWidget* box = _eqViews[i]->parentWidget()) {
                    for (QObject* child : box->children()) {
                        if ((title = dynamic_cast<HudTitle*>(child)) != nullptr) break;
                    }
                }
                if (title) {
                    QFont font = _display.fontFamily.isEmpty() ? QFont("Segoe UI") : QFont(_display.fontFamily);
                    font.setPointSizeF(9.0 * _display.sizePercent / 100.0);
                    font.setBold(kHudBoldText);
                    title->setFont(font);
                    title->SetOutline(kHudTextOutline);
                }
                if (_display.mode != 0) {
                    QPalette palette = _eqViews[i]->palette();
                    palette.setColor(QPalette::WindowText, QColor("#e8f4ff"));
                    _eqViews[i]->setPalette(palette);
                }
            }
            if (i < _strips.size() && _strips[i]) {
                _strips[i]->SetRx(_display.mode == 2 ? 2 : 1);
                const QMargins m = _layout ? _layout->contentsMargins() : QMargins();
                _strips[i]->SetTargetWidth(_display.mode != 0 ? std::max(0, _display.widthPx - m.left() - m.right()) : 0);
                _strips[i]->Style(_display.fontFamily, kHudBoldText, _display.sizePercent / 100.0, _display.mode != 0 ? _display.backingPercent : 0, kHudTextOutline);
            }
            continue;
        }
        _meters[i]->SetFontFamily(item.ownFont ? item.fontFamily : _display.fontFamily);
        _meters[i]->SetFontBold(kHudBoldText);
        _meters[i]->SetTitlePercent(_display.titlePercent);
        _meters[i]->SetUiScale((item.ownFont ? item.sizePercent * _display.ownScale : static_cast<double>(_display.sizePercent)) / 100.0);
        _meters[i]->SetStyleOverride(item.style.isEmpty() ? _display.meterStyle : item.style);
        _meters[i]->SetTextOutline(kHudTextOutline);
        _meters[i]->SetAccentPresetOverride(hudAccent);
        _meters[i]->SetBacking(_display.mode != 0 ? _display.backingPercent : 0);
    }
    if (!_contentGuard) return;
    for (QLabel* label : _content->findChildren<QLabel*>()) {   // a changed Title size, where no other font changed
        if (auto* heading = dynamic_cast<HudTitle*>(label)) heading->KeepTitleSize();
    }
}

void CustomMeterGroupWindow::SetWanted(bool wanted) {
    _wanted = wanted;
    UpdateVisibility();
}

// Own window: shown whenever wanted. HUD: shown while wanted and the spectrum it sits on is on screen.
void CustomMeterGroupWindow::UpdateVisibility() {
    bool show = _wanted;
    if (show && _display.showWhen != 0 && !_preview) {   // only while transmitting / only while receiving
        const bool transmitting = _txActive && _txActive();
        show = (_display.showWhen == 1) ? transmitting : !transmitting;
    }
    if (_display.dock != 0) {   // inside the RX / TX Meters window: the content moves there while wanted, and this window itself stays hidden
        QWidget* host = (show && _dockHost) ? _dockHost(_display.dock) : nullptr;
        if (host) EmbedInto(host);
        else Unembed();
        if (isVisible()) hide();
        return;
    }
    if (_dockedTo) Unembed();   // it was docked and is not any more
    if (MeterWindowsAway()) show = false;   // console performance mode
    if (show && _display.mode != 0 && HudsSuspended()) show = false;   // the Antenna Designer or Analyzer is open: every HUD stays off meanwhile
    if (show && _display.mode != 0 && _display.onTopOfAll && SettingsInFront()) show = false;   // a HUD kept in front of every program would cover the Settings window
    if (show && _display.mode != 0) {
        QWidget* anchor = _anchors ? _anchors(_display.mode) : nullptr;
        show = anchor && anchor->isVisible();
    }
    if (show && !isVisible()) {
        if (_display.mode != 0) PositionOnAnchor();
        QMainWindow::show();
        if (_display.mode == 0) raise();
    } else if (!show && isVisible()) {
        hide();
    }
}

bool CustomMeterGroupWindow::DockedVisible() const { return _dockedTo && _contentGuard && _content->isVisible(); }

void CustomMeterGroupWindow::EmbedInto(QWidget* host) {
    if (!host || !_contentGuard) return;
    if (_dockedTo == host) return;
    auto* hostLayout = qobject_cast<QVBoxLayout*>(host->layout());
    if (!hostLayout) return;
    if (_dockedTo) Unembed();
    hostLayout->addWidget(_content);   // (moves the content out of this window's central slot into the row)
    _dockedTo = host;
    _content->setMinimumWidth(0);
    _content->show();
    const bool wasHidden = host->isHidden();
    host->show();
    if (wasHidden) {   // the first group in: the window grows by the height of it, so the meters above keep their room
        if (QWidget* top = host->window()) top->resize(top->width(), top->height() + _content->sizeHint().height() + 8);
    }
    StyleMeters();
}

void CustomMeterGroupWindow::Unembed() {
    if (!_dockedTo || !_contentGuard) {
        _dockedTo.clear();
        return;
    }
    ReleaseSpectra();
    QWidget* host = _dockedTo;
    _dockedTo.clear();
    _content->hide();
    setCentralWidget(_content);   // back in this group's own window
    _content->show();
    if (host->layout() && host->layout()->count() == 0) host->hide();
}

void CustomMeterGroupWindow::ApplyDisplay() {
    _display = ReadDisplay(_groupId);
    const bool hud = _display.mode != 0;
    // Window flags and the see-through background only take effect on a new native window: hide, change, show again below.
    _noGeometrySave = true;   // this hide is a rebuild, not the user closing the window: its position must not be saved (a HUD's is not an own-window position)
    hide();
    _noGeometrySave = false;
    Qt::WindowFlags flags = hud ? (Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus) : Qt::Window;   // a click on a HUD must not take the focus from the main window (its title bar and the stacking order flickered)
    if (hud && _display.clickThrough) flags |= Qt::WindowTransparentForInput;
    if (hud && _display.onTopOfAll) flags |= Qt::WindowStaysOnTopHint;   // in front of every program
    setWindowFlags(flags);
    setAttribute(Qt::WA_TranslucentBackground, hud);
    setAttribute(Qt::WA_ShowWithoutActivating, hud);
    setWindowOpacity(hud ? _display.opacityPercent / 100.0 : 1.0);
    if (hud) {
        // A HUD has no panel behind it: only the meters show.
        setStyleSheet("QMainWindow, QWidget { background: transparent; } QLabel { color: #e8f4ff; }");
        _content->setMinimumWidth(_display.widthPx);
        FitHud();
    } else {
        setStyleSheet(PanelStyleSheet(true));
        _content->setMinimumWidth(0);
    }
    StyleMeters();   // after the style sheet, so the backing and colours just set are not undone by it
    if (hud) FitHud();   // the EQ heights depend on the group's size, which StyleMeters has only just applied
    UpdateVisibility();
    if (!_spotLayer) _spotLayer = new HudSpotLayer(this);
    _spotLayer->SetOn(hud);
    if (hud) QTimer::singleShot(0, this, [this] { FitHud(); });   // and once more when shown: cards take their height from their width only then
}

void CustomMeterGroupWindow::PositionOnAnchor() {
    if (_display.freeDesktop && _deskPlaced) {
        // Placed by screen position: put there when it is shown and then left alone (the spectrum moving or resizing does not move it). A saved place no screen
        // shows any more (a monitor unplugged) falls back to the place on the spectrum.
        bool onScreen = false;
        for (const QScreen* screen : QGuiApplication::screens()) {
            if (screen->geometry().adjusted(0, 0, -40, -40).contains(_deskPos)) onScreen = true;
        }
        if (onScreen) {
            if (!isVisible() && pos() != _deskPos) move(_deskPos);
            return;
        }
    }
    QWidget* anchor = _anchors ? _anchors(_display.mode) : nullptr;
    if (!anchor || !anchor->isVisible()) return;
    const QPoint origin = anchor->mapToGlobal(QPoint(0, 0));
    int x = origin.x() + static_cast<int>(_hudX * anchor->width());
    int y = origin.y() + static_cast<int>(_hudY * anchor->height());
    x = std::clamp(x, origin.x(), std::max(origin.x(), origin.x() + anchor->width() - width()));
    y = std::clamp(y, origin.y(), std::max(origin.y(), origin.y() + anchor->height() - height()));
    if (pos() != QPoint(x, y)) move(x, y);
}

void CustomMeterGroupWindow::Tick() {
    UpdateGrip();
    if (_wanted) {
        UpdateVisibility();   // also follows the transmit / receive choice
        if (_display.mode != 0 && isVisible() && !_dragging && !_grip->Dragging()) PositionOnAnchor();
        // Stay in front of the program's other floating windows (a window clicked afterwards would otherwise cover the HUD). Only while this
        // program is the active one, so the HUD never pops up over another program.
        if (isVisible() && !_dragging && !_grip->Dragging() && !QApplication::activePopupWidget() && QGuiApplication::applicationState() == Qt::ApplicationActive && !SettingsInFront() && (++_raiseTicks % 10) == 0) raise();   // about once a second
    }
    if (_dockedTo && !_contentGuard) _dockedTo.clear();   // the window it was docked in is gone, and the meters with it
    if (!isVisible() && !DockedVisible()) return;
    // An accent colour was changed in Settings while the HUD is showing. Asked every half second, not every tick: the name comes from
    // the registry.
    if (_stripTick % 5 == 0 && property("HudAccentPreset").toString() != HudAccentName()) StyleMeters();
    ++_stripTick;
    AcquireSpectra();   // an item that found the TX spectrum held by another HUD asks again (it is free once that HUD hides or is rebuilt)
    for (size_t i = 0; i < _items.size() && i < _meters.size(); ++i) {
        if (!_meters[i]) {   // band / mode buttons
            if (i < _lists.size() && _lists[i]) _lists[i]->Refresh();
            if (i < _rotators.size() && _rotators[i]) _rotators[i]->Refresh();
            if (i < _antennas.size() && _antennas[i]) _antennas[i]->Refresh();
            if (i < _amps.size() && _amps[i]) {
                _amps[i]->Refresh();
                if (_amps[i]->TakeLayoutChange()) {
                    const AmpLook look = SavedAmpLook();
                    const bool wide = look == AmpLook::Strip || look == AmpLook::Safety;
                    if (wide && _display.widthPx < 480) _display.widthPx = 520;
                    if (!wide && _display.widthPx > 460) _display.widthPx = 300;
                    QSettings().setValue("customMeters/groupWidth/" + _groupId, _display.widthPx);
                    if (_contentGuard) _content->setMinimumWidth(_display.widthPx);
                    StyleMeters();
                    QTimer::singleShot(0, this, [this] { FitHud(); });
                }
            }
            if (i < _maps.size() && _maps[i]) _maps[i]->Refresh();
            if (i < _beacons.size() && _beacons[i]) _beacons[i]->Refresh();
            if (i < _keyers.size() && _keyers[i]) _keyers[i]->Refresh();
            if (i < _qsls.size() && _qsls[i]) _qsls[i]->Refresh();
            if (i < _sstvs.size() && _sstvs[i]) _sstvs[i]->Refresh();
            if (i < _strips.size() && _strips[i]) _strips[i]->Refresh(_preview, _stripTick);
            continue;
        }
        if (_preview) FeedPreviewMeter(_meters[i], _items[i], i);
        else FeedMeter(_meters[i], _items[i], _lookup(_items[i].source));
    }
}

bool CustomMeterGroupWindow::ShowsSourceAsHud(const QString& sourceId) const {
    // A HUD that is switched on and shows this meter while receiving counts, whether or not it happens to be on screen at this moment (a
    // receive-only HUD goes away while transmitting, and the original meter must not come back then). A transmit-only HUD does not count.
    if (_display.mode == 0 || !_wanted || _display.showWhen == 1) return false;
    return std::any_of(_items.begin(), _items.end(), [&](const CustomMeterItem& item) { return !item.group && item.source == sourceId; });
}

bool CustomMeterGroupWindow::ShowsSignal(int rx) const {
    // A HUD counts while it is switched on (as ShowsSourceAsHud says); a window, floating or docked in a meters window, while it is on screen.
    const bool onShow = _display.mode != 0 ? _wanted && _display.showWhen != 1
                                           : (isVisible() && !isMinimized()) || (_dockedTo && _dockedTo->isVisible() && !_dockedTo->window()->isMinimized());
    if (!onShow) return false;
    const QString source = rx == 1 ? QStringLiteral("rx1.smeter") : QStringLiteral("rx2.smeter");
    return std::any_of(_items.begin(), _items.end(), [&](const CustomMeterItem& item) {
        // Kind 34 is the drawn RX meters board, which shows the receiver chosen in its "Signal from" menu.
        return !item.group && (item.source == source || (item.kind == 34 && SavedRxMeterReceiver() == rx));
    });
}

bool CustomMeterGroupWindow::ShowsChoiceAsHud(int kind, int rx) const {
    // Same rule as ShowsSourceAsHud: switched on, a HUD over that receiver, and not a transmit-only one.
    if (_display.mode != rx || !_wanted || _display.showWhen == 1) return false;
    return std::any_of(_items.begin(), _items.end(), [&](const CustomMeterItem& item) { return !item.group && item.kind == kind; });
}

double CustomMeterGroupWindow::HudHeightFraction() const {
    QWidget* anchor = _anchors ? _anchors(_display.mode) : nullptr;
    return (anchor && anchor->height() > 0) ? static_cast<double>(height()) / anchor->height() : 0.2;
}

bool CustomMeterGroupWindow::UsesSource(const QString& sourceId) const {
    if (!isVisible()) return false;
    return std::any_of(_items.begin(), _items.end(), [&](const CustomMeterItem& item) { return !item.group && item.source == sourceId; });
}

void CustomMeterGroupWindow::SetDefaultSlot(int slot) {
    if (_hudPlaced) return;   // the user has placed it
    _hudX = 0.02;
    _hudY = std::clamp(0.05 + 0.22 * slot, 0.05, 0.75);
}

void CustomMeterGroupWindow::SetPreview(bool on) {
    _preview = on;
    if (on) UpdateVisibility();
}

// A HUD is a see-through window, and Windows lets a click through any pixel that is fully transparent: a click that just missed a button then landed on the
// spectrum underneath and retuned the radio. Painting the whole HUD with a fill too faint to see makes the gaps catch the click (a drag there moves the HUD).
void CustomMeterGroupWindow::paintEvent(QPaintEvent* event) {
    QWidget::paintEvent(event);
    if (_display.mode == 0 || _display.clickThrough) return;
    QPainter p(this);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.fillRect(rect(), QColor(0, 0, 0, 6));   // alpha 2 may round to 0 once the window opacity scales it, which lets clicks through
}

bool CustomMeterGroupWindow::eventFilter(QObject* watched, QEvent* event) {
    if (watched == _content && event->type() == QEvent::ContextMenu) {
        ShowOptionsMenu(static_cast<QContextMenuEvent*>(event)->globalPos());
        event->accept();
        return true;
    }
    return QMainWindow::eventFilter(watched, event);
}

void CustomMeterGroupWindow::ShowOptionsMenu(const QPoint& globalPos) {
    if (_dragging || _dragItem >= 0 || _grip->Dragging()) return;   // not in the middle of a drag
    // No parent: a HUD's see-through style sheet would make the menu unreadable.
    auto* menu = new QMenu();
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->setStyleSheet(PanelStyleSheet(true));
    connect(this, &QObject::destroyed, menu, &QObject::deleteLater);   // its actions use this window: the menu goes if the window does
    // Everything is done after the menu has closed: applying a change hides and rebuilds this window.
    const auto later = [this](std::function<void()> what) { QTimer::singleShot(0, this, std::move(what)); };
    HudOptionsMenuHooks hooks;
    hooks.changed = [this, later] {
        later([this] {
            ApplyDisplay();
            if (_onOptionsChanged) _onOptionsChanged();
        });
    };
    hooks.chooseFont = [this, later] {
        later([this] {
            const QStringList families = QFontDatabase::families();
            const QString current = _display.fontFamily.isEmpty() ? QString("Segoe UI") : _display.fontFamily;
            bool ok = false;
            const QString family = QInputDialog::getItem(nullptr, "Choose font", "Font for this group's meters:", families,
                                                         std::max(0, static_cast<int>(families.indexOf(current))), false, &ok);
            if (!ok || family.isEmpty()) return;
            QSettings().setValue("customMeters/groupFont/" + _groupId, family);
            ApplyDisplay();
            if (_onOptionsChanged) _onOptionsChanged();
        });
    };
    hooks.resetSize = [this, later] { later([this] { ResetSize(); }); };
    hooks.hideWindow = [this, later] { later([this] { close(); }); };   // closeEvent unticks "Show window"
    hooks.allOptions = [this, later] { later([this] { if (_onAllOptions) _onAllOptions(); }); };
    // A propagation map brings its own actions, first in the menu.
    {
        const QPoint at = _content->mapFromGlobal(globalPos);
        for (int i = 0; i < static_cast<int>(_items.size()) && i < static_cast<int>(_maps.size()); ++i) {
            const QWidget* widget = ItemWidget(i);
            if (!_maps[static_cast<size_t>(i)] || !widget || !widget->geometry().contains(at)) continue;
            _maps[static_cast<size_t>(i)]->FillContentMenu(*menu);
            if (!menu->isEmpty()) menu->addSeparator();
        }
    }
    // So do the world clocks.
    {
        const QPoint at = _content->mapFromGlobal(globalPos);
        for (int i = 0; i < static_cast<int>(_items.size()); ++i) {
            QWidget* widget = ItemWidget(i);
            if (!widget || (_items.size() > 1 && !widget->geometry().contains(at))) continue;
            for (QWidget* child : widget->findChildren<QWidget*>()) {
                if (auto* clocks = dynamic_cast<WorldClockWidget*>(child)) {
                    clocks->FillMenu(*menu);
                    menu->addSeparator();
                }
                if (auto* needles = dynamic_cast<CrossNeedleMeter*>(child)) {
                    needles->FillMenu(*menu);
                    menu->addSeparator();
                }
                if (auto* monitor = dynamic_cast<SystemMonitorView*>(child)) {
                    monitor->FillMenu(*menu);
                    menu->addSeparator();
                }
            }
        }
    }
    // And the audio interface panels: their brushed aluminium colours.
    {
        const QPoint at = _content->mapFromGlobal(globalPos);
        for (int i = 0; i < static_cast<int>(_items.size()); ++i) {
            QWidget* widget = ItemWidget(i);
            if (!widget || (_items.size() > 1 && !widget->geometry().contains(at))) continue;
            for (QWidget* child : widget->findChildren<QWidget*>()) {
                if (auto* panel = dynamic_cast<InterfacePanel*>(child)) {
                    panel->FillMenu(*menu);
                    menu->addSeparator();
                }
            }
        }
    }
    // And the effect meters.
    {
        const QPoint at = _content->mapFromGlobal(globalPos);
        for (int i = 0; i < static_cast<int>(_items.size()); ++i) {
            QWidget* widget = ItemWidget(i);
            if (!widget || (_items.size() > 1 && !widget->geometry().contains(at))) continue;
            for (QWidget* child : widget->findChildren<QWidget*>()) {
                if (auto* meters = dynamic_cast<EffectMetersView*>(child)) {
                    meters->FillMenu(*menu);
                    menu->addSeparator();
                }
            }
        }
    }
    // So does a list with options of its own: the one clicked, or the only thing the group holds.
    {
        const QPoint at = _content->mapFromGlobal(globalPos);
        for (int i = 0; i < static_cast<int>(_items.size()) && i < static_cast<int>(_lists.size()); ++i) {
            const QWidget* widget = ItemWidget(i);
            if (!_lists[static_cast<size_t>(i)] || (_items.size() > 1 && (!widget || !widget->geometry().contains(at)))) continue;
            const int before = menu->actions().size();
            _lists[static_cast<size_t>(i)]->FillMenu(*menu);
            if (menu->actions().size() > before) menu->addSeparator();
        }
    }
    // Only what applies to the thing that was right-clicked (or, between items, to what the group holds). Positions are taken from the
    // content, which may be docked in another window.
    HudOptionsMenuContent offer{false, false, {}};
    std::vector<HudSettingsItem> shownItems;
    {
        const QPoint at = _content->mapFromGlobal(globalPos);
        int clicked = -1;
        for (int i = 0; i < static_cast<int>(_items.size()); ++i) {
            const QWidget* widget = ItemWidget(i);
            if (widget && widget->geometry().contains(at)) clicked = i;
        }
        for (int i = 0; i < static_cast<int>(_items.size()); ++i) {
            if (clicked >= 0 && i != clicked) continue;
            if (_items[static_cast<size_t>(i)].kind == 0) offer.meterOptions = true;
            shownItems.push_back({_items[static_cast<size_t>(i)].kind, _items[static_cast<size_t>(i)].source});
            const int kind = _items[static_cast<size_t>(i)].kind;
            if (!tabledata::IsEqKind(kind) && !tabledata::IsMapKind(kind)) offer.textOptions = true;   // a graphic EQ or a map is not text
        }
    }
    offer.links = HudSettingsLinks(shownItems);
    if (HudFreeDvMenu() && std::any_of(shownItems.begin(), shownItems.end(), [](const HudSettingsItem& item) { return item.kind == 17; })) {
        HudFreeDvMenu()(*menu);
        menu->addSeparator();
    }
    FillHudOptionsMenu(*menu, _groupId, ReadDisplay(_groupId), MeterWidget::AvailableStyles(), hooks, offer);
    // Right-clicked on the antenna switch (or the group holds nothing else): its own choices come first.
    {
        const QPoint at = _content->mapFromGlobal(globalPos);
        for (int i = 0; i < static_cast<int>(_items.size()); ++i) {
            const CustomMeterItem& item = _items[static_cast<size_t>(i)];
            const QWidget* widget = ItemWidget(i);
            if (!tabledata::IsAntennaKind(item.kind) || (_items.size() > 1 && (!widget || !widget->geometry().contains(at)))) continue;
            InsertHudAntennaChoices(
                *menu, std::max(1, item.columns), item.antAuto, item.antWifi,
                [this, later, i](int columns, bool showAuto, bool showWifi) {
                    later([this, i, columns, showAuto, showWifi] { if (_onAntennaOptions) _onAntennaOptions(_groupId, i, columns, showAuto, showWifi); });
                },
                [this, later] {
                    later([this] {
                        const HudAntennaHooks* hooks = _antennaHooks ? _antennaHooks() : nullptr;
                        if (hooks && hooks->openWindow) hooks->openWindow();
                    });
                });
            break;
        }
    }
    // Right-clicked on the voice keyer (or the group holds nothing else): its own choices come first.
    {
        const QPoint at = _content->mapFromGlobal(globalPos);
        for (int i = 0; i < static_cast<int>(_items.size()); ++i) {
            const CustomMeterItem& item = _items[static_cast<size_t>(i)];
            const QWidget* widget = ItemWidget(i);
            if (!tabledata::IsVoiceKeyerKind(item.kind) || (_items.size() > 1 && (!widget || !widget->geometry().contains(at)))) continue;
            InsertHudVoiceKeyerChoices(
                *menu, item.columns > 0 ? item.columns : 2, item.vkArmSecs, item.vkRequireArm,
                [this, later, i](int columns, int armSecs) {
                    later([this, i, columns, armSecs] { if (_onVoiceKeyerOptions) _onVoiceKeyerOptions(_groupId, i, columns, armSecs); });
                },
                [this, later] {
                    later([this] {
                        const HudVoiceKeyerHooks* hooks = _voiceKeyerHooks ? _voiceKeyerHooks() : nullptr;
                        if (hooks && hooks->openWindow) hooks->openWindow();
                    });
                });
            break;
        }
    }
    // Right-clicked on a graphic EQ (RX1, RX2 or TX): its graphics come first. (Positions are taken from the content, which may be docked in another window.)
    const QPoint inContent = _content->mapFromGlobal(globalPos);
    for (int i = 0; i < static_cast<int>(_items.size()); ++i) {
        const CustomMeterItem& item = _items[static_cast<size_t>(i)];
        const QWidget* widget = ItemWidget(i);
        if (!widget || (item.kind != 3 && item.kind != 4 && item.kind != 5) || !widget->geometry().contains(inContent)) continue;
        QStringList looks;
        for (int s = 0; s < EqStyleWidget::kStyleCount; ++s)
            looks << QString("%1. %2").arg(QChar('A' + s)).arg(EqStyleWidget::StyleName(static_cast<EqStyleWidget::Style>(s)));
        InsertHudEqLookChoices(*menu, item.kind == 3 ? "RX1 EQ graphic" : item.kind == 4 ? "RX2 EQ graphic" : "TX EQ graphic", looks, item.eqStyle, item.eqGradient, item.eqAnimate,
                               [this, later, i](int look, bool gradient, bool animate) {
                                   later([this, i, look, gradient, animate] { if (_onEqLook) _onEqLook(_groupId, i, look, gradient, animate); });
                               },
                               qApp->property("LowPowerMode").toBool());
        break;
    }
    // Right-clicked on the TX spectrum (or the group holds nothing else): its own choices come first.
    for (int i = 0; i < static_cast<int>(_items.size()); ++i) {
        QWidget* widget = ItemWidget(i);
        if (_items[static_cast<size_t>(i)].kind != 10 || !widget || (_items.size() > 1 && !widget->geometry().contains(inContent))) continue;
        auto* spectrum = widget->findChild<SpectrumWidget*>();
        if (!spectrum) continue;   // another HUD has it
        QAction* before = menu->actions().isEmpty() ? nullptr : menu->actions().constFirst();
        menu->insertSection(before, "TX spectrum");
        spectrum->InsertTxMenu(*menu, before);
        menu->insertSection(before, "This HUD");
        break;
    }
    if (_groupId == QLatin1String("winhud.swrsweep") && QuickSwrModeChanger()) {
        menu->addSeparator();
        menu->setToolTipsVisible(true);
        for (const auto& [text, mode] : {std::pair<const char*, int>{"Change to the strip under the spectrum", 0}, {"Change to a normal window", 2}}) {
            QAction* move = menu->addAction(text);
            move->setToolTip(mode == 0 ? "Moves the SWR chart to the strip under the spectrum, where the scope shows, and closes this HUD."
                                       : "Moves the SWR chart to a small window of its own and closes this HUD.");
            connect(move, &QAction::triggered, this, [this, mode] {
                QuickSwrModeChanger()(mode);
                QTimer::singleShot(0, this, [this] { close(); });   // after the menu has finished
            });
        }
    }
    if (_groupId == QLatin1String("winhud.txmeters")) AddTxMeterLookMenu(*menu, {});
    if (_groupId == QLatin1String("winhud.rxmeters")) AddRxMeterLookMenu(*menu, {});
    if (_groupId == QLatin1String("winhud.amplifier")) AddAmpLookMenu(*menu, {});
    if (_groupId == QLatin1String("winhud.decodes")) AddDecodeLookMenu(*menu, {});
    if (_groupId == QLatin1String("winhud.dxspots")) AddDxLookMenu(*menu, {}, SavedDxLook() != DxLook::Classic);
    menu->popup(globalPos);
}

void CustomMeterGroupWindow::mousePressEvent(QMouseEvent* event) {
    if (_display.mode != 0 && !_display.clickThrough && !_display.lockItems && !_display.lockPosition && event->button() == Qt::LeftButton && (event->modifiers() & Qt::ControlModifier)) {
        const int item = ItemIndexAt(event->pos());
        if (item >= 0) {
            StartItemDrag(item, event->pos());
            event->accept();
            return;
        }
    }
    if (_display.mode != 0 && !_display.clickThrough && event->button() == Qt::LeftButton) {
        if (_display.lockPosition) {   // locked in place: a press on the HUD itself neither drags it nor reaches the spectrum underneath (buttons handle their own clicks)
            event->accept();
            return;
        }
        _dragging = true;
        _dragOffset = event->globalPosition().toPoint() - frameGeometry().topLeft();
        event->accept();
        return;
    }
    QMainWindow::mousePressEvent(event);
}

void CustomMeterGroupWindow::CommitPosition() {
    if (_display.freeDesktop) {   // the screen position too, whichever monitor it is on
        _deskPos = pos();
        _deskPlaced = true;
        QSettings().setValue("customMeters/groupDesktopPos/" + _groupId, _deskPos);
    }
    QWidget* anchor = _anchors ? _anchors(_display.mode) : nullptr;
    if (!anchor || anchor->width() <= 0 || anchor->height() <= 0) return;
    const QPoint origin = anchor->mapToGlobal(QPoint(0, 0));
    _hudX = std::clamp(static_cast<double>(pos().x() - origin.x()) / anchor->width(), 0.0, 1.0);
    _hudY = std::clamp(static_cast<double>(pos().y() - origin.y()) / anchor->height(), 0.0, 1.0);
    RememberHudPosition(_groupId);
    QSettings().setValue("customMeters/groupHudPos/" + _groupId, QPointF(_hudX, _hudY));   // remembered relative to the spectrum
    _hudPlaced = true;
}

void CustomMeterGroupWindow::mouseMoveEvent(QMouseEvent* event) {
    if (_dragItem >= 0) {
        if (_ghost) _ghost->move(QCursor::pos() - _dragHot);
        if (EscapeHeld()) FinishItemDrag(true);
        event->accept();
        return;
    }
    if (_dragging) {
        move(event->globalPosition().toPoint() - _dragOffset);
        event->accept();
        return;
    }
    QMainWindow::mouseMoveEvent(event);
}

void CustomMeterGroupWindow::mouseReleaseEvent(QMouseEvent* event) {
    if (_dragItem >= 0) {
        FinishItemDrag(EscapeHeld());
        event->accept();
        return;
    }
    if (_dragging) {
        _dragging = false;
        CommitPosition();
        event->accept();
        return;
    }
    QMainWindow::mouseReleaseEvent(event);
}

void CustomMeterGroupWindow::closeEvent(QCloseEvent* event) {
    event->ignore();
    _wanted = false;
    hide();
    if (_onUserClosed) _onUserClosed();
}

void CustomMeterGroupWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    AcquireSpectra();
}

void CustomMeterGroupWindow::AcquireSpectra() {
    bool took = false;
    for (HudSpectrumItem* item : _spectra) {
        if (item && !item->HasHost()) {
            item->Acquire();
            took = took || item->HasHost();
        }
    }
    if (took && _display.mode != 0) QTimer::singleShot(0, this, [this] { FitHud(); });   // the spectrum came in: fit the HUD to it
}

void CustomMeterGroupWindow::ReleaseSpectra() {
    for (HudSpectrumItem* item : _spectra) {
        if (item) item->Release();
    }
}

// ---- The corner grip ----------------------------------------------------------------------------------------------------------

void CustomMeterGroupWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    PlaceGrip();
}

void CustomMeterGroupWindow::PlaceGrip() {
    if (!_grip) return;
    _grip->move(width() - _grip->width(), height() - _grip->height());
    _grip->raise();   // the items are made after it
}

void CustomMeterGroupWindow::UpdateGrip() {
    // Only on a HUD that can be moved: not a locked one, not one the mouse goes through, not an own or docked window.
    bool show = _display.mode != 0 && isVisible() && !_display.lockPosition && !_display.clickThrough;
    if (show && !_grip->Dragging()) {
        const QWidget* under = QApplication::widgetAt(QCursor::pos());   // nothing when another window covers the HUD there
        show = !_dragging && _dragItem < 0 && under && under->window() == this;
    }
    if (show) PlaceGrip();
    if (_grip->isVisibleTo(this) != show) _grip->setVisible(show);
}

void CustomMeterGroupWindow::FitHud() {
    if (_display.mode == 0) return;
    if (_contentGuard) ActivateHudLayouts(_content);   // every item's own layout too, or a shrunk HUD keeps the old height and has a gap
    if (layout()) layout()->activate();
    QSize fit = sizeHint().expandedTo(minimumSizeHint());
    if (_contentGuard && _content->layout() && _content->layout()->hasHeightForWidth())   // wrapped text needs its height for this width
        fit.setHeight(std::max(fit.height(), _content->layout()->totalHeightForWidth(fit.width())));
    resize(fit);
}

void CustomMeterGroupWindow::BeginResize() {
    CommitPosition();   // a HUD never dragged before keeps this corner where it is from now on
    _resizeStart = {_display.sizePercent, _display.widthPx, 1.0};
    _resizeNow = _resizeStart;
    _resizeStartOwnScale = _display.ownScale;
    _resizeStartPx = size();
    _resizeMaxPx = screen() ? screen()->availableGeometry().size() : QSize();
    _resizePending = false;
}

void CustomMeterGroupWindow::DragResize(const QPoint& drag) {
    _resizeNow = ScaledHud(_resizeStart, _resizeStartPx, drag, _resizeMaxPx);
    _resizePending = true;
    if (!_resizeTimer->isActive()) {
        ApplyResize();
        _resizeTimer->start();
    }
}

void CustomMeterGroupWindow::ApplyResize() {
    _resizePending = false;
    if (_resizeNow.sizePercent == _display.sizePercent && _resizeNow.widthPx == _display.widthPx) return;
    // The look only: ApplyDisplay would remake the native window, which flickers and drops the drag.
    _display.sizePercent = _resizeNow.sizePercent;
    _display.widthPx = _resizeNow.widthPx;
    _display.ownScale = std::clamp(_resizeStartOwnScale * _resizeNow.factor, 0.1, 10.0);
    if (_contentGuard) _content->setMinimumWidth(_display.widthPx);
    StyleMeters();
    FitHud();
    QTimer::singleShot(0, this, [this] { FitHud(); });   // again once items that size themselves from their new width have done so
}

void CustomMeterGroupWindow::EndResize(bool moved) {
    _resizeTimer->stop();
    if (!moved) return;
    ApplyResize();
    QSettings settings;
    settings.setValue("customMeters/groupSize/" + _groupId, _display.sizePercent);
    settings.setValue("customMeters/groupWidth/" + _groupId, _display.widthPx);
    settings.setValue("customMeters/groupOwnScale/" + _groupId, _display.ownScale);
    CommitPosition();
    // Not _onOptionsChanged: it rebuilds every HUD's contents (a web page would reload), and the settings page writes no HUD size back.
}

void CustomMeterGroupWindow::ResetSize() {
    const HudScale usual = DefaultHudScale(_groupId, windowTitle());
    QSettings settings;
    settings.setValue("customMeters/groupSize/" + _groupId, usual.sizePercent);
    settings.setValue("customMeters/groupWidth/" + _groupId, usual.widthPx);
    settings.remove("customMeters/groupOwnScale/" + _groupId);
    ApplyDisplay();
}

void CustomMeterGroupWindow::hideEvent(QHideEvent* event) {
    if (_grip) _grip->Finish();   // hidden under the mouse (it went to transmit, say): keep the size reached
    ReleaseSpectra();   // the TX spectrum goes back to its own window while this one is not on screen
    QMainWindow::hideEvent(event);
    if (!isMinimized() && _display.mode == 0 && !_noGeometrySave) QSettings().setValue(GroupGeometryKey(_groupId), saveGeometry());   // remembered however it was closed
}


// ---- Dragging single items of a HUD (Ctrl + drag) ------------------------------------------------------------------------------

CustomMeterGroupWindow::~CustomMeterGroupWindow() {
    if (_dockedTo && _contentGuard) Unembed();   // the content goes back into this window before it is destroyed
    ReleaseSpectra();
    delete _ghost;
}

QWidget* CustomMeterGroupWindow::ItemWidget(int index) const {
    if (index < 0 || index >= static_cast<int>(_items.size())) return nullptr;
    const size_t i = static_cast<size_t>(index);
    if (i < _meters.size() && _meters[i]) return _meters[i];
    if (i < _strips.size() && _strips[i]) return _strips[i];
    if (i < _eqViews.size() && _eqViews[i]) return _eqViews[i]->parentWidget() ? _eqViews[i]->parentWidget() : _eqViews[i];
    if (i < _lists.size() && _lists[i]) return _lists[i];
    if (i < _spectra.size() && _spectra[i]) return _spectra[i];
    if (i < _rotators.size() && _rotators[i]) return _rotators[i];
    if (i < _antennas.size() && _antennas[i]) return _antennas[i];
    if (i < _amps.size() && _amps[i]) return _amps[i];
    if (i < _maps.size() && _maps[i]) return _maps[i];
    if (i < _beacons.size() && _beacons[i]) return _beacons[i];
    if (i < _keyers.size() && _keyers[i]) return _keyers[i];
    if (i < _qsls.size() && _qsls[i]) return _qsls[i];
    if (i < _sstvs.size() && _sstvs[i]) return _sstvs[i];
    if (i < _views.size() && _views[i]) return _views[i];
    return nullptr;
}

int CustomMeterGroupWindow::ItemIndexAt(const QPoint& windowPos) const {
    const QPoint inContent = _content->mapFrom(this, windowPos);
    for (int i = 0; i < static_cast<int>(_items.size()); ++i) {
        const QWidget* w = ItemWidget(i);
        if (w && w->geometry().contains(inContent)) return i;
    }
    return -1;
}

std::vector<int> CustomMeterGroupWindow::ItemCentersY() const {
    std::vector<int> centers;
    for (int i = 0; i < static_cast<int>(_items.size()); ++i) {
        const QWidget* w = ItemWidget(i);
        centers.push_back(w ? w->mapToGlobal(QPoint(0, w->height() / 2)).y() : 0);
    }
    return centers;
}

void CustomMeterGroupWindow::PlaceAt(double x, double y) {
    _hudX = std::clamp(x, 0.0, 0.95);
    _hudY = std::clamp(y, 0.0, 0.95);
    RememberHudPosition(_groupId);   // the place it had, for Undo (the setting still holds it)
    _hudPlaced = true;
    QSettings().setValue("customMeters/groupHudPos/" + _groupId, QPointF(_hudX, _hudY));
    if (isVisible()) PositionOnAnchor();
}

void CustomMeterGroupWindow::StartItemDrag(int index, const QPoint& windowPos) {
    QWidget* w = ItemWidget(index);
    if (!w) return;
    _dragItem = index;
    _dragHot = _content->mapFrom(this, windowPos) - w->pos();
    delete _ghost;
    _ghost = new QLabel(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus);
    _ghost->setAttribute(Qt::WA_TranslucentBackground);
    _ghost->setAttribute(Qt::WA_ShowWithoutActivating);
    _ghost->setPixmap(w->grab());
    _ghost->resize(w->size());
    _ghost->setWindowOpacity(0.8);
    _ghost->move(QCursor::pos() - _dragHot);
    _ghost->show();
}

void CustomMeterGroupWindow::FinishItemDrag(bool cancelled) {
    const int index = _dragItem;
    const QPoint hot = _dragHot;
    const QPoint where = QCursor::pos();
    _dragItem = -1;
    if (_ghost) _ghost->hide();
    if (cancelled || index < 0 || !_onItemDropped) return;
    // Later, not from inside this mouse event: dropping rebuilds this very window.
    QTimer::singleShot(0, this, [this, index, where, hot] { _onItemDropped(_groupId, index, where, hot); });
}

// ---- The manager window ------------------------------------------------------------------------------------------------------

CustomMetersPanel::CustomMetersPanel(MainWindow* mainWindow, QWidget* parent) : QWidget(parent), _mainWindow(mainWindow) {
    // A new TX meter layout: a TX meters HUD that is up swaps its contents to match. Later, so that the menu that asked has closed.
    SetTxMeterLookHandler([self = QPointer<CustomMetersPanel>(this)] {
        if (!self) return;
        QTimer::singleShot(0, self.data(), [self] {
            const auto it = self->_groupWindows.find(QStringLiteral("winhud.txmeters"));
            if (it == self->_groupWindows.end() || !it->second->isVisible()) return;
            self->ShowAsHud(QStringLiteral("txmeters"), QSettings().value("customMeters/groupMode/winhud.txmeters", 1).toInt());
        });
    });
    SetDxBoardHooks(_mainWindow->MakeDxHooks());
    SetSystemMonitorRadioSource([mw = _mainWindow] { return mw->RadioTrafficNow(); });
    SetDxLookHandler([self = QPointer<CustomMetersPanel>(this)] {
        if (!self) return;
        QTimer::singleShot(0, self.data(), [self] {
            const auto it = self->_groupWindows.find(QStringLiteral("winhud.dxspots"));
            if (it == self->_groupWindows.end() || !it->second->isVisible()) return;
            self->ShowAsHud(QStringLiteral("dxspots"), QSettings().value("customMeters/groupMode/winhud.dxspots", 1).toInt());
        });
    });
    SetDecodeBoardSource([mw = _mainWindow] { return mw->DecodeBoardEntries(); });
    SetDecodeLookHandler([self = QPointer<CustomMetersPanel>(this)] {
        if (!self) return;
        QTimer::singleShot(0, self.data(), [self] {
            const auto it = self->_groupWindows.find(QStringLiteral("winhud.decodes"));
            if (it == self->_groupWindows.end() || !it->second->isVisible()) return;
            self->ShowAsHud(QStringLiteral("decodes"), QSettings().value("customMeters/groupMode/winhud.decodes", 1).toInt());
        });
    });
    SetRxMeterLookHandler([self = QPointer<CustomMetersPanel>(this)] {
        if (!self) return;
        QTimer::singleShot(0, self.data(), [self] {
            const auto it = self->_groupWindows.find(QStringLiteral("winhud.rxmeters"));
            if (it == self->_groupWindows.end() || !it->second->isVisible()) return;
            self->ShowAsHud(QStringLiteral("rxmeters"), QSettings().value("customMeters/groupMode/winhud.rxmeters", 1).toInt());
        });
    });
    {
        QSettings settings;
        ApplyFreeDesktopDefault(settings);   // once: HUDs set up before free became the default are switched to it
    }
    auto* layout = new QVBoxLayout(this);
    QWidget* central = this;   // the widgets below are children of the panel itself

    // Everything that can go into a group, in one menu (it replaces the row of Add buttons).
    _addMenu = new QMenu(this);
    _addMenu->setToolTipsVisible(true);
    _addMenu->addAction("Meter...", this, [this] { AddMeter(); });
    _addMenu->addAction("Band buttons", this, [this] { AddChoiceButtons(1); });
    _addMenu->addAction("Mode buttons", this, [this] { AddChoiceButtons(2); });
    _addMenu->addAction("On/off buttons", this, [this] { AddChoiceButtons(9); });
    {
        auto* sub = _addMenu->addMenu("Graphic EQ");
        sub->addAction("RX1 graphic EQ", this, [this] { AddEqItem(3); });
        sub->addAction("RX2 graphic EQ", this, [this] { AddEqItem(4); });
        sub->addAction("TX graphic EQ", this, [this] { AddEqItem(5); });
    }
    _addMenu->addAction("TX spectrum", this, [this] { AddSpectrumItem(); });
    _addMenu->addAction("Rotator", this, [this] { AddRotatorItem(); });
    _addMenu->addAction("Antenna switch", this, [this] { AddAntennaItem(); });
    _addMenu->addAction("Amplifier", this, [this] { AddAmplifierItem(); });
    _addMenu->addAction("Beacon monitor", this, [this] { AddBeaconItem(); });
    _addMenu->addAction("Voice keyer", this, [this] { AddVoiceKeyerItem(); });
    _addMenu->addAction("QSL cards", this, [this] { AddQslItem(); });
    _addMenu->addAction("SSTV picture", this, [this] { AddSstvItem(); });
    _addMenu->addAction("PureSignal badge", this, [this] { AddPureSignalItem(); });
    _addMenu->addAction("Live map", this, [this] { AddMapItem(); });
    {
        auto* sub = _addMenu->addMenu("List");
        sub->addAction("Digital Decodes", this, [this] { AddListItem(6); });
        sub->addAction("VFO Favorites", this, [this] { AddListItem(7); });
        sub->addAction("DX spots", this, [this] { AddListItem(8); });
        sub->addAction("Shortwave stations (EiBi)", this, [this] { AddListItem(14); });
        sub->addAction("FreeDV Reporter stations", this, [this] { AddListItem(17); });
        sub->addAction("CW Skimmer", this, [this] { AddListItem(22); });
        for (int kind = 23; kind <= 28; ++kind) sub->addAction(tabledata::WindowKindName(kind), this, [this, kind] { AddListItem(kind); });
        sub->addSeparator();
        const int lastKind = hl2::gui::LoupedeckInstalled() ? 32 : 31;   // 32 is the Loupedeck CT layout
        for (int kind = 29; kind <= lastKind; ++kind) sub->addAction(tabledata::WindowKindName(kind), this, [this, kind] { AddViewItem(kind); });
        sub->addAction(tabledata::WindowKindName(40), this, [this] { AddViewItem(40); });
        sub->addAction(tabledata::WindowKindName(41), this, [this] { AddViewItem(41); });
        sub->addAction(tabledata::WindowKindName(42), this, [this] { AddViewItem(42); });
        sub->addAction(tabledata::WindowKindName(43), this, [this] { AddViewItem(43); });
        sub->addAction(tabledata::WindowKindName(44), this, [this] { AddViewItem(44); });
        sub->addAction(tabledata::WindowKindName(45), this, [this] { AddViewItem(45); });
        sub->addAction(tabledata::WindowKindName(46), this, [this] { AddViewItem(46); });
        sub->addAction(tabledata::WindowKindName(47), this, [this] { AddViewItem(47); });
    }

    auto* columns = new QHBoxLayout();
    auto* left = new QVBoxLayout();
    _groupList = new QListWidget(central);
    connect(_groupList, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* current, QListWidgetItem*) {
        if (!current) return;
        _selectedGroup = current->data(Qt::UserRole).toString();
        QTimer::singleShot(0, this, [this] { BuildDetail(); });
    });
    left->addWidget(_groupList, 1);
    auto* addGroup = new QPushButton("Add group window...", central);
    connect(addGroup, &QPushButton::clicked, this, [this] { AddGroup(); });
    left->addWidget(addGroup);
    auto* addSuggested = new QPushButton("Add suggested HUDs...", central);
    connect(addSuggested, &QPushButton::clicked, this, [this] { AddSuggestedGroups(); });
    left->addWidget(addSuggested);
    auto* resetDefaults = new QPushButton("Reset to defaults...", central);
    connect(resetDefaults, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, "Custom meters", "Replace your custom meters and groups with the default set?") != QMessageBox::Yes) return;
        SeedDefaults();
        _selectedGroup.clear();
        Rebuild();
    });
    left->addWidget(resetDefaults);
    auto* leftBox = new QWidget(central);
    leftBox->setLayout(left);
    left->setContentsMargins(0, 0, 0, 0);
    leftBox->setFixedWidth(210);
    columns->addWidget(leftBox);

    auto* scroll = new QScrollArea(central);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    _content = new QWidget(scroll);
    _contentLayout = new QVBoxLayout(_content);
    _contentLayout->setContentsMargins(0, 0, 0, 0);
    scroll->setWidget(_content);
    columns->addWidget(scroll, 1);
    layout->addLayout(columns, 1);

    _footerLayout = new QHBoxLayout();   // what can be done with the chosen group as a whole
    layout->addLayout(_footerLayout);

    _timer = new QTimer(this);
    _timer->setInterval(100);
    connect(_timer, &QTimer::timeout, this, [this] { Tick(); });
    _timer->start();
}

CustomMetersPanel::~CustomMetersPanel() = default;

void CustomMetersPanel::EnsureLoaded() {
    if (_loaded) return;
    _loaded = true;
    _mainWindow->EnsureMeterWindowsForCustomMeters();   // the TX and RX Meters windows own the meters this follows
    _sources = _mainWindow->CustomMeterSources();
    Load();
    HudUndoStack().clear();   // what loading and tidying the saved layout did at start-up is not something to undo
    Rebuild();
}

void CustomMetersPanel::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    if (_loaded) Rebuild();   // picks up a changed accent colour for the group titles
    else EnsureLoaded();
}

void CustomMetersPanel::StackUnplacedHuds() {
    // HUDs the user placed keep their spot; each unplaced one goes to the first free gap below the top of its spectrum.
    // Only redo the stacking when something it depends on changed (the timer calls this every 100 ms).
    std::vector<double> signature;
    for (const CustomMeterItem& item : _items) {
        if (!item.group) continue;
        const auto it = _groupWindows.find(item.id);
        if (it == _groupWindows.end() || !it->second->IsHudOnScreen()) { signature.push_back(-1.0); continue; }
        signature.insert(signature.end(), {it->second->IsUnplacedHud() ? 1.0 : 2.0, static_cast<double>(it->second->HudMode()), it->second->HudX(), it->second->HudY(), it->second->HudHeightFraction()});
    }
    if (signature == _stackSignature) return;
    _stackSignature = signature;

    constexpr int kColumns = 4;
    constexpr double kColumnStep = 0.25;
    auto columnOf = [&](double x) { return std::clamp(static_cast<int>(x / kColumnStep), 0, kColumns - 1); };
    std::vector<std::pair<double, double>> taken[3][kColumns];   // by HUD mode and column: occupied vertical ranges (fractions of the spectrum height)
    for (const CustomMeterItem& item : _items) {
        if (!item.group) continue;
        const auto it = _groupWindows.find(item.id);
        if (it == _groupWindows.end() || !it->second->IsHudOnScreen() || it->second->IsUnplacedHud()) continue;
        taken[std::clamp(it->second->HudMode(), 1, 2)][columnOf(it->second->HudX())].push_back({it->second->HudY(), it->second->HudY() + it->second->HudHeightFraction()});
    }
    for (const CustomMeterItem& item : _items) {
        if (!item.group) continue;
        const auto it = _groupWindows.find(item.id);
        if (it == _groupWindows.end() || !it->second->IsUnplacedHud()) continue;
        const int mode = std::clamp(it->second->HudMode(), 1, 2);
        const double height = it->second->HudHeightFraction();
        // first column with room for it; a tall stack that no longer fits moves on to the next column to the right
        int column = 0;
        double y = 0.05;
        for (; column < kColumns; ++column) {
            auto& ranges = taken[mode][column];
            std::sort(ranges.begin(), ranges.end());
            y = 0.05;
            for (const auto& range : ranges) {
                if (y + height > range.first && y < range.second) y = range.second + 0.02;
            }
            if (y + height <= 0.95) break;
        }
        if (column == kColumns) { column = kColumns - 1; y = 0.92; }   // nothing fits anywhere: overlap at the bottom of the last column
        it->second->SetDefaultPos(0.02 + kColumnStep * column, y);
        taken[mode][column].push_back({y, y + height});
    }
}

void CustomMetersPanel::UpdateOriginalSignalMeters() {
    for (int rx = 1; rx <= 2; ++rx) {
        const bool elsewhere = _mainWindow->RxMetersWindowShowsSignal(rx)
            || std::any_of(_groupWindows.begin(), _groupWindows.end(), [&](const auto& entry) { return entry.second->ShowsSignal(rx); });
        _mainWindow->HideOriginalSignalMeter(rx, elsewhere);
        const bool bandsHud = std::any_of(_groupWindows.begin(), _groupWindows.end(), [&](const auto& entry) { return entry.second->ShowsChoiceAsHud(1, rx); });
        const bool modesHud = std::any_of(_groupWindows.begin(), _groupWindows.end(), [&](const auto& entry) { return entry.second->ShowsChoiceAsHud(2, rx); });
        _mainWindow->HideOriginalQuickButtons(rx, bandsHud, modesHud);
        const QString floorSource = rx == 1 ? QStringLiteral("rx1.noiseFloor") : QStringLiteral("rx2.noiseFloor");
        const bool floorShown = std::any_of(_groupWindows.begin(), _groupWindows.end(), [&](const auto& entry) { return entry.second->UsesSource(floorSource); });
        _mainWindow->SetNoiseFloorMeterWanted(rx, floorShown);
    }
}

void CustomMetersPanel::HideGroupWindows() {
    for (auto& entry : _groupWindows) entry.second->hide();
}

void CustomMetersPanel::OpenStartupGroups() {
    EnsureLoaded();
    for (auto& entry : _groupWindows) {
        if (qEnvironmentVariableIsSet("HL2_HUD_PREVIEW") || QSettings().value(GroupStartupKey(entry.first), false).toBool()) entry.second->SetWanted(true);
    }
}

const CustomMeterSource* CustomMetersPanel::FindSource(const QString& id) const {
    for (const auto& source : _sources) {
        if (source.id == id) return &source;
    }
    return nullptr;
}

// A fresh install (no saved layout at all) starts with groups that mirror the meters the program always had: one Transmit group with every
// transmit-related meter (power and SWR, then the level and processing meters, as in TX Meters) and one Receive group (as in RX Meters). The windows stay closed until the user
// opens them (Show window / Open at start-up), and the user's own changes replace this from then on.
void CustomMetersPanel::SeedDefaults() {
    struct Group {
        const char* title;
        std::vector<const char*> sources;
    };
    const std::vector<Group> groups = {
        {"Transmit", {"tx.fwd", "tx.swrHl2", "tx.fwdAmp", "tx.swrAmp", "tx.mic", "tx.alc", "tx.alcComp", "tx.cfcComp", "tx.cfcAvg", "tx.comp", "tx.eq", "tx.leveler", "tx.lvlrGain"}},
        {"Receive", {"rx1.smeter", "rx.adcAvg", "rx.adcPeak", "rx.agcGain", "rx.agcAvg", "rx.agcPeak"}},
    };
    _items.clear();
    for (const auto& group : groups) {
        CustomMeterItem header;
        header.group = true;
        header.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        header.title = QString::fromUtf8(group.title);
        _items.push_back(header);
        for (const char* id : group.sources) {
            const CustomMeterSource* source = FindSource(QString::fromUtf8(id));
            if (!source) continue;
            CustomMeterItem meter;
            meter.source = source->id;
            meter.title = source->name;
            meter.unit = source->unit;
            meter.decimals = source->decimals;
            meter.min = 0.0;
            meter.max = 100.0;
            if (const MeterWidget* widget = source->widget ? source->widget() : nullptr) {
                meter.min = widget->Min();
                meter.max = widget->Max();
            }
            meter.peakHold = true;
            meter.stickyPeak = (source->id == "tx.mic");   // the mic meter's amber peak marker, as in TX Meters
            _items.push_back(meter);
        }
    }
    Save();
}

void CustomMetersPanel::Load() {
    _items.clear();
    if (!QSettings().contains(kLayoutKey)) {   // nothing saved yet: a fresh install
        SeedDefaults();
        return;
    }
    bool addedId = false;
    const QJsonDocument doc = QJsonDocument::fromJson(QSettings().value(kLayoutKey).toString().toUtf8());
    if (!doc.isArray()) return;
    for (const QJsonValue& value : doc.array()) {
        const QJsonObject o = value.toObject();
        CustomMeterItem item;
        item.group = o.value("group").toBool();
        item.kind = o.value("kind").toInt(0);
        if (!tabledata::IsKnownKind(item.kind)) continue;   // saved by a newer build: leave it out rather than show it as something else
        for (const QJsonValue& toggle : o.value("toggles").toArray()) item.toggles << toggle.toString();
        item.rotDial = o.value("rotDial").toBool(true);
        item.rotNumeric = o.value("rotNumeric").toBool(true);
        item.rotStyle = std::clamp(o.value("rotStyle").toInt(0), 0, RotatorDialWidget::kStyleCount - 1);
        item.antAuto = o.value("antAuto").toBool(true);
        item.antWifi = o.value("antWifi").toBool(true);
        item.ampControls = o.value("ampControls").toBool(true);
        item.ampReadings = o.value("ampReadings").toBool(true);
        item.beaconMap = o.value("beaconMap").toBool(false);
        item.beaconLog = o.value("beaconLog").toBool(false);
        item.vkRequireArm = o.value("vkRequireArm").toBool(true);
        item.vkArmSecs = std::clamp(o.value("vkArmSecs").toInt(10), 3, 60);
        item.qslSeconds = std::clamp(o.value("qslSeconds").toInt(8), 2, 120);
        item.maxRows = std::clamp(o.value("maxRows").toInt(8), 1, 50);
        item.showHeader = o.value("showHeader").toBool(true);
        item.clickToTune = o.value("clickToTune").toBool(false);
        for (const QJsonValue& column : o.value("listColumns").toArray()) item.listColumns << column.toString();
        item.filterBand = o.value("filterBand").toString("ALL");
        item.filterMode = o.value("filterMode").toString("ALL");
        item.filterCall = o.value("filterCall").toString();
        item.decFt8 = o.value("decFt8").toBool(true);
        item.decFt4 = o.value("decFt4").toBool(true);
        item.decWspr = o.value("decWspr").toBool(true);
        item.decJtty = o.value("decJtty").toBool(true);
        item.decCw = o.value("decCw").toBool(true);
        item.swlOnAir = o.value("swlOnAir").toBool(true);
        item.swlRx = std::clamp(o.value("swlRx").toInt(1), 1, 2);
        item.mapType = std::clamp(o.value("mapType").toInt(0), 0, 3);
        item.globeSpin = std::clamp(o.value("globeSpin").toInt(60), 0, 100);
        item.eqStyle = std::clamp(o.value("eqStyle").toInt(0), 0, EqStyleWidget::kStyleCount - 1);
        item.eqGradient = o.value("eqGradient").toBool(false);
        item.eqAnimate = o.value("eqAnimate").toBool(true);
        item.heightPx = std::clamp(o.value("heightPx").toInt(200), 80, 800);
        item.columns = std::clamp(o.value("columns").toInt(0), 0, 30);
        item.rows = std::clamp(o.value("rows").toInt(0), 0, 30);
        item.fillDown = o.value("fillDown").toBool(false);
        item.id = o.value("id").toString();
        item.title = o.value("title").toString();
        item.source = o.value("source").toString();
        item.min = o.value("min").toDouble(0.0);
        item.max = o.value("max").toDouble(100.0);
        item.unit = o.value("unit").toString();
        item.decimals = std::clamp(o.value("decimals").toInt(1), 0, 3);
        item.peakHold = o.value("peakHold").toBool(true);
        item.stickyPeak = o.value("stickyPeak").toBool(false);
        item.warnOn = o.value("warnOn").toBool(false);
        item.warnAbove = o.value("warnAbove").toDouble(0.0);
        item.alarmOn = o.value("alarmOn").toBool(false);
        item.alarmAbove = o.value("alarmAbove").toDouble(0.0);
        item.ownFont = o.value("ownFont").toBool(false);
        item.fontFamily = o.value("fontFamily").toString();
        item.sizePercent = std::clamp(o.value("sizePercent").toInt(100), 50, 400);
        item.style = o.value("style").toString();
        if (item.group && item.title.isEmpty()) continue;
        if (!item.group && item.kind == 0 && (item.source.isEmpty() || item.max <= item.min)) continue;
        if (item.group && item.id.isEmpty()) {
            item.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            addedId = true;
        }
        _items.push_back(item);
    }
    if (addedId) Save();
    // Developer aid (with HL2_HUD_PREVIEW): a "Signal" group holding the RX1 signal meter, so hiding the original meter can be checked. Never saved.
    if (qEnvironmentVariableIsSet("HL2_HUD_PREVIEW")) {
        CustomMeterItem header;
        header.group = true;
        header.id = "hud-preview-signal";
        header.title = "Signal";
        _items.push_back(header);
        for (const char* previewSource : {"rx1.smeter", "rx.adcPeak", "rx1.noiseFloor", "rx.audio"}) {
            const CustomMeterSource* source = FindSource(previewSource);
            if (!source) continue;
            CustomMeterItem meter;
            meter.source = source->id;
            meter.title = source->name;
            meter.unit = source->unit;
            meter.decimals = source->decimals;
            if (const MeterWidget* widget = source->widget ? source->widget() : nullptr) {
                meter.min = widget->Min();
                meter.max = widget->Max();
            }
            _items.push_back(meter);
        }
    }
}

void CustomMetersPanel::Save() const {
    QJsonArray array;
    bool inPreviewGroup = false;   // the developer-aid group (HL2_HUD_PREVIEW) is never saved
    for (const CustomMeterItem& item : _items) {
        if (item.group) inPreviewGroup = (item.id == "hud-preview-signal");
        if (inPreviewGroup) continue;
        QJsonObject o;
        o["group"] = item.group;
        o["title"] = item.title;
        if (item.kind != 0) {
            o["kind"] = item.kind;
            o["columns"] = item.columns;
            o["rows"] = item.rows;
            o["fillDown"] = item.fillDown;
            o["maxRows"] = item.maxRows;
            o["showHeader"] = item.showHeader;
            o["clickToTune"] = item.clickToTune;
            o["listColumns"] = QJsonArray::fromStringList(item.listColumns);
            o["toggles"] = QJsonArray::fromStringList(item.toggles);
            o["rotDial"] = item.rotDial;
            o["rotNumeric"] = item.rotNumeric;
            o["rotStyle"] = item.rotStyle;
            o["antAuto"] = item.antAuto;
            o["antWifi"] = item.antWifi;
            o["ampControls"] = item.ampControls;
            o["ampReadings"] = item.ampReadings;
            o["beaconMap"] = item.beaconMap;
            o["beaconLog"] = item.beaconLog;
            o["vkRequireArm"] = item.vkRequireArm;
            o["vkArmSecs"] = item.vkArmSecs;
            o["qslSeconds"] = item.qslSeconds;
            o["filterBand"] = item.filterBand;
            o["filterMode"] = item.filterMode;
            o["filterCall"] = item.filterCall;
            o["decFt8"] = item.decFt8;
            o["decFt4"] = item.decFt4;
            o["decWspr"] = item.decWspr;
            o["decJtty"] = item.decJtty;
            o["decCw"] = item.decCw;
            o["swlOnAir"] = item.swlOnAir;
            o["swlRx"] = item.swlRx;
            o["mapType"] = item.mapType;
            o["globeSpin"] = item.globeSpin;
            o["eqStyle"] = item.eqStyle;
            o["eqGradient"] = item.eqGradient;
            o["eqAnimate"] = item.eqAnimate;
            o["heightPx"] = item.heightPx;
        }
        if (item.group) {
            o["id"] = item.id;
        } else {
            o["source"] = item.source;
            o["min"] = item.min;
            o["max"] = item.max;
            o["unit"] = item.unit;
            o["decimals"] = item.decimals;
            o["peakHold"] = item.peakHold;
            o["stickyPeak"] = item.stickyPeak;
            o["warnOn"] = item.warnOn;
            o["warnAbove"] = item.warnAbove;
            o["alarmOn"] = item.alarmOn;
            o["alarmAbove"] = item.alarmAbove;
            o["ownFont"] = item.ownFont;
            o["fontFamily"] = item.fontFamily;
            o["sizePercent"] = item.sizePercent;
            o["style"] = item.style;
        }
        array.append(o);
    }
    const QString json = QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
    {
        QSettings settings;
        const QString previous = settings.value(kLayoutKey).toString();
        if (settings.contains(kLayoutKey) && previous != json) {
            HudUndoEntry e;
            e.layoutJson = previous;
            PushHudUndo(std::move(e));
        }
        settings.setValue(kLayoutKey, json);
    }
}

bool CustomMetersPanel::UndoLastChange() {
    auto& stack = HudUndoStack();
    if (stack.empty()) return false;
    const HudUndoEntry top = stack.back();
    stack.pop_back();
    HudUndoBusy() = true;
    if (top.layout) {
        QSettings().setValue(kLayoutKey, top.layoutJson);
        Load();
        Rebuild();
        SyncGroupWindows();
    } else {
        // Every HUD position changed in the same moment (HUDs moved in one go) goes back with it.
        std::vector<HudUndoEntry> batch{top};
        while (!stack.empty() && !stack.back().layout && top.ms - stack.back().ms < 400) {
            batch.push_back(stack.back());
            stack.pop_back();
        }
        for (const HudUndoEntry& e : batch) {
            const auto it = _groupWindows.find(e.groupId);
            if (it != _groupWindows.end()) it->second->PlaceAt(e.pos.x(), e.pos.y());
            else QSettings().setValue("customMeters/groupHudPos/" + e.groupId, e.pos);
        }
    }
    HudUndoBusy() = false;
    return true;
}

void CustomMetersPanel::ShowAllOptions() {
    _mainWindow->ShowSettingsWindow();
    // Select this page in every tab widget above it (the Display tab, then Custom Meters).
    for (QWidget* page = this; page; page = page->parentWidget()) {
        auto* stack = qobject_cast<QStackedWidget*>(page->parentWidget());
        if (!stack) continue;
        if (auto* tabs = qobject_cast<QTabWidget*>(stack->parentWidget())) tabs->setCurrentWidget(page);
    }
}

void CustomMetersPanel::Rebuild() {
    std::vector<const CustomMeterItem*> groups;
    const bool ungrouped = !_items.empty() && !_items.front().group;   // meters above the first group are shown on this page
    for (const CustomMeterItem& item : _items) {
        if (item.group) groups.push_back(&item);
    }
    const bool stillThere = (_selectedGroup.isEmpty() && ungrouped) ||
                            std::any_of(groups.begin(), groups.end(), [this](const CustomMeterItem* g) { return g->id == _selectedGroup; });
    if (!stillThere) _selectedGroup = groups.empty() || ungrouped ? QString() : groups.front()->id;
    {
        const QSignalBlocker blocker(_groupList);
        _groupList->clear();
        const auto addRow = [this](const QString& title, const QString& id) {
            auto* row = new QListWidgetItem(title, _groupList);
            row->setData(Qt::UserRole, id);
            if (id == _selectedGroup) _groupList->setCurrentItem(row);
        };
        if (ungrouped) addRow("Not in a group", QString());
        for (const CustomMeterItem* group : groups) addRow(group->title, group->id);
    }
    BuildDetail();
    SyncGroupWindows();
}

// The right-hand side and the bottom row: the group chosen in the list.
void CustomMetersPanel::BuildDetail() {
    _meters.clear();
    _showChecks.clear();
    const auto clear = [](QLayout* layout) {
        while (QLayoutItem* child = layout->takeAt(0)) {
            if (QWidget* w = child->widget()) {
                w->hide();
                w->deleteLater();
            }
            delete child;
        }
    };
    clear(_contentLayout);
    clear(_footerLayout);
    _meters.assign(_items.size(), nullptr);
    const QColor accent = AccentColor();
    const int header = GroupHeaderIndex(_selectedGroup);

    const auto heading = [this, accent](const QString& text) {
        auto* label = new QLabel(text, _content);
        label->setStyleSheet(QString("color: %1;").arg(accent.name()));
        _contentLayout->addWidget(label);
    };

    if (_items.empty()) {
        auto* hint = new QLabel("Nothing here yet. Press Add group window... to make a window of your own, then Add to this group to fill it.", _content);
        hint->setWordWrap(true);
        _contentLayout->addWidget(hint);
    }

    if (header >= 0) {
        const CustomMeterItem item = _items[static_cast<size_t>(header)];
        const QString id = item.id;
        heading(item.title);
        auto* box = new QWidget(_content);
        auto* boxLayout = new QVBoxLayout(box);
        boxLayout->setContentsMargins(0, 0, 0, 0);
        boxLayout->setSpacing(6);

        auto* show = new QCheckBox("Show window", box);
        const auto existing = _groupWindows.find(id);
        show->setChecked(existing != _groupWindows.end() && existing->second->Wanted());
        connect(show, &QCheckBox::toggled, this, [this, id](bool on) {
            const auto it = _groupWindows.find(id);
            if (it == _groupWindows.end()) return;
            it->second->SetWanted(on);
        });
        _showChecks[id] = show;
        auto* startup = new QCheckBox("Open at start-up", box);
        startup->setChecked(QSettings().value(GroupStartupKey(id), false).toBool());
        connect(startup, &QCheckBox::toggled, this, [id](bool on) { QSettings().setValue(GroupStartupKey(id), on); });

        auto* modeCombo = new QComboBox(box);
        modeCombo->addItem("Own window", 0);
        modeCombo->addItem("HUD over RX1 spectrum", 1);
        modeCombo->addItem("HUD over RX2 spectrum", 2);
        modeCombo->addItem("Inside the RX Meters window", 3);
        modeCombo->addItem("Inside the TX Meters window", 4);
        const CustomMeterGroupDisplay display = CustomMeterGroupWindow::ReadDisplay(item.id);
        modeCombo->setCurrentIndex(std::max(0, modeCombo->findData(display.dock != 0 ? display.dock + 2 : display.mode)));
        auto* opacity = new QSlider(Qt::Horizontal, box);
        opacity->setRange(20, 100);
        opacity->setValue(display.opacityPercent);
        opacity->setMaximumWidth(220);
        auto* lock = new QCheckBox("Click through", box);
        lock->setChecked(display.clickThrough);
        auto* lockPositionCheck = new QCheckBox("Lock position", box);
        lockPositionCheck->setChecked(display.lockPosition);
        auto* freeDesktopCheck = new QCheckBox("Free on desktop", box);
        freeDesktopCheck->setChecked(display.freeDesktop);
        auto* fontCombo = new QFontComboBox(box);
        fontCombo->setEditable(false);
        if (!display.fontFamily.isEmpty()) fontCombo->setCurrentFont(QFont(display.fontFamily));
        else fontCombo->setCurrentFont(QFont("Segoe UI"));
        auto* sizeSpin = new QSpinBox(box);
        sizeSpin->setRange(kHudMinSizePercent, kHudMaxSizePercent);
        sizeSpin->setSuffix(" %");
        sizeSpin->setValue(display.sizePercent);
        auto* styleCombo = new QComboBox(box);
        styleCombo->addItem("App meter style", QString());
        for (const QString& s : MeterWidget::AvailableStyles()) styleCombo->addItem(s, s);
        styleCombo->setCurrentIndex(std::max(0, styleCombo->findData(display.meterStyle)));
        auto* whenCombo = new QComboBox(box);
        whenCombo->addItem("Always", 0);
        whenCombo->addItem("Only while transmitting", 1);
        whenCombo->addItem("Only while receiving", 2);
        whenCombo->setCurrentIndex(display.showWhen);
        auto* topCheck = new QCheckBox("On top of all programs", box);
        topCheck->setChecked(display.onTopOfAll);
        auto* backing = new QSlider(Qt::Horizontal, box);
        backing->setRange(0, 80);
        backing->setValue(display.backingPercent);
        backing->setMaximumWidth(220);
        auto* lockItemsCheck = new QCheckBox("Lock items", box);
        lockItemsCheck->setChecked(display.lockItems);
        auto apply = [this, id, modeCombo, opacity, lock, lockPositionCheck, freeDesktopCheck, fontCombo, styleCombo, topCheck, whenCombo, backing, lockItemsCheck] {
            QSettings settings;
            settings.setValue("customMeters/groupMode/" + id, modeCombo->currentData().toInt());
            settings.setValue("customMeters/groupOpacity/" + id, opacity->value());
            settings.setValue("customMeters/groupClickThrough/" + id, lock->isChecked());
            settings.setValue("customMeters/groupFont/" + id, fontCombo->currentFont().family());
            settings.setValue("customMeters/groupStyle/" + id, styleCombo->currentData().toString());
            settings.setValue("customMeters/groupBacking/" + id, backing->value());
            settings.setValue("customMeters/groupTopMost/" + id, topCheck->isChecked());
            settings.setValue("customMeters/groupShowWhen/" + id, whenCombo->currentData().toInt());
            settings.setValue("customMeters/groupLockItems/" + id, lockItemsCheck->isChecked());
            settings.setValue("customMeters/groupLockPosition/" + id, lockPositionCheck->isChecked());
            settings.setValue("customMeters/groupFreeDesktop/" + id, freeDesktopCheck->isChecked());
            const auto it = _groupWindows.find(id);
            if (it != _groupWindows.end()) it->second->ApplyDisplay();
        };
        // A slider or spin box fires on every step: wait until the changes stop, then save and apply once (applying rebuilds the window).
        auto* applyTimer = new QTimer(box);
        applyTimer->setSingleShot(true);
        applyTimer->setInterval(150);
        connect(applyTimer, &QTimer::timeout, this, apply);
        auto later = [applyTimer] { applyTimer->start(); };
        connect(modeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, later);
        connect(opacity, &QSlider::valueChanged, this, later);
        connect(lock, &QCheckBox::toggled, this, later);
        connect(fontCombo, &QFontComboBox::currentFontChanged, this, [later](const QFont&) { later(); });
        // Written only when the box itself is changed: its value must not undo a size since dragged on the HUD.
        connect(sizeSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [id, later](int percent) {
            QSettings().setValue("customMeters/groupSize/" + id, percent);
            QSettings().remove("customMeters/groupOwnScale/" + id);
            later();
        });
        connect(styleCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, later);
        connect(backing, &QSlider::valueChanged, this, later);
        connect(topCheck, &QCheckBox::toggled, this, later);
        connect(whenCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, later);
        connect(lockItemsCheck, &QCheckBox::toggled, this, later);
        connect(lockPositionCheck, &QCheckBox::toggled, this, later);
        connect(freeDesktopCheck, &QCheckBox::toggled, this, later);

        auto* ticks = new QHBoxLayout();
        ticks->addWidget(show);
        ticks->addWidget(startup);
        ticks->addWidget(lock);
        ticks->addStretch(1);
        boxLayout->addLayout(ticks);
        auto* shown = new QFormLayout();
        shown->addRow("Show as:", modeCombo);
        shown->addRow("Show when:", whenCombo);
        boxLayout->addLayout(shown);
        modeCombo->setMaximumWidth(260);
        whenCombo->setMaximumWidth(260);

        // The look of the group. Closed to start with: the same choices are on the window's or HUD's right-click menu.
        const bool open = QSettings().value("customMetersWindow/appearanceOpen", false).toBool();
        auto* more = new QToolButton(box);
        more->setText("Appearance");
        more->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        more->setAutoRaise(true);
        more->setCheckable(true);
        more->setChecked(open);
        more->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
        boxLayout->addWidget(more, 0, Qt::AlignLeft);
        auto* looks = new QWidget(box);
        auto* form = new QFormLayout(looks);
        form->setContentsMargins(18, 0, 0, 0);
        form->addRow("Style:", styleCombo);
        // The style is a meter design: with no meter in the group it would change nothing, so it is not shown.
        bool hasMeters = false;
        for (int i = GroupHeaderIndex(id) + 1; i > 0 && i < static_cast<int>(_items.size()) && !_items[static_cast<size_t>(i)].group; ++i)
            hasMeters = hasMeters || _items[static_cast<size_t>(i)].kind == 0;
        form->setRowVisible(styleCombo, hasMeters);
        form->addRow("Size:", sizeSpin);
        auto* gripHint = new QLabel("Drag the grip in the HUD's bottom-right corner.", looks);
        gripHint->setWordWrap(true);
        form->addRow("Size:", gripHint);
        const auto showSizeRow = [id, form, sizeSpin, gripHint, modeCombo] {
            const int mode = modeCombo->currentData().toInt();
            const bool hud = mode == 1 || mode == 2;
            if (!hud) {   // it may have been dragged to another size as a HUD since this page was built
                const QSignalBlocker blocker(sizeSpin);
                sizeSpin->setValue(CustomMeterGroupWindow::ReadDisplay(id).sizePercent);
            }
            form->setRowVisible(sizeSpin, !hud);
            form->setRowVisible(gripHint, hud);
        };
        connect(modeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), gripHint, showSizeRow);
        form->addRow("Font:", fontCombo);
        form->addRow("Opacity:", opacity);
        form->addRow("Backing:", backing);
        form->addRow(lockPositionCheck);
        form->addRow(lockItemsCheck);
        form->addRow(freeDesktopCheck);
        form->addRow(topCheck);
        showSizeRow();
        for (QWidget* w : {static_cast<QWidget*>(styleCombo), static_cast<QWidget*>(fontCombo)}) w->setMaximumWidth(260);
        sizeSpin->setMaximumWidth(110);
        looks->setVisible(open);
        connect(more, &QToolButton::toggled, looks, [more, looks](bool on) {
            QSettings().setValue("customMetersWindow/appearanceOpen", on);
            more->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
            looks->setVisible(on);
        });
        boxLayout->addWidget(looks);
        // Hover help for the group's boxes (wrapped: only the tooltip catalogue's own texts are wrapped for us).
        const auto tipFor = [](QWidget* widget, const char* text) { widget->setToolTip(QStringLiteral("<qt>") + QString::fromUtf8(text) + QStringLiteral("</qt>")); };
        tipFor(show, "Shows or hides this group's window or HUD.");
        tipFor(startup, "Shows it again each time the program starts.");
        tipFor(lock, "HUD only: the mouse goes through it to what is behind. It then cannot be moved, resized or right-clicked until this is switched off here.");
        tipFor(modeCombo, "Its own window, a see-through HUD over the RX1 or RX2 spectrum, or inside the RX or TX Meters window.");
        tipFor(whenCombo, "Show it always, only while transmitting, or only while receiving.");
        tipFor(more, "Shows or hides this group's look settings.");
        tipFor(styleCombo, "The design of this group's meters.");
        tipFor(sizeSpin, "How large the contents of this window are. A HUD is sized with the grip in its corner instead.");
        tipFor(gripHint, "Move the mouse over the HUD, then drag the grip. Double-click the grip to put back its usual size.");
        tipFor(fontCombo, "The font for this group's text.");
        tipFor(opacity, "HUD only: how solid it is. A lower figure lets more show through.");
        tipFor(backing, "HUD only: how dark the panel behind its contents is.");
        tipFor(lockPositionCheck, "HUD only: it cannot be moved or resized. Its buttons still work.");
        tipFor(lockItemsCheck, "HUD only: Ctrl + drag cannot reorder its items or pull them out.");
        tipFor(freeDesktopCheck, "HUD only, on by default: drag it anywhere, off the spectrum onto the desktop or another monitor, and it stays there. Until you drag it, it sits on the spectrum.");
        tipFor(topCheck, "HUD only: stays in front of other programs too.");
        _contentLayout->addWidget(box);

        // ---- the bottom row: the group as a whole
        auto* footer = new QWidget(this);
        auto* footerRow = new QHBoxLayout(footer);
        footerRow->setContentsMargins(0, 0, 0, 0);
        auto* preview = new QCheckBox("Preview with test values", footer);
        {
            const auto live = _groupWindows.find(id);
            preview->setChecked(live != _groupWindows.end() && live->second->Preview());   // the tick shows the real state after a rebuild
        }
        connect(preview, &QCheckBox::toggled, this, [this, id, show](bool on) {
            if (on) show->setChecked(true);
            const auto it = _groupWindows.find(id);
            if (it != _groupWindows.end()) it->second->SetPreview(on);
        });
        footerRow->addWidget(preview);
        footerRow->addStretch(1);
        auto* rename = new QPushButton("Rename...", footer);
        connect(rename, &QPushButton::clicked, this, [this, id] { EditItem(GroupHeaderIndex(id)); });
        footerRow->addWidget(rename);
        auto* copyStyle = new QPushButton("Copy style to all groups", footer);
        connect(copyStyle, &QPushButton::clicked, this, [this, id, opacity, fontCombo, styleCombo, backing, copyStyle, hasMeters] {
            std::vector<QString> others;
            for (const CustomMeterItem& other : _items) {
                if (other.group && other.id != id) others.push_back(other.id);
            }
            if (others.empty()) {
                QMessageBox::information(this, "Copy style", "There are no other groups to copy to.");
                return;
            }
            const auto answer = QMessageBox::question(copyStyle, "Copy style",
                                                      QString("Give the other %1 group(s) this group's font, %2opacity and backing?\n\nTheir places, sizes and locks are not changed.")
                                                          .arg(others.size()).arg(hasMeters ? "meter style, " : ""));
            if (answer != QMessageBox::Yes) return;
            QSettings settings;
            for (const QString& target : others) {
                settings.setValue("customMeters/groupOpacity/" + target, opacity->value());
                settings.setValue("customMeters/groupFont/" + target, fontCombo->currentFont().family());
                if (hasMeters) settings.setValue("customMeters/groupStyle/" + target, styleCombo->currentData().toString());
                settings.setValue("customMeters/groupBacking/" + target, backing->value());
                const auto window = _groupWindows.find(target);
                if (window != _groupWindows.end()) window->second->ApplyDisplay();
            }
            QTimer::singleShot(0, this, [this] { Rebuild(); });   // the other groups' boxes show their new values (after this click has finished)
        });
        footerRow->addWidget(copyStyle);
        auto* removeGroup = new QPushButton("Remove group...", footer);
        connect(removeGroup, &QPushButton::clicked, this, [this, id] { RemoveGroup(GroupHeaderIndex(id)); });
        footerRow->addWidget(removeGroup);
        tipFor(preview, "Moves the meters with test values, so the look can be seen without the radio. Not saved.");
        tipFor(rename, "Changes this group's name.");
        tipFor(copyStyle, "Gives every other group this one's font, opacity and backing, and its meter style if it has meters. Asks first.");
        tipFor(removeGroup, "Removes this group's window. Asks first.");
        _footerLayout->addWidget(footer);
    }

    // ---- the meters and controls in the chosen group (or the meters above the first group)
    auto* add = new QPushButton(header >= 0 ? "Add to this group" : "Add", _content);
    add->setMenu(_addMenu);
    add->setToolTip(header >= 0 ? "<qt>Adds a meter or control to this group.</qt>" : "<qt>Adds a meter or control to this page.</qt>");
    heading(header >= 0 ? "Meters and controls in this group" : "Meters shown on this page");
    _contentLayout->addWidget(add, 0, Qt::AlignLeft);

    const int first = header >= 0 ? header + 1 : 0;
    int end = first;
    while (end < static_cast<int>(_items.size()) && !_items[static_cast<size_t>(end)].group) ++end;
    if (header < 0 && !_selectedGroup.isEmpty()) end = first;
    if (end > first) {
        auto* hint = new QLabel(QString::fromUtf8("Drag \xE2\x89\xA1 to reorder. On a HUD, Ctrl + drag moves an item."), _content);
        hint->setStyleSheet("color: #9aa4b0;");
        hint->setWordWrap(true);
        _contentLayout->addWidget(hint);
    }
    for (int i = first; i < end; ++i) {
        const CustomMeterItem& item = _items[static_cast<size_t>(i)];
        auto* row = new DropRow(_content);
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        row->onDrop = [this, i](int source, bool after) { MoveRowTo(source, i, after); };
        rowLayout->addWidget(new DragHandle(i, row, row), 0, Qt::AlignTop);

        if (item.kind != 0) {
            auto* label = new QLabel(QString("%1  -  %2").arg(item.title.isEmpty() ? QString("(no title)") : item.title, (item.kind >= 23 ? (tabledata::IsViewKind(item.kind) ? QString("%1, %2 px high").arg(tabledata::WindowKindName(item.kind)).arg(item.heightPx) : QString("%1 list, %2 rows").arg(tabledata::WindowKindName(item.kind)).arg(item.maxRows)) : item.kind == 1 ? QString("band buttons") + GridText(item) : item.kind == 2 ? QString("mode buttons") + GridText(item) : item.kind == 9 ? QString("on/off buttons") + GridText(item) : item.kind == 10 ? QString("TX spectrum, %1 px high").arg(item.heightPx) : item.kind == 11 ? QString("Rotator, %1 px dial").arg(item.heightPx) : item.kind == 12 ? QString("Antenna switch") : item.kind == 13 ? QString("Amplifier") : item.kind == 16 ? QString("Beacon Monitor") : item.kind == 21 ? QString("PureSignal badge") : item.kind == 18 ? QString("Voice keyer") : item.kind == 19 ? QString("QSL card show, %1 px high").arg(item.heightPx) : item.kind == 20 ? QString("SSTV picture, %1 px high").arg(item.heightPx) : item.kind == 15 ? QString("%1, %2 px high").arg(item.mapType == 1 ? "Live Map (web)" : item.mapType == 2 ? "Propagation Map (web)" : item.mapType == 3 ? "3D globe" : "Live map").arg(item.heightPx) : item.kind == 3 ? QString("RX1 graphic EQ") : item.kind == 4 ? QString("RX2 graphic EQ") : item.kind == 5 ? QString("TX graphic EQ") : item.kind == 6 ? QString("Digital Decodes list, %1 rows").arg(item.maxRows) : item.kind == 7 ? QString("VFO Favorites list, %1 rows").arg(item.maxRows) : item.kind == 14 ? QString("Shortwave stations list, %1 rows").arg(item.maxRows) : item.kind == 17 ? QString("FreeDV Reporter list, %1 rows").arg(item.maxRows) : item.kind == 22 ? QString("CW Skimmer list, %1 rows").arg(item.maxRows) : QString("DX spots list, %1 rows").arg(item.maxRows))), row);
            rowLayout->addWidget(label, 1);
        } else if (header < 0) {
            // Above the first group title: shown live here.
            MeterWidget* meter = MakeCustomMeter(item, row, FindSource(item.source) == nullptr);
            rowLayout->addWidget(meter, 1);
            _meters[static_cast<size_t>(i)] = meter;
        } else {
            const CustomMeterSource* source = FindSource(item.source);
            const QString detail = source ? source->name : QString("(reading not available)");
            rowLayout->addWidget(new QLabel(QString("%1  -  %2").arg(item.title, detail), row), 1);
        }

        const auto addButton = [&](const QString& text, const QString& tip, bool enabled, auto handler) {
            auto* b = new QToolButton(row);
            b->setText(text);
            b->setToolTip("<qt>" + QString(tip) + "</qt>");
            b->setAutoRaise(true);
            b->setEnabled(enabled);
            connect(b, &QToolButton::clicked, this, handler);
            rowLayout->addWidget(b, 0, Qt::AlignTop);
            return b;
        };
        addButton(QString::fromUtf8("\xE2\x96\xB2"), "Moves this item up.", i > first, [this, i] { MoveItem(i, -1); });
        addButton(QString::fromUtf8("\xE2\x96\xBC"), "Moves this item down.", i + 1 < end, [this, i] { MoveItem(i, +1); });
        // Moving to another group used to be done by moving past its title; the groups are no longer all on show, so it has its own button.
        auto* moveMenu = new QMenu(row);
        for (const CustomMeterItem& other : _items) {
            if (!other.group || other.id == _selectedGroup) continue;
            const QString target = other.id;
            moveMenu->addAction(QString(other.title).replace("&", "&&"), this, [this, i, target] {
                QTimer::singleShot(0, this, [this, i, target] { MoveItemToGroup(i, target, static_cast<int>(_items.size())); });
            });
        }
        QToolButton* moveTo = addButton("Move to", "Moves this item to another group.", !moveMenu->isEmpty(), [] {});
        moveTo->setMenu(moveMenu);
        moveTo->setPopupMode(QToolButton::InstantPopup);
        addButton("Edit", "Changes this item's settings.", true, [this, i] { EditItem(i); });
        addButton(QString::fromUtf8("\xE2\x9C\x95"), "Deletes this item, after asking.", true, [this, i] { DeleteItem(i); });
        _contentLayout->addWidget(row);
    }
    _contentLayout->addStretch(1);
}

// Makes sure every group has its window with the right title and meters, and drops the windows of groups that no longer exist.
void CustomMetersPanel::SyncGroupWindows() {
    struct Group {
        QString id, title;
        std::vector<CustomMeterItem> meters;
    };
    std::vector<Group> groups;
    for (const auto& item : _items) {
        if (item.group) groups.push_back({item.id, item.title, {}});
        else if (!groups.empty()) groups.back().meters.push_back(item);
    }
    int slot = 0;
    for (const auto& group : groups) {
        auto it = _groupWindows.find(group.id);
        if (it == _groupWindows.end()) {
            const QString id = group.id;
            auto window = std::make_unique<CustomMeterGroupWindow>(
                id, [this](const QString& source) { return FindSource(source); },
                [this](int rx) -> QWidget* { return _anchors ? _anchors(rx) : nullptr; },
                [this]() { return _txActive && _txActive(); },
                [this, id] {   // the user closed the window itself: untick its "Show window" box
                    if (id.startsWith("winhud.")) QSettings().setValue(GroupStartupKey(id), false);   // hidden: not back at the next start
                    const auto check = _showChecks.find(id);
                    if (check != _showChecks.end()) {
                        const QSignalBlocker blocker(check->second);
                        check->second->setChecked(false);
                    }
                },
                _mainWindow);
            it = _groupWindows.emplace(group.id, std::move(window)).first;
            it->second->SetChoiceHooks([this]() -> const HudChoiceHooks* { return &_choiceHooks; });
            it->second->SetDockHostLookup([this](int which) -> QWidget* { return _mainWindow->MeterDockHost(which); });
            it->second->SetListHooks([this]() -> const HudListHooks* { return &_listHooks; });
            it->second->SetEqHooks([this]() -> const HudEqHooks* { return &_eqHooks; });
            it->second->SetSpectrumHooks([this]() -> const HudSpectrumHooks* { return &_spectrumHooks; });
            it->second->SetRotatorHooks([this]() -> const HudRotatorHooks* { return &_rotatorHooks; });
            it->second->SetAntennaHooks([this]() -> const HudAntennaHooks* { return &_antennaHooks; });
            it->second->SetAmplifierHooks([this]() -> const HudAmplifierHooks* { return &_amplifierHooks; });
            it->second->SetMapHooks([this]() -> const HudMapHooks* { return &_mapHooks; });
            it->second->SetBeaconHooks([this]() -> const HudBeaconHooks* { return &_beaconHooks; });
            it->second->SetVoiceKeyerHooks([this]() -> const HudVoiceKeyerHooks* { return &_voiceKeyerHooks; });
            it->second->SetViewHooks([this]() -> const HudViewHooks* { return &_viewHooks; });
            it->second->SetMapTypeHandler([this](const QString& g, int i, int type) { MapTypeChosen(g, i, type); });
            it->second->SetItemDroppedHandler([this](const QString& g, int i, const QPoint& p, const QPoint& h) { ItemDropped(g, i, p, h); });
            it->second->SetDeleteEmptyHandler([this](const QString& id) {
                for (int i = 0; i < static_cast<int>(_items.size()); ++i) {
                    if (_items[static_cast<size_t>(i)].group && _items[static_cast<size_t>(i)].id == id) { RemoveGroup(i); return; }
                }
            });
            it->second->SetOptionsMenuHandlers(
                [this] { QTimer::singleShot(0, this, [this] { Rebuild(); }); },   // the page's own boxes must show the new value, or their next change would write the old one back
                [this, id] {
                    _selectedGroup = id;
                    QSettings().setValue("customMetersWindow/appearanceOpen", true);   // straight to this one's own options
                    Rebuild();
                    ShowAllOptions();
                });
            it->second->SetAntennaOptionHandler([this](const QString& g, int i, int columns, bool a, bool w) { AntennaOptionsChosen(g, i, columns, a, w); });
            it->second->SetVoiceKeyerOptionHandler([this](const QString& g, int i, int columns, int armSecs) { VoiceKeyerOptionsChosen(g, i, columns, armSecs); });
            it->second->SetEqLookHandler([this](const QString& g, int i, int look, bool gradient, bool animate) { EqLookChosen(g, i, look, gradient, animate); });
            it->second->SetDefaultSlot(slot);
            it->second->ApplyDisplay();
        }
        it->second->SetContent(group.title, group.meters);
        ++slot;
    }
    for (auto it = _groupWindows.begin(); it != _groupWindows.end();) {
        const bool kept = std::any_of(groups.begin(), groups.end(), [&](const Group& g) { return g.id == it->first; });
        if (kept) {
            ++it;
        } else {
            // This can run from inside that very window's own handler (a drop that empties a floating group, or its delete-empty button ->
            // RemoveGroup -> Rebuild -> here). Destroying it on the spot would free the window while its event handler is still on the stack,
            // so it is taken out of the map and deleted once that handler has returned.
            CustomMeterGroupWindow* gone = it->second.release();
            it = _groupWindows.erase(it);
            gone->HideForRemoval();   // (and no position saved under the removed group's id)
            gone->deleteLater();
        }
    }
}

void CustomMetersPanel::Tick() {
    UpdateOriginalSignalMeters();   // also while this tab is closed: the HUDs are what matter
    StackUnplacedHuds();
    if (!isVisible()) return;
    for (size_t i = 0; i < _items.size() && i < _meters.size(); ++i) {
        if (_meters[i]) FeedMeter(_meters[i], _items[i], FindSource(_items[i].source));
    }
}

bool CustomMetersPanel::EditMeterDialog(CustomMeterItem& item, bool isNew) {
    QDialog dialog(this);
    dialog.setWindowTitle(isNew ? "Add meter" : "Edit meter");
    auto* form = new QFormLayout(&dialog);

    auto* sourceCombo = new QComboBox(&dialog);
    for (const auto& source : _sources) sourceCombo->addItem(source.name, source.id);
    const int current = sourceCombo->findData(item.source);
    if (current >= 0) sourceCombo->setCurrentIndex(current);
    form->addRow("Reading:", sourceCombo);

    auto* titleEdit = new QLineEdit(item.title, &dialog);
    titleEdit->setPlaceholderText("Name shown on the meter");
    form->addRow("Title:", titleEdit);
    auto* unitEdit = new QLineEdit(item.unit, &dialog);
    unitEdit->setPlaceholderText("for example W or dB (optional)");
    form->addRow("Unit:", unitEdit);
    auto* minSpin = new QDoubleSpinBox(&dialog);
    minSpin->setRange(-1.0e6, 1.0e6);
    minSpin->setDecimals(2);
    minSpin->setValue(item.min);
    form->addRow("Minimum:", minSpin);
    auto* maxSpin = new QDoubleSpinBox(&dialog);
    maxSpin->setRange(-1.0e6, 1.0e6);
    maxSpin->setDecimals(2);
    maxSpin->setValue(item.max);
    form->addRow("Maximum:", maxSpin);
    auto* decimalsSpin = new QSpinBox(&dialog);
    decimalsSpin->setRange(0, 3);
    decimalsSpin->setValue(item.decimals);
    form->addRow("Decimals shown:", decimalsSpin);
    auto* peakCheck = new QCheckBox("Peak-hold marker (white, holds a short while)", &dialog);
    peakCheck->setChecked(item.peakHold);
    form->addRow(peakCheck);
    auto* stickyCheck = new QCheckBox("Sticky peak marker (amber, stays until you click the meter)", &dialog);
    stickyCheck->setChecked(item.stickyPeak);
    form->addRow(stickyCheck);
    auto* warnCheck = new QCheckBox("Amber warning above", &dialog);
    warnCheck->setChecked(item.warnOn);
    auto* warnSpin = new QDoubleSpinBox(&dialog);
    warnSpin->setRange(-100000.0, 100000.0);
    warnSpin->setDecimals(2);
    warnSpin->setValue(item.warnAbove);
    warnSpin->setEnabled(item.warnOn);
    connect(warnCheck, &QCheckBox::toggled, warnSpin, &QWidget::setEnabled);
    form->addRow(warnCheck, warnSpin);
    auto* alarmCheck = new QCheckBox("Red alarm above", &dialog);
    alarmCheck->setChecked(item.alarmOn);
    auto* alarmSpin = new QDoubleSpinBox(&dialog);
    alarmSpin->setRange(-100000.0, 100000.0);
    alarmSpin->setDecimals(2);
    alarmSpin->setValue(item.alarmAbove);
    alarmSpin->setEnabled(item.alarmOn);
    connect(alarmCheck, &QCheckBox::toggled, alarmSpin, &QWidget::setEnabled);
    form->addRow(alarmCheck, alarmSpin);

    auto* styleCombo = new QComboBox(&dialog);
    styleCombo->addItem("(group's / app's style)", QString());
    for (const QString& s : MeterWidget::AvailableStyles()) styleCombo->addItem(s, s);
    styleCombo->setCurrentIndex(std::max(0, styleCombo->findData(item.style)));
    form->addRow("Meter style:", styleCombo);

    // This meter's own font and size; off = it follows its group's font settings (Settings > Display > Custom Meters).
    auto* ownFontCheck = new QCheckBox("Own font and size for this meter (otherwise the group's)", &dialog);
    ownFontCheck->setChecked(item.ownFont);
    form->addRow(ownFontCheck);
    auto* fontCombo = new QFontComboBox(&dialog);
    fontCombo->setEditable(false);
    fontCombo->setCurrentFont(QFont(item.fontFamily.isEmpty() ? QString("Segoe UI") : item.fontFamily));
    form->addRow("Font:", fontCombo);
    auto* sizeSpin = new QSpinBox(&dialog);
    sizeSpin->setRange(50, 400);
    sizeSpin->setSuffix(" %");
    sizeSpin->setValue(item.sizePercent);
    form->addRow("Size:", sizeSpin);
    auto updateFontEnabled = [=] {
        const bool on = ownFontCheck->isChecked();
        fontCombo->setEnabled(on);
        sizeSpin->setEnabled(on);
    };
    connect(ownFontCheck, &QCheckBox::toggled, &dialog, updateFontEnabled);
    updateFontEnabled();

    // Choosing a reading fills in sensible defaults (while the title is still the previous reading's name or empty).
    QString lastDefaultName = isNew ? QString() : item.title;
    auto applyDefaults = [&, this] {
        const CustomMeterSource* source = FindSource(sourceCombo->currentData().toString());
        if (!source) return;
        if (titleEdit->text().isEmpty() || titleEdit->text() == lastDefaultName) titleEdit->setText(source->name);
        lastDefaultName = source->name;
        unitEdit->setText(source->unit);
        decimalsSpin->setValue(source->decimals);
        if (const MeterWidget* widget = source->widget ? source->widget() : nullptr) {
            minSpin->setValue(widget->Min());
            maxSpin->setValue(widget->Max());
        }
    };
    if (isNew) applyDefaults();
    connect(sourceCombo, &QComboBox::currentIndexChanged, &dialog, [&] { applyDefaults(); });

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {   // checked here, so the dialog stays open and nothing the user typed is lost
        if (maxSpin->value() <= minSpin->value()) {
            QMessageBox::warning(&dialog, "Custom meter", "The maximum must be larger than the minimum.");
            return;
        }
        dialog.accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    form->addRow(buttons);

    if (dialog.exec() != QDialog::Accepted) return false;
    if (sourceCombo->currentIndex() < 0) return false;
    item.source = sourceCombo->currentData().toString();
    item.title = titleEdit->text().trimmed().isEmpty() ? sourceCombo->currentText() : titleEdit->text().trimmed();
    item.unit = unitEdit->text().trimmed();
    item.min = minSpin->value();
    item.max = maxSpin->value();
    item.decimals = decimalsSpin->value();
    item.peakHold = peakCheck->isChecked();
    item.stickyPeak = stickyCheck->isChecked();
    item.warnOn = warnCheck->isChecked();
    item.warnAbove = warnSpin->value();
    item.alarmOn = alarmCheck->isChecked();
    item.alarmAbove = alarmSpin->value();
    item.ownFont = ownFontCheck->isChecked();
    item.style = styleCombo->currentData().toString();
    item.fontFamily = fontCombo->currentFont().family();
    item.sizePercent = sizeSpin->value();
    return true;
}

// A new item goes to the end of the group chosen in the list. With "Not in a group" chosen, a meter stays above the first group; anything
// else only lives in a group, so it joins the last one (which is then shown).
void CustomMetersPanel::PlaceNewItem(const CustomMeterItem& item) {
    const int header = GroupHeaderIndex(_selectedGroup);
    if (header >= 0) {
        _items.insert(_items.begin() + header + 1 + GroupItemCount(header), item);
        return;
    }
    const auto firstGroup = std::find_if(_items.begin(), _items.end(), [](const CustomMeterItem& i) { return i.group; });
    if (item.kind == 0) {
        _items.insert(firstGroup, item);
        return;
    }
    _items.push_back(item);
    for (const CustomMeterItem& other : _items) {
        if (other.group) _selectedGroup = other.id;
    }
}

void CustomMetersPanel::AddMeter() {
    if (_sources.empty()) return;
    CustomMeterItem item;
    item.source = _sources.front().id;
    if (!EditMeterDialog(item, /*isNew=*/true)) return;
    PlaceNewItem(item);
    Save();
    Rebuild();
}

// Title and grid layout of a band / mode button row.
bool CustomMetersPanel::EditChoiceDialog(CustomMeterItem& item) {
    QDialog dialog(this);
    dialog.setWindowTitle(item.kind == 1 ? "Band buttons" : item.kind == 9 ? "On/off buttons" : "Mode buttons");
    auto* form = new QFormLayout(&dialog);
    auto* titleEdit = new QLineEdit(item.title, &dialog);
    form->addRow("Title:", titleEdit);
    auto* columns = new QSpinBox(&dialog);
    columns->setRange(0, 30);
    columns->setSpecialValueText("Automatic");
    columns->setValue(item.columns);
    form->addRow("Columns:", columns);
    auto* rows = new QSpinBox(&dialog);
    rows->setRange(0, 30);
    rows->setSpecialValueText("Automatic");
    rows->setValue(item.rows);
    form->addRow("Rows:", rows);
    auto* down = new QCheckBox("Fill down each column first", &dialog);
    down->setChecked(item.fillDown);
    form->addRow(down);
    // On/off buttons: which of them the row shows (all ticked = every one, also any added later).
    std::vector<QCheckBox*> toggleChecks;
    if (tabledata::IsToggleKind(item.kind)) {
        const std::vector<int> shown = tabledata::ResolveToggles(1, item.toggles);
        for (int i = 0; i < static_cast<int>(tabledata::Toggles().size()); ++i) {
            const auto& t = tabledata::Toggles()[static_cast<size_t>(i)];
            auto* check = new QCheckBox(t.rx1Only ? t.title + " (RX1 only)" : t.title, &dialog);
            check->setChecked(std::find(shown.begin(), shown.end(), i) != shown.end());
            form->addRow(check);
            toggleChecks.push_back(check);
        }
    }
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return false;
    item.title = titleEdit->text().trimmed();
    if (!toggleChecks.empty()) {
        QStringList chosen;
        for (size_t i = 0; i < toggleChecks.size(); ++i) {
            if (toggleChecks[i]->isChecked()) chosen << tabledata::Toggles()[i].id;
        }
        if (!chosen.isEmpty()) {   // nothing ticked keeps the old choice (an empty row makes no sense)
            item.toggles = chosen;
            if (item.toggles.size() == static_cast<int>(toggleChecks.size())) item.toggles.clear();   // everything ticked = the default
        }
    }
    item.columns = columns->value();
    item.rows = rows->value();
    item.fillDown = down->isChecked();
    return true;
}

void CustomMetersPanel::AddListItem(int kind) {
    const bool hasGroup = std::any_of(_items.begin(), _items.end(), [](const CustomMeterItem& i) { return i.group; });
    if (!hasGroup) {
        QMessageBox::information(this, "Custom meters", "Add a group window first (Add group window...), then add the list to it.");
        return;
    }
    CustomMeterItem item;
    item.kind = kind;
    item.title = kind == 6 ? "Digital Decodes" : kind == 7 ? "VFO Favorites" : kind == 14 ? "Shortwave stations" : kind == 17 ? "FreeDV Reporter" : kind >= 22 ? tabledata::WindowKindName(kind) : QString("DX spots");
    item.maxRows = kind == 7 || kind == 14 || kind == 17 || kind >= 22 ? 10 : 8;
    item.clickToTune = kind != 6 && kind < 23;   // favorites and spots tune on a click; decodes are only a display until you ask; the window lists never tune
    if (kind == 8) item.listColumns = QStringList{"time", "age", "call", "freq", "band", "mode", "spotter", "comment"};   // a new DX list starts with every column
    PlaceNewItem(item);
    Save();
    Rebuild();
}

void CustomMetersPanel::AddViewItem(int kind) {
    const bool hasGroup = std::any_of(_items.begin(), _items.end(), [](const CustomMeterItem& i) { return i.group; });
    if (!hasGroup) {
        QMessageBox::information(this, "Custom meters", "Add a group window first (Add group window...), then add this to it.");
        return;
    }
    CustomMeterItem item;
    item.kind = kind;
    item.title = tabledata::WindowKindName(kind);
    item.heightPx = kind == 29 ? 240 : kind == 41 ? kEffectMetersHudHeight : kind == 42 || kind == 43 ? InterfacePanel::kHeight : kind == 30 || kind == 32 || kind == 47 ? 420 : 380;
    PlaceNewItem(item);
    Save();
    Rebuild();
}

// Title and height of a camera or web page item.
bool CustomMetersPanel::EditViewDialog(CustomMeterItem& item) {
    QDialog dialog(this);
    dialog.setWindowTitle(tabledata::WindowKindName(item.kind));
    auto* form = new QFormLayout(&dialog);
    auto* titleEdit = new QLineEdit(item.title, &dialog);
    form->addRow("Title:", titleEdit);
    auto* height = new QSpinBox(&dialog);
    height->setRange(80, 1200);
    height->setSuffix(" px");
    height->setValue(item.heightPx);
    form->addRow("Height:", height);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return false;
    item.title = titleEdit->text().trimmed();
    item.heightPx = height->value();
    return true;
}

// Title, rows, headings and click-to-tune of a list item on a HUD.
bool CustomMetersPanel::EditListDialog(CustomMeterItem& item) {
    QDialog dialog(this);
    dialog.setWindowTitle(item.kind == 6 ? "Digital Decodes list" : item.kind == 7 ? "VFO Favorites list" : item.kind == 14 ? "Shortwave stations list" : item.kind == 17 ? "FreeDV Reporter list" : item.kind >= 22 ? tabledata::WindowKindName(item.kind) + " list" : QString("DX spots list"));
    auto* form = new QFormLayout(&dialog);
    auto* titleEdit = new QLineEdit(item.title, &dialog);
    form->addRow("Title:", titleEdit);
    auto* rows = new QSpinBox(&dialog);
    rows->setRange(1, 50);
    rows->setValue(item.maxRows);
    form->addRow("Rows:", rows);
    auto* header = new QCheckBox("Show the column headings", &dialog);
    header->setChecked(item.showHeader);
    form->addRow(header);
    auto* tune = new QCheckBox(item.kind == 6 ? "A click on a row tunes RX1 to that decode's frequency"
                               : item.kind == 14 ? "A click on a row tunes RX1 to it in AM (right-click a row to tune RX2)"
                               : item.kind == 17 ? "A click on a row tunes RX1 to that station's frequency"
                               : item.kind == 22 ? "A click on a row tunes RX1 to that signal in CW"
                                                 : "A click on a row tunes RX1 to it", &dialog);
    tune->setChecked(item.clickToTune);
    form->addRow(tune);
    tune->setVisible(item.kind < 23);   // the window lists never tune

    // Which columns to show: the same columns as the normal panel (table_data.hpp), in the panel's order.
    const auto& allColumns = tabledata::ColumnsForKind(item.kind);
    const std::vector<int> shown = tabledata::ResolveColumns(item.kind, item.listColumns);
    auto* columnsRow = new QHBoxLayout();
    std::vector<QCheckBox*> columnChecks;
    for (int i = 0; i < static_cast<int>(allColumns.size()); ++i) {
        auto* check = new QCheckBox(allColumns[static_cast<size_t>(i)].title, &dialog);
        check->setChecked(std::find(shown.begin(), shown.end(), i) != shown.end());
        columnChecks.push_back(check);
        columnsRow->addWidget(check);
    }
    form->addRow("Columns:", columnsRow);

    // The same filters as the normal panel.
    QComboBox* bandCombo = nullptr;
    QComboBox* modeCombo = nullptr;
    QLineEdit* callEdit = nullptr;
    QCheckBox* swlOnAirCheck = nullptr;
    QComboBox* swlRxCombo = nullptr;
    std::vector<QCheckBox*> decodeChecks;
    if (item.kind == 8) {   // no Band box: the RX1 / RX2 tabs choose the band (2026-11-28)
        modeCombo = new QComboBox(&dialog);
        modeCombo->setEditable(true);
        modeCombo->addItems({"ALL", "CW", "SSB", "FT8", "FT4", "RTTY", "AM", "FM"});
        modeCombo->setCurrentText(item.filterMode);
        form->addRow("Mode:", modeCombo);
        callEdit = new QLineEdit(item.filterCall, &dialog);
        form->addRow("Call filter:", callEdit);
    } else if (item.kind == 14) {
        bandCombo = new QComboBox(&dialog);
        bandCombo->addItems({"ALL", "120m", "90m", "61m", "49m", "41m", "31m", "25m", "22m", "19m", "16m", "14m", "13m", "11m"});   // the names kSwlBands uses
        bandCombo->setEditable(true);
        bandCombo->setCurrentText(item.filterBand);
        form->addRow("Band:", bandCombo);
        callEdit = new QLineEdit(item.filterCall, &dialog);
        form->addRow("Filter:", callEdit);
        swlOnAirCheck = new QCheckBox("Only broadcasts on the air now (UTC)", &dialog);
        swlOnAirCheck->setChecked(item.swlOnAir);
        form->addRow(swlOnAirCheck);
        swlRxCombo = new QComboBox(&dialog);
        swlRxCombo->addItems({"RX1", "RX2"});
        swlRxCombo->setCurrentIndex(item.swlRx == 2 ? 1 : 0);
        form->addRow("Stations nearest:", swlRxCombo);
    } else if (item.kind == 6) {
        auto* modesRow = new QHBoxLayout();
        const std::pair<const char*, bool> modes[] = {{"FT8", item.decFt8}, {"WSPR", item.decWspr}, {"JTTY", item.decJtty}, {"CW", item.decCw}};
        for (const auto& [name, on] : modes) {
            auto* check = new QCheckBox(name, &dialog);
            check->setChecked(on);
            decodeChecks.push_back(check);
            modesRow->addWidget(check);
        }
        form->addRow("Show modes:", modesRow);
    }
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return false;
    item.title = titleEdit->text().trimmed();
    item.maxRows = rows->value();
    item.showHeader = header->isChecked();
    item.clickToTune = tune->isChecked();
    item.listColumns.clear();
    for (int i = 0; i < static_cast<int>(columnChecks.size()); ++i) {
        if (columnChecks[static_cast<size_t>(i)]->isChecked()) item.listColumns << allColumns[static_cast<size_t>(i)].id;
    }
    if (bandCombo) item.filterBand = bandCombo->currentText().trimmed().isEmpty() ? QString("ALL") : bandCombo->currentText().trimmed();
    if (modeCombo) item.filterMode = modeCombo->currentText().trimmed().isEmpty() ? QString("ALL") : modeCombo->currentText().trimmed();
    if (callEdit) item.filterCall = callEdit->text().trimmed();
    if (swlOnAirCheck) item.swlOnAir = swlOnAirCheck->isChecked();
    if (swlRxCombo) item.swlRx = swlRxCombo->currentIndex() + 1;
    if (decodeChecks.size() == 4) {
        item.decFt8 = decodeChecks[0]->isChecked();
        item.decWspr = decodeChecks[1]->isChecked();
        item.decJtty = decodeChecks[2]->isChecked();
        item.decCw = decodeChecks[3]->isChecked();
    }
    return true;
}

void CustomMetersPanel::AddEqItem(int kind) {
    const bool hasGroup = std::any_of(_items.begin(), _items.end(), [](const CustomMeterItem& i) { return i.group; });
    if (!hasGroup) {
        QMessageBox::information(this, "Custom meters", "Add a group window first (Add group window...), then add the EQ to it.");
        return;
    }
    CustomMeterItem item;
    item.kind = kind;
    item.title = kind == 3 ? "RX1 graphic EQ" : kind == 4 ? "RX2 graphic EQ" : "TX graphic EQ";
    item.heightPx = 200;
    PlaceNewItem(item);
    Save();
    Rebuild();
}

// Look, gradient, animation and height of a graphic EQ item on a HUD.
bool CustomMetersPanel::EditEqDialog(CustomMeterItem& item) {
    QDialog dialog(this);
    dialog.setWindowTitle(item.kind == 3 ? "RX1 graphic EQ" : item.kind == 4 ? "RX2 graphic EQ" : "TX graphic EQ");
    auto* form = new QFormLayout(&dialog);
    auto* style = new QComboBox(&dialog);
    for (int s = 0; s < EqStyleWidget::kStyleCount; ++s) style->addItem(QString("%1. %2").arg(QChar('A' + s)).arg(EqStyleWidget::StyleName(static_cast<EqStyleWidget::Style>(s))), s);
    style->setCurrentIndex(std::clamp(item.eqStyle, 0, EqStyleWidget::kStyleCount - 1));
    form->addRow("Look:", style);
    auto* gradient = new QCheckBox("Gradient fills", &dialog);
    gradient->setChecked(item.eqGradient);
    form->addRow(gradient);
    auto* animate = new QCheckBox("Animate (bands glide and show the live band levels)", &dialog);
    animate->setChecked(item.eqAnimate);
    form->addRow(animate);
    auto* height = new QSpinBox(&dialog);
    height->setRange(80, 800);
    height->setSuffix(" px");
    height->setValue(item.heightPx);
    form->addRow("Height:", height);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return false;
    item.eqStyle = style->currentData().toInt();
    item.eqGradient = gradient->isChecked();
    item.eqAnimate = animate->isChecked();
    item.heightPx = height->value();
    return true;
}

void CustomMetersPanel::AddSpectrumItem() {
    const bool hasGroup = std::any_of(_items.begin(), _items.end(), [](const CustomMeterItem& i) { return i.group; });
    if (!hasGroup) {
        QMessageBox::information(this, "Custom meters", "Add a group window first (Add group window...), then add the TX spectrum to it.");
        return;
    }
    CustomMeterItem item;
    item.kind = 10;
    item.title = "TX spectrum";
    item.heightPx = 220;
    PlaceNewItem(item);
    Save();
    Rebuild();
}

bool CustomMetersPanel::EditSpectrumDialog(CustomMeterItem& item) {
    QDialog dialog(this);
    dialog.setWindowTitle("TX spectrum");
    auto* form = new QFormLayout(&dialog);
    auto* titleEdit = new QLineEdit(item.title, &dialog);
    form->addRow("Title:", titleEdit);
    auto* height = new QSpinBox(&dialog);
    height->setRange(100, 600);
    height->setSuffix(" px");
    height->setValue(item.heightPx);
    form->addRow("Height:", height);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return false;
    item.title = titleEdit->text().trimmed();
    item.heightPx = height->value();
    return true;
}

void CustomMetersPanel::AddMapItem() {
    const bool hasGroup = std::any_of(_items.begin(), _items.end(), [](const CustomMeterItem& i) { return i.group; });
    if (!hasGroup) {
        QMessageBox::information(this, "Custom meters", "Add a group window first (Add group window...), then add the live map to it.");
        return;
    }
    CustomMeterItem item;
    item.kind = 15;
    item.title = "Live map";
    item.heightPx = 180;
    PlaceNewItem(item);
    Save();
    Rebuild();
}

void CustomMetersPanel::AntennaOptionsChosen(const QString& groupId, int indexInGroup, int columns, bool showAuto, bool showWifi) {
    const int header = GroupHeaderIndex(groupId);
    if (header < 0 || indexInGroup < 0 || indexInGroup >= GroupItemCount(header)) return;
    CustomMeterItem& item = _items[static_cast<size_t>(header + 1 + indexInGroup)];
    if (!tabledata::IsAntennaKind(item.kind)) return;
    item.columns = std::clamp(columns, 1, 8);
    item.antAuto = showAuto;
    item.antWifi = showWifi;
    Save();
    QTimer::singleShot(0, this, [this] { Rebuild(); });
}

void CustomMetersPanel::VoiceKeyerOptionsChosen(const QString& groupId, int indexInGroup, int columns, int armSecs) {
    const int header = GroupHeaderIndex(groupId);
    if (header < 0 || indexInGroup < 0 || indexInGroup >= GroupItemCount(header)) return;
    CustomMeterItem& item = _items[static_cast<size_t>(header + 1 + indexInGroup)];
    if (!tabledata::IsVoiceKeyerKind(item.kind)) return;
    item.columns = std::clamp(columns, 1, 6);
    item.vkArmSecs = std::clamp(armSecs, 3, 60);
    Save();
    QTimer::singleShot(0, this, [this] { Rebuild(); });
}

void CustomMetersPanel::EqLookChosen(const QString& groupId, int indexInGroup, int look, bool gradient, bool animate) {
    const int header = GroupHeaderIndex(groupId);
    if (header < 0 || indexInGroup < 0 || indexInGroup >= GroupItemCount(header)) return;
    CustomMeterItem& item = _items[static_cast<size_t>(header + 1 + indexInGroup)];
    if (!tabledata::IsEqKind(item.kind)) return;
    item.eqStyle = std::clamp(look, 0, EqStyleWidget::kStyleCount - 1);
    item.eqGradient = gradient;
    item.eqAnimate = animate;
    Save();
    QTimer::singleShot(0, this, [this] { Rebuild(); });   // rebuilds the HUD with the new look
}

void CustomMetersPanel::MapTypeChosen(const QString& groupId, int indexInGroup, int type) {
    const int header = GroupHeaderIndex(groupId);
    if (header < 0 || indexInGroup < 0 || indexInGroup >= GroupItemCount(header)) return;
    CustomMeterItem& item = _items[static_cast<size_t>(header + 1 + indexInGroup)];
    if (!tabledata::IsMapKind(item.kind) || item.mapType == type) return;
    item.mapType = std::clamp(type, 0, 3);
    Save();
    QTimer::singleShot(0, this, [this] { Rebuild(); });   // after the click that asked for it has finished (the button is rebuilt with the HUD)
}

bool CustomMetersPanel::EditMapDialog(CustomMeterItem& item) {
    QDialog dialog(this);
    dialog.setWindowTitle("Live map");
    auto* form = new QFormLayout(&dialog);
    auto* titleEdit = new QLineEdit(item.title, &dialog);
    form->addRow("Title:", titleEdit);
    auto* height = new QSpinBox(&dialog);
    height->setRange(80, 800);
    height->setSuffix(" px");
    height->setValue(item.heightPx);
    form->addRow("Height:", height);
    auto* spin = new QSlider(Qt::Horizontal, &dialog);
    spin->setRange(0, 100);
    spin->setValue(item.globeSpin);
    form->addRow("Globe spin:", spin);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return false;
    item.title = titleEdit->text().trimmed();
    item.heightPx = height->value();
    item.globeSpin = spin->value();
    return true;
}

void CustomMetersPanel::AddRotatorItem() {
    const bool hasGroup = std::any_of(_items.begin(), _items.end(), [](const CustomMeterItem& i) { return i.group; });
    if (!hasGroup) {
        QMessageBox::information(this, "Custom meters", "Add a group window first (Add group window...), then add the rotator to it.");
        return;
    }
    CustomMeterItem item;
    item.kind = 11;
    item.title = "Rotator";
    item.heightPx = 200;
    PlaceNewItem(item);
    Save();
    Rebuild();
}

bool CustomMetersPanel::EditRotatorDialog(CustomMeterItem& item) {
    QDialog dialog(this);
    dialog.setWindowTitle("Rotator");
    auto* form = new QFormLayout(&dialog);
    auto* titleEdit = new QLineEdit(item.title, &dialog);
    form->addRow("Title:", titleEdit);
    auto* size = new QSpinBox(&dialog);
    size->setRange(100, 500);
    size->setSuffix(" px");
    size->setValue(item.heightPx);
    form->addRow("Dial size:", size);
    auto* dial = new QCheckBox("Compass dial", &dialog);
    dial->setChecked(item.rotDial);
    form->addRow(dial);
    auto* styleBox = new QComboBox(&dialog);
    styleBox->addItems(RotatorDialWidget::StyleNames());
    styleBox->setCurrentIndex(std::clamp(item.rotStyle, 0, RotatorDialWidget::kStyleCount - 1));
    form->addRow("Compass style:", styleBox);
    auto* numeric = new QCheckBox("Numeric readout", &dialog);
    numeric->setChecked(item.rotNumeric);
    form->addRow(numeric);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return false;
    item.title = titleEdit->text().trimmed();
    item.heightPx = size->value();
    item.rotDial = dial->isChecked();
    item.rotNumeric = numeric->isChecked();
    item.rotStyle = styleBox->currentIndex();
    return true;
}

void CustomMetersPanel::AddAntennaItem() {
    const bool hasGroup = std::any_of(_items.begin(), _items.end(), [](const CustomMeterItem& i) { return i.group; });
    if (!hasGroup) {
        QMessageBox::information(this, "Custom meters", "Add a group window first (Add group window...), then add the antenna switch to it.");
        return;
    }
    CustomMeterItem item;
    item.kind = 12;
    item.title = "Antenna switch";
    PlaceNewItem(item);
    Save();
    Rebuild();
}

bool CustomMetersPanel::EditAntennaDialog(CustomMeterItem& item) {
    QDialog dialog(this);
    dialog.setWindowTitle("Antenna switch");
    auto* form = new QFormLayout(&dialog);
    auto* titleEdit = new QLineEdit(item.title, &dialog);
    form->addRow("Title:", titleEdit);
    auto* columns = new QSpinBox(&dialog);
    columns->setRange(1, 8);
    columns->setValue(std::max(1, item.columns));
    form->addRow("Port columns:", columns);
    auto* autoCheck = new QCheckBox("Auto (band-follow) button", &dialog);
    autoCheck->setChecked(item.antAuto);
    form->addRow(autoCheck);
    auto* wifiCheck = new QCheckBox("WiFi line", &dialog);
    wifiCheck->setChecked(item.antWifi);
    form->addRow(wifiCheck);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return false;
    item.title = titleEdit->text().trimmed();
    item.columns = columns->value();
    item.antAuto = autoCheck->isChecked();
    item.antWifi = wifiCheck->isChecked();
    return true;
}

void CustomMetersPanel::AddVoiceKeyerItem() {
    const bool hasGroup = std::any_of(_items.begin(), _items.end(), [](const CustomMeterItem& i) { return i.group; });
    if (!hasGroup) {
        QMessageBox::information(this, "Custom meters", "Add a group window first (Add group window...), then add the voice keyer to it.");
        return;
    }
    CustomMeterItem item;
    item.kind = 18;
    item.title = "Voice keyer";
    item.columns = 2;
    item.vkRequireArm = true;
    item.vkArmSecs = 10;
    PlaceNewItem(item);
    Save();
    Rebuild();
}

bool CustomMetersPanel::EditVoiceKeyerDialog(CustomMeterItem& item) {
    QDialog dialog(this);
    dialog.setWindowTitle("Voice keyer");
    auto* form = new QFormLayout(&dialog);
    auto* titleEdit = new QLineEdit(item.title, &dialog);
    form->addRow("Title:", titleEdit);
    auto* columns = new QSpinBox(&dialog);
    columns->setRange(1, 6);
    columns->setValue(item.columns > 0 ? item.columns : 2);
    form->addRow("Columns:", columns);
    auto* armCheck = new QCheckBox("Safeguard: press Arm before a clip will transmit", &dialog);
    armCheck->setChecked(item.vkRequireArm);
    form->addRow(armCheck);
    auto* armSecs = new QSpinBox(&dialog);
    armSecs->setRange(3, 60);
    armSecs->setSuffix(" s");
    armSecs->setValue(std::clamp(item.vkArmSecs, 3, 60));
    form->addRow("Arm stays on for:", armSecs);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return false;
    if (item.vkRequireArm && !armCheck->isChecked() &&
        QMessageBox::question(this, "Voice keyer", "With the safeguard off, one click on a clip button transmits it at once. Turn it off?") != QMessageBox::Yes) {
        return false;
    }
    item.title = titleEdit->text().trimmed();
    item.columns = columns->value();
    item.vkRequireArm = armCheck->isChecked();
    item.vkArmSecs = armSecs->value();
    return true;
}

void CustomMetersPanel::AddQslItem() {
    const bool hasGroup = std::any_of(_items.begin(), _items.end(), [](const CustomMeterItem& i) { return i.group; });
    if (!hasGroup) {
        QMessageBox::information(this, "Custom meters", "Add a group window first (Add group window...), then add the QSL cards to it.");
        return;
    }
    CustomMeterItem item;
    item.kind = 19;
    item.title = "QSL cards";
    item.heightPx = 200;
    item.qslSeconds = 8;
    item.showHeader = true;
    PlaceNewItem(item);
    Save();
    Rebuild();
}

bool CustomMetersPanel::EditQslDialog(CustomMeterItem& item) {
    QDialog dialog(this);
    dialog.setWindowTitle("QSL cards");
    auto* form = new QFormLayout(&dialog);
    auto* titleEdit = new QLineEdit(item.title, &dialog);
    form->addRow("Title:", titleEdit);
    auto* heightSpin = new QSpinBox(&dialog);
    heightSpin->setRange(60, 800);
    heightSpin->setSuffix(" px");
    heightSpin->setValue(std::max(60, item.heightPx));
    form->addRow("Height:", heightSpin);
    auto* secondsSpin = new QSpinBox(&dialog);
    secondsSpin->setRange(2, 120);
    secondsSpin->setSuffix(" s");
    secondsSpin->setValue(std::clamp(item.qslSeconds, 2, 120));
    form->addRow("Change card every:", secondsSpin);
    auto* nameCheck = new QCheckBox("Show the card's file name", &dialog);
    nameCheck->setChecked(item.showHeader);
    form->addRow(nameCheck);
    form->addRow(new QLabel("The cards come from the folder chosen in View > Logs and Reminders > QSL Cards.", &dialog));
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return false;
    item.title = titleEdit->text().trimmed();
    item.heightPx = heightSpin->value();
    item.qslSeconds = secondsSpin->value();
    item.showHeader = nameCheck->isChecked();
    return true;
}

void CustomMetersPanel::AddSstvItem() {
    const bool hasGroup = std::any_of(_items.begin(), _items.end(), [](const CustomMeterItem& i) { return i.group; });
    if (!hasGroup) {
        QMessageBox::information(this, "Custom meters", "Add a group window first (Add group window...), then add the SSTV picture to it.");
        return;
    }
    CustomMeterItem item;
    item.kind = 20;
    item.title = "SSTV";
    item.heightPx = 240;
    item.showHeader = true;
    PlaceNewItem(item);
    Save();
    Rebuild();
}

bool CustomMetersPanel::EditSstvDialog(CustomMeterItem& item) {
    QDialog dialog(this);
    dialog.setWindowTitle("SSTV picture");
    auto* form = new QFormLayout(&dialog);
    auto* titleEdit = new QLineEdit(item.title, &dialog);
    form->addRow("Title:", titleEdit);
    auto* heightSpin = new QSpinBox(&dialog);
    heightSpin->setRange(60, 800);
    heightSpin->setSuffix(" px");
    heightSpin->setValue(std::max(60, item.heightPx));
    form->addRow("Height:", heightSpin);
    auto* statusCheck = new QCheckBox("Show the mode and progress", &dialog);
    statusCheck->setChecked(item.showHeader);
    form->addRow(statusCheck);
    form->addRow(new QLabel("It shows what the SSTV receiver has: tick Receive SSTV in Settings > Digital Services > SSTV.", &dialog));
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return false;
    item.title = titleEdit->text().trimmed();
    item.heightPx = heightSpin->value();
    item.showHeader = statusCheck->isChecked();
    return true;
}

void CustomMetersPanel::AddBeaconItem() {
    const bool hasGroup = std::any_of(_items.begin(), _items.end(), [](const CustomMeterItem& i) { return i.group; });
    if (!hasGroup) {
        QMessageBox::information(this, "Custom meters", "Add a group window first (Add group window...), then add the beacon monitor to it.");
        return;
    }
    CustomMeterItem item;
    item.kind = 16;
    item.title = "Beacon monitor";
    item.beaconMap = true;
    item.beaconLog = true;
    item.heightPx = 150;
    item.maxRows = 5;
    PlaceNewItem(item);
    Save();
    Rebuild();
}

bool CustomMetersPanel::EditBeaconDialog(CustomMeterItem& item) {
    QDialog dialog(this);
    dialog.setWindowTitle("Beacon monitor");
    auto* form = new QFormLayout(&dialog);
    auto* titleEdit = new QLineEdit(item.title, &dialog);
    form->addRow("Title:", titleEdit);
    auto* mapCheck = new QCheckBox("Beacon map", &dialog);
    mapCheck->setChecked(item.beaconMap);
    form->addRow(mapCheck);
    auto* heightSpin = new QSpinBox(&dialog);
    heightSpin->setRange(60, 600);
    heightSpin->setSuffix(" px");
    heightSpin->setValue(std::max(60, item.heightPx));
    form->addRow("Map height:", heightSpin);
    auto* logCheck = new QCheckBox("Latest results", &dialog);
    logCheck->setChecked(item.beaconLog);
    form->addRow(logCheck);
    auto* rowsSpin = new QSpinBox(&dialog);
    rowsSpin->setRange(1, 30);
    rowsSpin->setValue(std::clamp(item.maxRows, 1, 30));
    form->addRow("Result rows:", rowsSpin);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return false;
    item.title = titleEdit->text().trimmed();
    item.beaconMap = mapCheck->isChecked();
    item.heightPx = heightSpin->value();
    item.beaconLog = logCheck->isChecked();
    item.maxRows = rowsSpin->value();
    return true;
}

void CustomMetersPanel::AddAmplifierItem() {
    const bool hasGroup = std::any_of(_items.begin(), _items.end(), [](const CustomMeterItem& i) { return i.group; });
    if (!hasGroup) {
        QMessageBox::information(this, "Custom meters", "Add a group window first (Add group window...), then add the amplifier to it.");
        return;
    }
    CustomMeterItem item;
    item.kind = 13;
    item.title = "Amplifier";
    item.columns = 5;
    PlaceNewItem(item);
    Save();
    Rebuild();
}

bool CustomMetersPanel::EditAmplifierDialog(CustomMeterItem& item) {
    QDialog dialog(this);
    dialog.setWindowTitle("Amplifier");
    auto* form = new QFormLayout(&dialog);
    auto* titleEdit = new QLineEdit(item.title, &dialog);
    form->addRow("Title:", titleEdit);
    auto* columns = new QSpinBox(&dialog);
    columns->setRange(1, 9);
    columns->setValue(item.columns > 0 ? item.columns : 5);
    form->addRow("Band columns:", columns);
    auto* controlsCheck = new QCheckBox("Band, gain and Clear Alarms buttons", &dialog);
    controlsCheck->setChecked(item.ampControls);
    form->addRow(controlsCheck);
    auto* readingsCheck = new QCheckBox("Power, SWR, temperature and supply readings", &dialog);
    readingsCheck->setChecked(item.ampReadings);
    form->addRow(readingsCheck);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return false;
    item.title = titleEdit->text().trimmed();
    item.columns = columns->value();
    item.ampControls = controlsCheck->isChecked();
    item.ampReadings = readingsCheck->isChecked();
    return true;
}

void CustomMetersPanel::AddChoiceButtons(int kind) {

    const bool hasGroup = std::any_of(_items.begin(), _items.end(), [](const CustomMeterItem& i) { return i.group; });
    if (!hasGroup) {
        QMessageBox::information(this, "Custom meters", "Add a group window first (Add group window...), then add the buttons to it.");
        return;
    }
    CustomMeterItem item;
    item.kind = kind;
    item.title = kind == 1 ? "Band" : kind == 9 ? "Filters" : "Mode";
    PlaceNewItem(item);
    Save();
    Rebuild();
}

void CustomMetersPanel::HideHud(const QString& key) {
    const auto it = _groupWindows.find("winhud." + key);
    if (it != _groupWindows.end() && it->second && it->second->isVisible()) it->second->close();   // the user's own close: also unticks "Show window"
}

bool CustomMetersPanel::IsHudShown(const QString& key) const {
    const auto it = _groupWindows.find("winhud." + key);
    return it != _groupWindows.end() && it->second && it->second->IsHudOnScreen();
}

bool CustomMetersPanel::ShowAsHud(const QString& key, int rx) {
    const bool meters = key == "rxmeters" || key == "txmeters" || key == "atr1000";
    const Single* single = nullptr;
    for (const Single& s : singles) {
        if (key == QLatin1String(s.key)) single = &s;
    }
    const int dial = DialKeyView(key);
    if (!single && !meters && dial < 0) return false;
    if (single && single->kind == 32 && !hl2::gui::LoupedeckInstalled()) return false;
    _mainWindow->EnsureMeterWindowsForCustomMeters();   // so the meters' ranges can be read
    if (key == "atr1000") _mainWindow->EnsureAtr1000Window();
    EnsureLoaded();

    const QString id = "winhud." + key;
    int header = GroupHeaderIndex(id);
    const bool isNew = header < 0;
    if (isNew) {
        CustomMeterItem group;
        group.group = true;
        group.id = id;
        group.title = dial >= 0 ? DialViewName(static_cast<DialView>(dial)) + " dial" : single ? QString::fromLatin1(single->title) : QString(key == "rxmeters" ? "RX meters" : key == "atr1000" ? "ATR-1000" : "TX meters");
        _items.push_back(group);
        header = static_cast<int>(_items.size()) - 1;
    }
    const bool board = (key == "txmeters" && SavedTxMeterLook() != TxMeterLook::Classic) ||
                       (key == "rxmeters" && SavedRxMeterLook() != RxMeterLook::Classic);
    const int boardKind = key == "rxmeters" ? 34 : 33;
    if ((key == "txmeters" || key == "rxmeters") && GroupItemCount(header) > 0) {
        // The layout has changed since the HUD was filled: swap the board for the separate meters, or the other way round. A HUD that
        // holds anything else has been arranged by the user and is left alone.
        const auto first = _items.begin() + header + 1;
        const auto last = first + GroupItemCount(header);
        const bool isBoard = std::all_of(first, last, [boardKind](const CustomMeterItem& i) { return i.kind == boardKind; });
        const QString prefix = key.left(2) + ".";   // "tx." or "rx."
        const bool isMeters = std::all_of(first, last, [&prefix](const CustomMeterItem& i) { return i.kind == 0 && i.source.startsWith(prefix); });
        if ((isBoard && !board) || (isMeters && board)) _items.erase(first, last);
    }
    const bool decodeBoard = key == "decodes" && SavedDecodeLook() != DecodeLook::Classic;
    if (key == "decodes" && GroupItemCount(header) > 0) {   // as above: swap the board and the list
        const auto first = _items.begin() + header + 1;
        const auto last = first + GroupItemCount(header);
        const int wanted = decodeBoard ? 6 : 35;   // the kind to be replaced
        if (std::all_of(first, last, [wanted](const CustomMeterItem& i) { return i.kind == wanted; })) _items.erase(first, last);
    }
    const bool dxBoard = key == "dxspots" && SavedDxLook() != DxLook::Classic;
    if (key == "dxspots" && GroupItemCount(header) > 0) {
        const auto first = _items.begin() + header + 1;
        const auto last = first + GroupItemCount(header);
        const int wanted = dxBoard ? 8 : 36;
        if (std::all_of(first, last, [wanted](const CustomMeterItem& i) { return i.kind == wanted; })) {
            _items.erase(first, last);
            QSettings().setValue("customMeters/groupWidth/" + id, dxBoard ? 420 : 700);
        }
    }
    if (GroupItemCount(header) == 0) {   // new, or the user emptied it: fill it
        std::vector<CustomMeterItem> content;
        if (dial >= 0) {
            CustomMeterItem item;
            item.kind = 39;
            item.title = DialViewName(static_cast<DialView>(dial));   // something to drag the HUD by
            item.source = QString("dial:%1").arg(dial);
            item.heightPx = 240;
            content.push_back(item);
        } else if (dxBoard) {
            CustomMeterItem item;
            item.kind = 36;
            item.heightPx = 300;
            content.push_back(item);
        } else if (decodeBoard) {
            CustomMeterItem item;
            item.kind = 35;
            item.heightPx = 300;
            content.push_back(item);
        } else if (board) {
            CustomMeterItem item;
            item.kind = boardKind;
            // In proportion to the HUD's usual width.
            item.heightPx = boardKind == 33 ? 260 * TxBoard::kDesignHeight / TxBoard::kDesignWidth : 260 * RxBoard::kDesignHeight / RxBoard::kDesignWidth;
            content.push_back(item);
        } else if (single) {
            CustomMeterItem item;
            item.kind = single->kind;
            item.title = QString::fromLatin1(single->title);
            item.heightPx = single->heightPx;
            if (item.kind == 7 || item.kind == 14 || item.kind == 17 || (item.kind >= 22 && item.kind <= 28)) item.maxRows = item.kind == 27 ? 14 : 10;
            if (item.kind == 7 || item.kind == 8 || item.kind == 14 || item.kind == 17 || item.kind == 22) item.clickToTune = true;
            if (item.kind == 8) item.listColumns = QStringList{"time", "age", "call", "freq", "band", "mode", "spotter", "comment"};
            if (item.kind == 13) item.columns = 5;
            if (key == "propmap") {
                item.mapType = 2;         // the web propagation map, as in View > Propagation Map
                item.mapChoice = false;   // it stands in for that window: no buttons for the other maps
            }
            if (item.kind == 16) {
                item.beaconMap = true;
                item.beaconLog = true;
                item.maxRows = 5;
            }
            if (item.kind == 18) item.columns = 2;
            content.push_back(item);
        } else {
            const std::vector<const char*> ids = key == "rxmeters"
                ? std::vector<const char*>{"rx.adcAvg", "rx.adcPeak", "rx.agcGain", "rx.agcAvg", "rx.agcPeak"}
                : key == "atr1000" ? std::vector<const char*>{"atr.power", "atr.swr"}
                : std::vector<const char*>{"tx.fwd", "tx.swrHl2", "tx.fwdAmp", "tx.swrAmp", "tx.mic", "tx.alc", "tx.alcComp", "tx.cfcComp",
                                           "tx.cfcAvg", "tx.comp", "tx.eq", "tx.leveler", "tx.lvlrGain"};
            for (const char* sourceId : ids) {
                const CustomMeterSource* source = FindSource(QString::fromLatin1(sourceId));
                if (!source) continue;
                CustomMeterItem meter;
                meter.source = source->id;
                meter.title = source->name;
                meter.unit = source->unit;
                meter.decimals = source->decimals;
                if (const MeterWidget* widget = source->widget ? source->widget() : nullptr) {
                    meter.min = widget->Min();
                    meter.max = widget->Max();
                }
                meter.peakHold = true;
                meter.stickyPeak = (source->id == "tx.mic");
                content.push_back(meter);
            }
        }
        _items.insert(_items.begin() + header + 1, content.begin(), content.end());
    }
    QSettings settings;
    settings.setValue("customMeters/groupMode/" + id, rx);
    settings.setValue(GroupStartupKey(id), true);   // it stands in for a window, so it comes back like one
    if (isNew) {
        settings.setValue("customMeters/groupWidth/" + id, dxBoard ? 420 : single ? single->widthPx : 260);
        if (key == "txmeters" && !board) settings.setValue("customMeters/groupSize/" + id, 75);   // thirteen meters: small enough to fit a spectrum
    }
    Save();
    Rebuild();   // makes the group's window if it is new
    const auto it = _groupWindows.find(id);
    if (it == _groupWindows.end()) return false;
    it->second->ApplyDisplay();
    const auto check = _showChecks.find(id);
    if (check != _showChecks.end()) {
        const QSignalBlocker blocker(check->second);
        check->second->setChecked(true);
    }
    it->second->SetWanted(true);
    return true;
}

void CustomMetersPanel::AddGroup() {
    bool ok = false;
    const QString title = QInputDialog::getText(this, "Add group window", "Title for the group (it becomes the window's title, for example Amplifier or Transmit level):",
                                                QLineEdit::Normal, QString(), &ok).trimmed();
    if (!ok || title.isEmpty()) return;
    CustomMeterItem item;
    item.group = true;
    item.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    item.title = title;
    _items.push_back(item);
    _selectedGroup = item.id;
    Save();
    Rebuild();
    // Open the new window so the user sees it straight away.
    const auto check = _showChecks.find(item.id);
    if (check != _showChecks.end()) check->second->setChecked(true);   // runs SetWanted(true)
}

void CustomMetersPanel::EditItem(int index) {
    if (index < 0 || index >= static_cast<int>(_items.size())) return;
    CustomMeterItem item = _items[static_cast<size_t>(index)];
    if (item.group) {
        bool ok = false;
        const QString title = QInputDialog::getText(this, "Edit group title", "Title for the group:", QLineEdit::Normal, item.title, &ok).trimmed();
        if (!ok || title.isEmpty()) return;
        item.title = title;
    } else if (tabledata::IsListKind(item.kind)) {
        if (!EditListDialog(item)) return;
    } else if (tabledata::IsRotatorKind(item.kind)) {
        if (!EditRotatorDialog(item)) return;
    } else if (tabledata::IsAntennaKind(item.kind)) {
        if (!EditAntennaDialog(item)) return;
    } else if (tabledata::IsAmplifierKind(item.kind)) {
        if (!EditAmplifierDialog(item)) return;
    } else if (tabledata::IsQslKind(item.kind)) {
        if (!EditQslDialog(item)) return;
    } else if (tabledata::IsPureSignalKind(item.kind)) {
        if (!EditPureSignalDialog(item)) return;
    } else if (tabledata::IsSstvKind(item.kind)) {
        if (!EditSstvDialog(item)) return;
    } else if (tabledata::IsViewKind(item.kind)) {
        if (!EditViewDialog(item)) return;
    } else if (tabledata::IsVoiceKeyerKind(item.kind)) {
        if (!EditVoiceKeyerDialog(item)) return;
    } else if (tabledata::IsBeaconKind(item.kind)) {
        if (!EditBeaconDialog(item)) return;
    } else if (tabledata::IsMapKind(item.kind)) {
        if (!EditMapDialog(item)) return;
    } else if (tabledata::IsSpectrumKind(item.kind)) {
        if (!EditSpectrumDialog(item)) return;
    } else if (tabledata::IsEqKind(item.kind)) {
        if (!EditEqDialog(item)) return;
    } else if (item.kind != 0) {
        if (!EditChoiceDialog(item)) return;
    } else if (!EditMeterDialog(item, /*isNew=*/false)) {
        return;
    }
    _items[static_cast<size_t>(index)] = item;
    Save();
    Rebuild();
}

void CustomMetersPanel::MoveItem(int index, int delta) {
    const int target = index + delta;
    if (index < 0 || target < 0 || index >= static_cast<int>(_items.size()) || target >= static_cast<int>(_items.size())) return;
    std::swap(_items[static_cast<size_t>(index)], _items[static_cast<size_t>(target)]);
    Save();
    Rebuild();
}

void CustomMetersPanel::AddSuggestedGroups() {
    _mainWindow->EnsureMeterWindowsForCustomMeters();   // so the meters' ranges can be read
    struct Spec {
        const char* source;
        bool zones;
        double warn;
        double alarm;
    };
    struct GroupSpec {
        const char* title;
        int showWhen;   // 1 = only while transmitting, 2 = only while receiving
        std::vector<Spec> meters;
        bool choice = false;   // band and mode buttons instead of meters
    };
    const std::vector<GroupSpec> specs = {
        {"Overload watch", 2, {{"rx.adcPeak", true, -12.0, -3.0}, {"rx.agcGain", false, 0, 0}, {"rx1.noiseFloor", false, 0, 0}, {"rx.audio", true, -6.0, -1.0}}},
        {"Mic and compression", 1, {{"tx.mic", true, -6.0, -1.0}, {"tx.comp", false, 0, 0}, {"tx.alcComp", false, 0, 0}}},
        {"Band and mode", 0, {}, true},
    };
    std::vector<QString> newIds;
    for (const GroupSpec& spec : specs) {
        const bool exists = std::any_of(_items.begin(), _items.end(), [&](const CustomMeterItem& i) { return i.group && i.title == QString::fromUtf8(spec.title); });
        if (exists) continue;   // already added: pressing the button again does not add a second copy
        CustomMeterItem header;
        header.group = true;
        header.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        header.title = QString::fromUtf8(spec.title);
        _items.push_back(header);
        newIds.push_back(header.id);
        if (spec.choice) {
            for (int kind = 1; kind <= 2; ++kind) {
                CustomMeterItem buttons;
                buttons.kind = kind;
                buttons.title = kind == 1 ? "Band" : "Mode";
                _items.push_back(buttons);
            }
        }
        for (const Spec& m : spec.meters) {
            const CustomMeterSource* source = FindSource(QString::fromUtf8(m.source));
            if (!source) continue;
            CustomMeterItem meter;
            meter.source = source->id;
            meter.title = source->name;
            meter.unit = source->unit;
            meter.decimals = source->decimals;
            if (const MeterWidget* widget = source->widget ? source->widget() : nullptr) {
                meter.min = widget->Min();
                meter.max = widget->Max();
            }
            meter.peakHold = true;
            meter.stickyPeak = (source->id == "tx.mic");
            if (m.zones) {
                meter.warnOn = true;
                meter.warnAbove = m.warn;
                meter.alarmOn = true;
                meter.alarmAbove = m.alarm;
            }
            _items.push_back(meter);
        }
        QSettings settings;
        settings.setValue("customMeters/groupMode/" + header.id, 1);   // a HUD over the RX1 spectrum
        settings.setValue("customMeters/groupShowWhen/" + header.id, spec.showWhen);
        settings.setValue("customMeters/groupWidth/" + header.id, spec.choice ? 360 : 260);
        settings.setValue("customMeters/groupStartup/" + header.id, true);
    }
    if (newIds.empty()) {
        QMessageBox::information(this, "Custom meters", "The suggested HUDs are already in your list.");
        return;
    }
    Save();
    Rebuild();
    for (const QString& id : newIds) {
        const auto check = _showChecks.find(id);
        if (check != _showChecks.end()) check->second->setChecked(true);   // runs SetWanted(true)
    }
}

// ---- Moving single items: from a HUD (Ctrl + drag) or from a row of the list ----------------------------------------------------

namespace {
const char* const kGroupSettingPrefixes[] = {"groupStartup", "groupGeometry", "groupMode", "groupOpacity", "groupWidth", "groupClickThrough", "groupFont",
                                             "groupSize", "groupBold", "groupStyle", "groupOutline", "groupBacking", "groupTopMost", "groupShowWhen", "groupHudPos", "groupLockItems", "groupLockPosition", "groupFreeDesktop", "groupDesktopPos", "groupTitleSize", "groupOwnScale"};
// Everything of a group that is a look rather than a place or a state: copied to the group a dragged item floats off into.
const char* const kGroupLookPrefixes[] = {"groupStartup", "groupMode", "groupOpacity", "groupWidth", "groupClickThrough", "groupFont", "groupSize",
                                          "groupBold", "groupStyle", "groupOutline", "groupBacking", "groupTopMost", "groupShowWhen", "groupLockItems", "groupTitleSize", "groupOwnScale"};
}

int CustomMetersPanel::GroupHeaderIndex(const QString& groupId) const {
    for (int i = 0; i < static_cast<int>(_items.size()); ++i) {
        if (_items[static_cast<size_t>(i)].group && _items[static_cast<size_t>(i)].id == groupId) return i;
    }
    return -1;
}

int CustomMetersPanel::GroupItemCount(int headerIndex) const {
    int n = 0;
    for (size_t i = static_cast<size_t>(headerIndex) + 1; i < _items.size() && !_items[i].group; ++i) ++n;
    return n;
}

// A float group left empty by moving its only item away is not worth keeping.
void CustomMetersPanel::DropEmptyFloatGroup(const QString& groupId) {
    if (!groupId.startsWith("float-")) return;
    const int header = GroupHeaderIndex(groupId);
    if (header < 0 || GroupItemCount(header) != 0) return;
    QSettings settings;
    for (const char* prefix : kGroupSettingPrefixes) settings.remove(QString("customMeters/%1/%2").arg(prefix, groupId));
    _items.erase(_items.begin() + header);
}

void CustomMetersPanel::MoveItemToGroup(int sourceIndex, const QString& targetGroupId, int indexInTarget) {
    if (sourceIndex < 0 || sourceIndex >= static_cast<int>(_items.size()) || _items[static_cast<size_t>(sourceIndex)].group) return;
    QString sourceGroupId;
    for (int i = sourceIndex; i >= 0; --i) {
        if (_items[static_cast<size_t>(i)].group) { sourceGroupId = _items[static_cast<size_t>(i)].id; break; }
    }
    if (GroupHeaderIndex(targetGroupId) < 0) return;   // checked before the item is taken out: a missing target must not lose the item
    const CustomMeterItem item = _items[static_cast<size_t>(sourceIndex)];
    _items.erase(_items.begin() + sourceIndex);
    const int header = GroupHeaderIndex(targetGroupId);
    if (header < 0) return;
    const int count = GroupItemCount(header);
    _items.insert(_items.begin() + header + 1 + std::clamp(indexInTarget, 0, count), item);
    if (!sourceGroupId.isEmpty() && sourceGroupId != targetGroupId) DropEmptyFloatGroup(sourceGroupId);
    Save();
    Rebuild();
}

// The item becomes a HUD of its own, with the look of the group it left, placed where it was dropped.
void CustomMetersPanel::FloatItem(int sourceIndex, const QString& sourceGroupId, double x, double y) {
    if (sourceIndex < 0 || sourceIndex >= static_cast<int>(_items.size()) || _items[static_cast<size_t>(sourceIndex)].group) return;
    const CustomMeterItem item = _items[static_cast<size_t>(sourceIndex)];
    _items.erase(_items.begin() + sourceIndex);
    CustomMeterItem header;
    header.group = true;
    header.id = "float-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    header.title = item.title.isEmpty() ? QString("Item") : item.title;
    {
        QSettings settings;
        for (const char* prefix : kGroupLookPrefixes) {
            const QString from = QString("customMeters/%1/%2").arg(prefix, sourceGroupId);
            if (settings.contains(from)) settings.setValue(QString("customMeters/%1/%2").arg(prefix, header.id), settings.value(from));
        }
        settings.setValue("customMeters/groupHudPos/" + header.id, QPointF(std::clamp(x, 0.0, 0.95), std::clamp(y, 0.0, 0.95)));
    }
    _items.push_back(header);
    _items.push_back(item);
    Save();
    Rebuild();
    const auto check = _showChecks.find(header.id);
    if (check != _showChecks.end()) check->second->setChecked(true);   // runs SetWanted(true)
}

// The drop of a Ctrl + dragged HUD item: on a HUD (this one: reorder; another: move there), on the spectrum (float it), or elsewhere (nothing).
void CustomMetersPanel::ItemDropped(const QString& groupId, int indexInGroup, const QPoint& globalPos, const QPoint& hotSpot) {
    const int header = GroupHeaderIndex(groupId);
    if (header < 0 || indexInGroup < 0 || indexInGroup >= GroupItemCount(header)) return;
    const int sourceIndex = header + 1 + indexInGroup;
    const auto sourceWindow = _groupWindows.find(groupId);
    if (sourceWindow == _groupWindows.end()) return;

    CustomMeterGroupWindow* target = nullptr;
    QString targetId;
    for (const auto& [id, window] : _groupWindows) {
        if (window->IsHudOnScreen() && window->frameGeometry().contains(globalPos)) {
            target = window.get();
            targetId = id;
            break;
        }
    }
    if (target) {
        const std::vector<int> centers = target->ItemCentersY();
        int slot = 0;
        for (int i = 0; i < static_cast<int>(centers.size()); ++i) {
            if (target == sourceWindow->second.get() && i == indexInGroup) continue;   // not counted against itself
            if (centers[static_cast<size_t>(i)] < globalPos.y()) ++slot;
        }
        MoveItemToGroup(sourceIndex, targetId, slot);
        return;
    }
    QWidget* anchor = _anchors ? _anchors(sourceWindow->second->HudMode()) : nullptr;
    if (!anchor || !anchor->isVisible() || anchor->width() <= 0 || anchor->height() <= 0) return;
    const QRect area(anchor->mapToGlobal(QPoint(0, 0)), anchor->size());
    if (!area.contains(globalPos)) return;   // dropped off the spectrum: nothing happens
    const double x = static_cast<double>(globalPos.x() - hotSpot.x() - area.left()) / area.width();
    const double y = static_cast<double>(globalPos.y() - hotSpot.y() - area.top()) / area.height();
    if (GroupItemCount(header) == 1) {   // the only item: the HUD itself simply moves
        sourceWindow->second->PlaceAt(x, y);
        return;
    }
    FloatItem(sourceIndex, groupId, x, y);
}

// A row of the list dropped on another row (or on a group row: the item goes to the top of that group).
void CustomMetersPanel::MoveRowTo(int source, int target, bool after) {
    if (source < 0 || target < 0 || source >= static_cast<int>(_items.size()) || target >= static_cast<int>(_items.size()) || source == target) return;
    if (_items[static_cast<size_t>(source)].group) return;
    int position = _items[static_cast<size_t>(target)].group ? target + 1 : (after ? target + 1 : target);
    const CustomMeterItem item = _items[static_cast<size_t>(source)];
    _items.erase(_items.begin() + source);
    if (source < position) --position;
    _items.insert(_items.begin() + std::clamp(position, 0, static_cast<int>(_items.size())), item);
    Save();
    Rebuild();
}

void CustomMetersPanel::RemoveGroup(int index) {
    if (index < 0 || index >= static_cast<int>(_items.size()) || !_items[static_cast<size_t>(index)].group) return;
    const CustomMeterItem group = _items[static_cast<size_t>(index)];
    int meterCount = 0;
    for (size_t i = static_cast<size_t>(index) + 1; i < _items.size() && !_items[i].group; ++i) ++meterCount;
    QMessageBox box(QMessageBox::Question, "Remove group window", QString("Remove the group window \"%1\"?").arg(group.title), QMessageBox::NoButton, this);
    box.setInformativeText(meterCount > 0 ? QString("It holds %1 meter(s). You can remove them with it, or keep them (they then join the group listed before it, when there is one).").arg(meterCount)
                                          : QString("It holds no meters."));
    auto* withMeters = box.addButton(meterCount > 0 ? "Remove group and its meters" : "Remove group", QMessageBox::DestructiveRole);
    bool groupAbove = false;   // kept meters join the group above, so that choice needs one
    for (int i = 0; i < index; ++i) groupAbove = groupAbove || _items[static_cast<size_t>(i)].group;
    QPushButton* keepMeters = (meterCount > 0 && groupAbove) ? box.addButton("Remove group, keep meters", QMessageBox::AcceptRole) : nullptr;
    box.addButton(QMessageBox::Cancel);
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    const QAbstractButton* clicked = box.clickedButton();
    if (clicked != withMeters && clicked != keepMeters) return;
    {
        QSettings settings;
        // The shared list, so lock, link and any later per-group key are cleaned up too (the old inline list had missed them).
        for (const char* prefix : kGroupSettingPrefixes) {
            settings.remove(QString("customMeters/%1/%2").arg(prefix, group.id));
        }
    }
    size_t last = static_cast<size_t>(index);   // the last item to erase
    if (clicked == withMeters) {
        while (last + 1 < _items.size() && !_items[last + 1].group) ++last;
    }
    _items.erase(_items.begin() + index, _items.begin() + static_cast<long>(last) + 1);
    Save();
    Rebuild();
}

void CustomMetersPanel::DeleteItem(int index) {
    if (index < 0 || index >= static_cast<int>(_items.size())) return;
    if (_items[static_cast<size_t>(index)].group) {   // a group goes through the fuller question
        RemoveGroup(index);
        return;
    }
    const CustomMeterItem item = _items[static_cast<size_t>(index)];
    const QString what = item.group ? QString("the group \"%1\" (its window closes; its meters stay and join the group listed before it)").arg(item.title)
                                    : QString("\"%1\"").arg(item.title);
    if (QMessageBox::question(this, "Custom meters", "Delete " + what + "?") != QMessageBox::Yes) return;
    if (item.group) {
        QSettings settings;
        settings.remove(GroupStartupKey(item.id));
        settings.remove(GroupGeometryKey(item.id));
    }
    _items.erase(_items.begin() + index);
    Save();
    Rebuild();
}


void CustomMetersPanel::AddPureSignalItem() {
    const bool hasGroup = std::any_of(_items.begin(), _items.end(), [](const CustomMeterItem& i) { return i.group; });
    if (!hasGroup) {
        QMessageBox::information(this, "Custom meters", "Add a group window first (Add group window...), then add the PureSignal badge to it.");
        return;
    }
    CustomMeterItem item;
    item.kind = 21;
    item.title = "";
    PlaceNewItem(item);
    Save();
    Rebuild();
}

bool CustomMetersPanel::EditPureSignalDialog(CustomMeterItem& item) {
    QDialog dialog(this);
    dialog.setWindowTitle("PureSignal badge");
    auto* form = new QFormLayout(&dialog);
    auto* titleEdit = new QLineEdit(item.title, &dialog);
    form->addRow("Title:", titleEdit);
    form->addRow(new QLabel("The badge shows whether PureSignal is off, ready, learning, corrected, adjusting, in over-drive or paused.", &dialog));
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return false;
    item.title = titleEdit->text().trimmed();
    return true;
}
} // namespace hl2::gui
