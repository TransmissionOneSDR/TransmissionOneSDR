#include "receiver_panel.hpp"

#include <cmath>

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QDoubleValidator>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QVBoxLayout>
#include <QWidget>

#include "main_window.hpp"
#include "meter_widget.hpp"
#include "radio_constants.hpp"
#include "settings_persist.hpp"
#include "vfo_display.hpp"

using namespace hl2::wdsp;

namespace hl2::gui {

// real reference S-meter conversion, 2026-08-13 - ported directly (not
// approximated) from a known-good reference implementation's own `Common.SMeterFromDBM2`
// (Common.cs:888-934, real clone read this session), since the user wants
// CPP23's meters reading "the same units as Thetis." WDSP's raw RXA SAv
// meter value is treated as dBm directly, same as a known-good reference implementation does (no extra
// conversion) - the reference switches to a different threshold table above its
// own `_s9Frequency` (30MHz default), which this app doesn't otherwise
// track; matched here by just checking the current VFO frequency inline.
// Declared in receiver_panel.hpp (2026-10-01) so TouchConsoleWindow's own
// signal meter can reuse it - see that declaration's own remarks.
QString FormatSMeterReading(double dbm, bool aboveS9Frequency) {
    int s = 9;
    int over9 = 0;
    if (aboveS9Frequency) {
        if (dbm <= -144.0) { s = 0; over9 = 0; }
        else if (dbm <= -138.0) { s = 1; over9 = 0; }
        else if (dbm <= -132.0) { s = 2; over9 = 0; }
        else if (dbm <= -126.0) { s = 3; over9 = 0; }
        else if (dbm <= -120.0) { s = 4; over9 = 0; }
        else if (dbm <= -114.0) { s = 5; over9 = 0; }
        else if (dbm <= -108.0) { s = 6; over9 = 0; }
        else if (dbm <= -102.0) { s = 7; over9 = 0; }
        else if (dbm <= -96.0) { s = 8; over9 = 0; }
        else if (dbm <= -90.0) { s = 9; over9 = 0; }
        else if (dbm <= -86.0) { s = 9; over9 = 5; }
        else if (dbm <= -80.0) { s = 9; over9 = 10; }
        else if (dbm <= -76.0) { s = 9; over9 = 15; }
        else if (dbm <= -66.0) { s = 9; over9 = 20; }
        else if (dbm <= -56.0) { s = 9; over9 = 30; }
        else if (dbm <= -46.0) { s = 9; over9 = 40; }
        else if (dbm <= -36.0) { s = 9; over9 = 50; }
        else { s = 9; over9 = 60; }
    } else {
        if (dbm <= -124.0) { s = 0; over9 = 0; }
        else if (dbm <= -118.0) { s = 1; over9 = 0; }
        else if (dbm <= -112.0) { s = 2; over9 = 0; }
        else if (dbm <= -106.0) { s = 3; over9 = 0; }
        else if (dbm <= -100.0) { s = 4; over9 = 0; }
        else if (dbm <= -94.0) { s = 5; over9 = 0; }
        else if (dbm <= -88.0) { s = 6; over9 = 0; }
        else if (dbm <= -82.0) { s = 7; over9 = 0; }
        else if (dbm <= -76.0) { s = 8; over9 = 0; }
        else if (dbm <= -70.0) { s = 9; over9 = 0; }
        else if (dbm <= -66.0) { s = 9; over9 = 5; }
        else if (dbm <= -60.0) { s = 9; over9 = 10; }
        else if (dbm <= -56.0) { s = 9; over9 = 15; }
        else if (dbm <= -46.0) { s = 9; over9 = 20; }
        else if (dbm <= -36.0) { s = 9; over9 = 30; }
        else if (dbm <= -26.0) { s = 9; over9 = 40; }
        else if (dbm <= -16.0) { s = 9; over9 = 50; }
        else { s = 9; over9 = 60; }
    }
    if (over9 > 0) return QString("S%1+%2").arg(s).arg(over9);
    return QString("S%1").arg(s);
}

ReceiverPanel::ReceiverPanel(MainWindow* mainWindow, bool isRx2, QWidget* parent)
    : QGroupBox(isRx2 ? "Receive (RX2)" : "Receive (RX1)", parent), _mainWindow(mainWindow), _isRx2(isRx2) {
    BuildUi();
}

void ReceiverPanel::BuildUi() {
    if (_isRx2) {
        BuildUiRx2();
    } else {
        BuildUiRx1();
    }
}

void ReceiverPanel::BuildUiRx1() {
    // Real cleanup, 2026-09-18 (code review) - rxForm (a QFormLayout) used
    // to hold every row this method builds; by this session's end every
    // row had been moved elsewhere (top bar/Rx1Window's own header rows),
    // leaving rxForm constructed but never once referenced again. Removed
    // rather than left as a dead local with no explanation - this widget
    // is hidden entirely now anyway (see Rx1Window::BuildUi's own
    // _receiverPanel->hide() remarks), so it needs no layout at all.

    // Layout order, 2026-08-24 (user: "move the rx1 signal meter above the
    // mode settings and bring the frequency read out above the signal
    // meter") - Frequency, then Signal, then everything else (Mode
    // included) in its previous relative order. Moved verbatim from their
    // original spots further down this function - see this function's own
    // later comments for each widget's real sourcing/history, unchanged.

    // Big click/scroll-tunable VFO display, 2026-08-13 - purely additive
    // alongside the typed-entry field below: kept in sync FROM
    // _frequencyEdit's own textChanged (so every existing retune path -
    // band select, VFO favorites, touch console, typed entry - already
    // keeps it correct with no per-path changes needed), and requests new
    // frequencies back through MainWindow::OnVfoDigitStepRequested, same
    // "display reflects state" pattern as everything else in this panel.
    // Last-used frequency restore, 2026-08-16 (user: "have the radio when
    // the app is closed down and later loaded that it defaults back to the
    // last used frequency") - falls back to the original 14.074MHz default
    // the first time the app ever runs (nothing persisted yet). The actual
    // hardware retune on connect is a separate fix - see
    // MainWindow::ConnectWorker's own remarks (_pendingConnectFrequencyHz) -
    // this only restores what the GUI displays before/while connecting.
    double restoredFreqMhz = QSettings().value("radio/lastFrequencyMhz", 14.074).toDouble();
    // A saved value that is not a real frequency (0 from an empty box, NaN, or out of the radio's 0-60 MHz range) would be tuned to on connect
    // and overflow the Hz conversion; the 14.074 default is used instead.
    if (!(restoredFreqMhz >= 0.01 && restoredFreqMhz <= 60.0)) restoredFreqMhz = 14.074;
    QString restoredFreqText = QString::number(restoredFreqMhz, 'f', 6);

    _mainWindow->_vfoDisplay = new VfoDisplayWidget(this);
    _mainWindow->_vfoDisplay->SetFrequencyHz(restoredFreqMhz * 1'000'000.0);
    _mainWindow->_vfoDisplay->setEnabled(false);
    // Not added as a visible row here, 2026-08-29 (user: "the frequency
    // readout and signal meter for rx1 and rx2 ... moved to the title
    // bar") - constructed with `this` (ReceiverPanel) as a convenient
    // parent for now, but MainWindow::BuildUi reparents it into the top
    // bar right after both ReceiverPanel instances exist (Qt's own
    // QLayout::addWidget/insertWidget reparents automatically). All the
    // wiring below is unaffected by where the widget is actually shown.
    connect(_mainWindow->_vfoDisplay, &VfoDisplayWidget::FrequencyChangeRequested, _mainWindow, &MainWindow::OnVfoDigitStepRequested);

    _mainWindow->_frequencyEdit = new QLineEdit(restoredFreqText, this);
    _mainWindow->_frequencyEdit->setValidator(new QDoubleValidator(0.0, 60.0, 6, _mainWindow->_frequencyEdit));
    _mainWindow->_frequencyEdit->setEnabled(false);
    connect(_mainWindow->_frequencyEdit, &QLineEdit::editingFinished, _mainWindow, &MainWindow::OnFrequencyEditingFinished);
    connect(_mainWindow->_frequencyEdit, &QLineEdit::textChanged, _mainWindow->_vfoDisplay, [this](const QString& text) {
        bool ok = false;
        const double mhz = text.toDouble(&ok);
        if (ok) _mainWindow->_vfoDisplay->SetFrequencyHz(mhz * 1'000'000.0);
    });
    // Not added as a visible row, 2026-08-24 (user: duplicate frequency
    // display now that the VFO display sits right above it - kept the big
    // VFO display, this typed-entry box stays hidden) - _frequencyEdit is
    // still constructed and wired exactly as before (it remains the real
    // data model dozens of other call sites read _frequencyEdit->text()
    // from), it's just not placed in the form layout/shown any more.
    _mainWindow->_frequencyEdit->hide();

    // real reference S-meter scale, 2026-08-13 (see FormatSMeterReading's own
    // remarks) - -133..-13 dBm, S9 fixed at -73dBm, S-unit+over-dB text
    // instead of a raw number. MainWindow* is captured (not `this`) since
    // ReceiverPanel itself is never destroyed before MainWindow.
    _mainWindow->_sMeterBar = new MeterWidget(this);
    _mainWindow->_sMeterBar->SetLabel("Signal");
    _mainWindow->_sMeterBar->SetKind(MeterKind::Signal);
    _mainWindow->_sMeterBar->SetRange(-133.0, -13.0);
    {
        MainWindow* mainWindow = _mainWindow;
        _mainWindow->_sMeterBar->SetValueFormatter([mainWindow](double dbm) {
            const bool aboveS9Frequency = mainWindow->CurrentFrequencyMhz() >= 30.0;
            return FormatSMeterReading(dbm, aboveS9Frequency);
        });
    }
    _mainWindow->_sMeterBar->SetValue(-133.0); // idle default reads S0, not MeterWidget's own generic 0.0 construction default
    // Not added as a visible row here - see _vfoDisplay's own remarks just
    // above, same top-bar relocation applies to the Signal meter too.

    _mainWindow->_rxModeCombo = new QComboBox(this);
    for (auto [name, mode] : {
             std::pair{"LSB", RxMode::Lsb}, std::pair{"USB", RxMode::Usb}, std::pair{"AM", RxMode::Am},
             std::pair{"FM", RxMode::Fm}, std::pair{"CW-L", RxMode::CwL}, std::pair{"CW-U", RxMode::CwU},
             std::pair{"DIGU", RxMode::DigU}, std::pair{"DIGL", RxMode::DigL}, std::pair{"SAM", RxMode::Sam},
             std::pair{"DSB", RxMode::Dsb}}) {
        _mainWindow->_rxModeCombo->addItem(name, static_cast<int>(mode));
    }
    _mainWindow->_rxModeCombo->setCurrentIndex(1); // USB, matches RxChannel's own construction-time default
    _mainWindow->_rxModeCombo->setEnabled(false);
    connect(_mainWindow->_rxModeCombo, &QComboBox::currentIndexChanged, _mainWindow, &MainWindow::OnRxModeChanged);
    // Restore across restart, 2026-09-03 - OnRxModeChanged/OnRxFilterWidthChanged/
    // OnDspSettingsChanged/ApplyVfoSync are all already _rx/_session-null-guarded
    // (confirmed by reading each), so re-firing once here at BuildUi time is
    // harmless, same pattern the other Persist* calls below already rely on.
    PersistComboData(_mainWindow->_rxModeCombo, "rx/mode");
    // Not added as a visible row, 2026-09-17 (user: "remove the duplicate
    // buttons from the rx1 and rx2 panels") - superseded by Rx1Window's own
    // quick mode buttons (headerGroupLayout, right beside the VFO digits),
    // which just drive this same combo's setCurrentIndex - see
    // Rx1Window::BuildUi's own remarks. _rxModeCombo is still constructed
    // and wired exactly as before (still the real data model
    // OnRxModeChanged/PersistComboData/the quick buttons all read from and
    // write to), same "hidden data model" pattern as _frequencyEdit above -
    // explicitly hidden (unlike _vfoDisplay/_sMeterBar just above, which
    // get reparented OUT of ReceiverPanel entirely by MainWindow::BuildUi -
    // this combo stays parented here with no layout membership, so without
    // hide() it would render as an orphaned, unlabeled floating widget).
    _mainWindow->_rxModeCombo->hide();

    // RX filter width - real receive passband width control, 2026-08-15
    // (see MainWindow::_rxFilterWidthSpin's own remarks for the full
    // story/sourcing). Spin box + preset combo, same idiom this file
    // already uses elsewhere (_matchedCwFilterBandwidthSpin), since this
    // codebase doesn't use QSlider for receiver tuning knobs anywhere else.
    // Not added as a visible row here, 2026-09-17 (user: "move filter
    // width tab and tuning step from rx1 to the right hand side of the
    // signal read out") - laid out fresh in Rx1Window's own header row,
    // right after the S-meter, same "hidden data model, real layout lives
    // in the header" pattern as AGC Mode/Auto AGC/Notch-NR above.
    _mainWindow->_rxFilterWidthSpin = new QSpinBox(this);
    _mainWindow->_rxFilterWidthSpin->setRange(100, 20'000);
    _mainWindow->_rxFilterWidthSpin->setSuffix(" Hz");
    _mainWindow->_rxFilterWidthSpin->setValue(kRxFilterWidthDefaultHz);
    _mainWindow->_rxFilterWidthSpin->setEnabled(false);
    connect(_mainWindow->_rxFilterWidthSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnRxFilterWidthChanged);
    PersistSpin(_mainWindow->_rxFilterWidthSpin, "rx/filterWidthHz");
    _mainWindow->_rxFilterWidthPresetCombo = new QComboBox(this);
    _mainWindow->_rxFilterWidthPresetCombo->setAccessibleName("Filter Width");   // picks its tooltip
    for (int hz : kRxFilterWidthPresetsHz) {
        QString label = hz < 1000 ? QString("%1 Hz").arg(hz) : QString("%1 kHz").arg(hz / 1000.0);
        _mainWindow->_rxFilterWidthPresetCombo->addItem(label, hz);
    }
    // The drop-down shows the width in use (blank for one that is not in the list), not just its first line.
    {
        QSpinBox* spin = _mainWindow->_rxFilterWidthSpin;
        QComboBox* presets = _mainWindow->_rxFilterWidthPresetCombo;
        const auto showWidth = [spin, presets] { presets->setCurrentIndex(presets->findData(spin->value())); };
        connect(spin, &QSpinBox::valueChanged, presets, showWidth);
        showWidth();
    }
    _mainWindow->_rxFilterWidthPresetCombo->setEnabled(false);
    _mainWindow->_rxFilterFitButton = new QPushButton("Fit", this);
    _mainWindow->_rxFilterFitButton->setObjectName("rxFilterFit");
    _mainWindow->_rxFilterFitButton->setAccessibleName("Fit Filter");
    _mainWindow->_rxFilterFitButton->setProperty("tooltipKey", "Fit Filter");   // a button's tooltip is found by its text or this key
    _mainWindow->_rxFilterFitButton->setAutoDefault(false);
    _mainWindow->_rxFilterFitButton->setEnabled(false);
    connect(_mainWindow->_rxFilterFitButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow] { mw->StartFilterFit(0); });
    connect(_mainWindow->_rxFilterWidthPresetCombo, &QComboBox::activated, _mainWindow, &MainWindow::OnRxFilterWidthPresetChanged);

    _mainWindow->_bandCombo = new QComboBox(this);
    for (const auto& band : kBands) _mainWindow->_bandCombo->addItem(band.Name);
    // Shortwave broadcast bands follow the ham bands (BandForComboIndex): selected from the "SW" button on the RX1 band row.
    for (int i = static_cast<int>(kBands.size()); BandForComboIndex(i); ++i) _mainWindow->_bandCombo->addItem("SW " + BandForComboIndex(i)->Name);
    // Restore across restart, 2026-09-03 - set BEFORE connecting OnBandSelected
    // (like the plain 20m default below), NOT via the usual post-connect
    // PersistComboText pattern: OnBandSelected unconditionally overwrites
    // _frequencyEdit with the band's own DefaultHz (unlike OnBandSelected2,
    // which is fully _session-guarded), so firing it here would silently
    // clobber the last-frequency restore already applied above. Restoring the
    // combo's index with no signal connected yet avoids that entirely.
    {
        const QString savedBand = QSettings().value("rx/band").toString();
        const int savedIdx = savedBand.isEmpty() ? -1 : _mainWindow->_bandCombo->findText(savedBand);
        _mainWindow->_bandCombo->setCurrentIndex(savedIdx >= 0 ? savedIdx : 5); // 20m - matches _frequencyEdit's own existing 14.074 default
    }
    _mainWindow->_bandCombo->setEnabled(false);
    connect(_mainWindow->_bandCombo, &QComboBox::currentIndexChanged, _mainWindow, &MainWindow::OnBandSelected);
    connect(_mainWindow->_bandCombo, &QComboBox::currentIndexChanged, _mainWindow->_bandCombo,
            [bandCombo = _mainWindow->_bandCombo] { QSettings().setValue("rx/band", bandCombo->currentText()); });
    // Not added as a visible row, 2026-09-17 - superseded by Rx1Window's own
    // quick band buttons, same "hidden data model" reasoning (and explicit
    // hide() need) as _rxModeCombo just above.
    _mainWindow->_bandCombo->hide();

    // Tuning step, 2026-08-15 (user: "add a step option for tuning") -
    // see SpectrumWidget::SetBaseStepHz's own remarks (spectrum_widget.hpp)
    // for what this actually controls (the mouse-wheel step over the
    // spectrum/waterfall, both RX1 and RX2) and why Shift/Ctrl scale
    // relative to it rather than keeping their own separate fixed values.
    _mainWindow->_tuneStepCombo = new QComboBox(this);
    for (double hz : {1.0, 10.0, 100.0, 500.0, 1000.0, 5000.0, 10000.0, 100000.0}) {
        QString label = hz < 1000.0 ? QString("%1 Hz").arg(static_cast<int>(hz))
                                     : QString("%1 kHz").arg(hz / 1000.0);
        _mainWindow->_tuneStepCombo->addItem(label, hz);
    }
    _mainWindow->_tuneStepCombo->setCurrentIndex(4); // 1kHz - matches the previous hardcoded default (index shifted by inserting 500Hz above)
    connect(_mainWindow->_tuneStepCombo, &QComboBox::currentIndexChanged, _mainWindow, &MainWindow::OnTuneStepChanged);
    PersistComboData(_mainWindow->_tuneStepCombo, "rx/tuneStepHz");
    // Real bug fixed 2026-09-07 (user: "fresh run and the step problem is
    // back... 11m cb band auto load with 5 kHz steps" - i.e. seeing the
    // wrong, stale tuning step on a freshly-launched app): PersistComboData
    // just above restores whatever "rx/tuneStepHz" was last saved as,
    // completely independent of the real current band. That was fine when
    // tuning step had no per-band behavior, but since 2026-08-27/09-06
    // every band has its own real DefaultTuneStepHz (11m CB -> 5kHz,
    // everything else -> 1kHz) meant to apply deterministically whenever
    // you're ON that band (OnBandSelected always overwrites on every real
    // band CHANGE, never "only if not already set") - so leaving it
    // un-applied at startup was a real inconsistency: whatever kHz
    // happened to be persisted from a PREVIOUS session silently won on
    // every fresh launch instead.
    //
    // FIRST FIX ATTEMPT used _bandCombo->currentIndex() as the source of
    // "what band are we on" - WRONG, caught via live testing before
    // shipping: _bandCombo's own initial index (set further up) comes
    // from the SEPARATELY-persisted "rx/band" text, which can drift out
    // of sync with the actual restored frequency (e.g. if the user last
    // tuned somewhere new without ever re-touching the Band dropdown).
    // MainWindow's own periodic 100ms display-sync (main_window.cpp, its
    // own "passive display sync" remarks) reconciles _bandCombo to match
    // the REAL frequency moments after startup anyway - but deliberately
    // WITHOUT touching tuning step, specifically to avoid a step reset
    // while just tuning around. Using the stale _bandCombo index here
    // meant the tuning step could end up computed for a DIFFERENT band
    // than the one the display settles on a moment later - e.g. band
    // shows the real "11m CB" once the passive sync catches up, but
    // tuning step stays stuck on whatever the stale band's default was.
    // Fixed by computing the band the SAME way that passive sync does -
    // from restoredFreqMhz (already restored a few lines up in this same
    // function) via OcBandIndexForFreq - guaranteeing this always agrees
    // with whatever the display converges to, not a second, independently
    // stale source of truth.
    {
        const auto restoredFreqHz = static_cast<uint32_t>(std::llround(restoredFreqMhz * 1'000'000.0));
        const int bandIdx = MainWindow::OcBandIndexForFreq(kBands, restoredFreqHz);
        if (bandIdx >= 0 && kBands[static_cast<size_t>(bandIdx)].DefaultTuneStepHz > 0.0) {
            int stepIdx = _mainWindow->_tuneStepCombo->findData(kBands[static_cast<size_t>(bandIdx)].DefaultTuneStepHz);
            if (stepIdx >= 0) _mainWindow->_tuneStepCombo->setCurrentIndex(stepIdx);
        }
    }
    // Not added as a visible row, 2026-09-17 - see Filter Width's own
    // identical remarks just above (moved into Rx1Window's own header row).

    // Split VFO / Quick Split - see MainWindow::_splitCheck's own remarks
    // (main_window.hpp) for the real reference sourcing. Not added as a
    // visible row here, 2026-09-18 (user: "the remaining tabs for split
    // tx (mhz) etc they now need to be placed similar to the rest of the
    // tabs we moved like agc mode etc" -> "can they be moved to the nn-
    // sdr(c++23) window") - moved into the main top bar's own trailing
    // group instead, same "constructed here, added to a layout there"
    // cross-class pattern AGC Mode/Filter Width used for their own moves
    // into Rx1Window's header row. See MainWindow::BuildUi's own remarks
    // for where these actually land now.
    _mainWindow->_splitCheck = new QCheckBox(this);
    _mainWindow->_splitCheck->setEnabled(false);
    connect(_mainWindow->_splitCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnSplitToggled);
    _mainWindow->_txFrequencyEdit = new QLineEdit("14.074", this);
    _mainWindow->_txFrequencyEdit->setAccessibleName("Split TX frequency");   // picks its tooltip
    _mainWindow->_txFrequencyEdit->setValidator(new QDoubleValidator(0.0, 60.0, 6, _mainWindow->_txFrequencyEdit));
    // Real bug found+fixed 2026-09-18 during the top-bar move: this field's
    // old QFormLayout row gave it generous default width; packed into the
    // top bar's dense QHBoxLayout among a dozen other widgets, its default
    // width shrank enough to clip "14.074" down to just ".074" - confirmed
    // via screenshot. Wide enough for "XX.XXXXXX" (up to 60MHz, 6 decimal
    // places, per the validator above) plus padding.
    _mainWindow->_txFrequencyEdit->setMinimumWidth(80);
    _mainWindow->_txFrequencyEdit->setEnabled(false);
    connect(_mainWindow->_txFrequencyEdit, &QLineEdit::editingFinished, _mainWindow, &MainWindow::OnTxFrequencyEditingFinished);
    // Restore across restart, 2026-09-03 - placed here (not right after the
    // toggled connect above) because OnSplitToggled unconditionally touches
    // _txFrequencyEdit, which doesn't exist until the line just above this.
    PersistCheck(_mainWindow->_splitCheck, "rx/split");

    _mainWindow->_quickSplitButton = new QPushButton("Quick Split", this);
    _mainWindow->_quickSplitButton->setEnabled(false);
    connect(_mainWindow->_quickSplitButton, &QPushButton::clicked, _mainWindow, &MainWindow::OnQuickSplitClicked);
    _mainWindow->_quickSplitShiftSpin = new QDoubleSpinBox(this);
    _mainWindow->_quickSplitShiftSpin->setRange(-10000.0, 10000.0);
    _mainWindow->_quickSplitShiftSpin->setSuffix(" kHz shift");
    _mainWindow->_quickSplitShiftSpin->setValue(0.0); // real live reference nudQuickSplitShift - never customized by the user
    PersistDoubleSpin(_mainWindow->_quickSplitShiftSpin, "rx/quickSplitShiftKhz");

    // RIT (Receive Incremental Tuning) - see MainWindow::_ritCheck's own
    // remarks (main_window.hpp) for the full real mechanism/sourcing.
    // Slider range +/-9999Hz, 10Hz step - a wide enough range for any
    // real off-frequency station, snapped to a sensible tuning
    // granularity. Offset label/slider start hidden - only meaningful
    // once RIT is engaged, same "hide what doesn't apply yet" idiom
    // _txFrequencyEdit's own
    // enabled-only-when-Split-checked convention uses nearby.
    // Not added as a visible row, 2026-09-17 (user: "remove the rit and if
    // shift from both rx") - the real widgets/connections/persistence
    // below are unchanged (RIT stays off, same as its existing default,
    // for anyone who never touched it), just no longer shown anywhere.
    auto* ritRow = new QWidget(this);
    auto* ritLayout = new QHBoxLayout(ritRow);
    ritLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_ritCheck = new QCheckBox(this);
    _mainWindow->_ritCheck->setEnabled(false);
    connect(_mainWindow->_ritCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnRitToggled);
    ritLayout->addWidget(_mainWindow->_ritCheck);
    _mainWindow->_ritOffsetSlider = new QSlider(Qt::Horizontal, this);
    _mainWindow->_ritOffsetSlider->setRange(-9999, 9999);
    _mainWindow->_ritOffsetSlider->setSingleStep(10);
    _mainWindow->_ritOffsetSlider->setValue(0);
    _mainWindow->_ritOffsetSlider->setVisible(false);
    connect(_mainWindow->_ritOffsetSlider, &QSlider::valueChanged, _mainWindow, &MainWindow::OnRitOffsetChanged);
    ritLayout->addWidget(_mainWindow->_ritOffsetSlider);
    _mainWindow->_ritOffsetLabel = new QLabel("0 Hz", this);
    _mainWindow->_ritOffsetLabel->setFixedWidth(55);
    _mainWindow->_ritOffsetLabel->setVisible(false);
    ritLayout->addWidget(_mainWindow->_ritOffsetLabel);
    // Restore across restart, 2026-09-03 - RIT-enabled only (not the offset
    // slider): OnRitToggled unconditionally touches _ritOffsetSlider/
    // _ritOffsetLabel, both only built just above, so this must come after
    // them. The offset itself isn't separately persisted - OnRitToggled's
    // own "fresh anchor on every new engage" behavior resets it to 0 every
    // time RIT is enabled (by design, see that method's own remarks), so a
    // saved nonzero offset would just be immediately discarded anyway.
    PersistCheck(_mainWindow->_ritCheck, "rx/rit");

    // IF/Passband Shift - see MainWindow::_ifShiftSlider's own remarks
    // (main_window.hpp) for the full real mechanism/sourcing. Range
    // +/-2000Hz - wide enough to shift a passband meaningfully within a
    // typical band's own real-world crowding - always visible/live,
    // unlike RIT above (no enable state).
    auto* ifShiftRow = new QWidget(this);
    auto* ifShiftLayout = new QHBoxLayout(ifShiftRow);
    ifShiftLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_ifShiftSlider = new QSlider(Qt::Horizontal, this);
    _mainWindow->_ifShiftSlider->setRange(-2000, 2000);
    _mainWindow->_ifShiftSlider->setValue(0);
    _mainWindow->_ifShiftSlider->setEnabled(false);
    connect(_mainWindow->_ifShiftSlider, &QSlider::valueChanged, _mainWindow, &MainWindow::OnIfShiftChanged);
    ifShiftLayout->addWidget(_mainWindow->_ifShiftSlider);
    _mainWindow->_ifShiftLabel = new QLabel("+0 Hz", this);
    _mainWindow->_ifShiftLabel->setFixedWidth(55);
    ifShiftLayout->addWidget(_mainWindow->_ifShiftLabel);
    // Not added as a visible row, 2026-09-17 - see RIT's own identical
    // remarks just above (user: "i dont really think anyone uses those
    // these days").
    // Restore across restart, 2026-09-03 - placed here (not right after the
    // valueChanged connect above) because OnIfShiftChanged unconditionally
    // touches _ifShiftLabel, only built just above.
    PersistSlider(_mainWindow->_ifShiftSlider, "rx/ifShiftHz");

    // MNF (Manual/fixed Notch Filter) - see MainWindow::_notches's own
    // remarks (main_window.hpp) for the full real mechanism/sourcing.
    // Master run + Auto Width, plus the notch list itself. Not added as a
    // visible row here, 2026-09-18 - same "split (tx mhz) etc... moved to
    // the nn-sdr(c++23) window" move as _splitCheck's own remarks just
    // above; MNF/Notch moved together with it in the same pass. See
    // MainWindow::BuildUi's own remarks for where these land now.
    _mainWindow->_mnfEnabledCheck = new QCheckBox("Enable", this);
    _mainWindow->_mnfEnabledCheck->setEnabled(false);
    connect(_mainWindow->_mnfEnabledCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnMnfSettingsChanged);
    PersistCheck(_mainWindow->_mnfEnabledCheck, "rx/mnfEnabled");
    _mainWindow->_mnfAutoIncreaseCheck = new QCheckBox("Auto Width", this);
    _mainWindow->_mnfAutoIncreaseCheck->setEnabled(false);
    connect(_mainWindow->_mnfAutoIncreaseCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnMnfSettingsChanged);
    PersistCheck(_mainWindow->_mnfAutoIncreaseCheck, "rx/mnfAutoIncrease");

    // Notch list - fixed notches applied by MNF above. Add places a new
    // notch at RX1's CURRENT frequency, 200Hz wide (a reasonable general-
    // purpose notch width). Delete removes whichever notch is currently
    // selected in the combo - deliberately no per-item inline delete, a
    // scoped-down v1.
    _mainWindow->_notchCombo = new QComboBox(this);
    _mainWindow->_notchCombo->setEnabled(false);
    _mainWindow->_addNotchButton = new QPushButton("+", this);
    _mainWindow->_addNotchButton->setEnabled(false);
    connect(_mainWindow->_addNotchButton, &QPushButton::clicked, _mainWindow, &MainWindow::OnAddNotchClicked);
    _mainWindow->_deleteNotchButton = new QPushButton(QString::fromUtf8("\xE2\x88\x92"), this); // minus sign
    _mainWindow->_deleteNotchButton->setEnabled(false);
    connect(_mainWindow->_deleteNotchButton, &QPushButton::clicked, _mainWindow, &MainWindow::OnDeleteNotchClicked);
    _mainWindow->LoadNotches();
    _mainWindow->RefreshNotchCombo();

    // RX AGC - real live reference defaults, see MainWindow::_agcModeCombo's
    // own remarks (main_window.hpp) for the full sourcing.
    _mainWindow->_agcModeCombo = new QComboBox(this);
    for (auto [name, mode] : {
             std::pair{"Off", AgcMode::Off}, std::pair{"Long", AgcMode::Long}, std::pair{"Slow", AgcMode::Slow},
             std::pair{"Medium", AgcMode::Medium}, std::pair{"Fast", AgcMode::Fast}}) {
        _mainWindow->_agcModeCombo->addItem(name, static_cast<int>(mode));
    }
    _mainWindow->_agcModeCombo->setCurrentIndex(3); // Medium - real live reference value (comboAGC="Med")
    _mainWindow->_agcModeCombo->setEnabled(false);
    connect(_mainWindow->_agcModeCombo, &QComboBox::currentIndexChanged, _mainWindow, &MainWindow::OnAgcSettingsChanged);
    PersistComboData(_mainWindow->_agcModeCombo, "rx/agcMode");
    // Not added as a visible row, 2026-09-17 (user: "the agc mode / auto
    // agc / step atten and notch / nr tabs can be moved to the same panel
    // as the frequency read out") - moved into Rx1Window's own new row
    // below the header (see Rx1Window::BuildUi's own remarks), same
    // "hidden data model" pattern as _rxModeCombo/_bandCombo above.

    // AGC:/AGC (adv): moved to SettingsWindow's own RX tab, 2026-08-13 -
    // user request, freeing up main-panel space for less-often-touched
    // tuning knobs. Widgets/signal wiring unchanged, only which container
    // builds them - see SettingsWindow::BuildRxTab.

    // Real spectral "Auto AGC" - see MainWindow::_autoAgcCheck's own
    // remarks (main_window.hpp) for the full port rationale. No longer
    // wrapped in its own row widget here, 2026-09-17 (user: "agc mode /
    // auto agc / step atten and notch / nr ... moved to the same panel as
    // the frequency read out") - the three widgets below are still real
    // MainWindow members, just laid out fresh in Rx1Window's own new row
    // (see that class's own BuildUi remarks) instead of a wrapper built
    // here.
    _mainWindow->_autoAgcCheck = new QCheckBox("Enable", this);
    _mainWindow->_autoAgcCheck->setChecked(true);   // on by default (user, 2026-10-12): the proven set-up is Auto AGC on, shift -3 dB, attack 2000 ms
    _mainWindow->_autoAgcCheck->setEnabled(false);
    connect(_mainWindow->_autoAgcCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnAutoAgcSettingsChanged);
    PersistCheck(_mainWindow->_autoAgcCheck, "rx/autoAgcEnabled");
    // Shift/Attack, 2026-08-28 - see _autoAgcShiftSpin's own header remarks
    // (main_window.hpp) for the real reference source confirming both.
    _mainWindow->_autoAgcShiftSpin = new QDoubleSpinBox(this);
    _mainWindow->_autoAgcShiftSpin->setRange(-12.0, 12.0); // matches a known-good reference implementation's own real NFshiftDBM clamp, 2026-09-05
    _mainWindow->_autoAgcShiftSpin->setDecimals(1);
    _mainWindow->_autoAgcShiftSpin->setValue(-3.0);
    _mainWindow->_autoAgcShiftSpin->setSuffix(" dB shift");
    _mainWindow->_autoAgcShiftSpin->setEnabled(false);
    PersistDoubleSpin(_mainWindow->_autoAgcShiftSpin, "rx/autoAgcShiftDb");
    _mainWindow->_autoAgcAttackMsSpin = new QDoubleSpinBox(this);
    _mainWindow->_autoAgcAttackMsSpin->setRange(0.0, 20000.0);
    _mainWindow->_autoAgcAttackMsSpin->setDecimals(0);
    _mainWindow->_autoAgcAttackMsSpin->setValue(2000.0);
    _mainWindow->_autoAgcAttackMsSpin->setSuffix(" ms attack");
    _mainWindow->_autoAgcAttackMsSpin->setEnabled(false);
    PersistDoubleSpin(_mainWindow->_autoAgcAttackMsSpin, "rx/autoAgcAttackMs");

    // Step Atten - construction of its own real widgets (_stepAttenuateEnabledCheck/
    // _stepAttenuateValueSpin) still happens later in MainWindow::BuildUi
    // (unchanged - see those members' own remarks for why), but the row
    // that lays them out now lives in Rx1Window::BuildUi directly, alongside
    // AGC Mode/Auto AGC/Notch-NR above - AddStepAttenRow()'s old deferred-
    // insert-by-row-index mechanism (needed only because ReceiverPanel used
    // to build its own row before those widgets existed) is gone, 2026-09-17.

    // RX Squelch (SSQL) - real WDSP "Syllabic Squelch", see
    // MainWindow::_squelchEnabledCheck's own remarks. Not added as a
    // visible row here, 2026-09-18 (user: "move the squelch tab and am
    // squelch into the top panel beside the nr tabs") - moved into
    // Rx1Window's own controlsRow instead, right after the Notch/NR
    // cluster, same "constructed here, added to a layout there" pattern
    // AGC Mode/Notch-NR used for their own earlier moves. See
    // Rx1Window::BuildUi's own remarks for where this lands now.
    _mainWindow->_squelchEnabledCheck = new QCheckBox("Enable", this);
    _mainWindow->_squelchEnabledCheck->setEnabled(false);
    connect(_mainWindow->_squelchEnabledCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnSquelchSettingsChanged);
    PersistCheck(_mainWindow->_squelchEnabledCheck, "rx/squelchEnabled");
    _mainWindow->_squelchThresholdSpin = new QDoubleSpinBox(this);
    _mainWindow->_squelchThresholdSpin->setAccessibleName("Squelch level");   // picks its tooltip
    _mainWindow->_squelchThresholdSpin->setRange(0.0, 1.0);
    _mainWindow->_squelchThresholdSpin->setSingleStep(0.01);
    _mainWindow->_squelchThresholdSpin->setValue(0.16); // WDSP's own real author-recommended default (WU2O testing)
    _mainWindow->_squelchThresholdSpin->setEnabled(false);
    connect(_mainWindow->_squelchThresholdSpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnSquelchSettingsChanged);
    PersistDoubleSpin(_mainWindow->_squelchThresholdSpin, "rx/squelchThreshold");

    // AM/SAM demod + DC Block moved to SettingsWindow's own RX tab,
    // 2026-08-13 - user request. Widgets/signal wiring unchanged, only
    // which container builds them - see SettingsWindow::BuildRxTab.

    // AM Squelch (AMSQ) - a genuinely different real WDSP squelch mechanism
    // from SSQL above, see MainWindow::_amSquelchEnabledCheck's own
    // remarks. Not added as a visible row here, 2026-09-18 - same move as
    // Squelch just above, into the same controlsRow.
    _mainWindow->_amSquelchEnabledCheck = new QCheckBox("Enable", this);
    _mainWindow->_amSquelchEnabledCheck->setEnabled(false);
    connect(_mainWindow->_amSquelchEnabledCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnAmSamSettingsChanged);
    PersistCheck(_mainWindow->_amSquelchEnabledCheck, "rx/amSquelchEnabled");
    _mainWindow->_amSquelchThresholdSpin = new QDoubleSpinBox(this);
    _mainWindow->_amSquelchThresholdSpin->setAccessibleName("AM Squelch level");   // picks its tooltip
    _mainWindow->_amSquelchThresholdSpin->setRange(-60.0, 20.0);
    _mainWindow->_amSquelchThresholdSpin->setSuffix(" dB");
    _mainWindow->_amSquelchThresholdSpin->setValue(-20.0); // a plausible starting point - no real live default confirmed for this specific field
    _mainWindow->_amSquelchThresholdSpin->setEnabled(false);
    connect(_mainWindow->_amSquelchThresholdSpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnAmSamSettingsChanged);
    PersistDoubleSpin(_mainWindow->_amSquelchThresholdSpin, "rx/amSquelchThresholdDb");
    _mainWindow->_amSquelchMaxTailSpin = new QDoubleSpinBox(this);
    _mainWindow->_amSquelchMaxTailSpin->setRange(0.0, 1.5); // 1.5s is WDSP's own real max_tail ceiling (create_amsq's own construction call)
    _mainWindow->_amSquelchMaxTailSpin->setSuffix(" s tail");
    _mainWindow->_amSquelchMaxTailSpin->setValue(0.1); // real live reference config
    _mainWindow->_amSquelchMaxTailSpin->setEnabled(false);
    connect(_mainWindow->_amSquelchMaxTailSpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnAmSamSettingsChanged);
    PersistDoubleSpin(_mainWindow->_amSquelchMaxTailSpin, "rx/amSquelchMaxTailSec");

    // Notch Filter (ANF) / Noise Reduction (ANR, "NR") / Spectral Noise
    // Reduction (EMNR, "NR2") / Spectral Noise Blanker (SNB) / NB1 / NB2 -
    // real WDSP calls, see MainWindow::_notchFilterCheck's own remarks.
    // No longer wrapped in a multi-row container here, 2026-09-17 (user:
    // "notch / nr ... moved to the same panel as the frequency read out")
    // - these six checkboxes are still real MainWindow members, laid out
    // fresh in a single flat row in Rx1Window::BuildUi instead (that wide
    // header area doesn't need the two/three-row wrapping this panel's own
    // narrow width used to require - see Rx1Window::BuildUi's own remarks).
    _mainWindow->_notchFilterCheck = new QCheckBox("Notch", this);
    _mainWindow->_notchFilterCheck->setEnabled(false);
    connect(_mainWindow->_notchFilterCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnNoiseReductionSettingsChanged);
    PersistCheck(_mainWindow->_notchFilterCheck, "rx/notchEnabled");
    _mainWindow->_noiseReductionCheck = new QCheckBox("NR", this);
    _mainWindow->_noiseReductionCheck->setEnabled(false);
    connect(_mainWindow->_noiseReductionCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnNoiseReductionSettingsChanged);
    PersistCheck(_mainWindow->_noiseReductionCheck, "rx/nrEnabled");
    _mainWindow->_spectralNrCheck = new QCheckBox("NR2", this);
    _mainWindow->_spectralNrCheck->setEnabled(false);
    connect(_mainWindow->_spectralNrCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnNoiseReductionSettingsChanged);
    PersistCheck(_mainWindow->_spectralNrCheck, "rx/nr2Enabled");
    // NNR (WDSP 2.10 neural noise reduction), 2026-09-24 - on/off lives in the NR Group dropdown like its siblings;
    // model/position/tuning are in Settings > Receive > RX. Off by default (heavy on CPU, opt-in).
    _mainWindow->_nnrCheck = new QCheckBox("NNR", this);
    _mainWindow->_nnrCheck->setEnabled(false);
    connect(_mainWindow->_nnrCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnNoiseReductionSettingsChanged);
    PersistCheck(_mainWindow->_nnrCheck, "rx/nnrEnabled");
    _mainWindow->_nr3Check = new QCheckBox("NR3", this);
    _mainWindow->_nr3Check->setEnabled(false);
    connect(_mainWindow->_nr3Check, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow] { mw->OnRxDenoiserChanged(0); });
    PersistCheck(_mainWindow->_nr3Check, "rx/nr3Enabled");
    _mainWindow->_dfnCheck = new QCheckBox("DFN", this);
    _mainWindow->_dfnCheck->setEnabled(false);
    _mainWindow->_nr4Check = new QCheckBox("NR4", this);
    _mainWindow->_nr4Check->setEnabled(false);
    for (QCheckBox* box : {_mainWindow->_dfnCheck, _mainWindow->_nr4Check}) {
        connect(box, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow] { mw->OnRxDenoiserChanged(0); });
    }
    // NR3, DFN and NR4: one at a time.
    for (QCheckBox* box : {_mainWindow->_nr3Check, _mainWindow->_dfnCheck, _mainWindow->_nr4Check}) {
        connect(box, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow, box](bool on) {
            if (!on) return;
            for (QCheckBox* other : {mw->_nr3Check, mw->_dfnCheck, mw->_nr4Check}) {
                if (other != box && other->isChecked()) other->setChecked(false);
            }
        });
    }
    PersistCheck(_mainWindow->_dfnCheck, "rx/dfnEnabled");
    PersistCheck(_mainWindow->_nr4Check, "rx/nr4Enabled");
    _mainWindow->_snbCheck = new QCheckBox("SNB", this);
    _mainWindow->_snbCheck->setChecked(false); // off unless ticked (user, 2026-12-14: "snb should be off as default")
    _mainWindow->_snbCheck->setEnabled(false);
    connect(_mainWindow->_snbCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnNoiseReductionSettingsChanged);
    PersistCheck(_mainWindow->_snbCheck, "rx/snbEnabled");
    // NB1/NB2 (classic time-domain "ANB"/"NOB" blankers), 2026-08-16 - the
    // backend (RxChannel::SetNoiseBlanker1/2Enabled etc, real WDSP
    // nob.c/nobII.c calls) was already fully wired in an earlier session,
    // but no checkbox anywhere in the app ever called it - the feature was
    // permanently stuck disabled with zero way for the user to turn it on.
    // Full parameter set (Threshold/Tau/Hangtime/Advtime/Backtau/NB2 Mode)
    // lives in Settings > Receive > RX (BuildRxTab) - only the two enable checkboxes
    // live here, matching Notch/NR/NR2/SNB's own "toggle here, tune there"
    // split above.
    _mainWindow->_nb1Check = new QCheckBox("NB1", this);
    _mainWindow->_nb1Check->setEnabled(false);
    connect(_mainWindow->_nb1Check, &QCheckBox::toggled, _mainWindow, &MainWindow::OnNoiseBlankerSettingsChanged);
    PersistCheck(_mainWindow->_nb1Check, "rx/nb1Enabled");
    _mainWindow->_nb2Check = new QCheckBox("NB2", this);
    _mainWindow->_nb2Check->setEnabled(false);
    connect(_mainWindow->_nb2Check, &QCheckBox::toggled, _mainWindow, &MainWindow::OnNoiseBlankerSettingsChanged);
    PersistCheck(_mainWindow->_nb2Check, "rx/nb2Enabled");

    // VFO Sync ("VFO B") moved OUT to the main window's top bar, 2026-09-13
    // (user: "vfo sync (rx1 rx2) tab remove from rx1 screen and put it in
    // the nn-sdr (c++23) window") - see MainWindow::BuildUi's own
    // construction site for where it lives now and this comment's own
    // former remarks (git history) for the real Rx1ToRx2/Rx2ToRx1/Nothing
    // mechanism, unchanged.

    // Enable RX2 used to live here (added 2026-08-14, user: "add the
    // option to enable/disable rx2 ... same as in thetis") - moved into
    // MainWindow's own top-bar icon toolbar, 2026-09-11 (user: "can we
    // move the rx2 enable tab to the main burger screen menu"), see
    // MainWindow::BuildUi's own toolbar construction for where it lives
    // now and OnRx2EnabledToggled for the real mechanism (unchanged).
}

void ReceiverPanel::BuildUiRx2() {
    // RX2 - a real second receiver, 2026-08-13 (the project plan).
    // Hand-duplicated widget set, deliberately TRIMMED from RX1's own full
    // surface (no Split/Quick Split, no advanced AGC spinboxes, no Auto
    // AGC/Auto Attenuate/AM Squelch/RX EQ) - see MainWindow::_rxModeCombo2's
    // own header remarks for the full scope-trim rationale. Every widget
    // built here is a MainWindow member (_rxModeCombo2 etc.) wired to
    // MainWindow's own parallel Rx2 slots (OnRxModeChanged2, ...), same
    // "container just organizes widgets, MainWindow alone owns the wiring"
    // discipline as BuildUiRx1 above.
    // Real cleanup, 2026-09-18 (code review) - rxForm removed, same
    // reasoning as BuildUiRx1's own identical removal above: every row
    // moved out over this session's reorg, nothing left to hold, this
    // widget is hidden entirely now anyway.

    // Layout order, 2026-08-24 (user: "i would like the rx2 when it is i
    // use to follow the same layout" - matching RX1's own reorder just
    // above in BuildUiRx1: Frequency, then Signal, then everything else in
    // its previous relative order). Moved verbatim from their original
    // spots further down this function.
    _mainWindow->_vfoDisplay2 = new VfoDisplayWidget(this);
    _mainWindow->_vfoDisplay2->SetFrequencyHz(14'074'000.0);
    _mainWindow->_vfoDisplay2->setEnabled(false);
    // Not added as a visible row here - see RX1's own _vfoDisplay remarks
    // in BuildUiRx1 above, same top-bar relocation.
    connect(_mainWindow->_vfoDisplay2, &VfoDisplayWidget::FrequencyChangeRequested, _mainWindow, &MainWindow::OnVfoDigitStepRequested2);

    _mainWindow->_frequencyEdit2 = new QLineEdit("14.074", this);
    _mainWindow->_frequencyEdit2->setValidator(new QDoubleValidator(0.0, 60.0, 6, _mainWindow->_frequencyEdit2));
    _mainWindow->_frequencyEdit2->setEnabled(false);
    connect(_mainWindow->_frequencyEdit2, &QLineEdit::editingFinished, _mainWindow, &MainWindow::OnFrequencyEditingFinished2);
    connect(_mainWindow->_frequencyEdit2, &QLineEdit::textChanged, _mainWindow->_vfoDisplay2, [this](const QString& text) {
        bool ok = false;
        const double mhz = text.toDouble(&ok);
        if (ok) _mainWindow->_vfoDisplay2->SetFrequencyHz(mhz * 1'000'000.0);
    });
    // Not added as a visible row - same treatment as RX1's own
    // _frequencyEdit just above.
    _mainWindow->_frequencyEdit2->hide();

    _mainWindow->_sMeterBar2 = new MeterWidget(this);
    _mainWindow->_sMeterBar2->SetLabel("Signal");
    _mainWindow->_sMeterBar2->SetKind(MeterKind::Signal);
    _mainWindow->_sMeterBar2->SetRange(-133.0, -13.0);
    {
        MainWindow* mainWindow = _mainWindow;
        _mainWindow->_sMeterBar2->SetValueFormatter([mainWindow](double dbm) {
            // RX2 has no CurrentFrequencyMhz2() touch-console-style accessor -
            // this formatter only needs the S9-frequency threshold, so it reads
            // _frequencyEdit2 directly rather than adding one just for this.
            bool ok = false;
            double mhz = mainWindow->_frequencyEdit2 ? mainWindow->_frequencyEdit2->text().toDouble(&ok) : 0.0;
            const bool aboveS9Frequency = ok && mhz >= 30.0;
            return FormatSMeterReading(dbm, aboveS9Frequency);
        });
    }
    _mainWindow->_sMeterBar2->SetValue(-133.0);
    // Not added as a visible row here - see RX1's own remarks above, same
    // top-bar relocation applies to RX2's Signal meter too.

    _mainWindow->_rxModeCombo2 = new QComboBox(this);
    for (auto [name, mode] : {
             std::pair{"LSB", RxMode::Lsb}, std::pair{"USB", RxMode::Usb}, std::pair{"AM", RxMode::Am},
             std::pair{"FM", RxMode::Fm}, std::pair{"CW-L", RxMode::CwL}, std::pair{"CW-U", RxMode::CwU},
             std::pair{"DIGU", RxMode::DigU}, std::pair{"DIGL", RxMode::DigL}, std::pair{"SAM", RxMode::Sam},
             std::pair{"DSB", RxMode::Dsb}}) {
        _mainWindow->_rxModeCombo2->addItem(name, static_cast<int>(mode));
    }
    _mainWindow->_rxModeCombo2->setCurrentIndex(1); // USB, matches RX1's own construction-time default
    _mainWindow->_rxModeCombo2->setEnabled(false);
    connect(_mainWindow->_rxModeCombo2, &QComboBox::currentIndexChanged, _mainWindow, &MainWindow::OnRxModeChanged2);
    // Restore across restart, 2026-09-03 - OnRxModeChanged2 is fully _rx2-
    // null-guarded, safe to re-fire once here (unlike RX1's _bandCombo below).
    PersistComboData(_mainWindow->_rxModeCombo2, "rx/mode2");
    // Not added as a visible row, 2026-09-17 - superseded by Rx2Window's own
    // quick mode buttons, same reasoning (and explicit hide() need) as
    // RX1's own _rxModeCombo above.
    _mainWindow->_rxModeCombo2->hide();

    // RX2 Filter Width, 2026-09-09 (user: "rx2 needs its on volume
    // control, agc tunning steps filter widths etc like rx1") - real
    // independent bandwidth control, same widget pair/behavior as RX1's
    // own _rxFilterWidthSpin/_rxFilterWidthPresetCombo (this class's own
    // header remarks on that pair, and _rxFilterWidthSpin's own remarks
    // in main_window.hpp, are now superseded - RX2 DOES get this control
    // as of today). Also fixes RX2 no longer being stuck on the fixed
    // kRxFilterWidthDefaultHz literal from the 2026-09-09 passband bug
    // fix - see OnRxModeChanged2's own remarks.
    // Not added as a visible row here, 2026-09-17 - RX2 mirror of RX1's
    // own identical move (see BuildUiRx1's own remarks) into Rx2Window's
    // own header row, right after its S-meter.
    _mainWindow->_rxFilterWidthSpin2 = new QSpinBox(this);
    _mainWindow->_rxFilterWidthSpin2->setRange(100, 20'000);
    _mainWindow->_rxFilterWidthSpin2->setSuffix(" Hz");
    _mainWindow->_rxFilterWidthSpin2->setValue(kRxFilterWidthDefaultHz);
    _mainWindow->_rxFilterWidthSpin2->setEnabled(false);
    connect(_mainWindow->_rxFilterWidthSpin2, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnRxFilterWidthChanged2);
    PersistSpin(_mainWindow->_rxFilterWidthSpin2, "rx2/filterWidthHz");
    _mainWindow->_rxFilterWidthPresetCombo2 = new QComboBox(this);
    _mainWindow->_rxFilterWidthPresetCombo2->setAccessibleName("Filter Width");   // picks its tooltip
    for (int hz : kRxFilterWidthPresetsHz) {
        QString label = hz < 1000 ? QString("%1 Hz").arg(hz) : QString("%1 kHz").arg(hz / 1000.0);
        _mainWindow->_rxFilterWidthPresetCombo2->addItem(label, hz);
    }
    // The drop-down shows the width in use (blank for one that is not in the list), not just its first line.
    {
        QSpinBox* spin = _mainWindow->_rxFilterWidthSpin2;
        QComboBox* presets = _mainWindow->_rxFilterWidthPresetCombo2;
        const auto showWidth = [spin, presets] { presets->setCurrentIndex(presets->findData(spin->value())); };
        connect(spin, &QSpinBox::valueChanged, presets, showWidth);
        showWidth();
    }
    _mainWindow->_rxFilterWidthPresetCombo2->setEnabled(false);
    _mainWindow->_rxFilterFitButton2 = new QPushButton("Fit", this);
    _mainWindow->_rxFilterFitButton2->setObjectName("rxFilterFit2");
    _mainWindow->_rxFilterFitButton2->setAccessibleName("Fit Filter");
    _mainWindow->_rxFilterFitButton2->setProperty("tooltipKey", "Fit Filter");
    _mainWindow->_rxFilterFitButton2->setAutoDefault(false);
    _mainWindow->_rxFilterFitButton2->setEnabled(false);
    connect(_mainWindow->_rxFilterFitButton2, &QPushButton::clicked, _mainWindow, [mw = _mainWindow] { mw->StartFilterFit(1); });
    connect(_mainWindow->_rxFilterWidthPresetCombo2, &QComboBox::activated, _mainWindow, &MainWindow::OnRxFilterWidthPresetChanged2);

    _mainWindow->_bandCombo2 = new QComboBox(this);
    for (const auto& band : kBands) _mainWindow->_bandCombo2->addItem(band.Name);
    for (int i = static_cast<int>(kBands.size()); BandForComboIndex(i); ++i) _mainWindow->_bandCombo2->addItem("SW " + BandForComboIndex(i)->Name);
    _mainWindow->_bandCombo2->setCurrentIndex(5); // 20m - matches RX1's own default
    _mainWindow->_bandCombo2->setEnabled(false);
    connect(_mainWindow->_bandCombo2, &QComboBox::currentIndexChanged, _mainWindow, &MainWindow::OnBandSelected2);
    // Restore across restart, 2026-09-03 - safe to use the standard post-connect
    // pattern here (unlike RX1's _bandCombo above): OnBandSelected2 is fully
    // _session-guarded at its own top, so re-firing during BuildUi no-ops.
    PersistComboText(_mainWindow->_bandCombo2, "rx/band2");
    // Not added as a visible row, 2026-09-17 - superseded by Rx2Window's own
    // quick band buttons, same reasoning (and explicit hide() need) as
    // RX1's own _bandCombo above.
    _mainWindow->_bandCombo2->hide();

    // RX2 Tuning Step, 2026-09-09 - real independent instance, see
    // OnTuneStepChanged2's own remarks for the full mechanism/why RX1's
    // own _tuneStepCombo no longer drives RX2 as of today. Deliberately
    // simpler than RX1's own construction: no per-band auto-default
    // restore logic (that's a real, separate refinement RX1's own combo
    // picked up later, 2026-09-06/07 - out of scope for this pass, RX2
    // just restores whatever was last explicitly selected, same as every
    // other RX2 combo in this file).
    _mainWindow->_tuneStepCombo2 = new QComboBox(this);
    for (double hz : {1.0, 10.0, 100.0, 500.0, 1000.0, 5000.0, 10000.0, 100000.0}) {
        QString label = hz < 1000.0 ? QString("%1 Hz").arg(static_cast<int>(hz))
                                     : QString("%1 kHz").arg(hz / 1000.0);
        _mainWindow->_tuneStepCombo2->addItem(label, hz);
    }
    _mainWindow->_tuneStepCombo2->setCurrentIndex(4); // 1kHz - matches RX1's own pre-per-band-refinement default
    connect(_mainWindow->_tuneStepCombo2, &QComboBox::currentIndexChanged, _mainWindow, &MainWindow::OnTuneStepChanged2);
    PersistComboData(_mainWindow->_tuneStepCombo2, "rx2/tuneStepHz");
    // Not added as a visible row, 2026-09-17 - see RX1's own identical
    // remarks above (moved into Rx2Window's own header row).

    // RX2 RIT - see MainWindow::_ritCheck2's own remarks (main_window.hpp)
    // for the full real mechanism (simpler than RX1's own - no TX/Split
    // concept to anchor against).
    auto* ritRow2 = new QWidget(this);
    auto* ritLayout2 = new QHBoxLayout(ritRow2);
    ritLayout2->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_ritCheck2 = new QCheckBox(this);
    _mainWindow->_ritCheck2->setEnabled(false);
    connect(_mainWindow->_ritCheck2, &QCheckBox::toggled, _mainWindow, &MainWindow::OnRitToggled2);
    ritLayout2->addWidget(_mainWindow->_ritCheck2);
    _mainWindow->_ritOffsetSlider2 = new QSlider(Qt::Horizontal, this);
    _mainWindow->_ritOffsetSlider2->setRange(-9999, 9999);
    _mainWindow->_ritOffsetSlider2->setSingleStep(10);
    _mainWindow->_ritOffsetSlider2->setValue(0);
    _mainWindow->_ritOffsetSlider2->setVisible(false);
    connect(_mainWindow->_ritOffsetSlider2, &QSlider::valueChanged, _mainWindow, &MainWindow::OnRitOffsetChanged2);
    ritLayout2->addWidget(_mainWindow->_ritOffsetSlider2);
    _mainWindow->_ritOffsetLabel2 = new QLabel("0 Hz", this);
    _mainWindow->_ritOffsetLabel2->setFixedWidth(55);
    _mainWindow->_ritOffsetLabel2->setVisible(false);
    ritLayout2->addWidget(_mainWindow->_ritOffsetLabel2);
    // Not added as a visible row, 2026-09-17 - see RX1's own identical
    // remarks above (user: "remove the rit and if shift from both rx" /
    // "i dont really think anyone uses those these days").
    PersistCheck(_mainWindow->_ritCheck2, "rx2/rit");

    // RX2 IF/Passband Shift - see MainWindow::_ifShiftSlider2's own
    // remarks.
    auto* ifShiftRow2 = new QWidget(this);
    auto* ifShiftLayout2 = new QHBoxLayout(ifShiftRow2);
    ifShiftLayout2->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_ifShiftSlider2 = new QSlider(Qt::Horizontal, this);
    _mainWindow->_ifShiftSlider2->setRange(-2000, 2000);
    _mainWindow->_ifShiftSlider2->setValue(0);
    _mainWindow->_ifShiftSlider2->setEnabled(false);
    connect(_mainWindow->_ifShiftSlider2, &QSlider::valueChanged, _mainWindow, &MainWindow::OnIfShiftChanged2);
    ifShiftLayout2->addWidget(_mainWindow->_ifShiftSlider2);
    _mainWindow->_ifShiftLabel2 = new QLabel("+0 Hz", this);
    _mainWindow->_ifShiftLabel2->setFixedWidth(55);
    ifShiftLayout2->addWidget(_mainWindow->_ifShiftLabel2);
    // Not added as a visible row, 2026-09-17 - see RIT's own identical
    // remarks just above.
    PersistSlider(_mainWindow->_ifShiftSlider2, "rx2/ifShiftHz");

    // RX2 MNF (Manual/fixed Notch Filter) - see MainWindow::_notches2's
    // own remarks. Not added as a visible row here, 2026-09-18 (user:
    // "if there is any of these controls still in rx2 can they be
    // mirrored for rx2" - after RX1's own identical MNF/Notch/Squelch/AM
    // Squelch move) - moved into Rx2Window's own controlsRow2 instead,
    // same cross-class pattern as every other RX1/RX2 header move this
    // session. See Rx2Window::BuildUi's own remarks for where this lands.
    _mainWindow->_mnfEnabledCheck2 = new QCheckBox("Enable", this);
    _mainWindow->_mnfEnabledCheck2->setEnabled(false);
    connect(_mainWindow->_mnfEnabledCheck2, &QCheckBox::toggled, _mainWindow, &MainWindow::OnMnfSettingsChanged2);
    PersistCheck(_mainWindow->_mnfEnabledCheck2, "rx2/mnfEnabled");
    _mainWindow->_mnfAutoIncreaseCheck2 = new QCheckBox("Auto Width", this);
    _mainWindow->_mnfAutoIncreaseCheck2->setEnabled(false);
    connect(_mainWindow->_mnfAutoIncreaseCheck2, &QCheckBox::toggled, _mainWindow, &MainWindow::OnMnfSettingsChanged2);
    PersistCheck(_mainWindow->_mnfAutoIncreaseCheck2, "rx2/mnfAutoIncrease");

    // RX2 dedicated Notch list - Add places a new notch at RX2's CURRENT
    // frequency, same 200Hz-wide convention as RX1's own. Not added as a
    // visible row here, 2026-09-18 - same move as MNF just above.
    _mainWindow->_notchCombo2 = new QComboBox(this);
    _mainWindow->_notchCombo2->setEnabled(false);
    _mainWindow->_addNotchButton2 = new QPushButton("+", this);
    _mainWindow->_addNotchButton2->setEnabled(false);
    connect(_mainWindow->_addNotchButton2, &QPushButton::clicked, _mainWindow, &MainWindow::OnAddNotchClicked2);
    _mainWindow->_deleteNotchButton2 = new QPushButton(QString::fromUtf8("\xE2\x88\x92"), this); // minus sign
    _mainWindow->_deleteNotchButton2->setEnabled(false);
    connect(_mainWindow->_deleteNotchButton2, &QPushButton::clicked, _mainWindow, &MainWindow::OnDeleteNotchClicked2);
    _mainWindow->LoadNotches2();
    _mainWindow->RefreshNotchCombo2();

    // RX2 AGC - Mode only (see this class's own header remarks for why the
    // advanced slope/hang/decay/max-gain/fixed-gain spinboxes are RX1-only
    // in this pass) - ConnectWorker pushes the same real live reference
    // defaults RX1 uses at connect (AGC Max Gain differs: RX2's real live
    // value is 66dB vs RX1's 67dB, see RxChannel::SetAgcMaxGain's own
    // remarks - both pushed as literal ConnectWorker defaults either way).
    _mainWindow->_agcModeCombo2 = new QComboBox(this);
    for (auto [name, mode] : {
             std::pair{"Off", AgcMode::Off}, std::pair{"Long", AgcMode::Long}, std::pair{"Slow", AgcMode::Slow},
             std::pair{"Medium", AgcMode::Medium}, std::pair{"Fast", AgcMode::Fast}}) {
        _mainWindow->_agcModeCombo2->addItem(name, static_cast<int>(mode));
    }
    _mainWindow->_agcModeCombo2->setCurrentIndex(3); // Medium - matches RX1's own default
    _mainWindow->_agcModeCombo2->setEnabled(false);
    connect(_mainWindow->_agcModeCombo2, &QComboBox::currentIndexChanged, _mainWindow, &MainWindow::OnAgcSettingsChanged2);
    PersistComboData(_mainWindow->_agcModeCombo2, "rx2/agcMode");
    // Not added as a visible row, 2026-09-17 (user: "agc mode / auto agc /
    // step atten and notch / nr ... moved to the same panel as the
    // frequency read out") - moved into Rx2Window's own new row below the
    // header, same as RX1's own (see Rx1Window::BuildUi's own remarks).

    // Auto AGC, 2026-08-28 - RX2 mirror of RX1's own real spectral Auto
    // AGC (see MainWindow::_autoAgcCheck's own remarks, main_window.hpp).
    // No longer wrapped in its own row widget here, 2026-09-17 - see RX1's
    // own identical remarks just above (BuildUiRx1).
    _mainWindow->_autoAgcCheck2 = new QCheckBox("Enable", this);
    _mainWindow->_autoAgcCheck2->setChecked(true);
    _mainWindow->_autoAgcCheck2->setEnabled(false);
    connect(_mainWindow->_autoAgcCheck2, &QCheckBox::toggled, _mainWindow, &MainWindow::OnAutoAgcSettingsChanged2);
    PersistCheck(_mainWindow->_autoAgcCheck2, "rx2/autoAgcEnabled");
    _mainWindow->_autoAgcShiftSpin2 = new QDoubleSpinBox(this);
    _mainWindow->_autoAgcShiftSpin2->setRange(-12.0, 12.0); // matches a known-good reference implementation's own real NFshiftDBM clamp, 2026-09-05
    _mainWindow->_autoAgcShiftSpin2->setDecimals(1);
    _mainWindow->_autoAgcShiftSpin2->setValue(-3.0);
    _mainWindow->_autoAgcShiftSpin2->setSuffix(" dB shift");
    _mainWindow->_autoAgcShiftSpin2->setEnabled(false);
    PersistDoubleSpin(_mainWindow->_autoAgcShiftSpin2, "rx2/autoAgcShiftDb");
    _mainWindow->_autoAgcAttackMsSpin2 = new QDoubleSpinBox(this);
    _mainWindow->_autoAgcAttackMsSpin2->setRange(0.0, 20000.0);
    _mainWindow->_autoAgcAttackMsSpin2->setDecimals(0);
    _mainWindow->_autoAgcAttackMsSpin2->setValue(2000.0);
    _mainWindow->_autoAgcAttackMsSpin2->setSuffix(" ms attack");
    _mainWindow->_autoAgcAttackMsSpin2->setEnabled(false);
    PersistDoubleSpin(_mainWindow->_autoAgcAttackMsSpin2, "rx2/autoAgcAttackMs");

    // RX2 Squelch (SSQL) - not added as a visible row here, 2026-09-18 -
    // same move as MNF/Notch above, into the same controlsRow2.
    _mainWindow->_squelchEnabledCheck2 = new QCheckBox("Enable", this);
    _mainWindow->_squelchEnabledCheck2->setEnabled(false);
    connect(_mainWindow->_squelchEnabledCheck2, &QCheckBox::toggled, _mainWindow, &MainWindow::OnSquelchSettingsChanged2);
    PersistCheck(_mainWindow->_squelchEnabledCheck2, "rx2/squelchEnabled");
    _mainWindow->_squelchThresholdSpin2 = new QDoubleSpinBox(this);
    _mainWindow->_squelchThresholdSpin2->setAccessibleName("Squelch level");   // picks its tooltip
    _mainWindow->_squelchThresholdSpin2->setRange(0.0, 1.0);
    _mainWindow->_squelchThresholdSpin2->setSingleStep(0.01);
    _mainWindow->_squelchThresholdSpin2->setValue(0.16); // WDSP's own real author-recommended default, matches RX1
    _mainWindow->_squelchThresholdSpin2->setEnabled(false);
    connect(_mainWindow->_squelchThresholdSpin2, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnSquelchSettingsChanged2);
    PersistDoubleSpin(_mainWindow->_squelchThresholdSpin2, "rx2/squelchThreshold");

    // RX2 AM Squelch (AMSQ) - see MainWindow::_amSquelchEnabledCheck2's
    // own remarks. Not added as a visible row here, 2026-09-18 - same
    // move as Squelch just above.
    _mainWindow->_amSquelchEnabledCheck2 = new QCheckBox("Enable", this);
    _mainWindow->_amSquelchEnabledCheck2->setEnabled(false);
    connect(_mainWindow->_amSquelchEnabledCheck2, &QCheckBox::toggled, _mainWindow, &MainWindow::OnAmSamSettingsChanged2);
    PersistCheck(_mainWindow->_amSquelchEnabledCheck2, "rx2/amSquelchEnabled");
    _mainWindow->_amSquelchThresholdSpin2 = new QDoubleSpinBox(this);
    _mainWindow->_amSquelchThresholdSpin2->setAccessibleName("AM Squelch level");   // picks its tooltip
    _mainWindow->_amSquelchThresholdSpin2->setRange(-60.0, 20.0);
    _mainWindow->_amSquelchThresholdSpin2->setSuffix(" dB");
    _mainWindow->_amSquelchThresholdSpin2->setValue(-20.0); // matches RX1's own default
    _mainWindow->_amSquelchThresholdSpin2->setEnabled(false);
    connect(_mainWindow->_amSquelchThresholdSpin2, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnAmSamSettingsChanged2);
    PersistDoubleSpin(_mainWindow->_amSquelchThresholdSpin2, "rx2/amSquelchThresholdDb");
    _mainWindow->_amSquelchMaxTailSpin2 = new QDoubleSpinBox(this);
    _mainWindow->_amSquelchMaxTailSpin2->setRange(0.0, 1.5); // 1.5s is WDSP's own real max_tail ceiling, matches RX1
    _mainWindow->_amSquelchMaxTailSpin2->setSuffix(" s tail");
    _mainWindow->_amSquelchMaxTailSpin2->setValue(0.1); // matches RX1's own default
    _mainWindow->_amSquelchMaxTailSpin2->setEnabled(false);
    connect(_mainWindow->_amSquelchMaxTailSpin2, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnAmSamSettingsChanged2);
    PersistDoubleSpin(_mainWindow->_amSquelchMaxTailSpin2, "rx2/amSquelchMaxTailSec");

    // AM/SAM (RX2) moved to SettingsWindow's own RX tab, 2026-08-13 - same
    // treatment as RX1's, user request for consistency. Widgets/signal
    // wiring unchanged, only which container builds them - see
    // SettingsWindow::BuildRxTab.

    // No longer wrapped in a multi-row container here, 2026-09-17 - see
    // RX1's own identical remarks above (BuildUiRx1). RX2 has no NB1/NB2
    // checkboxes (never added - see main_window.hpp's own remarks), so
    // only these four.
    _mainWindow->_notchFilterCheck2 = new QCheckBox("Notch", this);
    _mainWindow->_notchFilterCheck2->setEnabled(false);
    connect(_mainWindow->_notchFilterCheck2, &QCheckBox::toggled, _mainWindow, &MainWindow::OnNoiseReductionSettingsChanged2);
    PersistCheck(_mainWindow->_notchFilterCheck2, "rx2/notchEnabled");
    _mainWindow->_noiseReductionCheck2 = new QCheckBox("NR", this);
    _mainWindow->_noiseReductionCheck2->setEnabled(false);
    connect(_mainWindow->_noiseReductionCheck2, &QCheckBox::toggled, _mainWindow, &MainWindow::OnNoiseReductionSettingsChanged2);
    PersistCheck(_mainWindow->_noiseReductionCheck2, "rx2/nrEnabled");
    _mainWindow->_spectralNrCheck2 = new QCheckBox("NR2", this);
    _mainWindow->_spectralNrCheck2->setEnabled(false);
    connect(_mainWindow->_spectralNrCheck2, &QCheckBox::toggled, _mainWindow, &MainWindow::OnNoiseReductionSettingsChanged2);
    PersistCheck(_mainWindow->_spectralNrCheck2, "rx2/nr2Enabled");
    _mainWindow->_nnrCheck2 = new QCheckBox("NNR", this);
    _mainWindow->_nnrCheck2->setEnabled(false);
    connect(_mainWindow->_nnrCheck2, &QCheckBox::toggled, _mainWindow, &MainWindow::OnNoiseReductionSettingsChanged2);
    PersistCheck(_mainWindow->_nnrCheck2, "rx2/nnrEnabled");
    _mainWindow->_nr3Check2 = new QCheckBox("NR3", this);
    _mainWindow->_nr3Check2->setEnabled(false);
    connect(_mainWindow->_nr3Check2, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow] { mw->OnRxDenoiserChanged(1); });
    PersistCheck(_mainWindow->_nr3Check2, "rx2/nr3Enabled");
    _mainWindow->_dfnCheck2 = new QCheckBox("DFN", this);
    _mainWindow->_dfnCheck2->setEnabled(false);
    _mainWindow->_nr4Check2 = new QCheckBox("NR4", this);
    _mainWindow->_nr4Check2->setEnabled(false);
    for (QCheckBox* box : {_mainWindow->_dfnCheck2, _mainWindow->_nr4Check2}) {
        connect(box, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow] { mw->OnRxDenoiserChanged(1); });
    }
    // NR3, DFN and NR4: one at a time.
    for (QCheckBox* box : {_mainWindow->_nr3Check2, _mainWindow->_dfnCheck2, _mainWindow->_nr4Check2}) {
        connect(box, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow, box](bool on) {
            if (!on) return;
            for (QCheckBox* other : {mw->_nr3Check2, mw->_dfnCheck2, mw->_nr4Check2}) {
                if (other != box && other->isChecked()) other->setChecked(false);
            }
        });
    }
    PersistCheck(_mainWindow->_dfnCheck2, "rx2/dfnEnabled");
    PersistCheck(_mainWindow->_nr4Check2, "rx2/nr4Enabled");
    _mainWindow->_snbCheck2 = new QCheckBox("SNB", this);
    _mainWindow->_snbCheck2->setChecked(false); // as RX1
    _mainWindow->_snbCheck2->setEnabled(false);
    connect(_mainWindow->_snbCheck2, &QCheckBox::toggled, _mainWindow, &MainWindow::OnNoiseReductionSettingsChanged2);
    PersistCheck(_mainWindow->_snbCheck2, "rx2/snbEnabled");

    // RX2 volume, 2026-08-16 (user: "add volume control for rx2") - RX1's
    // own AF slider lives in the bottom transport bar since RX1 is the
    // "always there" receiver; RX2 is a whole separate optional panel, so
    // its volume control lives here instead. Same 0-100/default-30
    // convention as RX1's own _volumeSlider (matches _player2's own
    // ConnectWorker construction-time SetVolume(0.3f) default).
    // Persisted (2026-08-16, user: "yes" to matching every other Settings
    // control's own save/reload convention) - see MainWindow::
    // _volumeSlider's own PersistSlider remarks (main_window.cpp) for the
    // full reasoning, identical here.
    // Not added as a visible row here, 2026-09-17 (user: "move the af
    // volume for rx2 and place it on the far right side of the snb
    // section") - laid out fresh in Rx2Window's own controlsRow2, right
    // after the Notch/NR checkboxes (see Rx2Window::BuildUi's own
    // remarks), same "hidden data model, real layout lives in the header"
    // pattern as AGC Mode/Filter Width/etc above.
    _mainWindow->_rx2VolumeSlider = new QSlider(Qt::Horizontal, this);
    _mainWindow->_rx2VolumeSlider->setRange(0, 100);
    _mainWindow->_rx2VolumeSlider->setValue(30);
    _mainWindow->_rx2VolumeSlider->setEnabled(false);
    connect(_mainWindow->_rx2VolumeSlider, &QSlider::valueChanged, _mainWindow, &MainWindow::OnRx2VolumeChanged);
    PersistSlider(_mainWindow->_rx2VolumeSlider, "rx2/volume");
}

} // namespace hl2::gui
