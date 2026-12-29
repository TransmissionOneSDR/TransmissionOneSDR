#include "antenna_analyzer_window.hpp"
#include "window_options_menu.hpp"
#include <QMenu>

#include <QCloseEvent>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QShowEvent>
#include <QHideEvent>
#include <QSpinBox>
#include <QTabWidget>
#include <QTime>
#include <algorithm>

#include "window_placement.hpp"
#include <QTextStream>
#include <QVBoxLayout>
#include <QWidget>
#include <cmath>

#include "main_window.hpp"
#include "smith_chart_widget.hpp"
#include "swr_sweep_chart_widget.hpp"
#include "theme.hpp"

namespace hl2::gui {

namespace {
// Sanity cap, not a physical limit - a runaway sweep (e.g. a full 1-30MHz
// range at a 1kHz step, ~29000 steps) would key TX for hours unattended-
// adjacent even though a person clicked Start. This bounds it to something
// a person can realistically watch start-to-finish in one sitting.
constexpr int kMaxSweepSteps = 200;
constexpr size_t kMaxStoredSweeps = 100;

// Real bug caught during this session's own live test (27.600-27.640 MHz
// at a 20kHz step displayed "2 steps" instead of the correct 3): a plain
// static_cast<int>(...) TRUNCATES, and (stopMhz-startMhz)/stepMhz can land
// just under an exact integer (e.g. 1.9999999996 instead of 2.0) due to
// ordinary double rounding on decimal inputs that aren't exactly
// representable in binary - truncating then silently drops one step from
// both the displayed estimate AND the kMaxSweepSteps validation check.
// std::round fixes it in both places from one shared helper, rather than
// leaving two copies of the same truncating cast to independently drift.
// MainWindow::StartAntennaSweep's own actual frequency-list generation
// already sidesteps this differently (a `+= stepMhz` loop with a `+1e-9`
// tolerance on the loop bound) - only the two COUNT ESTIMATES here
// (display + pre-flight validation) needed this fix to agree with it.
[[nodiscard]] int EstimateStepCount(double startMhz, double stopMhz, double stepMhz) {
    return static_cast<int>(std::round((stopMhz - startMhz) / stepMhz)) + 1;
}

// How many steps a sweep will really take. A quick sweep is twelve wide steps and then a few around the dip (MainWindow::StartAntennaSweep).
[[nodiscard]] int StepsToSweep(double startMhz, double stopMhz, double stepMhz, bool quick) {
    const double coarse = (stopMhz - startMhz) / 12.0;
    if (!quick || coarse <= stepMhz) return EstimateStepCount(startMhz, stopMhz, stepMhz);
    const double fine = std::max(stepMhz, coarse / 5.0);
    return 13 + static_cast<int>(hl2::antenna::QuickFineFrequencies(startMhz, stopMhz, coarse, fine, (startMhz + stopMhz) / 2.0).size());
}
} // namespace

AntennaAnalyzerWindow::AntennaAnalyzerWindow(MainWindow* mainWindow, QWidget* parent)
    : QMainWindow(parent), _mainWindow(mainWindow) {
    EnableWindowOptionsMenu(this, {false, {}, {}, true, {}, {}, [this](QMenu& menu) { if (_chart) _chart->AddLookMenu(menu); }});   // right-click: Settings and close, and the chart look (its controls are only worked in the window)
    BuildUi();

    QSettings settings;
    if (settings.contains("antennaAnalyzerWindow/geometry")) {
        restoreGeometry(settings.value("antennaAnalyzerWindow/geometry").toByteArray());
    } else {
        resize(760, 560);
    }
    hl2::gui::KeepOnAScreen(this); // 2026-11-22: stays on the screen it was on, see window_placement.hpp
}

void AntennaAnalyzerWindow::closeEvent(QCloseEvent* event) {
    QSettings settings;
    settings.setValue("antennaAnalyzerWindow/geometry", saveGeometry());
    // A sweep in progress keeps running even if this window is closed (it's
    // hide-not-destroy, same as every other floating window here) - closing
    // it is not a safety control, Stop Sweep is. "shown" persisted at the
    // top of MainWindow::closeEvent, not here - see its own remarks.
    if (_multiRunActive) OnStopClicked();   // an unattended multi-band run (it keys the radio on every band) ends with the window; a single sweep still runs on
    event->ignore();
    hide();
}

void AntennaAnalyzerWindow::BuildUi() {
    setWindowTitle("Transmission One SDR Antenna Analyzer");
    MarkAsPanel(this);   // floating panels follow RX1's accent colour (see theme.hpp)
    setStyleSheet(PanelStyleSheet());

    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setSpacing(10);

    auto* warningLabel = new QLabel(
        "Keys TX repeatedly at each swept frequency, at the Tune Power set on the main "
        "window's transport bar. Stay present and watch the antenna/dummy load and SWR - "
        "click Stop Sweep to abort immediately at any time.",
        central);
    warningLabel->setWordWrap(true);
    warningLabel->setStyleSheet(QString("color: %1; font-weight: 600;").arg(AccentLightColorFor(this).name()));
    layout->addWidget(warningLabel);

    auto* controlsGroup = new QGroupBox("Sweep Range", central);
    auto* controlsLayout = new QHBoxLayout(controlsGroup);

    controlsLayout->addWidget(new QLabel("Start (MHz):", controlsGroup));
    _startMhzSpin = new QDoubleSpinBox(controlsGroup);
    _startMhzSpin->setRange(1.8, 54.0);
    _startMhzSpin->setDecimals(3);
    _startMhzSpin->setValue(28.000);
    controlsLayout->addWidget(_startMhzSpin);

    controlsLayout->addWidget(new QLabel("Stop (MHz):", controlsGroup));
    _stopMhzSpin = new QDoubleSpinBox(controlsGroup);
    _stopMhzSpin->setRange(1.8, 54.0);
    _stopMhzSpin->setDecimals(3);
    _stopMhzSpin->setValue(29.000);
    controlsLayout->addWidget(_stopMhzSpin);

    controlsLayout->addWidget(new QLabel("Step (kHz):", controlsGroup));
    _stepKhzSpin = new QSpinBox(controlsGroup);
    _stepKhzSpin->setRange(1, 1000);
    _stepKhzSpin->setValue(20);
    controlsLayout->addWidget(_stepKhzSpin);

    controlsLayout->addWidget(new QLabel("Dwell (ms):", controlsGroup));
    _dwellMsSpin = new QSpinBox(controlsGroup);
    // Lower bound matches SwrTripMonitor::SwrStartupGraceTun (500ms) plus
    // margin - a dwell shorter than the trip monitor's own startup grace
    // period would read SWR before that safety check has even started
    // evaluating, not a real limit on the sweep itself.
    _dwellMsSpin->setRange(600, 5000);
    _dwellMsSpin->setValue(800);
    controlsLayout->addWidget(_dwellMsSpin);

    // Constant power (user, 2026-09-21): hold the transmit power at a fixed level for every step of the sweep, so the readings are
    // comparable. MainWindow trims the drive at each frequency until the forward-power meter reads the target (see
    // MainWindow::AntennaSweepAdjustPower). Accuracy is that of the calibrated forward-power meter (HL2 Options > Watt Meter Trim).
    _constantPowerCheck = new QCheckBox("Constant power:", controlsGroup);
    _targetWattsSpin = new QDoubleSpinBox(controlsGroup);
    _targetWattsSpin->setRange(0.5, 5.0);
    _targetWattsSpin->setDecimals(1);
    _targetWattsSpin->setSingleStep(0.5);
    _targetWattsSpin->setSuffix(" W");
    _targetWattsSpin->setValue(5.0);
    {
        QSettings settings;
        _constantPowerCheck->setChecked(settings.value("antennaAnalyzer/constantPower", true).toBool());
        _targetWattsSpin->setValue(settings.value("antennaAnalyzer/targetWatts", 5.0).toDouble());
    }
    _targetWattsSpin->setEnabled(_constantPowerCheck->isChecked());
    connect(_constantPowerCheck, &QCheckBox::toggled, this, [this](bool on) {
        _targetWattsSpin->setEnabled(on);
        QSettings().setValue("antennaAnalyzer/constantPower", on);
    });
    connect(_targetWattsSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
            [](double watts) { QSettings().setValue("antennaAnalyzer/targetWatts", watts); });
    controlsLayout->addWidget(_constantPowerCheck);
    controlsLayout->addWidget(_targetWattsSpin);

    layout->addWidget(controlsGroup);

    // Presets row (2026-10-27): a band picker that fills in the range and a sensible step, the Designer's frequency, a multi-band run, and
    // an optional stop when the SWR passes a limit.
    auto* presetRow = new QWidget(central);
    auto* presetLayout = new QHBoxLayout(presetRow);
    presetLayout->setContentsMargins(0, 0, 0, 0);
    presetLayout->addWidget(new QLabel("Band:", presetRow));
    _bandCombo = new QComboBox(presetRow);
    _bandCombo->addItem("Custom range", -1);
    for (size_t i = 0; i < hl2::antenna::AmateurBands().size(); ++i) _bandCombo->addItem(hl2::antenna::AmateurBands()[i].name, static_cast<int>(i));
    connect(_bandCombo, QOverload<int>::of(&QComboBox::activated), this, [this](int index) { OnBandPicked(index); });
    presetLayout->addWidget(_bandCombo);
    auto* designerButton = new QPushButton("Around Designer frequency", presetRow);
    connect(designerButton, &QPushButton::clicked, this, [this] {
        const double f = _mainWindow->DesignerFrequencyMhz();
        if (f > _stopMhzSpin->maximum()) {   // a VHF/UHF design: nothing here can sweep it
            _trimLabel->setText(QString("The Designer is set to %1 MHz, above what the radio can sweep. Measure it with a VHF/UHF analyzer.").arg(f, 0, 'f', 3));
            return;
        }
        _startMhzSpin->setValue(std::max(_startMhzSpin->minimum(), f * 0.94));
        _stopMhzSpin->setValue(std::min(_stopMhzSpin->maximum(), f * 1.06));
        _stepKhzSpin->setValue(hl2::antenna::SuggestedStepKhz(_startMhzSpin->value(), _stopMhzSpin->value()));
        _bandCombo->setCurrentIndex(0);
        RefreshPrediction();
    });
    presetLayout->addWidget(designerButton);
    _multiBandButton = new QPushButton("Multi-band run...", presetRow);
    connect(_multiBandButton, &QPushButton::clicked, this, [this] { OnMultiBandClicked(); });
    presetLayout->addWidget(_multiBandButton);
    presetLayout->addStretch(1);
    _limitCheck = new QCheckBox("Stop if SWR over", presetRow);
    _limitSpin = new QDoubleSpinBox(presetRow);
    _limitSpin->setRange(1.5, 6.0);
    _limitSpin->setDecimals(1);
    _limitSpin->setSingleStep(0.5);
    _limitSpin->setSuffix(":1");
    {
        QSettings settings;
        _limitCheck->setChecked(settings.value("antennaAnalyzer/limitOn", false).toBool());
        _limitSpin->setValue(settings.value("antennaAnalyzer/limitSwr", 3.0).toDouble());
    }
    _limitSpin->setEnabled(_limitCheck->isChecked());
    connect(_limitCheck, &QCheckBox::toggled, this, [this](bool on) {
        _limitSpin->setEnabled(on);
        QSettings().setValue("antennaAnalyzer/limitOn", on);
    });
    connect(_limitSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [](double v) { QSettings().setValue("antennaAnalyzer/limitSwr", v); });
    presetLayout->addWidget(_limitCheck);
    presetLayout->addWidget(_limitSpin);
    layout->addWidget(presetRow);

    connect(_startMhzSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this] { UpdateEstimateLabel(); });
    connect(_stopMhzSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this] { UpdateEstimateLabel(); });
    connect(_stepKhzSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this] { UpdateEstimateLabel(); });
    connect(_dwellMsSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this] { UpdateEstimateLabel(); });

    auto* buttonRow = new QWidget(central);
    auto* buttonLayout = new QHBoxLayout(buttonRow);
    buttonLayout->setContentsMargins(0, 0, 0, 0);
    _startButton = new QPushButton("Start Sweep", buttonRow);
    connect(_startButton, &QPushButton::clicked, this, &AntennaAnalyzerWindow::OnStartClicked);
    buttonLayout->addWidget(_startButton);
    _stopButton = new QPushButton("Stop Sweep", buttonRow);
    _stopButton->setEnabled(false);
    connect(_stopButton, &QPushButton::clicked, this, &AntennaAnalyzerWindow::OnStopClicked);
    buttonLayout->addWidget(_stopButton);
    // CSV export, 2026-09-05 (user: "a full-blown antenna analysis suite
    // would be nice to have") - disabled until a sweep has actually
    // produced at least one point (see AddSweepPoint/OnStartClicked's own
    // remarks on _sweepPoints), so there's never an export producing an
    // empty/misleading file.
    _saveCsvButton = new QPushButton("Save CSV...", buttonRow);
    _saveCsvButton->setEnabled(false);
    connect(_saveCsvButton, &QPushButton::clicked, this, &AntennaAnalyzerWindow::OnSaveCsvClicked);
    buttonLayout->addWidget(_saveCsvButton);
    _quickCheck = new QCheckBox("Quick sweep", buttonRow);
    _quickCheck->setToolTip("A few wide steps first, then your step size around the lowest point only, so there is much less transmitting. A very narrow dip can fall between the wide steps: untick for loops and other sharp antennas.");
    _quickCheck->setChecked(QSettings().value("antennaAnalyzer/quick", false).toBool());
    connect(_quickCheck, &QCheckBox::toggled, this, [this](bool on) {
        QSettings().setValue("antennaAnalyzer/quick", on);
        UpdateEstimateLabel();
    });
    buttonLayout->addWidget(_quickCheck);
    _bestButton = new QPushButton("Go to best match", buttonRow);
    _bestButton->setToolTip("Tunes RX1 to the lowest SWR of the last sweep.");
    _bestButton->setEnabled(false);
    connect(_bestButton, &QPushButton::clicked, this, [this] {
        const auto s = hl2::antenna::SummariseSweep(CurrentSweep());
        if (!s.valid) return;
        _mainWindow->TuneRx1FromAnalyzer(s.bestMhz);
        UpdateMarker();
    });
    buttonLayout->addWidget(_bestButton);
    buttonLayout->addStretch(1);
    _estimateLabel = new QLabel(buttonRow);
    _estimateLabel->setStyleSheet("color: #9a9a9e;");
    buttonLayout->addWidget(_estimateLabel);
    layout->addWidget(buttonRow);

    // Stored sweeps (2026-10-27): keep a sweep, load one from a CSV, and overlay one behind the live sweep to see what a change did.
    auto* antennaRow = new QHBoxLayout();
    antennaRow->addWidget(new QLabel("Antenna:", central));
    _antennaCombo = new QComboBox(central);
    _antennaCombo->setEditable(true);
    _antennaCombo->setMinimumWidth(220);
    _antennaCombo->setToolTip("Name the antenna you are sweeping. Each finished sweep is then saved under that name with the date, so you can compare it months later.");
    _antennaCombo->addItems(QSettings().value("antennaAnalyzer/antennaNames").toStringList());
    _antennaCombo->setCurrentText(QSettings().value("antennaAnalyzer/antenna").toString());
    _antennaCombo->lineEdit()->setPlaceholderText("Not named: sweeps are not saved by themselves");
    connect(_antennaCombo, &QComboBox::currentTextChanged, this, [](const QString& text) { QSettings().setValue("antennaAnalyzer/antenna", text.trimmed()); });
    antennaRow->addWidget(_antennaCombo);
    antennaRow->addStretch(1);
    layout->addLayout(antennaRow);

    auto* storedRow = new QWidget(central);
    auto* storedLayout = new QHBoxLayout(storedRow);
    storedLayout->setContentsMargins(0, 0, 0, 0);
    _storeButton = new QPushButton("Store sweep...", storedRow);
    _storeButton->setEnabled(false);
    connect(_storeButton, &QPushButton::clicked, this, [this] { OnStoreClicked(); });
    storedLayout->addWidget(_storeButton);
    auto* loadButton = new QPushButton("Load CSV...", storedRow);
    connect(loadButton, &QPushButton::clicked, this, [this] { OnLoadCsvClicked(); });
    storedLayout->addWidget(loadButton);
    storedLayout->addWidget(new QLabel("Compare with:", storedRow));
    _compareCombo = new QComboBox(storedRow);
    _compareCombo->setMinimumWidth(200);
    connect(_compareCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] { UpdateComparison(); });
    storedLayout->addWidget(_compareCombo, 1);
    _deleteStoredButton = new QPushButton("Delete", storedRow);
    connect(_deleteStoredButton, &QPushButton::clicked, this, [this] { OnDeleteStoredClicked(); });
    storedLayout->addWidget(_deleteStoredButton);
    _predictionCheck = new QCheckBox("Show Designer prediction", storedRow);
    _predictionCheck->setChecked(QSettings().value("antennaAnalyzer/showPrediction", false).toBool());
    connect(_predictionCheck, &QCheckBox::toggled, this, [this](bool on) {
        QSettings().setValue("antennaAnalyzer/showPrediction", on);
        RefreshPrediction();
    });
    storedLayout->addWidget(_predictionCheck);
    layout->addWidget(storedRow);

    _statusLabel = new QLabel("Idle", central);
    layout->addWidget(_statusLabel);

    // Two views of the same sweep data, 2026-09-01 (user: "have a look at
    // the smith charting") - a QTabWidget rather than side-by-side, this
    // window is already fairly narrow and both charts want real width to
    // be readable. SmithChartWidget's own header remarks explain why it
    // draws constant-SWR rings, not plotted impedance points - this app
    // only ever measures magnitude, never phase.
    auto* chartTabs = new QTabWidget(central);
    _chart = new SwrSweepChartWidget(chartTabs);
    chartTabs->addTab(_chart, "SWR vs Frequency");
    connect(_chart, &SwrSweepChartWidget::FrequencyClicked, this, [this](double mhz) {
        _mainWindow->TuneRx1FromAnalyzer(mhz);
        UpdateMarker();
    });
    _markerTimer = new QTimer(this);   // follows retuning done elsewhere while the window is open
    _markerTimer->setInterval(500);
    connect(_markerTimer, &QTimer::timeout, this, [this] { UpdateMarker(); });
    _smithChart = new SmithChartWidget(chartTabs);
    chartTabs->addTab(_smithChart, "Smith Chart");
    layout->addWidget(chartTabs, 1);

    _bestMatchLabel = new QLabel(central);
    _bestMatchLabel->setStyleSheet("color: #2ecc71; font-weight: 600;");
    layout->addWidget(_bestMatchLabel);

    _bandwidthLabel = new QLabel(central);
    _bandwidthLabel->setStyleSheet("color: #9a9a9e;");
    layout->addWidget(_bandwidthLabel);

    _trimLabel = new QLabel(central);
    _trimLabel->setWordWrap(true);
    layout->addWidget(_trimLabel);

    _compareLabel = new QLabel(central);
    _compareLabel->setWordWrap(true);
    _compareLabel->setStyleSheet("color: #78aaff;");
    layout->addWidget(_compareLabel);

    _multiBandLabel = new QLabel(central);
    _multiBandLabel->setTextFormat(Qt::PlainText);
    _multiBandLabel->setStyleSheet("color: #cfcfd4;");
    layout->addWidget(_multiBandLabel);

    setCentralWidget(central);
    LoadStored();
    UpdateEstimateLabel();
    UpdateComparison();
}

std::vector<hl2::antenna::SwrPoint> AntennaAnalyzerWindow::CurrentSweep() const {
    std::vector<hl2::antenna::SwrPoint> out;
    out.reserve(_sweepPoints.size());
    for (const QPointF& p : _sweepPoints) out.push_back({p.x(), p.y()});
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.frequencyMhz < b.frequencyMhz; });
    return out;
}

void AntennaAnalyzerWindow::OnBandPicked(int index) {
    const int bandIndex = _bandCombo->itemData(index).toInt();
    if (bandIndex < 0) return;
    const auto& band = hl2::antenna::AmateurBands()[static_cast<size_t>(bandIndex)];
    _startMhzSpin->setValue(band.startMhz);
    _stopMhzSpin->setValue(band.stopMhz);
    _stepKhzSpin->setValue(hl2::antenna::SuggestedStepKhz(band.startMhz, band.stopMhz));
}

void AntennaAnalyzerWindow::RefreshPrediction() {
    std::vector<std::pair<double, double>> curve;
    if (_predictionCheck && _predictionCheck->isChecked() && _stopMhzSpin->value() > _startMhzSpin->value()) {
        for (const QPointF& p : _mainWindow->DesignerPredictedCurve(_startMhzSpin->value(), _stopMhzSpin->value(), 201)) curve.emplace_back(p.x(), p.y());
    }
    _chart->SetPredictionCurve(std::move(curve));
}

// ---- Stored sweeps ----

void AntennaAnalyzerWindow::LoadStored() {
    _stored.clear();
    const QJsonArray all = QJsonDocument::fromJson(QSettings().value("antennaAnalyzer/storedSweeps").toByteArray()).array();
    for (const QJsonValue& v : all) {
        const QJsonObject o = v.toObject();
        StoredSweep s;
        s.name = o.value("name").toString();
        for (const QJsonValue& pv : o.value("points").toArray()) {
            const QJsonArray pair = pv.toArray();
            if (pair.size() == 2) s.points.emplace_back(pair[0].toDouble(), pair[1].toDouble());
        }
        if (!s.name.isEmpty() && !s.points.empty()) _stored.push_back(std::move(s));
    }
    _compareCombo->blockSignals(true);
    _compareCombo->clear();
    _compareCombo->addItem("(none)");
    for (const auto& s : _stored) _compareCombo->addItem(s.name);
    _compareCombo->blockSignals(false);
}

void AntennaAnalyzerWindow::SaveStored() const {
    QJsonArray all;
    for (const auto& s : _stored) {
        QJsonArray pts;
        for (const QPointF& p : s.points) pts.append(QJsonArray{std::round(p.x() * 1000.0) / 1000.0, std::round(p.y() * 100.0) / 100.0});
        all.append(QJsonObject{{"name", s.name}, {"points", pts}});
    }
    QSettings().setValue("antennaAnalyzer/storedSweeps", QJsonDocument(all).toJson(QJsonDocument::Compact));
}

void AntennaAnalyzerWindow::OnStoreClicked() {
    if (_sweepPoints.empty()) return;
    const QString fallback = SweepName();
    bool ok = false;
    const QString name = QInputDialog::getText(this, "Store sweep", "Name for this sweep:", QLineEdit::Normal, fallback, &ok).trimmed();
    if (!ok || name.isEmpty()) return;
    StoreSweep(name);
    _compareCombo->setCurrentIndex(_compareCombo->count() - 1);   // runs UpdateComparison
}

QString AntennaAnalyzerWindow::SweepName() const {
    QString name = _antennaCombo->currentText().trimmed();
    if (!name.isEmpty()) name += ' ';
    return name + QString("%1-%2 MHz %3").arg(_sweepPoints.front().x(), 0, 'f', 3).arg(_sweepPoints.back().x(), 0, 'f', 3)
                      .arg(QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm"));
}

// Adds the sweep to the saved list, keeping whatever is picked for comparison picked.
void AntennaAnalyzerWindow::StoreSweep(const QString& name) {
    const bool wasFull = _stored.size() >= kMaxStoredSweeps;
    if (wasFull) _stored.erase(_stored.begin());   // the oldest goes
    _stored.push_back({name, _sweepPoints});
    SaveStored();
    int keep = _compareCombo->currentIndex();
    if (wasFull && keep > 0) --keep;   // every stored sweep moved up one place
    LoadStored();
    _compareCombo->setCurrentIndex(std::max(keep, 0));
    UpdateComparison();
}

void AntennaAnalyzerWindow::OnLoadCsvClicked() {
    const QString path = QFileDialog::getOpenFileName(this, "Load Sweep CSV", QString(), "Sweep files (*.csv *.s1p *.txt);;All files (*)");
    if (path.isEmpty()) return;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QMessageBox::warning(this, "Load Sweep CSV", "Could not open that file.");
        return;
    }
    const auto sweep = hl2::antenna::ParseSweepCsv(file.readAll().toStdString());
    if (sweep.size() < 2) {
        QMessageBox::warning(this, "Load Sweep CSV", "No sweep points found: the file needs a frequency column and an SWR column (this app's CSV, or an AntScope2 .csv or .s1p export).");
        return;
    }
    StoredSweep s;
    s.name = QFileInfo(path).completeBaseName();
    for (const auto& p : sweep) s.points.emplace_back(p.frequencyMhz, p.swr);
    if (_stored.size() >= kMaxStoredSweeps) _stored.erase(_stored.begin());
    _stored.push_back(std::move(s));
    SaveStored();
    LoadStored();
    _compareCombo->setCurrentIndex(_compareCombo->count() - 1);
}

void AntennaAnalyzerWindow::OnDeleteStoredClicked() {
    const int index = _compareCombo->currentIndex() - 1;
    if (index < 0 || index >= static_cast<int>(_stored.size())) return;
    _stored.erase(_stored.begin() + index);
    SaveStored();
    LoadStored();
    UpdateComparison();
}

// Draws the chosen stored sweep behind the live one and says how the two differ.
void AntennaAnalyzerWindow::UpdateComparison() {
    const int index = _compareCombo->currentIndex() - 1;
    _deleteStoredButton->setEnabled(index >= 0);
    if (index < 0 || index >= static_cast<int>(_stored.size())) {
        _chart->SetReferenceCurve({}, QString());
        _compareLabel->clear();
        return;
    }
    const StoredSweep& ref = _stored[static_cast<size_t>(index)];
    std::vector<std::pair<double, double>> curve;
    std::vector<hl2::antenna::SwrPoint> refPoints;
    for (const QPointF& p : ref.points) {
        curve.emplace_back(p.x(), p.y());
        refPoints.push_back({p.x(), p.y()});
    }
    std::sort(refPoints.begin(), refPoints.end(), [](const auto& a, const auto& b) { return a.frequencyMhz < b.frequencyMhz; });
    std::sort(curve.begin(), curve.end());
    _chart->SetReferenceCurve(std::move(curve), ref.name);

    auto describe = [](const hl2::antenna::SweepSummary& s) {
        if (!s.valid) return QString("no data");
        QString t = QString("best %1:1 at %2 MHz").arg(s.bestSwr, 0, 'f', 2).arg(s.bestMhz, 0, 'f', 3);
        t += s.hasBandwidth ? QString(", 2:1 over %1 kHz").arg(s.bandwidthKhz, 0, 'f', 0) : QString(", never under 2:1");
        return t;
    };
    const auto refSummary = hl2::antenna::SummariseSweep(refPoints);
    QString text = QString("Stored '%1': %2.").arg(ref.name, describe(refSummary));
    const auto now = hl2::antenna::SummariseSweep(CurrentSweep());
    if (now.valid && refSummary.valid) {
        text += QString("  This sweep: %1.  Resonance moved %2 kHz.").arg(describe(now)).arg((now.bestMhz - refSummary.bestMhz) * 1000.0, 0, 'f', 0);
    }
    _compareLabel->setText(text);
}

// ---- Multi-band run ----

void AntennaAnalyzerWindow::OnMultiBandClicked() {
    if (_running || _multiRunActive) return;
    QDialog dialog(this);
    dialog.setWindowTitle("Multi-band run");
    auto* box = new QVBoxLayout(&dialog);
    box->addWidget(new QLabel("Sweep these bands one after another. Each is keyed at the Tune Power as in a normal sweep;\nswitch the antenna or tuner to each band if it needs it, and stay present.", &dialog));
    std::vector<QCheckBox*> checks;
    QSettings settings;
    const QStringList saved = settings.value("antennaAnalyzer/multiBands").toStringList();
    auto* grid = new QHBoxLayout();
    auto* colA = new QVBoxLayout();
    auto* colB = new QVBoxLayout();
    const auto& bands = hl2::antenna::AmateurBands();
    for (size_t i = 0; i < bands.size(); ++i) {
        auto* check = new QCheckBox(QString("%1  (%2 to %3 MHz)").arg(bands[i].name).arg(bands[i].startMhz, 0, 'f', 3).arg(bands[i].stopMhz, 0, 'f', 3), &dialog);
        check->setChecked(saved.contains(bands[i].name));
        checks.push_back(check);
        (i < (bands.size() + 1) / 2 ? colA : colB)->addWidget(check);
    }
    grid->addLayout(colA);
    grid->addLayout(colB);
    box->addLayout(grid);
    auto* estimate = new QLabel(&dialog);
    estimate->setStyleSheet("color: #9a9a9e;");
    box->addWidget(estimate);
    auto update = [&] {
        int steps = 0;
        for (size_t i = 0; i < bands.size(); ++i) {
            if (checks[i]->isChecked()) steps += StepsToSweep(bands[i].startMhz, bands[i].stopMhz, hl2::antenna::SuggestedStepKhz(bands[i].startMhz, bands[i].stopMhz) / 1000.0, _quickCheck->isChecked());
        }
        const int perStepMs = 150 + _dwellMsSpin->value() + 25 + 200;
        estimate->setText(QString("%1 steps, about %2 minutes").arg(steps).arg(steps * perStepMs / 60000.0, 0, 'f', 1));
    };
    for (auto* c : checks) connect(c, &QCheckBox::toggled, &dialog, update);
    update();
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText("Start");
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    box->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted) return;

    QStringList chosen;
    _bandQueue.clear();
    for (size_t i = 0; i < bands.size(); ++i) {
        if (!checks[i]->isChecked()) continue;
        _bandQueue.push_back(bands[i]);
        chosen << bands[i].name;
    }
    settings.setValue("antennaAnalyzer/multiBands", chosen);
    if (_bandQueue.empty()) return;
    _multiRunActive = true;
    _multiResults.clear();
    _multiBandLabel->setText("Multi-band run starting...");
    StartNextBand();
}

void AntennaAnalyzerWindow::StartNextBand() {
    if (!_multiRunActive) return;
    if (_bandQueue.empty()) {
        FinishMultiRun("Multi-band run finished.");
        return;
    }
    const hl2::antenna::BandRange band = _bandQueue.front();
    _bandQueue.erase(_bandQueue.begin());
    _currentBandName = band.name;
    _startMhzSpin->setValue(band.startMhz);
    _stopMhzSpin->setValue(band.stopMhz);
    _stepKhzSpin->setValue(hl2::antenna::SuggestedStepKhz(band.startMhz, band.stopMhz));
    BeginSweep();
    if (!_running && _multiRunActive) FinishMultiRun("Could not start the sweep (is the radio connected?).");
}

void AntennaAnalyzerWindow::FinishMultiRun(const QString& why) {
    _multiRunActive = false;
    _bandQueue.clear();
    QString text = why;
    if (!_multiResults.isEmpty()) text += "\n" + _multiResults.join("\n");
    _multiBandLabel->setText(text);
}

void AntennaAnalyzerWindow::UpdateEstimateLabel() {
    double startMhz = _startMhzSpin->value();
    double stopMhz = _stopMhzSpin->value();
    double stepMhz = _stepKhzSpin->value() / 1000.0;
    // Chart axis previews the configured range live, even before a sweep
    // starts (was only ever set in OnStartClicked, so the chart sat at its
    // default 0-1 MHz placeholder range while the spin boxes already showed
    // real values above it - confirmed visually, fixed same session).
    if (stopMhz >= startMhz) {
        _chart->SetFrequencyRangeMhz(startMhz, stopMhz);
        _smithChart->SetFrequencyRangeMhz(startMhz, stopMhz);
    }
    if (_predictionCheck) RefreshPrediction();
    if (stopMhz < startMhz || stepMhz <= 0.0) {
        _estimateLabel->setText("Invalid range");
        return;
    }
    const int steps = StepsToSweep(startMhz, stopMhz, stepMhz, _quickCheck && _quickCheck->isChecked());
    // Rough per-step wall-clock budget: retune settle (150ms) + dwell +
    // tone fade-out (~25ms) + inter-step cooldown (200ms) - matches
    // MainWindow's own AntennaSweepStepFrequency/AntennaSweepKeyAndMeasure/
    // AntennaSweepReadAndUnkey timing, kept in sync by hand (display-only,
    // not safety-relevant if it drifts a little).
    int perStepMs = 150 + _dwellMsSpin->value() + 25 + 200;
    double totalSeconds = steps * perStepMs / 1000.0;
    if (steps > kMaxSweepSteps) {
        _estimateLabel->setText(QString("%1 steps exceeds the %2-step cap - narrow the range or widen the step")
                                     .arg(steps).arg(kMaxSweepSteps));
    } else {
        _estimateLabel->setText(QString("%1 steps, ~%2s").arg(steps).arg(totalSeconds, 0, 'f', 0));
    }
}

void AntennaAnalyzerWindow::OnStartClicked() {
    _multiRunActive = false;   // a single sweep, not part of a multi-band run
    _bandQueue.clear();
    _multiBandLabel->clear();
    BeginSweep();
}

void AntennaAnalyzerWindow::BeginSweep() {
    _finishedNormally = false;
    _limitTripped = false;
    double startMhz = _startMhzSpin->value();
    double stopMhz = _stopMhzSpin->value();
    double stepKhz = _stepKhzSpin->value();
    int dwellMs = _dwellMsSpin->value();

    if (stopMhz < startMhz) {
        SetStatusText("Stop frequency must be >= start frequency");
        return;
    }
    int steps = EstimateStepCount(startMhz, stopMhz, stepKhz / 1000.0);
    const bool quick = _quickCheck->isChecked();
    if (!quick && steps > kMaxSweepSteps) {
        SetStatusText(QString("%1 steps exceeds the %2-step cap - narrow the range or widen the step").arg(steps).arg(kMaxSweepSteps));
        return;
    }

    // Every step transmits, so a range that leaves the bands is asked about first (a multi-band run only uses the bands themselves).
    if (!hl2::antenna::InsideOneBand(startMhz, stopMhz) &&
        QMessageBox::warning(this, "Outside the bands",
                             QString("%1 to %2 MHz is not all inside one band. The sweep transmits at every step, including outside the band.\n\nSweep anyway?")
                                 .arg(startMhz, 0, 'f', 3).arg(stopMhz, 0, 'f', 3),
                             QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        SetStatusText("Not started: the range goes outside the band");
        return;
    }

    RefreshPrediction();
    _chart->SetFrequencyRangeMhz(startMhz, stopMhz);
    _chart->ClearPoints();
    _smithChart->SetFrequencyRangeMhz(startMhz, stopMhz);
    _smithChart->ClearPoints();
    _bestMatchLabel->clear();
    _bandwidthLabel->clear();
    _sweepPoints.clear();
    _trimLabel->clear();
    _bestButton->setEnabled(false);
    _operatingMhz = _mainWindow->Rx1Mhz();
    _chart->SetMarkerMhz(_operatingMhz);
    _storeButton->setEnabled(false);
    _saveCsvButton->setEnabled(false);
    _mainWindow->StartAntennaSweep(startMhz, stopMhz, stepKhz, dwellMs, quick);
}

void AntennaAnalyzerWindow::OnStopClicked() {
    // Stop also ends a multi-band run, including in the short gap between two bands (no sweep running then).
    const bool wasMultiRun = _multiRunActive;
    _multiRunActive = false;
    _mainWindow->StopAntennaSweep();
    if (wasMultiRun) FinishMultiRun("Multi-band run stopped.");
    if (!_running) _stopButton->setEnabled(false);
}

void AntennaAnalyzerWindow::OnSaveCsvClicked() {
    if (_sweepPoints.empty()) return; // button is disabled in this state anyway - defensive only
    QString path = QFileDialog::getSaveFileName(this, "Save Sweep CSV", QString(), "CSV Files (*.csv)");
    if (path.isEmpty()) return;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, "Save Sweep CSV", "Could not open that file for writing.");
        return;
    }
    QTextStream out(&file);
    out << "Frequency (MHz),SWR\n";
    for (const auto& p : _sweepPoints) {
        out << QString::number(p.x(), 'f', 3) << ',' << QString::number(p.y(), 'f', 2) << '\n';
    }
}

void AntennaAnalyzerWindow::SetSweepRunning(bool running) {
    _startButton->setEnabled(!running);
    // Between two bands of a multi-band run Stop stays available: it cancels the rest of the run.
    _stopButton->setEnabled(running || (_multiRunActive && _finishedNormally && !_bandQueue.empty()));
    _quickCheck->setEnabled(!running);
    _bestButton->setEnabled(!running && !_sweepPoints.empty());
    _startMhzSpin->setEnabled(!running);
    _stopMhzSpin->setEnabled(!running);
    _stepKhzSpin->setEnabled(!running);
    _dwellMsSpin->setEnabled(!running);
    _bandCombo->setEnabled(!running);
    _multiBandButton->setEnabled(!running);
    const bool wasRunning = _running;
    _running = running;
    if (wasRunning && !running && _multiRunActive) {
        // A sweep of a multi-band run ended: on to the next band if it finished by itself, otherwise (Stop, SWR limit) the run is over.
        if (_finishedNormally) {
            QTimer::singleShot(1000, this, [this] { StartNextBand(); });
        } else {
            FinishMultiRun(_limitTripped ? "Multi-band run stopped: SWR limit passed." : "Multi-band run stopped.");
        }
    }
}

double AntennaAnalyzerWindow::ConstantPowerTargetWatts() const {
    return (_constantPowerCheck && _constantPowerCheck->isChecked() && _targetWattsSpin) ? _targetWattsSpin->value() : 0.0;
}

void AntennaAnalyzerWindow::SetStatusText(const QString& text) { _statusLabel->setText(text); }

void AntennaAnalyzerWindow::AddSweepPoint(double freqMhz, double swr) {
    _chart->AddPoint(freqMhz, swr);
    _smithChart->AddPoint(freqMhz, swr);
    _sweepPoints.insert(std::find_if(_sweepPoints.begin(), _sweepPoints.end(), [&](const QPointF& p) { return p.x() > freqMhz; }), QPointF(freqMhz, swr));
    _saveCsvButton->setEnabled(true);
    _storeButton->setEnabled(true);
    if (_limitCheck->isChecked() && swr > _limitSpin->value() && _running) {
        // The point is kept, then the sweep is ended exactly as Stop does (the un-keying is MainWindow's own TUNE path).
        const QString text = QString("Stopped: %1:1 at %2 MHz is over the %3:1 limit").arg(swr, 0, 'f', 2).arg(freqMhz, 0, 'f', 3).arg(_limitSpin->value(), 0, 'f', 1);
        _limitTripped = true;
        _mainWindow->StopAntennaSweep();
        SetStatusText(text);
        _bestMatchLabel->setText(text);
        _bandwidthLabel->setText(ComputeBandwidthReport());
        UpdateComparison();
    }
}

void AntennaAnalyzerWindow::SweepFinished(const QString& summaryText) {
    _finishedNormally = true;
    _bestMatchLabel->setText(summaryText);
    _bandwidthLabel->setText(ComputeBandwidthReport());
    UpdateComparison();
    UpdateTrimAdvice();
    if (!_sweepPoints.empty()) {
        // Kept by itself when the antenna is named (and for every band of a multi-band run).
        const QString antenna = _antennaCombo->currentText().trimmed();
        if (!antenna.isEmpty()) {
            QSettings settings;
            QStringList names = settings.value("antennaAnalyzer/antennaNames").toStringList();
            if (!names.contains(antenna)) {
                names << antenna;
                settings.setValue("antennaAnalyzer/antennaNames", names);
                _antennaCombo->addItem(antenna);
            }
        }
        if (!antenna.isEmpty() || _multiRunActive) StoreSweep(SweepName());
    }
    if (_multiRunActive) {
        const auto s = hl2::antenna::SummariseSweep(CurrentSweep());
        QString line = QString("%1: ").arg(_currentBandName);
        if (!s.valid) {
            line += "no points measured";
        } else {
            line += QString("best %1:1 at %2 MHz").arg(s.bestSwr, 0, 'f', 2).arg(s.bestMhz, 0, 'f', 3);
            line += s.hasBandwidth ? QString(", 2:1 over %1 kHz (%2 to %3 MHz)").arg(s.bandwidthKhz, 0, 'f', 0).arg(s.lowMhz, 0, 'f', 3).arg(s.highMhz, 0, 'f', 3)
                                   : QString(", never under 2:1");
        }
        _multiResults << line;
        _multiBandLabel->setText(QString("Multi-band run in progress (%1 band(s) to go)\n%2").arg(_bandQueue.size()).arg(_multiResults.join("\n")));
    }
}

void AntennaAnalyzerWindow::UpdateMarker() {
    if (!_running) _chart->SetMarkerMhz(_mainWindow->Rx1Mhz());   // during a sweep it stays on the frequency you came from
}

// Which way to trim, aiming at the frequency you were on when the sweep started.
void AntennaAnalyzerWindow::UpdateTrimAdvice() {
    const auto s = hl2::antenna::SummariseSweep(CurrentSweep());
    if (!s.valid || _operatingMhz < _startMhzSpin->value() || _operatingMhz > _stopMhzSpin->value()) {
        _trimLabel->setText(s.valid ? "Trim advice: tune to the frequency you use, inside the range, before sweeping." : QString());
    } else if (s.bestMhz <= _sweepPoints.front().x() + 1e-6 || s.bestMhz >= _sweepPoints.back().x() - 1e-6) {
        _trimLabel->setText("Trim advice: the lowest SWR is at the end of the range, so the resonance may be outside it. Widen the sweep.");
    } else if (s.bestSwr > 3.0) {
        _trimLabel->setText("Trim advice: none, as nothing here is under 3:1. This does not look like the antenna's resonance.");
    } else {
        _trimLabel->setText(_mainWindow->DesignerTrimAdvice(_operatingMhz, s.bestMhz));
    }
}

void AntennaAnalyzerWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    _mainWindow->QueueHudSuspensionUpdate();   // every HUD is off while this window is open
    RefreshPrediction();   // the Designer may have changed since the analyzer was last open
    UpdateMarker();
    _markerTimer->start();
}

void AntennaAnalyzerWindow::hideEvent(QHideEvent* event) {
    QMainWindow::hideEvent(event);
    _markerTimer->stop();
    _mainWindow->QueueHudSuspensionUpdate();
}

QString AntennaAnalyzerWindow::ComputeBandwidthReport() const {
    if (_sweepPoints.empty()) return QString();
    constexpr double kThreshold = 2.0; // conventional "usable" SWR threshold
    // The unbroken stretch around the best point (edges interpolated), so a second dip elsewhere does not widen it.
    const auto s = hl2::antenna::SummariseSweep(CurrentSweep(), kThreshold);
    if (!s.hasBandwidth) return QString("No points under %1:1 in this sweep").arg(kThreshold, 0, 'f', 1);
    if (s.bandwidthKhz < 0.5) {
        return QString("Under %1:1 at only %2 MHz (widen the sweep to see the full bandwidth)").arg(kThreshold, 0, 'f', 1).arg(s.bestMhz, 0, 'f', 3);
    }
    return QString("Under %1:1 from %2 to %3 MHz (%4 kHz)").arg(kThreshold, 0, 'f', 1).arg(s.lowMhz, 0, 'f', 3).arg(s.highMhz, 0, 'f', 3).arg(s.bandwidthKhz, 0, 'f', 0);
}

} // namespace hl2::gui
