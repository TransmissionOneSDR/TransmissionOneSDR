#include "beacon_window.hpp"
#include "window_options_menu.hpp"

#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QTableWidget>
#include <QTimeZone>
#include <QTimer>
#include <QVBoxLayout>
#include <cmath>

#include "beacon_map_widget.hpp"
#include "hl2/beacon/ncdxf.hpp"
#include "hl2/logbook/geo_math.hpp"
#include "hl2/logbook/heard_report.hpp"
#include "table_look_board.hpp"
#include "theme.hpp"
#include <QMenu>
#include "window_placement.hpp"

namespace hl2::gui {

namespace {

constexpr size_t kMaxLogRows = 300;

std::optional<std::pair<double, double>> HomeFromSettings() {
    QSettings settings;
    if (settings.contains("stats/homeLat") && settings.contains("stats/homeLon")) {
        return std::make_pair(settings.value("stats/homeLat").toDouble(), settings.value("stats/homeLon").toDouble());
    }
    return std::nullopt;
}

QString DistanceText(const hl2::beacon::Beacon& beacon) {
    const auto home = HomeFromSettings();
    const auto there = hl2::logbook::MaidenheadCentre(std::string(beacon.grid));
    if (!home || !there) return "-";
    const double km = hl2::logbook::HaversineKm(home->first, home->second, there->first, there->second);
    const double bearing = hl2::logbook::InitialBearingDeg(home->first, home->second, there->first, there->second);
    return QString("%1 km, %2\xC2\xB0").arg(std::llround(km)).arg(std::llround(bearing));
}

QString BeaconText(int beaconIndex) {
    const auto& b = hl2::beacon::kBeacons[static_cast<size_t>(beaconIndex)];
    return QString("%1%2").arg(QString::fromUtf8(b.call.data(), static_cast<int>(b.call.size())), b.reportedOff ? " (reported off)" : "");
}

QString PlaceText(int beaconIndex) {
    const auto& b = hl2::beacon::kBeacons[static_cast<size_t>(beaconIndex)];
    return QString::fromUtf8(b.place.data(), static_cast<int>(b.place.size()));
}

}  // namespace

BeaconWindow::BeaconWindow(QWidget* parent) : QMainWindow(parent) {
    EnableWindowOptionsMenu(this, {true, {}, {}, true, {}, {}, [this](QMenu& menu) { if (_map) _map->AddLookMenu(menu); if (_lookBoard) _lookBoard->AddLookMenu(menu); }});   // right-click: this window's tick boxes and drop-downs
    OfferHudInOptionsMenu(this, "beacon");
    setWindowTitle("Transmission One SDR - Beacon Monitor");
    MarkAsPanel(this);
    setStyleSheet(PanelStyleSheet());
    resize(900, 860);

    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);

    _clock = new QLabel(central);
    layout->addWidget(_clock);

    _schedule = new QTableWidget(5, 7, central);
    _schedule->setHorizontalHeaderLabels({"Frequency", "On air now", "Where", "From you", "Next", "Last heard here", ""});
    _schedule->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _schedule->setSelectionMode(QAbstractItemView::NoSelection);
    _schedule->verticalHeader()->setVisible(false);
    _schedule->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    _schedule->horizontalHeader()->setSectionResizeMode(6, QHeaderView::ResizeToContents);
    _schedule->setMaximumHeight(210);
    for (int f = 0; f < 5; ++f) {
        auto* tune = new QPushButton("Tune", _schedule);
        connect(tune, &QPushButton::clicked, this, [this, f] { emit TuneRequested(hl2::beacon::kFrequenciesHz[static_cast<size_t>(f)]); });
        _schedule->setCellWidget(f, 6, tune);
    }
    layout->addWidget(_schedule);

    _receiverCombo = new QComboBox(central);
    _receiverCombo->addItem("RX1", 1);
    _receiverCombo->addItem("RX2", 2);
    _receiverCombo->setCurrentIndex(std::max(0, _receiverCombo->findData(QSettings().value("beaconWindow/receiver", 1).toInt())));
    connect(_receiverCombo, &QComboBox::currentIndexChanged, this, [this](int) { QSettings().setValue("beaconWindow/receiver", _receiverCombo->currentData().toInt()); });
    _receiverCombo->setProperty("optionsMenuText", "Use receiver");
    MoveToOptionsMenu(_receiverCombo);

    auto* listenRow = new QHBoxLayout();
    _listenCheck = new QCheckBox("Listen automatically", central);
    MoveToOptionsMenu(_listenCheck);
    QSettings settings;
    for (int f = 0; f < 5; ++f) {
        _frequencyChecks[static_cast<size_t>(f)] = new QCheckBox(QString::number(hl2::beacon::kFrequenciesHz[static_cast<size_t>(f)] / 1e6, 'f', 3), central);
        _frequencyChecks[static_cast<size_t>(f)]->setChecked(settings.value(QString("beaconWindow/freq%1").arg(f), true).toBool());
        _frequencyChecks[static_cast<size_t>(f)]->setProperty("optionsMenuText", "Listen on " + _frequencyChecks[static_cast<size_t>(f)]->text() + " MHz");
        MoveToOptionsMenu(_frequencyChecks[static_cast<size_t>(f)]);
        connect(_frequencyChecks[static_cast<size_t>(f)], &QCheckBox::toggled, this, [f](bool on) { QSettings().setValue(QString("beaconWindow/freq%1").arg(f), on); });
    }
    listenRow->addWidget(new QLabel("Heard if it rises", central));
    _riseSpin = new QDoubleSpinBox(central);
    _riseSpin->setRange(4.0, 30.0);
    _riseSpin->setSuffix(" dB");
    _riseSpin->setValue(settings.value("beaconWindow/riseDb", 8.0).toDouble());
    connect(_riseSpin, &QDoubleSpinBox::valueChanged, this, [](double v) { QSettings().setValue("beaconWindow/riseDb", v); });
    listenRow->addWidget(_riseSpin);
    listenRow->addStretch(1);
    layout->addLayout(listenRow);

    _summary = new QLabel(central);
    _summary->setWordWrap(true);
    layout->addWidget(_summary);

    _mapFrequencyCombo = new QComboBox(central);
    _mapFrequencyCombo->addItem("All frequencies", -1);
    for (int f = 0; f < 5; ++f) _mapFrequencyCombo->addItem(QString("%1 MHz").arg(hl2::beacon::kFrequenciesHz[static_cast<size_t>(f)] / 1e6, 0, 'f', 3), f);
    _mapFrequencyCombo->setProperty("optionsMenuText", "Map shows");
    MoveToOptionsMenu(_mapFrequencyCombo);
    _optionsLine = new QLabel(central);
    _optionsLine->setWordWrap(true);
    layout->addWidget(_optionsLine);
    connect(_receiverCombo, &QComboBox::currentIndexChanged, this, [this](int) { RefreshOptionsLine(); });
    connect(_mapFrequencyCombo, &QComboBox::currentIndexChanged, this, [this](int) { RefreshOptionsLine(); });
    _map = new BeaconMapWidget(central);
    _map->SetHome(HomeFromSettings());
    layout->addWidget(_map, 2);
    connect(_mapFrequencyCombo, &QComboBox::currentIndexChanged, this, [this](int) { _map->SetFrequencyFilter(_mapFrequencyCombo->currentData().toInt()); });

    _log = new QTableWidget(0, 6, central);
    _log->setHorizontalHeaderLabels({"Time (UTC)", "Frequency", "Beacon", "Where", "Rise", "Result"});
    _log->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _log->setSelectionBehavior(QAbstractItemView::SelectRows);
    _log->verticalHeader()->setVisible(false);
    _log->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    _log->setMinimumHeight(110);
    layout->addWidget(_log, 1);
    TableLookSpec lookSpec;   // the drawn looks of the heard-beacon log: the rise in dB is the bar
    lookSpec.settingsKey = "beaconWindow/look";
    lookSpec.title = 2;
    lookSpec.subtitle = {3};
    lookSpec.details = {0, 1, 5};
    lookSpec.meter = 4;
    lookSpec.meterMin = 0.0;
    lookSpec.meterMax = 30.0;
    lookSpec.emptyText = "No beacons logged yet. Tick \"Listen automatically\" to start.";
    _lookBoard = AttachTableLooks(_log, layout, lookSpec);
    setCentralWidget(central);

    connect(_listenCheck, &QCheckBox::toggled, this, [this](bool on) {
        _receiverCombo->setEnabled(!on);   // the receiver is fixed while the listener runs
        RefreshOptionsLine();
        emit ListenToggled(on);
    });

    _timer = new QTimer(this);
    _timer->setInterval(250);
    connect(_timer, &QTimer::timeout, this, [this] { RefreshSchedule(); });

    if (settings.contains("beaconWindow/geometry")) restoreGeometry(settings.value("beaconWindow/geometry").toByteArray());
    KeepOnAScreen(this);
    RefreshSchedule();
    RefreshSummary();
    RefreshOptionsLine();
}

std::array<bool, 5> BeaconWindow::EnabledFrequencies() const {
    std::array<bool, 5> out{};
    for (size_t f = 0; f < 5; ++f) out[f] = _frequencyChecks[f]->isChecked();
    return out;
}

double BeaconWindow::MinimumRiseDb() const { return _riseSpin->value(); }

void BeaconWindow::SetListening(bool on) {
    const QSignalBlocker blocker(_listenCheck);
    _listenCheck->setChecked(on);
    _receiverCombo->setEnabled(!on);
    RefreshOptionsLine();
}

void BeaconWindow::RefreshOptionsLine() {
    _optionsLine->setText(QString("Listening: %1 - receiver %2 - map: %3 - right-click for options")
                              .arg(_listenCheck->isChecked() ? "on" : "off", _receiverCombo->currentText(), _mapFrequencyCombo->currentText()));
}

int BeaconWindow::Receiver() const { return _receiverCombo->currentData().toInt() == 2 ? 2 : 1; }

bool BeaconWindow::IsListening() const { return _listenCheck->isChecked(); }

void BeaconWindow::SetReceiver(int receiver) {
    if (!_receiverCombo->isEnabled()) return;   // the listener is running: the receiver is fixed
    const int index = _receiverCombo->findData(receiver == 2 ? 2 : 1);
    if (index >= 0) _receiverCombo->setCurrentIndex(index);
}

void BeaconWindow::RequestListening(bool on) {
    if (_listenCheck->isChecked() != on) _listenCheck->setChecked(on);
}

QString BeaconWindow::LastHeardText(int frequencyIndex) const {
    if (frequencyIndex < 0 || frequencyIndex >= 5) return QString();
    const auto& last = _lastHeard[static_cast<size_t>(frequencyIndex)];
    if (!last) return QString();
    return QString("%1  (%2, +%3 dB, %4)")
        .arg(BeaconText(last->beaconIndex))
        .arg(QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(last->timeUnix * 1000.0), QTimeZone::UTC).toString("HH:mm"))
        .arg(std::llround(last->riseDb))
        .arg(PlaceText(last->beaconIndex));
}

void BeaconWindow::RefreshSchedule() {
    const double now = QDateTime::currentMSecsSinceEpoch() / 1000.0;
    const int slot = hl2::beacon::SlotAt(now);
    const double into = hl2::beacon::SecondsIntoSlot(now);
    _clock->setText(QString("%1 UTC   -   slot %2 of 18, next change in %3 s")
                        .arg(QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(now * 1000.0), QTimeZone::UTC).toString("HH:mm:ss"))
                        .arg(slot + 1)
                        .arg(static_cast<int>(std::ceil(hl2::beacon::kSlotSeconds - into))));
    for (int f = 0; f < 5; ++f) {
        const int onAir = hl2::beacon::BeaconOnAir(f, slot);
        const int next = hl2::beacon::BeaconOnAir(f, (slot + 1) % hl2::beacon::kSlotsPerCycle);
        QString heard = "-";
        if (const auto& last = _lastHeard[static_cast<size_t>(f)]) {
            heard = QString("%1  (%2, +%3 dB, %4)")
                        .arg(BeaconText(last->beaconIndex))
                        .arg(QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(last->timeUnix * 1000.0), QTimeZone::UTC).toString("HH:mm"))
                        .arg(std::llround(last->riseDb))
                        .arg(PlaceText(last->beaconIndex));
        }
        const QStringList cells = {QString("%1 MHz").arg(hl2::beacon::kFrequenciesHz[static_cast<size_t>(f)] / 1e6, 0, 'f', 3), BeaconText(onAir), PlaceText(onAir),
                                   DistanceText(hl2::beacon::kBeacons[static_cast<size_t>(onAir)]), BeaconText(next), heard};
        for (int c = 0; c < cells.size(); ++c) {
            auto* item = _schedule->item(f, c);
            if (!item) { item = new QTableWidgetItem(); _schedule->setItem(f, c, item); }
            if (item->text() != cells[c]) item->setText(cells[c]);
        }
    }
}

void BeaconWindow::AddResult(const hl2::beacon::BeaconResult& result) {
    _results.push_front(result);
    while (_results.size() > kMaxLogRows) _results.pop_back();
    if (result.heard) _lastHeard[static_cast<size_t>(result.frequencyIndex)] = result;
    _map->NoteResult(result);
    emit ResultAdded(result);

    _log->insertRow(0);
    const QStringList cells = {QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(result.timeUnix * 1000.0), QTimeZone::UTC).toString("HH:mm:ss"),
                               QString("%1").arg(hl2::beacon::kFrequenciesHz[static_cast<size_t>(result.frequencyIndex)] / 1e6, 0, 'f', 3), BeaconText(result.beaconIndex),
                               PlaceText(result.beaconIndex), QString("+%1 dB").arg(std::llround(result.riseDb)), result.heard ? "Heard" : "-"};
    for (int c = 0; c < cells.size(); ++c) {
        auto* item = new QTableWidgetItem(cells[c]);
        if (result.heard) item->setForeground(QColor("#3ddc5c"));
        _log->setItem(0, c, item);
    }
    while (_log->rowCount() > static_cast<int>(kMaxLogRows)) _log->removeRow(_log->rowCount() - 1);
    RefreshSummary();
}

void BeaconWindow::RefreshSummary() {
    if (_results.empty()) {
        _summary->setText("Right-click and choose \"Listen automatically\" to let RX1 step through the beacon frequencies. Results appear below; the summary shows, "
                          "per frequency, how many beacons were heard of those listened to in the last 30 minutes.");
        return;
    }
    const double now = QDateTime::currentMSecsSinceEpoch() / 1000.0;
    QStringList parts;
    for (int f = 0; f < 5; ++f) {
        int listened = 0, heard = 0;
        for (const auto& r : _results) {
            if (r.frequencyIndex != f || now - r.timeUnix > 30 * 60) continue;
            ++listened;
            heard += r.heard ? 1 : 0;
        }
        if (listened > 0) parts << QString("%1 MHz: %2 of %3 heard").arg(hl2::beacon::kFrequenciesHz[static_cast<size_t>(f)] / 1e6, 0, 'f', 3).arg(heard).arg(listened);
    }
    _summary->setText(parts.isEmpty() ? "Nothing listened to in the last 30 minutes." : "Last 30 minutes - " + parts.join("   |   "));
}

void BeaconWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    _map->SetHome(HomeFromSettings());   // picks up a location set since the window was built
    _timer->start();
    RefreshSchedule();
}

void BeaconWindow::closeEvent(QCloseEvent* event) {
    QSettings().setValue("beaconWindow/geometry", saveGeometry());
    _timer->stop();
    if (_listenCheck->isChecked()) _listenCheck->setChecked(false);   // closing the window stops the listening (and puts RX1 back)
    event->ignore();
    hide();
}

} // namespace hl2::gui
