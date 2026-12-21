#pragma once

#include <QObject>
#include <QTimer>
#include <QPointer>

#include "download_checksum.hpp"
#include <QString>

#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

#include <QVector>

#include "hl2/translate/speech_mixer.hpp"

class QNetworkAccessManager;
class QNetworkReply;
class QFile;
class QProcess;

namespace hl2::translate {
class ITextTranslator;
class LiveTranslator;
class SpeechSpeaker;
class NoteDictator;
class TransmitTranslator;
}

namespace hl2::gui {

/// Owns the live-captions pipeline for the receiver and the spoken translation: the settings, the downloaded speech and
/// voice models, the LiveTranslator worker, the SpeechSpeaker and the hand-off of receive audio.
/// See docs/research_live_translation.md.
///
/// PushRxAudio()/MixSpeechInto() may be called from the real-time receive thread; everything else belongs on the GUI
/// thread. Signals that originate on worker threads are delivered to GUI-thread receivers through queued connections.
class TranslationService : public QObject {
    Q_OBJECT

public:
    explicit TranslationService(QObject* parent = nullptr);
    ~TranslationService() override;

    // ---- Receive thread ------------------------------------------------------------------------------------------
    /// Real-time safe. `samples` are the demodulated receive audio at 48 kHz.
    void PushRxAudio(const float* samples, std::size_t count);
    /// True while a voice is speaking (or the radio is recovering from being turned down).
    [[nodiscard]] bool SpeechActive() const { return _mixer.Active(); }
    /// Mixes the voice into `samples` (the audio about to go to the speaker) and turns the radio down while it speaks.
    void MixSpeechInto(float* samples, std::size_t count);

    // ---- Captions ------------------------------------------------------------------------------------------------
    [[nodiscard]] bool RecognizerAvailable() const;
    [[nodiscard]] QString ModelsFolder() const;
    [[nodiscard]] bool ModelInstalled(const QString& modelId) const;
    [[nodiscard]] QString ModelFilePath(const QString& modelId) const;
    /// Where the download lands: the archive for Parakeet / Canary, the model file for Whisper.
    [[nodiscard]] QString ModelDownloadPath(const QString& modelId) const;

    [[nodiscard]] bool Enabled() const { return _enabled; }
    /// The most recent status messages, so a window opened later shows the current state instead of its defaults.
    struct StatusLine { QString text; bool failed = false; };
    [[nodiscard]] StatusLine LastStatus() const { return _lastStatus; }
    [[nodiscard]] StatusLine LastVoiceStatus() const { return _lastVoiceStatus; }
    [[nodiscard]] StatusLine LastTxStatus() const { return _lastTxStatus; }
    /// Plain-text activity log (what was heard and what became of each utterance), for finding out why nothing appeared.
    [[nodiscard]] QString LogFilePath() const;
    [[nodiscard]] QString ModelId() const;
    [[nodiscard]] QString Language() const;
    [[nodiscard]] bool TranslateToEnglish() const;
    /// Amateur-radio vocabulary in receive translation (on by default).
    [[nodiscard]] bool HamGlossary() const;
    [[nodiscard]] int Threads() const;

    // ---- Spoken translation --------------------------------------------------------------------------------------
    [[nodiscard]] bool SpeechAvailable() const;
    [[nodiscard]] QString VoiceModelFolder(const QString& voiceModelId) const;
    [[nodiscard]] bool VoiceModelInstalled(const QString& voiceModelId) const;
    [[nodiscard]] bool SpeakEnabled() const { return _speakEnabled.load(); }
    [[nodiscard]] QString VoiceModelId() const;
    [[nodiscard]] int VoiceId() const;
    [[nodiscard]] double Speed() const;
    [[nodiscard]] int VoiceVolumePercent() const;
    [[nodiscard]] int DuckPercent() const;

    // ---- Transmit translation -----------------------------------------------------------------------------------
    /// Microphone thread. Copies the raw microphone audio (48 kHz) while the operator is dictating; near-free otherwise.
    void PushMicAudio(const float* samples, std::size_t count);
    [[nodiscard]] bool Dictating() const { return _dictating.load(); }

    [[nodiscard]] bool TransmitTranslationAvailable() const;
    [[nodiscard]] QString TxModelFolder() const;
    [[nodiscard]] bool TxModelInstalled(const QString& txModelId) const;
    [[nodiscard]] QString TxModelId() const;
    [[nodiscard]] QString TxLanguage() const;
    [[nodiscard]] int TxVoiceId() const;
    [[nodiscard]] bool TxConfirm() const;
    /// True once a translated message has been prepared, so there is something to repeat.
    [[nodiscard]] bool HasLastTransmit() const;

public slots:
    /// Starts or stops the captions. Starting needs the chosen model to be downloaded; if it is not, the state text
    /// says so and nothing is started.
    void SetEnabled(bool enabled);
    void SetModelId(const QString& modelId);
    void SetLanguage(const QString& languageCode);
    void SetTranslateToEnglish(bool translate);
    void SetHamGlossary(bool on);
    void SetThreads(int threads);

    void StartDownload(const QString& modelId);
    void CancelDownload();

    // Spoken translation.
    void SetSpeakEnabled(bool enabled);
    void SetVoiceModelId(const QString& voiceModelId);
    void SetVoiceId(int speakerId);
    void SetSpeed(double speed);
    void SetVoiceVolumePercent(int percent);
    void SetDuckPercent(int percent);
    void SpeakSample();
    /// Spot speech was switched off: cuts off what is being said and unloads the voice at once, unless spoken translation is on
    /// (which needs it, and whose speech is then left alone).
    void ReleaseVoiceNow();
    /// Says `text` aloud through the voice, over the radio audio (which is turned down meanwhile). Returns false, with a message in the
    /// voice status, when no voice has been downloaded. Used by "Announce frequency and signal".
    bool Announce(const QString& text);
    /// Same, spoken in the fixed announcement voice ("Heart - US woman", the most natural one) whatever voice is chosen for spoken translation.
    bool AnnounceNatural(const QString& text);
    /// Cuts off whatever is being spoken right now (the queued voice audio is dropped).
    void StopSpeech() { _mixer.Clear(); }
    void StartVoiceDownload(const QString& voiceModelId);
    void CancelVoiceDownload();

    // Transmit translation.
    void SetTxLanguage(const QString& languageCode);
    void SetTxVoiceId(int speakerId);
    void SetTxModelId(const QString& txModelId);
    void SetTxConfirm(bool confirm);
    /// The operator presses (and holds) the speak button: start collecting microphone audio.
    void BeginDictation();
    /// ...and lets go: recognise and translate what was said.
    void EndDictation();
    void CancelDictation();
    /// The operator approves (possibly after editing) the translated text: speak it and hand it to the transmitter.
    void ApproveTransmit(const QString& text);
    void DiscardTransmit();
    /// Sends the last translated message again, exactly as it went out the first time (the same audio, no new recognition or translation).
    void RepeatLastTransmit();
    /// Asks the main window to stop a transmission that is under way.
    void StopTransmit();
    /// Called by the main window when a translated transmission has ended (or could not start).
    void NotifyTransmitFinished(bool ok, const QString& message);
    void StartTxModelDownload(const QString& txModelId);
    void CancelTxModelDownload();

    // ---- Dictated notes (2026-09-25) ------------------------------------------------------------------------------------
    /// Hold-to-talk dictation for the Logbook: listens to the microphone (never keys the transmitter) and turns the speech into text
    /// (NoteDictated). Returns false, with a NoteStatusChanged message, when it cannot start.
    bool BeginNoteDictation();
    void EndNoteDictation();
    void CancelNoteDictation();

    // ---- Voice control (2026-09-26) -------------------------------------------------------------------------------------
    /// Hold-to-talk voice commands: same microphone capture as a dictated note, but the words are reported as a command
    /// (VoiceCommandHeard) and the recogniser is given the command vocabulary. Nothing is ever transmitted.
    bool BeginVoiceCommand();
    void EndVoiceCommand();
    void CancelVoiceCommand();
    /// Recent English captions (newest last) and the callsigns heard recently with their countries, for reading aloud.
    [[nodiscard]] QStringList RecentCaptionLines(int count) const;
    [[nodiscard]] QStringList RecentStationLines(int count) const;

signals:
    void NoteStatusChanged(const QString& text, bool failed);
    void NoteDictationChanged(bool listening);
    /// The dictated note, cleaned; only ever a recognition the speech model was sure of.
    void NoteDictated(const QString& text);
    void VoiceCommandListening(bool listening);
    void VoiceCommandStatus(const QString& text, bool failed);
    /// What the operator said (already cleaned), ready for ParseVoiceCommand.
    void VoiceCommandHeard(const QString& text);
    /// One caption. `time` is local "HH:mm:ss"; `language` an ISO code (may be empty).
    /// `original` is what was actually said when `text` is a translation (empty otherwise).
    void CaptionReady(const QString& time, const QString& language, const QString& text, double audioSeconds,
                      double processingSeconds, const QString& original, bool uncertain);
    void StatusChanged(const QString& text, bool failed);
    void DownloadProgress(qint64 received, qint64 total);
    void DownloadFinished(bool ok, const QString& message);
    void EnabledChanged(bool enabled);

    void VoiceStatusChanged(const QString& text, bool failed);
    void VoiceDownloadProgress(qint64 received, qint64 total);
    void VoiceDownloadFinished(bool ok, const QString& message);
    void SpeakEnabledChanged(bool enabled);

    // Transmit translation.
    void TxStatusChanged(const QString& text, bool failed);
    /// What was heard and its translation; `needsConfirmation` tells the window to wait for the operator.
    void TxTranslated(const QString& heard, const QString& translated, bool needsConfirmation);
    void TxDictationChanged(bool recording);
    /// The translated speech is ready: the main window keys the transmitter and sends it (48 kHz mono, peak-normalised).
    void TransmitRequested(const QVector<float>& speech48k);
    void TransmitStopRequested();
    void TxTransmitState(const QString& text);
    void TxModelDownloadProgress(qint64 received, qint64 total);
    void TxModelDownloadFinished(bool ok, const QString& message);

private:
    void UnpackSpeechModel(const QString& archive, const QString& modelId);
    void Restart(bool waitForOld = true);
    void ScheduleRestart();   // settings-driven restart, coalesced so several quick changes cause one rebuild
    void BuildPipeline(int generation);   // creates the captions pipeline once the previous one is completely gone
    void CheckAudioFlow(); // warns when captions are "Listening" but no receiver audio is arriving
    // Detaches the pipeline; when `wait` is false it is torn down on a helper thread, because ending a recognition
    // that is in progress can take seconds and must not freeze the window.
    void Stop(bool wait = false);

    void StartSpeaker();
    void StopSpeaker(bool wait = false);
    void ApplyVoiceSettings();
    /// Every second: unloads a voice that only a passing announcement needed, once it has been idle a while.
    void CheckVoiceIdle();
    QTimer* _voiceIdleTimer = nullptr;
    int _voiceIdleSeconds = 0;

    bool _enabled = false;
    StatusLine _lastStatus{"Captions are off.", false};
    StatusLine _lastVoiceStatus{"Spoken translation is off.", false};
    StatusLine _lastTxStatus{"Ready.", false};
    void Log(const QString& line);
    std::mutex _logMutex;
    std::atomic<std::shared_ptr<hl2::translate::LiveTranslator>> _translator;
    std::atomic<long long> _rxSamples{0};   // receive audio seen so far (all of it, whether or not captions are on)
    QTimer* _audioWatch = nullptr;
    QTimer* _restartTimer = nullptr;
    std::atomic<int> _restartGeneration{0};   // bumped on every restart; a superseded pipeline's callbacks and a stale pending build are ignored
    long long _lastWatchedSamples = 0;
    int _silentTicks = 0;
    int _unusedTicks = 0;   // captions on with no receiver audio; see CheckAudioFlow
    bool _noAudioWarned = false;

    hl2::translate::SpeechMixer _mixer{48000};
    std::atomic<bool> _speakEnabled{false};
    std::atomic<bool> _noteDictating{false};
    std::atomic<int> _capturePurpose{0};   // 0 = a note, 1 = a voice command (what the current microphone capture is for)
    bool BeginMicCapture(int purpose);
    void EndMicCapture();
    mutable std::mutex _recentMutex;
    QStringList _recentCaptions;   // newest last
    QStringList _recentStations;   // newest last, unique
    void RememberCaption(const QString& text, const QString& original);
    std::shared_ptr<hl2::translate::NoteDictator> _noteDictator;   // UI thread only; freed after a few idle minutes
    QTimer* _noteIdleTimer = nullptr;
    std::atomic<bool> _translateMode{true};      // captions are English translations, so they can all be spoken
    std::atomic<std::shared_ptr<hl2::translate::SpeechSpeaker>> _speaker;

    /// One translation model shared by receive and transmit, so a large model is only held in memory once.
    std::shared_ptr<hl2::translate::ITextTranslator> SharedTranslator(const std::string& path, int threads, std::string& error);
    std::mutex _sharedTranslatorMutex;
    std::weak_ptr<hl2::translate::ITextTranslator> _sharedTranslator;
    std::string _sharedTranslatorPath;

    QNetworkAccessManager* _network = nullptr;
    QPointer<QNetworkReply> _reply;
    std::unique_ptr<QFile> _partFile;
    DownloadChecksum _modelChecksum;   // SHA-256 of the speech model while it downloads (see download_checksum.hpp)
    DownloadChecksum _voiceChecksum;
    DownloadChecksum _txModelChecksum;
    QString _downloadingId;

    QPointer<QNetworkReply> _voiceReply;
    std::unique_ptr<QFile> _voicePartFile;
    QPointer<QProcess> _unpack;

    // Transmit translation.
    void EnsureTransmitTranslator();
    /// Unloads the transmit translation models (they are loaded again when next needed). Does nothing while they are in use.
    void ReleaseTransmitTranslator();
    int _txIdleSeconds = 0;
    /// The voice is wanted for spoken translation: it is ticked and captions, which feed it, are on.
    [[nodiscard]] bool SpokenTranslationRunning() const { return _enabled && _speakEnabled.load(); }
    void ApplyTxTarget();
    std::atomic<bool> _dictating{false};
    mutable std::mutex _lastSpeechMutex;
    std::vector<float> _lastSpeech; // the most recent translated speech (48 kHz), kept for "repeat last message"
    std::mutex _micMutex;
    std::vector<float> _micBuffer;
    std::atomic<std::shared_ptr<hl2::translate::TransmitTranslator>> _tx;
    QPointer<QNetworkReply> _txModelReply;
    std::unique_ptr<QFile> _txModelPartFile;
};

} // namespace hl2::gui
