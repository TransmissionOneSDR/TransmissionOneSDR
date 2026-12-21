#pragma once

#include <QDateTime>
#include <QMap>

#include <QMainWindow>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QListWidget;
class QProgressBar;
class QPushButton;
class QSlider;
class QSpinBox;

namespace hl2::gui {

class TranslationService;

/// View > Live Translation: switches the receive captions on, chooses the speech model (downloaded on request), the
/// spoken language and whether to translate to English, and shows the captions as they arrive.
class TranslationWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit TranslationWindow(TranslationService* service, QWidget* parent = nullptr);

    // For the Live captions HUD.
    [[nodiscard]] QStringList CaptionLines(int newest) const;   // the last lines of the caption box, oldest first
    [[nodiscard]] bool CaptionsOn() const;
    void ToggleCaptions();                            // the "Show live captions" tick, worked as a click would

signals:
    /// The operator asked to log a station heard in the captions (the logbook opens with the call filled in; nothing is saved yet).
    void LogStationRequested(const QString& callsign, const QString& note);

protected:
    void closeEvent(QCloseEvent* event) override;
    void showEvent(QShowEvent* event) override;

    void SyncFromService();

private slots:
    void OnCaption(const QString& time, const QString& language, const QString& text, double audioSeconds,
                   double processingSeconds, const QString& original, bool uncertain);
    void OnStatus(const QString& text, bool failed);
    void OnDownloadProgress(qint64 received, qint64 total);
    void OnDownloadFinished(bool ok, const QString& message);
    void RefreshModelState();
    void OnVoiceStatus(const QString& text, bool failed);
    void OnVoiceDownloadProgress(qint64 received, qint64 total);
    void OnVoiceDownloadFinished(bool ok, const QString& message);
    void RefreshVoiceModelState();
    void OnTxStatus(const QString& text, bool failed);
    void OnTxTranslated(const QString& heard, const QString& translated, bool needsConfirmation);
    void OnTxDictationChanged(bool recording);
    void OnTxTransmitState(const QString& text);
    void OnTxModelDownloadProgress(qint64 received, qint64 total);
    void OnTxModelDownloadFinished(bool ok, const QString& message);
    void RefreshTxModelState();
    void FillTxVoices();

private:
    void BuildUi();

    TranslationService* _service;
    QCheckBox* _enableCheck = nullptr;
    QComboBox* _modelCombo = nullptr;
    QLabel* _modelStatus = nullptr;
    QPushButton* _downloadButton = nullptr;
    QProgressBar* _progress = nullptr;
    QComboBox* _languageCombo = nullptr;
    QComboBox* _modeCombo = nullptr;
    QSpinBox* _threadsSpin = nullptr;
    QLabel* _statusLabel = nullptr;
    QPlainTextEdit* _captions = nullptr;
    // Stations heard: callsigns found in the captions (written or spelled phonetically), with country, distance and bearing.
    QListWidget* _stationsList = nullptr;
    QMap<QString, QDateTime> _stationsSeen;
    void AddStationsFrom(const QString& text, const QString& language);

    // Spoken translation.
    QCheckBox* _speakCheck = nullptr;
    QComboBox* _voiceModelCombo = nullptr;
    QLabel* _voiceModelStatus = nullptr;
    QPushButton* _voiceDownloadButton = nullptr;
    QProgressBar* _voiceProgress = nullptr;
    QComboBox* _voiceCombo = nullptr;
    QSlider* _speedSlider = nullptr;
    QLabel* _speedLabel = nullptr;
    QSlider* _volumeSlider = nullptr;
    QLabel* _volumeLabel = nullptr;
    QSlider* _duckSlider = nullptr;
    QLabel* _duckLabel = nullptr;
    QLabel* _voiceStatus = nullptr;

    // Transmit translation.
    QComboBox* _txLanguageCombo = nullptr;
    QComboBox* _txVoiceCombo = nullptr;
    QComboBox* _txModelCombo = nullptr;
    QLabel* _txModelStatus = nullptr;
    QPushButton* _txDownloadButton = nullptr;
    QProgressBar* _txProgress = nullptr;
    QCheckBox* _txConfirmCheck = nullptr;
    QPushButton* _speakButton = nullptr;
    QLineEdit* _txHeardEdit = nullptr;
    QPlainTextEdit* _txTranslationEdit = nullptr;
    QPushButton* _txSendButton = nullptr;
    QPushButton* _txDiscardButton = nullptr;
    QPushButton* _txRepeatButton = nullptr;
    QPushButton* _txStopButton = nullptr;
    QLabel* _txStatus = nullptr;
};

} // namespace hl2::gui
