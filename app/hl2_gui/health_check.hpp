#pragma once

// Help > Why isn't it working? (2026-11-29): plain reasons for no sound, no transmit and no DX spots, from what the program
// itself can see. It reads and points; it never changes a setting, connects or transmits. Its one action is a short test
// tone through the receiver's audio.
// The rules are plain functions of a HealthState so that they can be tested without a radio.

#include <functional>
#include <vector>

#include <QDialog>
#include <QString>
#include <QStringList>

class QTabWidget;
class QTimer;

namespace hl2::gui {

struct HealthState {
    // the radio
    bool connected = false;
    bool noRadioData = false;      // connected, but not one packet has arrived
    bool radioBusy = false;        // the radio said another program or computer is using it
    bool receiveOnly = false;
    unsigned long long packetsReceived = 0;
    unsigned long long packetsLost = 0;   // gaps in the radio's packet numbers since connecting

    // sound
    int volumePercent = 50;
    bool rx2On = false;
    int rx2VolumePercent = 50;
    bool squelchOn = false;        // the three squelch switches of receiver 1
    bool amSquelchOn = false;
    bool fmSquelchOn = false;
    bool keyerRecording = false;
    bool freeDvOn = false;
    bool speakerMissing = false;   // the chosen output device is not on this PC
    bool usingAsio = false;

    // transmit
    QString transmittingWith;      // "PTT", "TUNE", ... ; empty when not transmitting
    bool pttAvailable = true;
    int txPowerPercent = 50;
    int tunePowerPercent = 10;
    bool paEnabled = true;
    bool micEnabled = true;
    bool micMissing = false;       // the chosen input device is not on this PC
    bool virtualCableOn = false;   // VAC 1 or VAC 2 feeds the transmitter as well as the microphone
    bool voiceInCwMode = false;    // the transmit mode is a CW one
    bool splitOn = false;
    bool antennaLocked = false;    // an antenna switch is in use and changes are blocked right now
    QString lastRefusal;           // the program's own latest "refused" or "forced off" message
    int lastRefusalMinutes = 0;

    // DX spots
    bool callsignSet = false;
    int savedServers = 0;
    int connections = 0;           // servers connected or trying to
    int connectionsUp = 0;
    int spots = 0;
    int spotsPassingFilter = 0;
    int spotsOnBand = 0;           // passing the filter and on receiver 1's band
    QString band;                  // receiver 1's band, empty when it is not known
    QString filterText;            // the logbook's DX cluster filter in words, empty when off
    bool spotsOnSpectrum = true;
};

enum class HealthLevel { Problem, Possible, Note };

/// Where "Show me" goes.
enum class HealthFix { None, Connect, Volume, Rx2Volume, Squelch, AmSquelch, FmSquelch, AudioDevices, Microphone, MicEnable, TxPower, TunePower, PaEnable,
                       TxMode, FreeDv, Split, DxCluster };

struct HealthFinding {
    HealthLevel level = HealthLevel::Note;
    QString problem;
    QString advice;
    HealthFix fix = HealthFix::None;
};

std::vector<HealthFinding> DiagnoseSound(const HealthState& state);
std::vector<HealthFinding> DiagnoseTransmit(const HealthState& state);
std::vector<HealthFinding> DiagnoseSpots(const HealthState& state);

/// Whether a status-bar message says that a transmission was refused or forced off.
[[nodiscard]] bool IsTransmitRefusal(const QString& message);

class HealthCheckDialog final : public QDialog {
public:
    /// `read` is asked every two seconds while the window is up; `show` is what a "Show me" button does; `testTone`
    /// plays the test tone and returns what to say about it.
    HealthCheckDialog(std::function<HealthState()> read, std::function<void(HealthFix)> show, std::function<QString()> testTone, QWidget* parent);
    void CheckNow();

protected:
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    std::function<HealthState()> _read;
    std::function<void(HealthFix)> _show;
    QTabWidget* _tabs = nullptr;
    QTimer* _timer = nullptr;
    QStringList _shown;   // what each page was last built from, so that an unchanged page is left alone
};

} // namespace hl2::gui
