#include "amplifier_window.hpp"
#include "window_options_menu.hpp"
#include "hud_options_menu.hpp"
#include <QMenu>

#include <array>

#include <QCheckBox>
#include <QCloseEvent>
#include <QFont>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include "auto_height_window.hpp"
#include "hl2/hardware/juma_controller.hpp"
#include "meter_widget.hpp"
#include "amp_board.hpp"
#include "main_window.hpp"
#include "theme.hpp"

namespace hl2::gui {

AmplifierWindow::AmplifierWindow(MainWindow* mainWindow, QWidget* parent)
    : QMainWindow(parent), _mainWindow(mainWindow) {
    EnableWindowOptionsMenu(this, {false, {}, {}, true, {}, {},
        [this](QMenu& menu) { AddAmpLookMenu(menu, [this] { ApplyLook(); }); }});   // right-click: close (its controls are only worked in the window)
    OfferHudInOptionsMenu(this, "amplifier");
    BuildUi();

    // Auto-height, 2026-09-06 - see auto_height_window.hpp's own remarks.
    EnableAutoHeight(this, "amplifierWindow");

    // Same immediate-refresh reasoning as AntennaSwitchWindow's own
    // constructor - see that class's own remarks.
    if (auto* amp = _mainWindow->Amplifier()) {
        _mainWindow->OnAmplifierConnectionChanged(amp->IsConnected());
        _mainWindow->OnAmplifierStatusUpdated();
    }
}

void AmplifierWindow::ApplyLook() {
    const bool classic = SavedAmpLook() == AmpLook::Classic;
    _classic->setVisible(classic);
    _board->setVisible(!classic);
    // The wide layouts need a wide window.
    const int wanted = !classic && AmpBoard::DesignSize(SavedAmpLook()).width() > 400 ? 640 : 420;
    resize(std::max(wanted == 640 ? 640 : 340, wanted == 640 ? width() : std::min(width(), 520)), height());
    if (!classic) _board->FitHeight();
    _board->update();
    QTimer::singleShot(0, this, [this] {
        centralWidget()->layout()->activate();
        resize(width(), sizeHint().height());
    });
}

void AmplifierWindow::closeEvent(QCloseEvent* event) {
    SaveAutoHeightGeometry(this, "amplifierWindow");
    event->ignore();
    hide();
}

void AmplifierWindow::BuildUi() {
    setWindowTitle("Transmission One SDR Amplifier");
    MarkAsPanel(this);   // floating panels follow RX1's accent colour (see theme.hpp)
    setStyleSheet(PanelStyleSheet());
    resize(420, 520);

    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);

    // Status + live-frequency, grouped in one row, 2026-09-12 (user: "move
    // the frequency readout for the amplifier so it sits in the same area
    // as the connected status") - was its own separate line under the
    // band row (see _amplifierFrequencyLabel's own header remarks,
    // main_window.hpp, for the original request this label answers).
    auto* statusRow = new QWidget(central);
    auto* statusLayout = new QHBoxLayout(statusRow);
    statusLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_amplifierStatusLabel = new QLabel("Not connected", central);
    statusLayout->addWidget(_mainWindow->_amplifierStatusLabel);
    statusLayout->addStretch();
    // Centred, 2026-09-12 (user request) - stretches on both sides keep it
    // centred in the row regardless of how wide _amplifierStatusLabel's
    // own text is. Same font as RX1's own big VFO digit readout (user
    // request - see VfoDisplayWidget::paintEvent's own real font,
    // vfo_display.cpp) rather than the plain default label font.
    _mainWindow->_amplifierFrequencyLabel = new QLabel(central);
    _mainWindow->_amplifierFrequencyLabel->setFont(QFont("Consolas", 20, QFont::DemiBold));
    _mainWindow->_amplifierFrequencyLabel->setAlignment(Qt::AlignCenter);
    // Same shared orange accent every other section/status label in the
    // app uses (theme.hpp's own QLabel#sectionLabel rule, kFluentStyleSheet)
    // - user request ("keep all colours fluent with each other") - not a
    // one-off hardcoded color, the same mechanism rx1_window.cpp/
    // rx2_window.cpp/stats_window.cpp/etc already use for their own
    // section headers, matching MeterWidget's own label-text color
    // (meter_widget.cpp's own paintEvent, e.g. TX Meters' "Fwd Power").
    _mainWindow->_amplifierFrequencyLabel->setObjectName("sectionLabel");
    statusLayout->addWidget(_mainWindow->_amplifierFrequencyLabel);
    statusLayout->addStretch();
    layout->addWidget(statusRow);

    _mainWindow->_amplifierOperateButton = new QPushButton("SET OPERATE", central);
    _mainWindow->_amplifierOperateButton->setProperty("accent", "amber");
    _mainWindow->_amplifierOperateButton->setEnabled(false);
    connect(_mainWindow->_amplifierOperateButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow] {
        if (mw->Amplifier()) mw->ShowAmplifierResult(mw->Amplifier()->SetOperate(!mw->Amplifier()->Current().Operate));
    });
    layout->addWidget(_mainWindow->_amplifierOperateButton);

    auto* bandRow = new QWidget(central);
    auto* bandLayout = new QHBoxLayout(bandRow);
    bandLayout->setContentsMargins(0, 0, 0, 0);
    // 160m..10m only (bands 1-9) - matches the amplifier's
    // real scope, no button for band 10/11m even though the protocol
    // supports it.
    constexpr std::array<const char*, 9> kAmpBandLabels = {"160m", "80m", "40m", "30m", "20m", "17m", "15m", "12m", "10m"};
    for (size_t i = 0; i < kAmpBandLabels.size(); i++) {
        auto* btn = new QPushButton(kAmpBandLabels[i], central);
        btn->setProperty("accent", "amber");
        btn->setEnabled(false);
        btn->setCheckable(true);
        int band = static_cast<int>(i) + 1;
        connect(btn, &QPushButton::clicked, _mainWindow, [mw = _mainWindow, band] { if (mw->Amplifier()) mw->ShowAmplifierResult(mw->Amplifier()->SetBand(band)); });
        bandLayout->addWidget(btn);
        _mainWindow->_amplifierBandButtons[i] = btn;
    }
    layout->addWidget(bandRow);

    // Follow the radio's band (2026-12-05): off until ticked. The amplifier is then left on manual band selection.
    _mainWindow->_amplifierFollowCheck = new QCheckBox("Follow the radio's band", central);
    _mainWindow->_amplifierFollowCheck->setChecked(QSettings().value("amplifier/followBand", false).toBool());
    connect(_mainWindow->_amplifierFollowCheck, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow](bool on) { mw->SetAmplifierFollow(on); });
    layout->addWidget(_mainWindow->_amplifierFollowCheck);
    _mainWindow->_amplifierFollowWarning = new QLabel(central);
    _mainWindow->_amplifierFollowWarning->setWordWrap(true);
    _mainWindow->_amplifierFollowWarning->setStyleSheet("color: #f59e0b; font-weight: 600;");
    _mainWindow->_amplifierFollowWarning->setText(_mainWindow->_amplifierFollowText);
    _mainWindow->_amplifierFollowWarning->setVisible(!_mainWindow->_amplifierFollowText.isEmpty());
    layout->addWidget(_mainWindow->_amplifierFollowWarning);

    auto* gainRow = new QWidget(central);
    auto* gainLayout = new QHBoxLayout(gainRow);
    gainLayout->setContentsMargins(0, 0, 0, 0);
    gainLayout->addWidget(new QLabel("Gain:", central));
    for (int i = 0; i < 4; i++) {
        auto* btn = new QPushButton(QString::number(i + 1), central);
        btn->setProperty("tooltipKey", "Amplifier Gain");   // a bare number: its tooltip is found by this key
        btn->setProperty("accent", "amber");
        btn->setEnabled(false);
        btn->setCheckable(true);
        int gain = i + 1;
        connect(btn, &QPushButton::clicked, _mainWindow, [mw = _mainWindow, gain] { if (mw->Amplifier()) mw->ShowAmplifierResult(mw->Amplifier()->SetGain(gain)); });
        gainLayout->addWidget(btn);
        _mainWindow->_amplifierGainButtons[i] = btn;
    }
    layout->addWidget(gainRow);

    _mainWindow->_amplifierClearAlarmsButton = new QPushButton("Clear Alarms", central);
    _mainWindow->_amplifierClearAlarmsButton->setEnabled(false);
    connect(_mainWindow->_amplifierClearAlarmsButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow] {
        if (mw->Amplifier()) mw->Amplifier()->ClearAlarms();
    });
    layout->addWidget(_mainWindow->_amplifierClearAlarmsButton);

    // MeterWidget, 2026-08-29 (user: "can the meter styles we just added
    // also work with the amplifier") - these three were plain QProgressBar
    // instances, the one part of the app's meter surface that didn't share
    // MeterWidget's own qApp-property-driven style picker (Bar/Peak-Hold
    // Bar/Analog Needle/Analog Needle (Peak Hold)/LED Segments/Dot Row -
    // see Settings > Display > Meter Style). SWR/Temp also each needed a
    // separate QLabel next to the old progress bar just to show the real
    // decimal reading (the bars themselves ran on an integer scale) -
    // MeterWidget's own built-in value readout + SetValueFormat covers
    // decimals natively, so those two labels are gone entirely, not just
    // recolored.
    auto* meterForm = new QFormLayout();
    _mainWindow->_amplifierPowerBar = new MeterWidget(central);
    _mainWindow->_amplifierPowerBar->SetLabel("Forward Power");
    _mainWindow->_amplifierPowerBar->SetKind(MeterKind::Power);
    _mainWindow->_amplifierPowerBar->SetRange(0.0, 200.0); // real hardware spec, confirmed by the user - NOT the JS source's own 0-120W UI choice
    _mainWindow->_amplifierPowerBar->SetValueFormat("%.0f W");
    meterForm->addRow(_mainWindow->_amplifierPowerBar);

    _mainWindow->_amplifierSwrBar = new MeterWidget(central);
    _mainWindow->_amplifierSwrBar->SetLabel("SWR");
    _mainWindow->_amplifierSwrBar->SetKind(MeterKind::Swr);
    _mainWindow->_amplifierSwrBar->SetRange(1.0, 3.0); // real decimal range natively - no more *10 integer-scale workaround
    _mainWindow->_amplifierSwrBar->SetValueFormat("%.1f:1"); // real reference SWR display format (AddSWRBar's ReadingUnits(Reading.SWR) appends ":1")
    _mainWindow->_amplifierSwrBar->SetValue(1.0);
    meterForm->addRow(_mainWindow->_amplifierSwrBar);

    _mainWindow->_amplifierTempBar = new MeterWidget(central);
    _mainWindow->_amplifierTempBar->SetLabel("PA Temp");
    _mainWindow->_amplifierTempBar->SetKind(MeterKind::Temperature);
    _mainWindow->_amplifierTempBar->SetRange(20.0, 80.0);
    // Sentinel for "unknown" (PaTemperatureC not yet reported, e.g. before
    // connect) - real Juma temperature readings are always well within
    // 20-80C, so a formatter check below this floor can't misfire on a
    // genuine reading. Shows a plain "-" placeholder until then.
    _mainWindow->_amplifierTempBar->SetValueFormatter([](double c) {
        return c <= -900.0 ? QString("-") : QString("%1 C").arg(c, 0, 'f', 1);
    });
    _mainWindow->_amplifierTempBar->SetValue(-1000.0);
    meterForm->addRow(_mainWindow->_amplifierTempBar);

    // Supply/Current/Fan - combined onto one centered row, 2026-09-06 (user
    // request: "can they be all on one line and centered horizontally so
    // they take up less space") - previously three separate QFormLayout
    // rows. addStretch on both ends centers the group rather than
    // stretching it to the row's full width.
    auto* miscRow = new QWidget(central);
    auto* miscRowLayout = new QHBoxLayout(miscRow);
    miscRowLayout->setContentsMargins(0, 0, 0, 0);
    miscRowLayout->addStretch();
    miscRowLayout->addWidget(new QLabel("Supply:", miscRow));
    _mainWindow->_amplifierVoltsLabel = new QLabel("-", miscRow);
    miscRowLayout->addWidget(_mainWindow->_amplifierVoltsLabel);
    miscRowLayout->addSpacing(16);
    miscRowLayout->addWidget(new QLabel("Current:", miscRow));
    _mainWindow->_amplifierCurrentLabel = new QLabel("-", miscRow);
    miscRowLayout->addWidget(_mainWindow->_amplifierCurrentLabel);
    miscRowLayout->addSpacing(16);
    miscRowLayout->addWidget(new QLabel("Fan:", miscRow));
    _mainWindow->_amplifierFanLabel = new QLabel("-", miscRow);
    miscRowLayout->addWidget(_mainWindow->_amplifierFanLabel);
    miscRowLayout->addStretch();
    meterForm->addRow(miscRow);
    layout->addLayout(meterForm);
    layout->addStretch();

    // The classic panel and the drawn layouts share the window; one of them shows.
    auto* both = new QWidget(this);
    auto* bothLayout = new QVBoxLayout(both);
    bothLayout->setContentsMargins(0, 0, 0, 0);
    _classic = central;
    central->setParent(both);
    _board = new AmpBoard([mw = _mainWindow] { return mw->MakeHudAmplifierHooks(); }, both);
    _board->SetInWindow();
    bothLayout->addWidget(central);
    bothLayout->addWidget(_board);
    bothLayout->addStretch();
    setCentralWidget(both);
    ApplyLook();
}

} // namespace hl2::gui
