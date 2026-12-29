// Transmit audio helpers (2026-12-13): record yourself and hear it as it would be sent, a TX profile chosen for each mode, and
// plain-language warnings about levels while transmitting.
#pragma once

#include <QString>
#include <QStringList>
#include <QWidget>

#include <functional>

class QComboBox;
class QLabel;
class QPushButton;

namespace hl2::gui {

/// Watches the transmit levels and says, in plain words, when something wants attention. A condition has to last about a second
/// and a half before it is mentioned, so one loud syllable does not count.
class TxLevelAdvisor {
public:
    /// micPeakDb: the microphone's peak (0 = full scale). alcReductionDb and cfcCompressionDb: how many dB are being taken off.
    /// Returns the advice to show now, or nothing.
    [[nodiscard]] QString Update(double micPeakDb, double alcReductionDb, double cfcCompressionDb, long long nowMs);
    /// Call when transmitting stops.
    void Reset();

private:
    long long _hotSince = -1, _alcSince = -1, _cfcSince = -1, _quietSince = -1;
};

/// The group a transmit mode belongs to for "a profile for each mode": "ssb", "am", "fm", "digital", or empty (CW and the rest).
/// The argument is a hl2::wdsp::TxMode as a number.
[[nodiscard]] QString TxProfileModeKey(int txMode);
/// The profile chosen for that group; empty for none.
[[nodiscard]] QString TxProfileForMode(const QString& modeKey);
void SetTxProfileForMode(const QString& modeKey, const QString& profile);

/// What the check window needs from the app. The strings returned by record and play are why it could not, empty when it did.
struct TxAudioCheckHost {
    std::function<QStringList()> profiles;
    std::function<QString()> currentProfile;
    std::function<bool(const QString&)> applyProfile;
    std::function<QString()> record;
    std::function<void()> stopRecording;
    std::function<QString()> play;
    std::function<void()> stopPlaying;
    std::function<bool()> recording;
    std::function<bool()> playing;
    std::function<double()> recordedSeconds;
};

class TxAudioCheckWindow : public QWidget {
public:
    explicit TxAudioCheckWindow(TxAudioCheckHost host, QWidget* parent = nullptr);
    /// Brings the buttons and lists up to date; also run on a timer while the window is visible.
    void Refresh();

protected:
    void hideEvent(QHideEvent* event) override;
    /// No empty strip under the last line: the window takes the height its contents need at this width.
    void showEvent(QShowEvent* event) override;

private:
    void FillProfiles(QComboBox* box, const QString& none, const QString& chosen);

    TxAudioCheckHost _host;
    QPushButton* _record = nullptr;
    QPushButton* _play = nullptr;
    QComboBox* _profile = nullptr;
    QLabel* _status = nullptr;
    QString _problem;   // why the last record or play was refused
    std::vector<std::pair<QString, QComboBox*>> _modeBoxes;
};

} // namespace hl2::gui
