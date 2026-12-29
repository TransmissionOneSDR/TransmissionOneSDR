#include "dx_cluster_panel.hpp"
#include "rotator_pointing.hpp"
#include "hl2/dxcluster/log_servers.hpp"
#include "hl2/logbook/dxcc_lookup.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <thread>

#include <QAbstractItemView>
#include <QBrush>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMessageBox>
#include <QMetaObject>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QStringList>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTimer>
#include <QVBoxLayout>

#include "hl2/dxcluster/spot_status.hpp"
#include "hl2/logbook/qso_repository.hpp"
#include "main_window.hpp"
#include "table_data.hpp"
#include "theme.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

using namespace hl2::dxcluster;
using namespace hl2::logbook;

namespace hl2::gui {

namespace {

std::string Trim(const std::string& s) {
    size_t begin = s.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) return "";
    size_t end = s.find_last_not_of(" \t\r\n");
    return s.substr(begin, end - begin + 1);
}

std::string ToUpperCopy(const std::string& s) {
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return out;
}

QTableWidgetItem* MakeReadOnlyItem(const QString& text) {
    auto* item = new QTableWidgetItem(text);
    item->setFlags(item->flags() & ~Qt::ItemIsEditable);
    return item;
}

// (The spot-mode -> RxMode mapping that lived here is now the shared RxModeForSpot, radio_constants.hpp - reached via
// MainWindow::TouchSetRxModeForSpot, 2026-09-25.)

/// Fire-and-forget alert tone - a detached thread so the ~150ms
/// Win32 Beep() call never blocks the GUI thread.
void PlayAlertBeep([[maybe_unused]] int freqHz) {
#ifdef _WIN32
    std::thread([freqHz] { ::Beep(static_cast<DWORD>(freqHz), 150); }).detach();
#endif
}

constexpr std::chrono::minutes kAlertCooldown{10};
constexpr std::chrono::seconds kAutoTuneCooldown{3};

} // namespace

DxClusterPanel::DxClusterPanel(MainWindow* mainWindow, QsoRepository* repo, QWidget* parent)
    : QWidget(parent), _mainWindow(mainWindow), _repo(repo), _manager(std::make_unique<ClusterManager>()) {
    LoadSettingsSeededIfMissing();
    BuildUi();

    // ClusterManager's callbacks fire on a ClusterConnection's own
    // background io-thread - marshal every one onto the Qt GUI thread
    // before touching any widget, same discipline main_window.cpp already
    // applies to RadioSession's own callbacks (QMetaObject::invokeMethod
    // + Qt::QueuedConnection).
    _manager->OnStatusChanged([this](ClusterConnection&) {
        QMetaObject::invokeMethod(this, [this] { OnStatusChangedUi(); }, Qt::QueuedConnection);
    });
    _manager->OnSpotReceived([this](const Spot& spot) {
        QMetaObject::invokeMethod(this, [this, spot] { OnSpotReceivedUi(spot); }, Qt::QueuedConnection);
    });
    _manager->OnRawTextReceived([this](const std::string& hostPort, const std::string& text) {
        QMetaObject::invokeMethod(this, [this, hostPort, text] { OnRawTextReceivedUi(hostPort, text); }, Qt::QueuedConnection);
    });

    SetActiveLog("ham");
    UpdateConnectionChips();
    UpdateStatusBadge();
    RenderSpotTable();

    _pruneTimer = new QTimer(this);
    _pruneTimer->setInterval(5000);
    connect(_pruneTimer, &QTimer::timeout, this, &DxClusterPanel::PruneOldSpots);
    _pruneTimer->start();
}

DxClusterPanel::~DxClusterPanel() { Shutdown(); }

void DxClusterPanel::Shutdown() {
    if (_pruneTimer) _pruneTimer->stop();
    if (_manager) _manager->DisconnectAll();
}

void DxClusterPanel::LoadSettingsSeededIfMissing() {
    QSettings settings;

    // First-run seed with the user's own REAL saved server lists/
    // callsigns/preferences (see the project plan's own remarks) - only
    // written if the key doesn't already exist, never overwriting
    // anything the user later changes here.
    if (!settings.contains("dxcluster/hamServers")) {
        settings.setValue(
            "dxcluster/hamServers", QStringList{
                                         "dxspider.co.uk:7300", "gb7djk.dxcluster.net:7300", "gb7mbc.dxcluster.net:7300",
                                         "dxc.mx0nca.uk:7373", "dxc.pa4ps.nl:7300", "spider.pe1rdw.net:7300", "ea5wa.net:7300",
                                         "ea4ure.com:7300", "dxfun.com:8000", "dx.da0bcc.de:7300", "jn1nop.dxcluster.net:7300",
                                         "dx.w1nr.net:7300", "dxc.wb3ffv.us:7300", "dxc.wa9pie.net:8000", "w3lpl.net:7373"});
    }
    if (!settings.contains("dxcluster/11mServers")) {
        settings.setValue("dxcluster/11mServers", QStringList{"cb.crx.cloud:7500", "dxc.ai9t.com:7373"});
    }
    // No default callsign (2026-09-25): a cluster login must use the operator's OWN callsign, so it starts blank and
    // the panel will not connect until one is entered and saved (see LoginCallsign / OnConnectClicked).
    if (!settings.contains("dxcluster/spotLifetimeMin")) settings.setValue("dxcluster/spotLifetimeMin", 30);
    if (!settings.contains("dxcluster/autoTuneEnabled")) settings.setValue("dxcluster/autoTuneEnabled", false);
    if (!settings.contains("dxcluster/showRaw")) settings.setValue("dxcluster/showRaw", false);
    if (!settings.contains("dxcluster/neededAlertEnabled")) settings.setValue("dxcluster/neededAlertEnabled", true);
    if (!settings.contains("dxcluster/newCallAlertEnabled")) settings.setValue("dxcluster/newCallAlertEnabled", true);

    _hamServers.clear();
    for (const QString& s : settings.value("dxcluster/hamServers").toStringList()) _hamServers.push_back(s.toStdString());
    _elevenMServers.clear();
    for (const QString& s : settings.value("dxcluster/11mServers").toStringList()) _elevenMServers.push_back(s.toStdString());

    _hamCallsign = settings.value("dxcluster/hamCallsign").toString().toStdString();
    _elevenMCallsign = settings.value("dxcluster/11mCallsign").toString().toStdString();
    _spotLifetimeMin = settings.value("dxcluster/spotLifetimeMin").toInt();
    _autoTuneEnabled = settings.value("dxcluster/autoTuneEnabled").toBool();
    _showRaw = settings.value("dxcluster/showRaw").toBool();
    _neededAlertEnabled = settings.value("dxcluster/neededAlertEnabled").toBool();
    _alertSoundEnabled = settings.value("dxcluster/alertSoundEnabled", true).toBool();
    _hamAlertsEnabled = settings.value("dxcluster/hamAlertsEnabled", false).toBool();
    _newCallAlertEnabled = settings.value("dxcluster/newCallAlertEnabled").toBool();
}

void DxClusterPanel::SaveServerList(const std::string& logKey, const std::vector<std::string>& servers) {
    QStringList list;
    for (const auto& s : servers) list << QString::fromStdString(s);
    QSettings settings;
    settings.setValue(logKey == "11m" ? "dxcluster/11mServers" : "dxcluster/hamServers", list);
}

std::vector<std::string>& DxClusterPanel::ActiveSavedServers() { return _activeLog == "11m" ? _elevenMServers : _hamServers; }

void DxClusterPanel::BuildUi() {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);

    // --- My Callsign ---
    auto* callGroup = new QGroupBox("DX Cluster", this);
    auto* callLayout = new QVBoxLayout(callGroup);
    _statusBadge = new QLabel("OFFLINE", callGroup);
    _statusBadge->setObjectName("sectionLabel");
    callLayout->addWidget(_statusBadge);

    auto* callRow = new QWidget(callGroup);
    auto* callRowLayout = new QHBoxLayout(callRow);
    callRowLayout->setContentsMargins(0, 0, 0, 0);
    _callsignLabel = new QLabel("My Callsign (Ham):", callRow);
    callRowLayout->addWidget(_callsignLabel);
    _myCallBox = new QLineEdit(callRow);
    _myCallBox->setAccessibleName("Cluster callsign");   // picks its tooltip
    callRowLayout->addWidget(_myCallBox, 1);
    _saveCallButton = new QPushButton("Save", callRow);
    connect(_saveCallButton, &QPushButton::clicked, this, &DxClusterPanel::OnSaveCallClicked);
    callRowLayout->addWidget(_saveCallButton);
    callLayout->addWidget(callRow);

    _alertToastLabel = new QLabel(callGroup);
    _alertToastLabel->setWordWrap(true);
    _alertToastLabel->setStyleSheet(QString("color: %1; font-weight: 600;").arg(AccentLightColorFor(this).name()));
    _alertToastLabel->setVisible(false);
    callLayout->addWidget(_alertToastLabel);

    root->addWidget(callGroup);

    // --- Servers ---
    auto* serverGroup = new QGroupBox(this);
    auto* serverLayout = new QVBoxLayout(serverGroup);
    _serverListLabel = new QLabel("Telnet Servers (Ham):", serverGroup);
    serverLayout->addWidget(_serverListLabel);

    auto* dropdownRow = new QWidget(serverGroup);
    auto* dropdownRowLayout = new QHBoxLayout(dropdownRow);
    dropdownRowLayout->setContentsMargins(0, 0, 0, 0);
    _serverDropdown = new QComboBox(dropdownRow);
    connect(_serverDropdown, &QComboBox::currentTextChanged, this, [this](const QString& text) {
        if (!text.isEmpty()) _customServerBox->setText(text);
    });
    dropdownRowLayout->addWidget(_serverDropdown, 1);
    _deleteServerButton = new QPushButton("Delete", dropdownRow);
    connect(_deleteServerButton, &QPushButton::clicked, this, &DxClusterPanel::OnDeleteServerClicked);
    dropdownRowLayout->addWidget(_deleteServerButton);
    serverLayout->addWidget(dropdownRow);

    auto* customRow = new QWidget(serverGroup);
    auto* customRowLayout = new QHBoxLayout(customRow);
    customRowLayout->setContentsMargins(0, 0, 0, 0);
    _customServerBox = new QLineEdit(customRow);
    _customServerBox->setAccessibleName("Cluster server address");   // picks its tooltip
    _customServerBox->setPlaceholderText("host:port");
    connect(_customServerBox, &QLineEdit::returnPressed, this, &DxClusterPanel::OnAddConnectClicked);
    customRowLayout->addWidget(_customServerBox, 1);
    _addConnectButton = new QPushButton("Add+Connect", customRow);
    connect(_addConnectButton, &QPushButton::clicked, this, &DxClusterPanel::OnAddConnectClicked);
    customRowLayout->addWidget(_addConnectButton);
    serverLayout->addWidget(customRow);

    auto* connectRow = new QWidget(serverGroup);
    auto* connectRowLayout = new QHBoxLayout(connectRow);
    connectRowLayout->setContentsMargins(0, 0, 0, 0);
    _connectButton = new QPushButton("Connect", connectRow);
    connect(_connectButton, &QPushButton::clicked, this, &DxClusterPanel::OnConnectClicked);
    connectRowLayout->addWidget(_connectButton);
    _connectAllButton = new QPushButton("Connect All", connectRow);
    connect(_connectAllButton, &QPushButton::clicked, this, &DxClusterPanel::OnConnectAllClicked);
    connectRowLayout->addWidget(_connectAllButton);
    _disconnectAllButton = new QPushButton("Disconnect All", connectRow);
    connect(_disconnectAllButton, &QPushButton::clicked, this, &DxClusterPanel::OnDisconnectAllClicked);
    connectRowLayout->addWidget(_disconnectAllButton);
    serverLayout->addWidget(connectRow);

    _connectionList = new QListWidget(serverGroup);
    _connectionList->setFixedHeight(90);
    _connectionList->setSelectionMode(QAbstractItemView::NoSelection);
    serverLayout->addWidget(_connectionList);

    root->addWidget(serverGroup);

    // --- Filters ---
    auto* filterGroup = new QGroupBox("Filters", this);
    auto* filterLayout = new QHBoxLayout(filterGroup);
    _bandFilterCombo = new QComboBox(filterGroup);
    _bandFilterCombo->setAccessibleName("Spot band filter");   // picks its tooltip
    _bandFilterCombo->addItems({"ALL", "160M", "80M", "40M", "30M", "20M", "17M", "15M", "12M", "11M", "10M", "OTH"});
    connect(_bandFilterCombo, &QComboBox::currentTextChanged, this, [this] { OnFilterChanged(); });
    filterLayout->addWidget(_bandFilterCombo);
    _modeFilterCombo = new QComboBox(filterGroup);
    _modeFilterCombo->setAccessibleName("Spot mode filter");   // picks its tooltip
    _modeFilterCombo->addItems({"ALL", "USB", "LSB", "AM", "FM", "CW", "FT8", "FT4", "RTTY", "WSPR", "JT65", "JT9", "PSK", "DIGI"});
    connect(_modeFilterCombo, &QComboBox::currentTextChanged, this, [this] { OnFilterChanged(); });
    filterLayout->addWidget(_modeFilterCombo);
    _callFilterBox = new QLineEdit(filterGroup);
    _callFilterBox->setAccessibleName("Spot call filter");   // picks its tooltip
    _callFilterBox->setPlaceholderText("Call filter...");
    connect(_callFilterBox, &QLineEdit::textChanged, this, [this] { OnFilterChanged(); });
    filterLayout->addWidget(_callFilterBox, 1);
    root->addWidget(filterGroup);

    // --- Spot table ---
    _spotTable = new QTableWidget(0, 9, this);
    _spotTable->setHorizontalHeaderLabels({"Time", "Age", "Call", "Freq", "Band", "Mode", "Spotter", "Comment", "Their time"});
    _spotTable->horizontalHeader()->moveSection(8, 3);   // shown beside the call; Comment stays last and takes the spare width
    _spotTable->horizontalHeaderItem(8)->setToolTip("The local time where the spotted station is. ~ is an estimate; a range means a large country. Grey line: dawn or dusk there, when long paths are often at their best.");
    _spotTable->verticalHeader()->setVisible(false);
    _spotTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _spotTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    _spotTable->setSelectionMode(QAbstractItemView::SingleSelection);
    _spotTable->horizontalHeader()->setStretchLastSection(true);
    _spotTable->setColumnWidth(2, 170);   // Call: a wider gap before the frequency (user, 2026-10-30)
    connect(_spotTable, &QTableWidget::cellDoubleClicked, this, &DxClusterPanel::OnTableDoubleClicked);
    AttachPointAntennaMenu(_spotTable, [this](int row) {
        PointSpec spec;
        if (row >= 0 && row < static_cast<int>(_displayedSpots.size())) {
            spec.call = QString::fromStdString(_displayedSpots[static_cast<size_t>(row)].dx);
            spec.band = QString::fromStdString(_displayedSpots[static_cast<size_t>(row)].band);
        }
        return spec;
    });
    root->addWidget(_spotTable, 1);

    _spotCountLabel = new QLabel(this);
    _spotCountLabel->setObjectName("captionLabel");
    root->addWidget(_spotCountLabel);

    // --- SH/DX + command ---
    auto* shdxRow = new QWidget(this);
    auto* shdxRowLayout = new QHBoxLayout(shdxRow);
    shdxRowLayout->setContentsMargins(0, 0, 0, 0);
    _shdxButton = new QPushButton("SH/DX", shdxRow);
    connect(_shdxButton, &QPushButton::clicked, this, &DxClusterPanel::OnShdxClicked);
    shdxRowLayout->addWidget(_shdxButton);
    _shdxCountBox = new QLineEdit("50", shdxRow);
    _shdxCountBox->setAccessibleName("SH/DX count");   // picks its tooltip
    _shdxCountBox->setFixedWidth(50);
    shdxRowLayout->addWidget(_shdxCountBox);
    _commandBox = new QLineEdit(shdxRow);
    _commandBox->setAccessibleName("Cluster command");   // picks its tooltip
    _commandBox->setPlaceholderText("Command (Enter sends to all)...");
    connect(_commandBox, &QLineEdit::returnPressed, this, &DxClusterPanel::OnCommandEntered);
    shdxRowLayout->addWidget(_commandBox, 1);
    root->addWidget(shdxRow);

    // --- Checkboxes + lifetime ---
    auto* optionsRow = new QWidget(this);
    auto* optionsRowLayout = new QHBoxLayout(optionsRow);
    optionsRowLayout->setContentsMargins(0, 0, 0, 0);
    _autoTuneCheck = new QCheckBox("Auto-tune", optionsRow);
    connect(_autoTuneCheck, &QCheckBox::toggled, this, &DxClusterPanel::OnAutoTuneToggled);
    optionsRowLayout->addWidget(_autoTuneCheck);
    _neededAlertCheck = new QCheckBox("Needed alert", optionsRow);
    connect(_neededAlertCheck, &QCheckBox::toggled, this, &DxClusterPanel::OnNeededAlertToggled);
    optionsRowLayout->addWidget(_neededAlertCheck);
    _newCallAlertCheck = new QCheckBox("New call alert", optionsRow);
    connect(_newCallAlertCheck, &QCheckBox::toggled, this, &DxClusterPanel::OnNewCallAlertToggled);
    optionsRowLayout->addWidget(_newCallAlertCheck);
    _alertSoundCheck = new QCheckBox("Alert sound", optionsRow);
    connect(_alertSoundCheck, &QCheckBox::toggled, this, &DxClusterPanel::OnAlertSoundToggled);
    optionsRowLayout->addWidget(_alertSoundCheck);
    _hamAlertsCheck = new QCheckBox("Ham spots", optionsRow);
    connect(_hamAlertsCheck, &QCheckBox::toggled, this, &DxClusterPanel::OnHamAlertsToggled);
    optionsRowLayout->addWidget(_hamAlertsCheck);
    _showRawCheck = new QCheckBox("Show raw", optionsRow);
    connect(_showRawCheck, &QCheckBox::toggled, this, &DxClusterPanel::OnShowRawToggled);
    optionsRowLayout->addWidget(_showRawCheck);
    optionsRowLayout->addStretch();
    optionsRowLayout->addWidget(new QLabel("Lifetime (min):", optionsRow));
    _lifetimeSpin = new QSpinBox(optionsRow);
    _lifetimeSpin->setRange(0, 999);
    connect(_lifetimeSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, &DxClusterPanel::OnLifetimeChanged);
    optionsRowLayout->addWidget(_lifetimeSpin);
    root->addWidget(optionsRow);

    _rawFeedBox = new QPlainTextEdit(this);
    _rawFeedBox->setAccessibleName("Cluster raw feed");   // picks its tooltip
    _rawFeedBox->setReadOnly(true);
    _rawFeedBox->setMaximumBlockCount(200);
    _rawFeedBox->setFixedHeight(100);
    root->addWidget(_rawFeedBox);

    // Apply loaded preferences to the widgets now that they all exist.
    _lifetimeSpin->setValue(_spotLifetimeMin);
    _autoTuneCheck->setChecked(_autoTuneEnabled);
    _neededAlertCheck->setChecked(_neededAlertEnabled);
    _newCallAlertCheck->setChecked(_newCallAlertEnabled);
    _alertSoundCheck->setChecked(_alertSoundEnabled);
    _hamAlertsCheck->setChecked(_hamAlertsEnabled);
    _showRawCheck->setChecked(_showRaw);
    _rawFeedBox->setVisible(_showRaw);
}

void DxClusterPanel::SetActiveLog(const std::string& logKey) {
    const std::string previous = _activeLog;
    _activeLog = logKey == "11m" ? "11m" : "ham";
    QString label = _activeLog == "11m" ? "11m/CB" : "Ham";
    _callsignLabel->setText(QString("My Callsign (%1):").arg(label));
    _serverListLabel->setText(QString("Telnet Servers (%1):").arg(label));
    _myCallBox->setText(QString::fromStdString(_activeLog == "11m" ? _elevenMCallsign : _hamCallsign));
    RenderServerDropdown();
    if (_activeLog != previous) emit ActiveLogChanged(QString::fromStdString(_activeLog));   // not on every retune: the maps would clear and replay each time
}

void DxClusterPanel::RenderServerDropdown() {
    QString current = _serverDropdown->currentText();
    _serverDropdown->blockSignals(true);
    _serverDropdown->clear();
    for (const auto& s : ActiveSavedServers()) _serverDropdown->addItem(QString::fromStdString(s));
    _serverDropdown->blockSignals(false);

    bool restored = false;
    for (const auto& s : ActiveSavedServers()) {
        if (QString::fromStdString(s) == current) {
            _serverDropdown->setCurrentText(current);
            restored = true;
            break;
        }
    }
    // Default to the first saved server so the box shows a real entry
    // rather than sitting blank (an empty ComboBox reads as "the
    // servers didn't come across" even when populated).
    if (!restored && _serverDropdown->count() > 0) _serverDropdown->setCurrentIndex(0);
}

void DxClusterPanel::OnSaveCallClicked() {
    std::string call = ToUpperCopy(Trim(_myCallBox->text().toStdString()));
    if (call.empty()) return;
    QSettings settings;
    if (_activeLog == "11m") {
        _elevenMCallsign = call;
        settings.setValue("dxcluster/11mCallsign", QString::fromStdString(call));
    } else {
        _hamCallsign = call;
        settings.setValue("dxcluster/hamCallsign", QString::fromStdString(call));
    }
}

void DxClusterPanel::OnConnectClicked() {
    QString hp = _serverDropdown->currentText();
    if (hp.isEmpty()) {
        QMessageBox::information(this, "DX Cluster", "Select a server from the dropdown first");
        return;
    }
    if (LoginCallsign().empty()) {
        QMessageBox::information(this, "DX Cluster", "Enter your callsign first (then press Save) - cluster servers need it to log in.");
        return;
    }
    OnSaveCallClicked();   // the callsign used is kept for this log: the band switch and the next start-up use it
    ConnectTo(hp.toStdString());
}

void DxClusterPanel::OnConnectAllClicked() {
    auto& servers = ActiveSavedServers();
    if (servers.empty()) {
        QMessageBox::information(this, "DX Cluster", "No saved servers - add one first");
        return;
    }
    if (LoginCallsign().empty()) {
        QMessageBox::information(this, "DX Cluster", "Enter your callsign first (then press Save) - cluster servers need it to log in.");
        return;
    }
    OnSaveCallClicked();
    for (const auto& hp : servers) ConnectTo(hp);
}

void DxClusterPanel::ConnectAllSavedServers() {
    // See this method's own header remarks (dx_cluster_panel.hpp) for why
    // this is a silent-no-op-on-empty twin of OnConnectAllClicked rather
    // than just calling that slot directly.
    // The saved callsign only: this runs on every retune, and a callsign half typed in the box must not be logged in with.
    const std::string& call = _activeLog == "11m" ? _elevenMCallsign : _hamCallsign;
    if (call.empty()) return;
    for (const auto& hp : ActiveSavedServers()) _manager->ConnectOne(hp, call);
    UpdateConnectionChips();
    UpdateStatusBadge();
}

void DxClusterPanel::DisconnectOtherLogServers(const std::string& logKeyToKeep) {
    const auto& otherLogServers = (logKeyToKeep == "11m") ? _hamServers : _elevenMServers;
    const auto& keepServers = (logKeyToKeep == "11m") ? _elevenMServers : _hamServers;
    const std::string& call = (logKeyToKeep == "11m") ? _elevenMCallsign : _hamCallsign;
    std::vector<std::string> drop;   // collected first: DisconnectOne destroys the connection
    for (auto* conn : _manager->Connections()) {
        if (hl2::dxcluster::ShouldDropForLog(conn->HostPort(), conn->Call(), call, keepServers, otherLogServers)) drop.push_back(conn->HostPort());
    }
    for (const auto& hp : drop) _manager->DisconnectOne(hp);
    UpdateConnectionChips();
    UpdateStatusBadge();
}

void DxClusterPanel::OnDisconnectAllClicked() {
    _manager->DisconnectAll();
    UpdateConnectionChips();
    UpdateStatusBadge();
}

void DxClusterPanel::OnAddConnectClicked() {
    std::string hp = Trim(_customServerBox->text().toStdString());
    if (hp.empty()) {
        QMessageBox::information(this, "DX Cluster", "Enter a hostname:port");
        return;
    }
    hp = ClusterManager::NormalizeHostPort(hp);
    auto& servers = ActiveSavedServers();
    if (std::find(servers.begin(), servers.end(), hp) == servers.end()) {
        servers.push_back(hp);
        SaveServerList(_activeLog, servers);
        RenderServerDropdown();
    }
    _customServerBox->clear();
    _serverDropdown->setCurrentText(QString::fromStdString(hp));
    OnSaveCallClicked();
    ConnectTo(hp);
}

void DxClusterPanel::OnDeleteServerClicked() {
    QString hp = _serverDropdown->currentText();
    if (hp.isEmpty()) {
        QMessageBox::information(this, "DX Cluster", "Select a server to delete");
        return;
    }
    auto confirm = QMessageBox::question(
        this, "Delete server", QString("Remove %1 from saved servers?").arg(hp), QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);
    if (confirm != QMessageBox::Yes) return;

    auto& servers = ActiveSavedServers();
    std::string target = hp.toStdString();
    servers.erase(std::remove(servers.begin(), servers.end(), target), servers.end());
    SaveServerList(_activeLog, servers);
    RenderServerDropdown();
}

bool DxClusterPanel::HasAnySavedCallsign() {
    const QSettings settings;
    return !settings.value("dxcluster/hamCallsign").toString().trimmed().isEmpty() ||
           !settings.value("dxcluster/11mCallsign").toString().trimmed().isEmpty();
}

// The callsign to log in with: what is typed in the box, else the saved one for the active log. Empty if none has
// been entered - there is deliberately no built-in default (a login must use the operator's own callsign).
std::string DxClusterPanel::LoginCallsign() const {
    std::string call = ToUpperCopy(Trim(_myCallBox->text().toStdString()));
    if (call.empty()) call = _activeLog == "11m" ? _elevenMCallsign : _hamCallsign;
    return call;
}

void DxClusterPanel::ConnectTo(const std::string& hostPort) {
    const std::string call = LoginCallsign();
    if (call.empty()) return; // no callsign yet: never connect (the button handlers explain why; auto-connect stays silent)
    _manager->ConnectOne(hostPort, call);
    UpdateConnectionChips();
    UpdateStatusBadge();
}

void DxClusterPanel::OnStatusChangedUi() {
    UpdateConnectionChips();
    UpdateStatusBadge();
}

namespace {
QString ConnectionStateLabel(ClusterConnectionState state) {
    switch (state) {
        case ClusterConnectionState::Connecting: return "CONNECTING";
        case ClusterConnectionState::Connected: return "CONNECTED";
        case ClusterConnectionState::Live: return "LIVE";
        case ClusterConnectionState::Reconnecting: return "RECONNECTING";
        case ClusterConnectionState::Error: return "ERROR";
        case ClusterConnectionState::Failed: return "FAILED";
        case ClusterConnectionState::Disconnected: return "DISCONNECTED";
    }
    return "?";
}
QColor ConnectionStateColor(ClusterConnectionState state) {
    switch (state) {
        case ClusterConnectionState::Live: return QColor("#22c55e");
        case ClusterConnectionState::Error:
        case ClusterConnectionState::Failed: return QColor("#d94f3f");
        default: return QColor("#f59e0b");
    }
}
} // namespace

void DxClusterPanel::UpdateConnectionChips() {
    _connectionList->clear();
    auto connections = _manager->Connections();
    if (connections.empty()) {
        auto* item = new QListWidgetItem("No servers connected");
        item->setForeground(QColor("#9a9a9e"));
        _connectionList->addItem(item);
        return;
    }
    for (auto* conn : connections) {
        QString text = QString("● %1 [%2]").arg(QString::fromStdString(conn->HostPort()), ConnectionStateLabel(conn->State()));
        auto* item = new QListWidgetItem(text);
        item->setForeground(ConnectionStateColor(conn->State()));
        _connectionList->addItem(item);
    }
}

void DxClusterPanel::UpdateStatusBadge() {
    auto connections = _manager->Connections();
    int live = static_cast<int>(std::count_if(
        connections.begin(), connections.end(), [](auto* c) { return c->State() == ClusterConnectionState::Live; }));
    int total = static_cast<int>(connections.size());
    if (total == 0) {
        _statusBadge->setText("OFFLINE");
        _statusBadge->setStyleSheet("color: #d94f3f; font-weight: 600;");
        return;
    }
    _statusBadge->setText(QString("%1/%2 LIVE").arg(live).arg(total));
    _statusBadge->setStyleSheet(live > 0 ? "color: #22c55e; font-weight: 600;" : "color: #f59e0b; font-weight: 600;");
}

void DxClusterPanel::OnRawTextReceivedUi(std::string hostPort, std::string text) {
    if (!_showRaw) return;
    if (text.empty()) return;
    _rawFeedBox->appendPlainText(QString("[%1] %2").arg(QString::fromStdString(hostPort), QString::fromStdString(text)));
}

void DxClusterPanel::OnSpotReceivedUi(Spot spot) {
    // Asking a server for its latest spots sends ones already listed again: those are left as they are.
    const bool listed = std::any_of(_spots.begin(), _spots.end(), [&spot](const Spot& s) {
        return s.dx == spot.dx && s.spotter == spot.spotter && s.time == spot.time && std::abs(s.freqKhz - spot.freqKhz) < 0.5;
    });
    if (listed) return;
    // An older spot in such a reply goes in by its age (the list is newest first), and never retunes or sounds an alert.
    const auto now = std::chrono::system_clock::now();
    const int age = SpotParser::AgeMinutes(spot.time, now);
    const bool oldReply = std::chrono::steady_clock::now() < _refreshUntil && age > 2;
    auto at = _spots.begin();
    if (oldReply) at = std::find_if(_spots.begin(), _spots.end(), [&](const Spot& s) { return SpotParser::AgeMinutes(s.time, now) >= age; });
    _spots.insert(at, spot);
    ++_arrivedCount;
    if (_spots.size() > kMaxSpots) _spots.resize(kMaxSpots);

    RenderSpotTable();
    if (!oldReply) {
        MaybeAutoTune(spot);
        MaybeAlertNeeded(spot);
        MaybeAlertNewCall(spot);
    }
    emit SpotReceived(spot);
    emit SpotsChanged();
}

void DxClusterPanel::RefreshSpots() {
    const auto now = std::chrono::steady_clock::now();
    if (_lastRefreshAt == std::chrono::steady_clock::time_point{} || now - _lastRefreshAt >= std::chrono::seconds(20)) {
        _lastRefreshAt = now;
        _refreshUntil = now + std::chrono::seconds(15);
        std::vector<std::string> dropped;
        for (auto* conn : _manager->Connections()) {
            const auto state = conn->State();
            if (state == ClusterConnectionState::Failed || state == ClusterConnectionState::Error ||
                state == ClusterConnectionState::Disconnected)
                dropped.push_back(conn->HostPort());
        }
        for (const auto& hostPort : dropped) {
            _manager->DisconnectOne(hostPort);
            ConnectTo(hostPort);
        }
        _manager->SendToAll("sh/dx/30");   // servers not logged in yet ignore this and send their spots as they log in
    }
    PruneOldSpots();   // drops expired spots, then redraws the tables, the receiver lists and the spectrum spots
}

void DxClusterPanel::PruneOldSpots() {
    if (_spotLifetimeMin > 0) {
        auto cutoff = std::chrono::system_clock::now() - std::chrono::minutes(_spotLifetimeMin);
        _spots.erase(std::remove_if(_spots.begin(), _spots.end(), [cutoff](const Spot& s) { return s.timestamp < cutoff; }), _spots.end());
    }
    RenderSpotTable();
    emit SpotsChanged();
}

SpotStatusResult DxClusterPanel::GetSpotStatus(const Spot& spot) const {
    std::string key = ToUpperCopy(spot.dx) + "|" + ToUpperCopy(spot.band);
    auto now = std::chrono::steady_clock::now();
    auto it = _spotStatusCache.find(key);
    if (it != _spotStatusCache.end() && now - it->second.second < kSpotStatusCacheTtl) {
        return it->second.first;
    }
    auto result = SpotStatus::Evaluate(*_repo, spot.dx, spot.band);
    _spotStatusCache[key] = {result, now};
    return result;
}

std::string DxClusterPanel::RowColorHex(const Spot& spot) const {
    if (!_repo) return "#c026d3";
    return GetSpotStatus(spot).ColorHex();
}

tabledata::DxFilter DxClusterPanel::CurrentFilter() const {
    return {_bandFilterCombo->currentText(), _modeFilterCombo->currentText(), _callFilterBox->text()};
}

void DxClusterPanel::RenderSpotTable() {
    const tabledata::DxFilter filter = CurrentFilter();

    std::vector<Spot> filtered;
    filtered.reserve(_spots.size());
    for (const auto& s : _spots) {
        if (!tabledata::DxSpotMatches(s, filter)) continue;
        filtered.push_back(s);
        if (filtered.size() >= kMaxDisplayedSpots) break;
    }

    _displayedSpots = filtered;

    // Spectrum spot overlay, 2026-08-27 (user: "option to have live spots
    // on the spectrum display above the signal traces... callsign/flag
    // shown") - pushes the FULL unfiltered _spots (not `filtered`, which
    // respects this panel's own band/mode/call filters that shouldn't
    // constrain what the spectrum shows) every time this method runs -
    // both from a new spot arriving (OnSpotReceivedUi) and from the 5s
    // prune tick (PruneOldSpots) - so MainWindow always has a current
    // snapshot with no separate getter or signal-connection dance
    // needed. _mainWindow is already a member here (the existing
    // TouchTuneToFrequencyMhz retune path), reused directly.
    if (_mainWindow) _mainWindow->OnDxClusterSpotsUpdated(_spots);

    _spotTable->setRowCount(static_cast<int>(filtered.size()));
    auto now = std::chrono::system_clock::now();
    for (int row = 0; row < static_cast<int>(filtered.size()); row++) {
        const Spot& s = filtered[static_cast<size_t>(row)];
        QColor color(QString::fromStdString(RowColorHex(s)));
        color.setAlpha(40);
        QBrush bg(color);

        auto setCell = [&](int col, const QString& text) {
            auto* item = MakeReadOnlyItem(text);
            item->setBackground(bg);
            _spotTable->setItem(row, col, item);
        };
        const QStringList cells = tabledata::DxSpotCells(s, now);
        for (int col = 0; col < cells.size(); ++col) setCell(col, cells[col]);
    }

    _spotCountLabel->setText(_spots.empty() ? "" : QString("%1 spots").arg(_spots.size()));
}

void DxClusterPanel::OnTableDoubleClicked(int row, int /*column*/) {
    if (row < 0 || row >= static_cast<int>(_displayedSpots.size())) return;
    ActivateSpot(_displayedSpots[static_cast<size_t>(row)]);
}

// The double-click action, shared with the DX spots list on a HUD: tune to the spot, then get the logbook entry ready for the contact.
void DxClusterPanel::ActivateSpot(const Spot& spot) {
    TuneTo(spot);
    if (_mainWindow) _mainWindow->PrefillLogbookForSpot(spot.dx);
}

void DxClusterPanel::TuneTo(const Spot& spot) {
    // The SAME existing frequency/mode-set path every other retune source
    // in this app already uses (TouchTuneToFrequencyMhz/TouchSetRxMode -
    // see main_window.hpp's own public touch-console surface) - not a new
    // tuning mechanism, and never touches TX (TouchTuneToFrequencyMhz only
    // calls SetReceiverFrequency(1,...)+SyncTxFrequency, the same RX1
    // retune every VFO-favorite/band-select/spectrum-click already does).
    if (!_mainWindow) return;
    // Plausibility check, audit finding 2026-08-29 - Spot::freqKhz
    // defaults to 0.0, and this same method is called unattended from
    // MaybeAutoTune for every live spot when Auto-tune is enabled (no
    // operator at the console to notice/undo a bad retune). Bounds match
    // this app's own real frequency range (_frequencyEdit's
    // QDoubleValidator(0.0, 60.0) MHz elsewhere in this file) - a spot
    // outside that range can't be a real tunable frequency regardless of
    // how it got here (a malformed/truncated line, or any future spot
    // source that doesn't go through SpotParser's own regex validation).
    if (!tabledata::SpotTunable(spot)) return;
    _mainWindow->TouchTuneToFrequencyMhz(spot.freqKhz / 1000.0);
    _mainWindow->TouchSetRxModeForSpot(QString::fromStdString(spot.mode)); // never pulls USB/LSB into a digital mode, see RxModeForSpot
}

void DxClusterPanel::MaybeAutoTune(const Spot& spot) {
    if (!_autoTuneEnabled) return;
    // Unattended retunes never happen mid-transmission: a retune also moves the TX frequency (same "Transmitting" flag the alert sound uses).
    if (qApp->property("Transmitting").toBool()) return;
    auto now = std::chrono::steady_clock::now();
    if (now - _lastAutoTuneAt < kAutoTuneCooldown) return;

    if (!tabledata::DxSpotMatches(spot, CurrentFilter())) return;

    _lastAutoTuneAt = now;
    TuneTo(spot);
}

void DxClusterPanel::MaybeAlertNeeded(const Spot& spot) {
    if (!_neededAlertEnabled || !_repo) return;
    const bool is11m = ToUpperCopy(spot.band) == "11M";
    if (!is11m && !_hamAlertsEnabled) return;
    auto status = AlertStatus(spot);
    if (status.needed != true || !status.country.has_value()) return;

    // 11m: one alert per entity per cooldown. Ham: per entity AND band (needed means "not worked on this band").
    const std::string key = is11m ? *status.country : *status.country + "|" + ToUpperCopy(spot.band);
    auto now = std::chrono::steady_clock::now();
    auto it = _neededAlertedEntities.find(key);
    if (it != _neededAlertedEntities.end() && now - it->second < kAlertCooldown) return;
    _neededAlertedEntities[key] = now;

    PlayAlertSound(880);
    _alertToastLabel->setText(QString::fromUtf8("\U0001F195 NEEDED: %1 — %2 (%3 MHz)")
                                   .arg(QString::fromStdString(spot.dx), QString::fromStdString(*status.country))
                                   .arg(spot.freqKhz / 1000.0, 0, 'f', 3));
    _alertToastLabel->setVisible(true);
    QTimer::singleShot(8000, this, [this] { _alertToastLabel->setVisible(false); });
}

void DxClusterPanel::MaybeAlertNewCall(const Spot& spot) {
    if (!_newCallAlertEnabled || !_repo) return;
    const bool is11m = ToUpperCopy(spot.band) == "11M";
    if (!is11m && !_hamAlertsEnabled) return;
    auto status = AlertStatus(spot);
    if (!status.country.has_value() || status.needed == true || status.callWorked != false) return;

    const std::string key = is11m ? spot.dx : spot.dx + "|" + ToUpperCopy(spot.band);
    auto now = std::chrono::steady_clock::now();
    auto it = _newCallAlertedCalls.find(key);
    if (it != _newCallAlertedCalls.end() && now - it->second < kAlertCooldown) return;
    _newCallAlertedCalls[key] = now;

    PlayAlertSound(660);
    _alertToastLabel->setText(QString::fromUtf8("\U0001F4E1 NEW CALLSIGN: %1 — %2 (%3 MHz)")
                                   .arg(QString::fromStdString(spot.dx), QString::fromStdString(*status.country))
                                   .arg(spot.freqKhz / 1000.0, 0, 'f', 3));
    _alertToastLabel->setVisible(true);
    QTimer::singleShot(8000, this, [this] { _alertToastLabel->setVisible(false); });
}

void DxClusterPanel::OnShdxClicked() {
    std::string n = Trim(_shdxCountBox->text().toStdString());
    _manager->SendToAll("SH/DX " + (n.empty() ? std::string("50") : n));
}

void DxClusterPanel::OnCommandEntered() {
    std::string cmd = Trim(_commandBox->text().toStdString());
    if (cmd.empty()) return;
    _manager->SendToAll(cmd);
    _commandBox->clear();
}

void DxClusterPanel::OnLifetimeChanged(int minutes) {
    if (minutes < 0) return;
    _spotLifetimeMin = minutes;
    QSettings settings;
    settings.setValue("dxcluster/spotLifetimeMin", minutes);
}

int DxClusterPanel::ConnectionCount() const { return static_cast<int>(_manager->Connections().size()); }

int DxClusterPanel::ConnectionsUp() const {
    int up = 0;
    for (const auto* connection : _manager->Connections()) {
        const auto state = connection->State();
        if (state == ClusterConnectionState::Connected || state == ClusterConnectionState::Live) ++up;
    }
    return up;
}

bool DxClusterPanel::AnyConnection() const {
    return !_manager->Connections().empty();
}

void DxClusterPanel::SetAutoTune(bool on) {
    if (_autoTuneCheck) _autoTuneCheck->setChecked(on);   // its toggled signal saves the setting
    else OnAutoTuneToggled(on);
}

void DxClusterPanel::OnAutoTuneToggled(bool checked) {
    _autoTuneEnabled = checked;
    QSettings settings;
    settings.setValue("dxcluster/autoTuneEnabled", checked);
}

void DxClusterPanel::OnNeededAlertToggled(bool checked) {
    _neededAlertEnabled = checked;
    QSettings settings;
    settings.setValue("dxcluster/neededAlertEnabled", checked);
}

SpotStatusResult DxClusterPanel::AlertStatus(const Spot& spot) const {
    if (ToUpperCopy(spot.band) == "11M") return GetSpotStatus(spot);
    if (!_hamAlertsEnabled || !_repo || spot.band.empty()) return {};
    // Ham band: judged against the ham log, same shape as SpotStatus::Evaluate does for 11m. Cached like GetSpotStatus (spots arrive fast).
    const std::string cacheKey = "HAM|" + ToUpperCopy(spot.dx) + "|" + ToUpperCopy(spot.band);
    auto now = std::chrono::steady_clock::now();
    auto cached = _spotStatusCache.find(cacheKey);
    if (cached != _spotStatusCache.end() && now - cached->second.second < kSpotStatusCacheTtl) return cached->second.first;

    SpotStatusResult result;
    const auto country = hl2::logbook::LookupCountry(spot.dx, spot.band);
    if (country.has_value()) {
        // The log stores bands upper-case ("20M") and compares them exactly, so ask for the same spelling.
        const std::string band = ToUpperCopy(spot.band);
        const auto entity = _repo->WorkedBefore("ham", country, band);
        const auto call = _repo->CallsignWorkedBefore("ham", spot.dx, band);
        result.country = country;
        result.needed = !entity.worked;
        result.callWorked = call.worked;
        result.state = result.needed.value() ? SpotState::Needed : (call.worked ? SpotState::Worked : SpotState::NewStation);
    }
    _spotStatusCache[cacheKey] = {result, now};
    return result;
}

void DxClusterPanel::OnHamAlertsToggled(bool checked) {
    _hamAlertsEnabled = checked;
    QSettings settings;
    settings.setValue("dxcluster/hamAlertsEnabled", checked);
}

void DxClusterPanel::OnAlertSoundToggled(bool checked) {
    _alertSoundEnabled = checked;
    QSettings settings;
    settings.setValue("dxcluster/alertSoundEnabled", checked);
}

void DxClusterPanel::PlayAlertSound(int freqHz) {
    if (!_alertSoundEnabled) return;
    // "Transmitting" is kept up to date by MainWindow's meter tick (PTT, TUNE or two-tone). Never a sound while the radio is transmitting.
    if (qApp->property("Transmitting").toBool()) return;
    PlayAlertBeep(freqHz);
}

void DxClusterPanel::OnNewCallAlertToggled(bool checked) {
    _newCallAlertEnabled = checked;
    QSettings settings;
    settings.setValue("dxcluster/newCallAlertEnabled", checked);
}

void DxClusterPanel::OnShowRawToggled(bool checked) {
    _showRaw = checked;
    _rawFeedBox->setVisible(checked);
    QSettings settings;
    settings.setValue("dxcluster/showRaw", checked);
}

void DxClusterPanel::OnFilterChanged() {
    RenderSpotTable();
    emit SpotsChanged();   // the DX Spots window's lists use these filters too
}

} // namespace hl2::gui
