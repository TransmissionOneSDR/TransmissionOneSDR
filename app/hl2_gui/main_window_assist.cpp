// Help that points the way (2026-11-29): the find box (Ctrl+K) and "Why isn't it working?". Kept out of main_window.cpp, which is large enough.
#include "main_window.hpp"

#include <algorithm>
#include <chrono>

#include <QCheckBox>
#include <QComboBox>
#include <QMenuBar>
#include <QPushButton>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QPointer>
#include <QStatusBar>
#include <QTimer>
#include <QWidget>

#include "dx_cluster_panel.hpp"
#include "find_anything.hpp"
#include "hl2/audio/wasapi_capture.hpp"
#include "hl2/audio/wasapi_player.hpp"
#include "hl2/dxcluster/spot_parser.hpp"
#include "logbook_window.hpp"
#include "radio_constants.hpp"
#include "table_data.hpp"
#include "settings_window.hpp"
#include "theme.hpp"

namespace hl2::gui {

namespace {
// A short-lived highlight laid over a control. Nothing about the control itself is touched.
void Flash(QWidget* target) {
    if (!target || !target->isVisible() || !target->parentWidget()) return;
    auto* flash = new QWidget(target->parentWidget());
    flash->setAttribute(Qt::WA_TransparentForMouseEvents);
    flash->setStyleSheet(QString("background: rgba(%1, %2, %3, 110); border-radius: 4px;")
                             .arg(AccentColor().red()).arg(AccentColor().green()).arg(AccentColor().blue()));
    flash->setGeometry(target->geometry().adjusted(-3, -3, 3, 3));
    flash->show();
    flash->raise();
    QTimer::singleShot(1800, flash, &QObject::deleteLater);
}
} // namespace

void MainWindow::ShowControl(QWidget* control) {
    if (!control) return;
    QWidget* top = control->window();
    if (_settingsWindow && top == static_cast<QWidget*>(_settingsWindow.get())) {
        ShowSettingsWindow();
        _settingsWindow->RevealWidget(control);
        return;
    }
    if (top->isMinimized()) top->showNormal();
    top->show();
    top->raise();
    top->activateWindow();
    QPointer<QWidget> guard(control);
    QTimer::singleShot(80, this, [this, guard] {
        if (!guard) return;
        if (guard->isVisible()) Flash(guard);
        else statusBar()->showMessage("That control is not on the screen at the moment: it may be in a folded or hidden panel.", 8000);
    });
}

void MainWindow::ShowFindAnything() {
    if (auto* open = findChild<QDialog*>("findAnythingDialog", Qt::FindDirectChildrenOnly)) {
        open->raise();
        open->activateWindow();
        return;
    }
    std::vector<FindEntry> entries = MenuFindEntries(menuBar());
    if (_settingsWindow) {
        auto settings = _settingsWindow->FindEntries([this](QWidget* widget) { ShowControl(widget); });
        entries.insert(entries.end(), std::make_move_iterator(settings.begin()), std::make_move_iterator(settings.end()));
    }
    (new FindAnythingDialog(std::move(entries), this))->show();
}

// ---- Help > Why isn't it working? ----------------------------------------------------------------------------------------

namespace {
// Whether a saved audio device is missing from the ones the PC has now ("" is the Windows default, never missing).
template <typename Devices>
bool Missing(const QString& saved, const Devices& devices) {
    if (saved.isEmpty() || devices.empty()) return false;
    return std::none_of(devices.begin(), devices.end(), [&](const auto& d) { return QString::fromStdString(d.id) == saved; });
}
} // namespace

HealthState MainWindow::ReadHealthState() {
    HealthState s;
    const QSettings settings;
    const auto ticked = [](const QCheckBox* box) { return box && box->isChecked(); };
    s.connected = _connected && _session != nullptr;
    s.noRadioData = s.connected && _iqPacketsSeen.load() == 0;
    s.radioBusy = _radioReportedBusy;
    s.packetsReceived = _iqPacketsSeen.load();
    s.packetsLost = _session ? _session->LostPackets().value_or(0) : 0;
    s.receiveOnly = _session && _session->IsReceiveOnly();

    s.volumePercent = _volumeSlider ? _volumeSlider->value() : 50;
    s.rx2On = Rx2SwitchedOn();
    s.rx2VolumePercent = _rx2VolumeSlider ? _rx2VolumeSlider->value() : 50;
    s.squelchOn = ticked(_squelchEnabledCheck);
    s.amSquelchOn = ticked(_amSquelchEnabledCheck);
    s.fmSquelchOn = ticked(_fmSquelchEnabledCheck);
    s.keyerRecording = _voiceKeyerRecording.load();
    s.freeDvOn = _freeDvEnabled.load();
    s.usingAsio = settings.value("audio/useAsio", false).toBool();
    // The device lists are asked for when this is first read and then every ten seconds: they change rarely.
    static QElapsedTimer devicesRead;
    static bool speakerMissing = false, micMissing = false;
    if (!devicesRead.isValid() || devicesRead.elapsed() > 10000) {
        devicesRead.start();
        try {
            speakerMissing = Missing(settings.value("audio/outputDeviceId").toString(), hl2::audio::ListOutputDevices());
            micMissing = Missing(settings.value("audio/inputDeviceId").toString(), hl2::audio::ListInputDevices());
        } catch (const std::exception&) {
            speakerMissing = micMissing = false;   // Windows would not say: claim nothing
        }
    }
    s.speakerMissing = speakerMissing;
    s.micMissing = micMissing;

    if (_pttEngaged.load()) s.transmittingWith = "PTT";
    else if (_tuning.load()) s.transmittingWith = "TUNE";
    else if (_twoTone.load()) s.transmittingWith = "2-Tone";
    s.pttAvailable = _pttButton && _pttButton->isEnabled();
    s.txPowerPercent = _txPowerSpin ? _txPowerSpin->value() : 50;
    s.tunePowerPercent = EffectiveTunePowerPercent();
    s.paEnabled = !_hl2PaEnabledCheck || _hl2PaEnabledCheck->isChecked();
    s.micEnabled = !_micEnabledCheck || _micEnabledCheck->isChecked();
    s.virtualCableOn = settings.value("vac/enabled", false).toBool() || settings.value("vac2/enabled", false).toBool();
    if (_txModeCombo) {
        const auto mode = static_cast<hl2::wdsp::TxMode>(_txModeCombo->currentData().toInt());
        s.voiceInCwMode = mode == hl2::wdsp::TxMode::CwL || mode == hl2::wdsp::TxMode::CwU;
    }
    s.splitOn = ticked(_splitCheck);
    s.antennaLocked = _antennaSwitch && _antennaSwitch->IsConnected() && _antennaSwitch->ChangesBlocked();
    if (_lastTransmitRefusalAt.isValid()) {
        s.lastRefusal = _lastTransmitRefusal;
        s.lastRefusalMinutes = static_cast<int>(_lastTransmitRefusalAt.secsTo(QDateTime::currentDateTime()) / 60);
    }

    s.spotsOnSpectrum = _showDxSpotsOnSpectrum;
    s.band = QString::fromStdString(ReceiverBand(1));
    const DxClusterPanel* cluster = _logbookWindow ? _logbookWindow->GetDxClusterPanel() : nullptr;
    if (cluster) {
        s.callsignSet = cluster->HasLoginCallsign();
        s.savedServers = cluster->SavedServerCount();
        s.connections = cluster->ConnectionCount();
        s.connectionsUp = cluster->ConnectionsUp();
        const auto filter = cluster->CurrentFilter();
        s.filterText = tabledata::DxFilterSummary(filter);
        for (const auto& spot : cluster->CurrentSpots()) {
            ++s.spots;
            if (!tabledata::DxSpotMatches(spot, filter)) continue;
            ++s.spotsPassingFilter;
            if (QString::fromStdString(spot.band).compare(s.band, Qt::CaseInsensitive) == 0) ++s.spotsOnBand;
        }
    } else {   // the logbook has not been opened yet, so nothing is connected; what is saved says the rest
        s.callsignSet = !settings.value("dxcluster/hamCallsign").toString().isEmpty() || !settings.value("dxcluster/11mCallsign").toString().isEmpty();
        s.savedServers = static_cast<int>(settings.value("dxcluster/hamServers").toStringList().size());
    }
    return s;
}

void MainWindow::ShowHealthFix(HealthFix fix) {
    const auto settingsPage = [this](const QStringList& tabs, const QString& section) { ShowSettingsLink({QString(), tabs, section}); };
    switch (fix) {
    case HealthFix::None: break;
    case HealthFix::Connect: ShowControl(_connectButton); break;
    case HealthFix::Volume: ShowControl(_volumeSlider); break;
    case HealthFix::Rx2Volume: ShowControl(_rx2VolumeSlider); break;
    case HealthFix::Squelch: ShowControl(_squelchEnabledCheck); break;
    case HealthFix::AmSquelch: ShowControl(_amSquelchEnabledCheck); break;
    case HealthFix::FmSquelch: ShowControl(_fmSquelchEnabledCheck); break;
    case HealthFix::AudioDevices: ShowControl(_audioOutputCombo); break;
    case HealthFix::Microphone: ShowControl(_audioInputCombo); break;
    case HealthFix::MicEnable: ShowControl(_micEnabledCheck); break;
    case HealthFix::TxPower: ShowControl(_txPowerSpin); break;
    case HealthFix::TunePower: ShowControl(_tunePowerSpin); break;
    case HealthFix::PaEnable: ShowControl(_hl2PaEnabledCheck); break;
    case HealthFix::TxMode: ShowControl(_txModeCombo); break;
    case HealthFix::FreeDv: ShowFreeDvReporterWindow(); break;
    case HealthFix::Split: ShowControl(_splitCheck); break;
    case HealthFix::DxCluster: ShowLogbookWindow(); break;
    }
}

QString MainWindow::PlayReceiverTestTone() {
    if (!_connected || !_rx) return "Connect the radio first: the tone goes through the receiver, which runs while connected.";
    if (AnyTransmitActive()) return "Not while transmitting: the receiver is silent then.";
    if (_testToneOn) return "The tone is already playing.";
    // In these two the tone could not be heard, and the advice that follows would send the operator the wrong way.
    if (_freeDvEnabled.load()) return "Switch FreeDV off first: while it is on, only decoded FreeDV speech reaches the speaker.";
    if (_voiceKeyerRecording.load()) return "Finish the voice keyer recording first: the speaker is muted while it records.";
    // The tone comes out of the speaker: with VOX on, the microphone could hear it and key the radio.
    if (_voxEnabledCheck && _voxEnabledCheck->isChecked()) return "Switch VOX off first: the microphone could hear the tone and transmit.";
    const auto mode = CurrentRxMode();
    using hl2::wdsp::RxMode;
    if (mode != RxMode::Usb && mode != RxMode::Lsb && mode != RxMode::CwU && mode != RxMode::CwL && mode != RxMode::DigU && mode != RxMode::DigL) {
        return "Choose USB, LSB, CW or a DIG mode on RX1 first: in the other modes a plain tone cannot be heard.";
    }
    const bool lower = mode == RxMode::Lsb || mode == RxMode::CwL || mode == RxMode::DigL;
    const double pitch = (mode == RxMode::CwU || mode == RxMode::CwL) ? kRxCwPitchHz : 1000.0;
    _testToneOn = true;
    _rx->SetTestTone(true, lower ? -pitch : pitch);
    QTimer::singleShot(2000, this, [this] {
        _testToneOn = false;
        _testToneEndedMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        if (_rx) _rx->SetTestTone(false);
    });
    return "Playing a tone for two seconds. If you hear it, the sound path works: look at the antenna, the frequency and the radio. "
           "If you do not, look at the volume, squelch, speaker and Windows' own mixer.";
}

void MainWindow::ShowHealthCheck() {
    auto* dialog = findChild<QDialog*>("healthCheckDialog", Qt::FindDirectChildrenOnly);
    if (!dialog) {
        dialog = new HealthCheckDialog([this] { return ReadHealthState(); }, [this](HealthFix fix) { ShowHealthFix(fix); },
                                       [this] { return PlayReceiverTestTone(); }, this);
    }
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
}

} // namespace hl2::gui
