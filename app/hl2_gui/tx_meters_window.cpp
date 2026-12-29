#include "tx_meters_window.hpp"
#include "after_resize_drag.hpp"
#include "tx_board.hpp"
#include "window_options_menu.hpp"
#include "hud_options_menu.hpp"
#include <QMenu>
#include <QToolButton>
#include <QWidgetAction>

#include <QComboBox>
#include <QCheckBox>
#include <QCloseEvent>
#include <QEvent>
#include <QFontMetrics>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QLabel>
#include <QMainWindow>
#include <QPainter>
#include <QPainterPath>
#include <QSettings>
#include <QShowEvent>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <functional>

#include "auto_height_window.hpp"
#include "hud_suspend.hpp"
#include "main_window.hpp"
#include "hl2/audio/tx_mic_analysis.hpp"
#include "meter_widget.hpp"
#include "spectrum_widget.hpp"
#include "theme.hpp"
#include "hl2/wdsp/puresignal_control.hpp"
#include "ps_badge.hpp"
#include "optional_hardware.hpp"
#include <QPointer>

// Last, after every project header: windows.h before asio (via main_window.hpp) or before the std::min/max users breaks them.
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace hl2::gui {

namespace {
// The power and SWR meters' own window, for those who want them apart from TX Meters. Closing hides it and remembers where it was.
// `onShown` takes the meters into it while it is up and gives them back after (not for a minimise).
class PowerSwrPanel : public QMainWindow {
public:
    using QMainWindow::QMainWindow;
    std::function<void(bool)> onShown;

protected:
    void showEvent(QShowEvent* event) override {
        if (!event->spontaneous() && onShown) onShown(true);
        QMainWindow::showEvent(event);
    }
    void hideEvent(QHideEvent* event) override {
        QMainWindow::hideEvent(event);
        if (!event->spontaneous() && onShown) onShown(false);
    }
    void closeEvent(QCloseEvent* event) override {
        QSettings().setValue("txPowerSwrWindow/geometry", saveGeometry());
        event->ignore();
        hide();
    }
};
// real reference meter scales, 2026-08-13 - ported directly from a local
// known-good reference implementation clone's own MeterManager.cs ScaleCalibration
// data (real clone read this session, not approximated), since the user
// wants CPP23's meters reading "the same units as Thetis." Level meters
// (Mic/ALC/CFC Average/Compression/EQ/Leveler - AddMicBar/AddALCBar/
// AddCFCBar/AddCompBar/AddEQBar/AddLevelerBar, all identical -30..+12dB
// scale) are a distinct family from Gain-reduction meters (ALC Gain/CFC
// Gain/Leveler Gain - AddALCGainBar/AddCFCGainBar/AddLevelerGainBar, all
// identical 0..25dB scale) - the reference implementation keeps these as separate meter types
// with separate scales, not one shared range.
MeterWidget* MakeLevelMeter(QWidget* parent, const QString& label) {
    auto* m = new MeterWidget(parent);
    m->SetLabel(label);
    m->SetRange(-30.0, 12.0);
    m->SetKind(MeterKind::Level);
    m->SetValueFormat("%.0f dB");
    return m;
}
MeterWidget* MakeGainMeter(QWidget* parent, const QString& label) {
    auto* m = new MeterWidget(parent);
    m->SetLabel(label);
    m->SetRange(0.0, 25.0);
    m->SetKind(MeterKind::GainReduction);
    m->SetValueFormat("%.1f dB");
    return m;
}
// Forward power, 2026-08-15 - 0-10W range: a reasonable real-world
// ceiling for this board's typical stock output (about 5 W), not an
// arbitrary UI choice. Values above 10W still display
// (MeterWidget doesn't clamp the live value, only the bar fill), just past
// the bar's own "expected full-scale" mark.
MeterWidget* MakeWattsMeter(QWidget* parent, const QString& label) {
    auto* m = new MeterWidget(parent);
    m->SetLabel(label);
    m->SetRange(0.0, 10.0);
    m->SetKind(MeterKind::Power);
    m->SetValueFormat("%.2f W");
    return m;
}
// Amp Fwd Power, 2026-09-12 - same real hardware range/format as
// AmplifierWindow's own _amplifierPowerBar (amplifier_window.cpp:
// SetRange(0.0, 200.0), "real hardware spec, confirmed by the user" -
// NOT MakeWattsMeter's own 0-10W range, that one's calibrated for the
// HL2's own onboard sensor, a completely different physical measurement
// point from the external amp's own bridge).
MeterWidget* MakeAmpWattsMeter(QWidget* parent, const QString& label) {
    auto* m = new MeterWidget(parent);
    m->SetLabel(label);
    m->SetRange(0.0, 200.0);
    m->SetKind(MeterKind::Power);
    m->SetValueFormat("%.0f W");
    return m;
}
// SWR, 2026-08-15 - 1.0-3.0 range matches the Amplifier panel's own real
// _amplifierSwrBar clamp range exactly (main_window.cpp's own
// OnAmplifierStatusUpdated), same external-amp-bridge data source.
MeterWidget* MakeSwrMeter(QWidget* parent, const QString& label) {
    auto* m = new MeterWidget(parent);
    m->SetLabel(label);
    m->SetRange(1.0, 3.0);
    m->SetKind(MeterKind::Swr);
    m->SetValueFormat("%.2f:1");
    return m;
}

}  // namespace

// Shrinks a label's or checkbox's font so its text fits the width it is given (and restores the normal size when there is room).
// Refits on every resize; call Refit() after the text changes.
class AutoFitText : public QObject {
public:
    AutoFitText(QWidget* widget, int reservedPx, bool bold) : QObject(widget), _widget(widget), _reservedPx(reservedPx), _bold(bold) {
        widget->installEventFilter(this);
    }
    void Refit() {
        if (_basePx == 0) {
            // The size the widget normally has, read on the first fit (after the window's styling has been applied to it).
            const QFont base = _widget->font();
            _basePx = base.pixelSize() > 0 ? base.pixelSize() : std::max(10, static_cast<int>(base.pointSizeF() * _widget->logicalDpiY() / 72.0 + 0.5));
        }
        const QString text = TextOf();
        // reservedPx < 0: a checkbox, which keeps room for its indicator and the gap after it (from the current style).
        const int reserved = _reservedPx >= 0 ? _reservedPx
                                              : _widget->style()->pixelMetric(QStyle::PM_IndicatorWidth) + _widget->style()->pixelMetric(QStyle::PM_CheckBoxLabelSpacing) + 2;
        const int avail = std::max(1, _widget->width() - reserved);
        QFont f = _widget->font();
        f.setBold(_bold);
        int px = _basePx;
        for (; px > kMinPx; --px) {
            f.setPixelSize(px);
            if (QFontMetrics(f).horizontalAdvance(text) <= avail) break;
        }
        if (px == _appliedPx) return;
        _appliedPx = px;
        _widget->setStyleSheet(QString("font-size: %1px;%2").arg(px).arg(_bold ? " font-weight: 600;" : ""));
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched == _widget && event->type() == QEvent::Resize) Refit();
        return QObject::eventFilter(watched, event);
    }

private:
    static constexpr int kMinPx = 7;
    QString TextOf() const {
        if (auto* label = qobject_cast<QLabel*>(_widget)) return label->text();
        if (auto* check = qobject_cast<QCheckBox*>(_widget)) return check->text();
        return {};
    }
    QWidget* _widget;
    int _reservedPx;
    bool _bold;
    int _basePx = 0;
    int _appliedPx = 0;
};

TxMetersWindow::TxMetersWindow(MainWindow* mainWindow, QWidget* parent)
    : QMainWindow(parent), _mainWindow(mainWindow) {
    EnableWindowOptionsMenu(this, {false, {}, {{"Meter style", [this]() -> QWidget* { return _mainWindow->_meterStyleCombo; }}}, true, {}, {MeterLookLink()},
        [this](QMenu& menu) {
            AddMicToneMenu(menu);
            AddTxMeterLookMenu(menu, [this] { ApplyMeterLook(); });
        }});   // right-click options
    OfferHudInOptionsMenu(this, "txmeters");
    BuildUi();

    // Auto-height, 2026-09-06 (user: "can all the meters panels and other
    // pop out windows have an auto height function build in") - see
    // auto_height_window.hpp's own remarks. Replaces the old
    // restoreGeometry/saveGeometry pair (an opaque full-geometry blob
    // that would restore a stale HEIGHT and immediately fight the new
    // auto-sizing) with position+width-only persistence.
    EnableAutoHeight(this, "txMetersWindow");
}

TxMetersWindow::~TxMetersWindow() {
    SetTxBoardSource({});
    if (_spectrumBorrowed && _spectrumHost) {   // a HUD still has it: it goes down with this window, not left to a HUD that may be destroyed later
        _spectrumBorrowed = false;
        _spectrumHost->hide();
        _spectrumHost->setParent(this);
    }
    if (_spectrumPanel && _spectrumPanel->isVisible()) QSettings().setValue("txMetersWindow/spectrumPanelGeometry", _spectrumPanel->saveGeometry());
}

void TxMetersWindow::closeEvent(QCloseEvent* event) {
    SaveAutoHeightGeometry(this, "txMetersWindow");
    // "shown" persisted in MainWindow's own destructor, not here - see its
    // own remarks (this closeEvent also fires on whole-app quit, not just
    // a user closing this one window).
    event->ignore();
    hide();
}

// Bass, Middle and Treble of the microphone without opening the wizard: each click moves those bands of the live TX equaliser by 1 dB
// (the wizard's own Quick tone), and the step is kept in the wizard's profiles. The menu stays open so a few clicks can follow.
void TxMetersWindow::AddMicToneMenu(QMenu& menu) {
    QMenu* tone = menu.addMenu("Mic tone (TX equaliser)");
    static const char* kNames[3] = {"Bass", "Middle", "Treble"};
    const auto reading = [](double dB) { return QString("%1%2 dB").arg(dB > 0.05 ? "+" : "").arg(dB, 0, 'f', 1); };
    for (int group = 0; group < 3; ++group) {
        auto* row = new QWidget(tone);
        auto* layout = new QHBoxLayout(row);
        layout->setContentsMargins(10, 2, 10, 2);
        auto* name = new QLabel(kNames[group], row);
        name->setMinimumWidth(52);
        auto* down = new QToolButton(row);
        down->setText(QString::fromUtf8("\u2212"));
        auto* up = new QToolButton(row);
        up->setText("+");
        auto* now = new QLabel(reading(_mainWindow->TxToneAverage(group)), row);
        now->setMinimumWidth(60);
        down->setToolTip(QString("%1 down 1 dB").arg(kNames[group]));
        up->setToolTip(QString("%1 up 1 dB").arg(kNames[group]));
        layout->addWidget(name);
        layout->addWidget(down);
        layout->addWidget(up);
        layout->addWidget(now);
        const auto nudge = [this, group, now, reading](double delta) {
            now->setText(reading(_mainWindow->NudgeTxTone(group, delta)));
            _mainWindow->SaveQuickToneToWizardProfiles(group, delta);
        };
        connect(down, &QToolButton::clicked, row, [nudge] { nudge(-1.0); });
        connect(up, &QToolButton::clicked, row, [nudge] { nudge(1.0); });
        auto* action = new QWidgetAction(tone);
        action->setDefaultWidget(row);
        tone->addAction(action);
    }
    tone->setToolTipsVisible(true);
}

void TxMetersWindow::BuildUi() {
    setWindowTitle("Transmission One SDR TX Meters");
    MarkAsPanel(this);   // floating panels follow RX1's accent colour (see theme.hpp)
    setStyleSheet(PanelStyleSheet());
    resize(340, 620);

    auto* central = new QWidget(this);
    auto* form = new QFormLayout(central);

    // TX spectrum, 2026-08-16 - see TxSpectrum()'s own header remarks.
    // Placed first, above every meter, matching a known-good reference implementation's own real
    // Display > TX panel showing the transmitted signal's own spectrum
    // (relevant to general TX quality / PureSignal-adjacent monitoring).
    // Same SpectrumWidget class RX1/RX2 use elsewhere, no click-to-tune
    // wiring here (TuneRequested left unconnected - retuning mid-
    // transmission from a spectrum click isn't a real interaction this
    // window needs to support) - a plain add-only widget instance.
    // The spectrum and its Display Grid tick sit in _spectrumHost so they can be moved together into a separate floating
    // panel (the "TX spectrum in its own window" option just below); _spectrumSlot is the row that holds them here.
    _spectrumSlot = new QWidget(central);
    auto* slotLayout = new QVBoxLayout(_spectrumSlot);
    slotLayout->setContentsMargins(0, 0, 0, 0);
    _spectrumHost = new QWidget(_spectrumSlot);
    auto* hostLayout = new QVBoxLayout(_spectrumHost);
    hostLayout->setContentsMargins(0, 0, 0, 0);   // the spectrum uses the whole width
    slotLayout->addWidget(_spectrumHost);
    // ("TX spectrum in its own window" and "Show only on TX" are in Settings > Display, with the background image options.)
    _psBadge = new PsBadge(central);   // the PureSignal state badge, first row
    form->addRow(_psBadge);
    form->addRow(_spectrumSlot);

    _txSpectrumWidget = new SpectrumWidget(_spectrumHost);
    _txSpectrumWidget->setMinimumHeight(190);   // room for the readings, trace and waterfall
    _txSpectrumWidget->SetIsTx(true); // its own background gradient and picture (Settings > Display)
    // Real live reference Display > TX Grid Max/Min (+20/-80), 2026-08-21 -
    // a genuinely different real range from either RX surface (TX signal
    // levels aren't on the same dB scale as RX) - see
    // SpectrumWidget::SetDbRange's own remarks.
    _txSpectrumWidget->SetDbRange(-80.0f, 20.0f);
    // The spectrum takes all spare height when the window (or the floating panel) is resized taller; the Display Grid line keeps its size.
    _txSpectrumWidget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    hostLayout->addWidget(_txSpectrumWidget, 1);    // Dragging the TX bandwidth bar's far edge changes the TX width (MainWindow decides which edge is adjustable per mode).
    connect(_txSpectrumWidget, &SpectrumWidget::TxFilterEdgeDragged, this,
            [this](double offsetHz, bool highEdge, bool finished) { _mainWindow->OnTxSpectrumEdgeDragged(offsetHz, highEdge, finished); });
    connect(_txSpectrumWidget, &SpectrumWidget::TxWidthMarkerClicked, this,
            [this](int index) { _mainWindow->OnTxSpectrumWidthMarkerClicked(index); });

    // Display Grid, 2026-08-21 - real reference Display > TX field, see
    // SpectrumWidget::SetGridEnabledOverride's own remarks. Defaulted off
    // 2026-09-12 (user request) - previously defaulted on to match
    // a known-good reference implementation's own default and this app's existing shared RX1/RX2 grid
    // toggle's own default.
    _txSpectrumWidget->SetGridEnabledOverride(false); // the Display Grid tick was removed (2026-11-02): the TX spectrum never shows the grid
    // The TX bandwidth as text, on the same line as Display Grid (set by MainWindow's meter tick via SetTxWidthText).
    _txWidthLabel = new QLabel(_spectrumHost);
    _txWidthLabel->setAlignment(Qt::AlignCenter);
    // Ignored horizontally: neither text sets the window's minimum width, so the window can be dragged narrow; instead each text
    // shrinks its font to fit the room it is given (AutoFitText), down to a small minimum (the full text is also the tooltip).
    _txWidthLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    _txWidthLabel->setMinimumWidth(0);
    _txWidthFit = new AutoFitText(_txWidthLabel, /*reservedPx=*/0, /*bold=*/true);
    // [Display Grid | width text | empty]: the text is centred in the whole row. The shares are what each needs at normal size,
    // so nothing shrinks until the row really is too narrow for them.
    // The width text row is no longer shown (2026-11-02, user request): the width is in the spectrum's top strip. The label stays,
    // hidden, so SetTxWidthText still has somewhere to write.
    _txWidthLabel->setVisible(false);


    // Forward power, 2026-08-15 (user: "move the power meter so it is
    // above the mic level meter") - first of the METERS, ahead of every
    // WDSP-sourced meter below it (the TX spectrum display above is a
    // separate, non-meter widget, added later).
    // Real bug fix, 2026-08-21 (user: "remove the following duplicate
    // headings in white") - every MakeXMeter helper above already calls
    // SetLabel(label) so the MeterWidget paints its OWN label internally;
    // passing a SECOND label string here as well made QFormLayout add its
    // own plain white QLabel row heading on top of that, showing every
    // meter's name twice. addRow(widget) alone (no label arg) gives the
    // widget the full row width and lets its own internal label be the
    // only one shown.
    // Label "(Radio) Fwd Power", 2026-09-12 (user request) - was plain
    // "Fwd Power", ambiguous now that "Fwd Power (Amp)" sits nearby (this
    // one reads the HL2's own onboard sensor, not the external amp).
    // The three power / SWR meters are part of this window (2026-12-24, user request). They can still be given a window of their own
    // (Settings > Display > Windows and Startup), which borrows them while it is open.
    auto* panel = new PowerSwrPanel(_mainWindow);
    panel->onShown = [self = QPointer<TxMetersWindow>(this)](bool shown) {
        if (self) self->PlacePowerMeters(shown);
    };
    _powerSwrWindow = panel;
    _powerSwrWindow->setWindowTitle("Transmission One SDR TX Power and SWR");
    MarkAsPanel(_powerSwrWindow);
    _powerSwrWindow->setStyleSheet(PanelStyleSheet());
    auto* powerCentral = new QWidget(_powerSwrWindow);
    new QVBoxLayout(powerCentral);
    _powerSwrWindow->setCentralWidget(powerCentral);
    _powerSwrWindow->resize(380, 190);
    _powerSlot = new QWidget(central);
    auto* powerSlotLayout = new QVBoxLayout(_powerSlot);
    powerSlotLayout->setContentsMargins(0, 0, 0, 0);
    _powerHost = new QWidget(_powerSlot);
    powerSlotLayout->addWidget(_powerHost);
    form->addRow(_powerSlot);
    auto* powerForm = new QFormLayout(_powerHost);
    powerForm->setContentsMargins(0, 0, 0, 0);
    _forwardPowerMeter = MakeWattsMeter(_powerHost, "(Radio) Fwd Power");
    powerForm->addRow(_forwardPowerMeter);

    // SWR (HL2), 2026-08-31 - see Hl2NativeSwrMeter's own header remarks.
    // Moved here 2026-09-12 (user request: "move the swr (hl2) meter
    // below the fwd power meter") - directly under the HL2's own Fwd
    // Power meter just above (same physical measurement point, the HL2's
    // own onboard bridge), ahead of the amp-sourced pair below.
    _hl2NativeSwrMeter = MakeSwrMeter(_powerHost, "SWR (HL2)");
    powerForm->addRow(_hl2NativeSwrMeter);

    // Fwd Power (Amp), 2026-09-12 (user request: "link the amplifier
    // forward power to it[s own] live meter in the tx meters placed
    // above the swr amp meter") - see AmpForwardPowerMeter's own header
    // remarks (tx_meters_window.hpp) for the real data source.
    _ampForwardPowerMeter = MakeAmpWattsMeter(_powerHost, "Fwd Power (Amp)");
    // Same "0.0 reads as a placeholder, not a real reading" convention as
    // SwrMeter's own formatter just below - 0W is ambiguous between
    // "amp not connected" and "not transmitting right now", so this
    // reads more like a real live wattmeter (real forward power is never
    // exactly 0.0 while genuinely keyed) - matches SwrMeter's own
    // reasoning, not a new pattern.
    _ampForwardPowerMeter->SetValueFormatter(
        [](double watts) { return watts <= 0.0 ? QString("-") : QString("%1 W").arg(watts, 0, 'f', 0); });
    powerForm->addRow(_ampForwardPowerMeter);

    // SWR (Amp), 2026-08-15 (user: "an swr meter placed below the Forward
    // power") - see SwrMeter's own header remarks for the real data source
    // (external Juma amp bridge, downstream of the HL2's own RF output).
    // Now sits directly under its own Fwd Power (Amp) pair just above,
    // same "power meter then SWR meter, same physical measurement point"
    // grouping as the HL2-sourced pair above it (2026-09-12 reorder).
    _swrMeter = MakeSwrMeter(central, "SWR (Amp)");
    // 0.0 is main_window.cpp's own deliberate sentinel for "no amp
    // connected" (real SWR is always >=1.0 - see that call site's own
    // remarks) - without this override it rendered as literal "0.00:1",
    // indistinguishable at a glance from a real reading and easy to read as
    // "showing nothing" (2026-09-01, user report: had no amp control cable
    // connected, expected some clearer indication rather than a
    // physically-impossible number). Same "-" placeholder convention as
    // _amplifierTempBar's own sentinel formatter (amplifier_window.cpp).
    _swrMeter->SetValueFormatter([](double swr) {
        return swr <= 0.0 ? QString("-") : QString("%1:1").arg(swr, 0, 'f', 2);
    });
    form->addRow(_swrMeter);

    // Mic level - moved here verbatim from the old Transmit dock (same
    // MicAv meter point, same range/format); MainWindow::OnMeterTimerTick
    // now writes to TxMetersWindow::MicMeter() instead of a MainWindow-
    // owned _micMeterBar directly.
    _micMeter = MakeLevelMeter(central, "Mic");
    _micMeter->SetKind(MeterKind::Mic);
    _micMeter->SetStickyPeakMarker(true);   // amber marker at the highest mic peak, kept after you stop talking
    // The levels the TX Mic Wizard works to: a green marker at the recommended peak, and a glow (amber, then red when too hot) whenever a peak goes over it.
    _micMeter->SetPeakLimits(hl2::audio::kWizardRecommendedPeakDbfs, hl2::audio::kWizardTooHotPeakDbfs);
    form->addRow(_micMeter);

    _alcMeter = MakeLevelMeter(central, "ALC");
    form->addRow(_alcMeter);

    _alcCompressionMeter = MakeGainMeter(central, "ALC Comp");
    form->addRow(_alcCompressionMeter);

    _cfcCompressionMeter = MakeGainMeter(central, "CFC Comp");
    form->addRow(_cfcCompressionMeter);

    _cfcAverageMeter = MakeLevelMeter(central, "CFC Avg");
    form->addRow(_cfcAverageMeter);

    _compressionMeter = MakeLevelMeter(central, "Comp");
    form->addRow(_compressionMeter);

    _eqMeter = MakeLevelMeter(central, "EQ");
    form->addRow(_eqMeter);

    _levelerMeter = MakeLevelMeter(central, "Leveler");
    form->addRow(_levelerMeter);

    _levelerGainMeter = MakeGainMeter(central, "Lvlr Gain");
    form->addRow(_levelerGainMeter);

    // Peak-hold marker on every meter here (2026-10-08, user request): holds each new peak for 1.5 s, then falls back to the live reading.
    for (auto* meter : central->findChildren<MeterWidget*>()) meter->SetPeakHoldMarker(true, 1500);
    {
        QSettings settings;
        if (settings.contains("txPowerSwrWindow/geometry")) _powerSwrWindow->restoreGeometry(settings.value("txPowerSwrWindow/geometry").toByteArray());
    }
    _board = new TxBoard(central);
    _board->SetFollowWidth(true);
    _board->setMinimumWidth(220);
    form->addRow(_board);
    SetTxBoardSource([this] {
        TxBoardData d;
        d.mic = _micMeter->Value();
        d.eq = _eqMeter->Value();
        d.leveler = _levelerMeter->Value();
        d.levelerGain = _levelerGainMeter->Value();
        d.cfcAvg = _cfcAverageMeter->Value();
        d.cfcComp = _cfcCompressionMeter->Value();
        d.comp = _compressionMeter->Value();
        d.alc = _alcMeter->Value();
        d.alcComp = _alcCompressionMeter->Value();
        // The amplifier's figures when it has them, otherwise the radio's own.
        d.watts = _ampForwardPowerMeter->Value() > 0.0 ? _ampForwardPowerMeter->Value() : _forwardPowerMeter->Value();
        d.swr = _swrMeter->Value() >= 1.0 ? _swrMeter->Value() : _hl2NativeSwrMeter->Value();
        return d;
    });
    // The row where custom meter groups set to "Inside the TX Meters window" are shown (Settings > Display > Custom Meters); hidden while empty.
    _customDock = new QWidget(central);
    auto* dockLayout = new QVBoxLayout(_customDock);
    dockLayout->setContentsMargins(0, 4, 0, 0);
    _customDock->setVisible(false);
    form->addRow(_customDock);

    setCentralWidget(central);
    ApplyMeterLook();

    // The two options (Settings > Display) as they were when this window was first opened.
    if (_mainWindow->TxSpectrumFloatingOption()) SetSpectrumFloating(true);
    UpdateSpectrumVisibility();
}

namespace {
// The TX spectrum's own floating window. Closing it ticks the option off, which puts the spectrum back in the TX Meters window.
class SpectrumPanel : public QWidget {
public:
    SpectrumPanel(QWidget* parent, std::function<void()> onClose) : QWidget(parent, Qt::Window), _onClose(std::move(onClose)) {}

protected:
    void closeEvent(QCloseEvent* event) override {
        QSettings().setValue("txMetersWindow/spectrumPanelGeometry", saveGeometry());
        event->accept();
        if (_onClose) _onClose();
    }

private:
    std::function<void()> _onClose;
};
} // namespace

void TxMetersWindow::PlacePowerMeters(bool ownWindow) {
    if (!_powerHost || !_powerSlot || !_powerSwrWindow) return;
    QWidget* home = ownWindow ? _powerSwrWindow->centralWidget() : _powerSlot;
    if (_powerHost->parentWidget() != home) home->layout()->addWidget(_powerHost);
    // Only these meters and the height: the full ApplyMeterLook would also bring up a floating TX spectrum, which must not happen
    // when their window is closed as the program quits.
    _powerHost->setVisible(ownWindow || SavedTxMeterLook() == TxMeterLook::Classic);
    RefitHeight();
}

// The amplifier's two meters are there only when the amplifier was picked (installer, or Settings > Connections > Hardware).
void TxMetersWindow::ApplyAmplifierOption() {
    const bool amp = OptionalDeviceEnabled(OptionalDevice::Amplifier);
    _ampForwardPowerMeter->setVisible(amp);
    _swrMeter->setVisible(amp && SavedTxMeterLook() == TxMeterLook::Classic);
    RefitHeight();
}

void TxMetersWindow::RefitHeight() {
    if (!isVisible()) return;
    QTimer::singleShot(0, this, [this] {
        centralWidget()->layout()->activate();
        resize(width(), sizeHint().height());
    });
}

void TxMetersWindow::ShowPowerSwrWindow() {
    if (!_powerSwrWindow) return;
    _powerSwrWindow->show();
    _powerSwrWindow->raise();
    _powerSwrWindow->activateWindow();
    QSettings().setValue("txPowerSwrOwnWindow/shown", true);
}

void TxMetersWindow::SetTxWidthText(const QString& text) {
    if (_txWidthLabel && _txWidthLabel->text() != text) {
        _txWidthLabel->setText(text);
        _txWidthLabel->setToolTip(text);
        if (_txWidthFit) _txWidthFit->Refit();
    }
}

QWidget* TxMetersWindow::BorrowSpectrumHost(QWidget* newParent) {
    if (_spectrumBorrowed || !_spectrumHost || !newParent) return nullptr;
    _spectrumBorrowed = true;
    _spectrumHost->setParent(newParent);
    UpdateSpectrumVisibility();
    return _spectrumHost;
}

void TxMetersWindow::ReturnSpectrumHost() {
    if (!_spectrumBorrowed || !_spectrumHost || !_spectrumSlot) return;
    const bool wasFloating = _spectrumFloated;
    _spectrumBorrowed = false;
    _spectrumHost->setParent(_spectrumSlot);   // home in the row, then SetSpectrumFloating moves it on to the panel if that is where it was
    _spectrumSlot->layout()->addWidget(_spectrumHost);
    _spectrumHost->show();
    _spectrumFloated = false;
    SetSpectrumFloating(wasFloating);
}

void TxMetersWindow::SetSpectrumFloating(bool floating) {
    if (!_spectrumHost || !_spectrumSlot) return;
    if (_spectrumBorrowed) {   // a HUD has it: only remember where it goes back to
        _spectrumFloated = floating;
        UpdateSpectrumVisibility();
        return;
    }
    if (floating == _spectrumFloated) { // already there: moving it again would add it to the layout a second time
        UpdateSpectrumVisibility();
        return;
    }
    _spectrumFloated = floating;
    if (floating) {
        if (!_spectrumPanel) {
            _spectrumPanel = new SpectrumPanel(this, [this] {
                // With "Show only on TX" the panel comes and goes by itself: closing it only hides it until the next transmission.
                // Otherwise closing it puts the spectrum back in the TX Meters window.
                if (_mainWindow->TxSpectrumAutoShowOption()) return;
                _mainWindow->SetTxSpectrumFloatingOption(false); // unticks the Settings option, which moves the spectrum back
            });
            _spectrumPanel->setWindowTitle("Transmission One SDR TX Spectrum");
            EnableWindowOptionsMenu(_spectrumPanel, {false, {}, {}, true});
            OfferHudInOptionsMenu(_spectrumPanel, "txspectrum");
            MarkAsPanel(_spectrumPanel);
            _spectrumPanel->setStyleSheet(PanelStyleSheet());
            auto* layout = new QVBoxLayout(_spectrumPanel);
            layout->setContentsMargins(2, 2, 2, 2); // the same thin border as the other floating panels
            _spectrumPanel->resize(560, 320);
            const QByteArray saved = QSettings().value("txMetersWindow/spectrumPanelGeometry").toByteArray();
            if (!saved.isEmpty()) _spectrumPanel->restoreGeometry(saved);
            _spectrumPanel->setAttribute(Qt::WA_ShowWithoutActivating); // appearing at the start of a transmission must not take the keyboard focus
        }
        _spectrumHost->setParent(_spectrumPanel); // the row in this window collapses; the spectrum moves out
        static_cast<QVBoxLayout*>(_spectrumPanel->layout())->addWidget(_spectrumHost, 1);
        _spectrumHost->show();
    } else {
        if (_spectrumPanel) {
            QSettings().setValue("txMetersWindow/spectrumPanelGeometry", _spectrumPanel->saveGeometry());
            _spectrumPanel->hide();
        }
        _spectrumHost->setParent(_spectrumSlot);
        _spectrumSlot->layout()->addWidget(_spectrumHost);
        _spectrumHost->show();
    }
    UpdateSpectrumVisibility();
}

void TxMetersWindow::SetTxActive(bool transmitting) {
    if (_txSpectrumWidget) {   // every meter tick, after the meters have been set
        TxReadings readings;
        readings.micDb = _micMeter->Value();
        readings.alcDb = _alcMeter->Value();
        // The amplifier's SWR when it has one, otherwise the radio's own.
        readings.swr = _swrMeter->Value() >= 1.0 ? _swrMeter->Value() : _hl2NativeSwrMeter->Value();
        readings.pureSignal = QString::fromUtf8(hl2::wdsp::IndicatorText(SharedPsIndicator()));
        _txSpectrumWidget->SetTxReadings(readings);
    }
    if (transmitting == _txActive) return;
    _txActive = transmitting;
    if (_mainWindow->TxSpectrumAutoShowOption()) UpdateSpectrumVisibility();
    if (transmitting) BringSpectrumPanelToFront(); // also when it was already open, buried under other windows
}

// At the start of a transmission the floating TX spectrum comes in front of the other windows, without taking the keyboard focus
// (a plain raise() only reorders it; on Windows SetWindowPos with SWP_NOACTIVATE is explicit about not activating it).
void TxMetersWindow::BringSpectrumPanelToFront() {
    if (!_spectrumPanel || !_spectrumPanel->isVisible()) return;
    _spectrumPanel->raise();
#ifdef _WIN32
    SetWindowPos(reinterpret_cast<HWND>(_spectrumPanel->winId()), HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
#endif
}

// Shows or hides the TX spectrum: the floating panel, or the row in this window. With "only while transmitting" ticked it is shown
// only while the radio transmits.
void TxMetersWindow::UpdateSpectrumVisibility() {
    FitSpectrumShape();   // the spectrum may just have moved out or come home
    if (!_spectrumHost || !_spectrumSlot) return;
    if (_spectrumBorrowed) {   // shown by a HUD: nothing here
        _spectrumSlot->hide();
        if (_spectrumPanel && _spectrumPanel->isVisible()) {
            QSettings().setValue("txMetersWindow/spectrumPanelGeometry", _spectrumPanel->saveGeometry());
            _spectrumPanel->hide();
        }
    } else {
    const bool floating = _mainWindow->TxSpectrumFloatingOption() && _spectrumPanel;
    const bool wanted = !_mainWindow->TxSpectrumAutoShowOption() || _txActive;
    if (floating) {
        _spectrumSlot->hide();
        // While the Antenna Designer or Analyzer is open the floating TX spectrum stays off too (it would come and go with every sweep step).
        if (wanted && !HudsSuspended()) {   // its own window: it stays up whether or not the TX Meters window itself is showing
            if (!_spectrumPanel->isVisible()) _spectrumPanel->show();
        } else if (_spectrumPanel->isVisible()) {
            QSettings().setValue("txMetersWindow/spectrumPanelGeometry", _spectrumPanel->saveGeometry());
            _spectrumPanel->hide();
        }
    } else {
        _spectrumSlot->setVisible(wanted);
    }
    }   // (not shown by a HUD)
    // The window is content-height (see EnableAutoHeight): refit now that the spectrum row has left, come back, or appeared, otherwise the
    // old height stays and leaves a large empty gap (or cuts the meters off). Deferred one turn so the layout has settled first.
    if (!isVisible()) return; // not shown yet (e.g. the startup restore): EnableAutoHeight / the first show does the fitting
    QTimer::singleShot(0, this, [this] {
        if (centralWidget() && centralWidget()->layout()) centralWidget()->layout()->activate();
        resize(width(), sizeHint().height());
        KeepOnAScreen(this);
    });
}

void TxMetersWindow::ApplyMeterLook() {
    const bool classic = SavedTxMeterLook() == TxMeterLook::Classic;
    for (MeterWidget* meter : {_micMeter, _alcMeter, _alcCompressionMeter, _cfcCompressionMeter, _cfcAverageMeter,
                               _compressionMeter, _eqMeter, _levelerMeter, _levelerGainMeter})
        meter->setVisible(classic);
    _powerHost->setVisible(classic || _powerHost->parentWidget() != _powerSlot);   // the board shows power and SWR itself
    _board->setVisible(!classic);
    if (!classic) _board->FitHeight();
    ApplyAmplifierOption();
    _board->update();
    UpdateSpectrumVisibility();   // also refits the window's height
}

// In the window the spectrum keeps its shape as the window is made wider or narrower, as the meters under it do. In a HUD or its own panel
// it fills whatever room it is given.
void TxMetersWindow::FitSpectrumShape() {
    if (!_txSpectrumWidget || !_spectrumHost || !centralWidget()) return;
    if (_spectrumHost->parentWidget() != _spectrumSlot) {
        _txSpectrumWidget->setMinimumHeight(190);
        _txSpectrumWidget->setMaximumHeight(QWIDGETSIZE_MAX);
        return;
    }
    const int wanted = std::max(190, centralWidget()->width() * 62 / 100);
    if (_txSpectrumWidget->minimumHeight() == wanted && _txSpectrumWidget->maximumHeight() == wanted) return;
    _txSpectrumWidget->setFixedHeight(wanted);
    QTimer::singleShot(0, this, [this] {
        if (!isVisible()) return;
        centralWidget()->layout()->activate();
        resize(width(), sizeHint().height());
    });
}

void TxMetersWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    AfterResizeDrag(this, [this] { FitSpectrumShape(); });
}

void TxMetersWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    ApplyMeterLook();   // it may have been changed on the HUD
    UpdateSpectrumVisibility();
}

void TxMetersWindow::hideEvent(QHideEvent* event) {
    QMainWindow::hideEvent(event);
    // The floating TX spectrum is its own window and stays open when the TX Meters window is closed.
}

} // namespace hl2::gui

namespace hl2::gui {

void TxMetersWindow::SetPureSignalState(hl2::wdsp::PsIndicator state) {
    if (_psBadge) static_cast<PsBadge*>(_psBadge)->SetState(state);
}

} // namespace hl2::gui
