#pragma once

#include <QElapsedTimer>
#include <QMainWindow>
#include <QStringList>
#include <memory>
#include <vector>

#include "hl2/audio/tx_mic_analysis.hpp"
#include "hl2/audio/wasapi_player.hpp"
#include "voice_finishing_preview.hpp"

class QCloseEvent;
class QEvent;
class QObject;
class QSlider;
class QComboBox;
class QShowEvent;
class QLabel;
class QPushButton;
class QProgressBar;
class QVBoxLayout;
class QCheckBox;
class QDoubleSpinBox;
class QGroupBox;
class QTimer;
class QWidget;

namespace hl2::gui {

class MainWindow;
class EqCurveWidget;
class BandCompareWidget;

// TxMicWizardWindow (2026-09-01, user: "have the user speak into the mic
// say a few sentences analyse it for best settings then apply them") - see
// the project's standing rule and
// a project note (the earlier, since-removed
// "Auto-Tune TX" feature - a fundamentally different, RF-linearity-
// measurement approach that failed for structural reasons, not relevant to
// this one) - this feature was discussed with the user before building:
// SUGGESTS values from a real, analyzable mic recording, never silently
// applies them. Nothing changes on the real radio until the user reviews
// the Current-vs-Suggested comparison and clicks Apply.
//
// ROUND 2 (2026-09-27, user: "optimising for the microphone audio level
// with prompts to turn it up or down... a background noise test should be
// run which should then provide the needed information for a noise
// gate... the profiles for different bandwidths should... have their own
// tests... one after the other and a profile created accordingly") - the
// flow is now FOUR phases run in order from one Start click:
//   1. Noise floor (auto, ~3s) - "stay silent" - informs the DEXP
//      suggestion (see tx_mic_analysis.hpp's own "ROUND 2" remarks).
//   2. Live level check (interactive) - a real-time meter while the
//      operator speaks normally and adjusts their input, confirmed by
//      clicking Continue - catches a badly-set raw level BEFORE the main
//      recording, since no downstream digital Mic Gain fixes that.
//   3. Main recording (adaptive length, 6-30s) - same chain-simulation
//      analysis as before, just no longer a fixed duration - extends past
//      6s while ShouldExtendRecording says the content so far isn't
//      enough to measure confidently yet.
//   4. Batch bandwidth profiles - the SAME two recordings (noise floor +
//      main) get re-simulated once per ticked bandwidth in the checklist,
//      each producing its own named TX Profile automatically - only the
//      CURRENTLY selected bandwidth's own result also gets the normal
//      interactive Current-vs-Suggested-plus-Apply treatment; the others
//      are saved straight to the profile store without ever touching a
//      live widget (see MainWindow::SaveMicWizardProfileForWidth's own
//      remarks for why that matters).
//
// Owns NO recording/analysis logic itself - MainWindow owns the mic-capture
// tap (same "MainWindow alone owns the wiring" discipline as every other
// TX-adjacent window in this app, see AntennaAnalyzerWindow's own header
// remarks) and calls back into this window with progress/results. Also
// keys NO TX/RF at all, unlike every other TX-adjacent window - it only
// ever reads the raw mic-capture stream that already runs continuously
// regardless of PTT state (see the mic-capture callback's own remarks,
// main_window.cpp) - there is nothing here for
// the project's standing rule to even apply to.
class TxMicWizardWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit TxMicWizardWindow(MainWindow* mainWindow, QWidget* parent = nullptr);

    TxMicWizardWindow(const TxMicWizardWindow&) = delete;
    TxMicWizardWindow& operator=(const TxMicWizardWindow&) = delete;

    // Driven by MainWindow as the sequence progresses. Phase 1.
    void OnNoiseFloorStarted();
    // Phase 2 - livePeakDbfs is a live reading, polled roughly every
    // 200ms while the operator watches and adjusts; this window shows the
    // real-time meter and the current AssessMicLevel guidance text.
    void OnLevelCheckStarted();
    void OnLevelCheckUpdate(hl2::audio::MicLevelAssessment assessment, double livePeakDbfs);
    // Phase 3.
    void OnRecordingStarted();
    // Fires each time the adaptive recording extends past the minimum -
    // secondsSoFar is real elapsed recording time, for a live "still
    // listening..." readout.
    void OnRecordingExtended(double secondsSoFar);
    void OnRecordingFinished(); // recording done, analysis about to run
    // Result of "Learn room noise now".
    void OnRoomNoiseLearned(bool ok, const QString& text);
    // Phase 4 result - for the CURRENTLY selected bandwidth only.
    // batchProfilesSaved lists the OTHER bandwidths' profile names that
    // were also just saved automatically (empty if none were ticked).
    // rawSamples is the recording itself (for Play original); suggested.previewAudio is the processed version (Play processed).
    void ShowAnalysisResult(const hl2::audio::TxMicAnalysisResult& analysis, const hl2::audio::TxMicSuggestedSettings& suggested,
                             const hl2::audio::TxMicCurrentSettings& current, const QStringList& batchProfilesSaved,
                             std::vector<float> rawSamples);

protected:
    void closeEvent(QCloseEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    void BuildUi();
    void resizeEvent(QResizeEvent* event) override;   // remembers the height the operator chooses
    void KeepHeightOnScreen();   // never taller than the screen; the contents scroll
    void OnStartClicked();
    void OnLevelCheckContinueClicked();
    void OnApplyClicked();
    void OnStartOverClicked();
    void OnRevertClicked();
    void SetStep(int step, const QString& text);   // the overall "Step n of 4" bar; 0 = not started, 5 = finished
    void PlaySamples(const std::vector<float>& samples);
    void StopPlayback();
    // Voice finishing (2026-11-22): try the de-esser and the reverb on the recording and hear it without and with them.
    void BuildFinishingGroup(QWidget* parent, QVBoxLayout* into);
    [[nodiscard]] std::vector<float> FinishingBaseAudio() const;   // the recording as the setup above would leave it (the processed version; the original if there is none)
    [[nodiscard]] VoiceFinishingSettings FinishingChoice() const;
    [[nodiscard]] std::vector<float> FinishingForPlayback(bool withFinishing) const;   // the recording without or with the options, and "as heard on the air" when that is ticked
    void FinishingPresetChosen(int index);                          // fills the reverb boxes from the preset (or from the current Settings)
    void ResetFinishingFromResult();                                // starts the finishing options from the suggestion and the current Settings
    void UseFinishingOptions();
    void FeedPlayback();
    // Real TX Width combo options, read once at BuildUi time - see
    // _bandwidthChecks's own remarks.
    std::vector<double> BatchWidthsHzTicked() const;

    MainWindow* _mainWindow; // not owned

    QLabel* _introLabel = nullptr;

    // Overall progress (2026-10-09): which of the four steps the setup is on.
    QProgressBar* _overallProgress = nullptr;
    QLabel* _overallLabel = nullptr;

    // Plain-words explanations under each result, the before/after summary, listen-back and undo (2026-10-09).
    QLabel* _micGainExplain = nullptr;
    QLabel* _levelerExplain = nullptr;
    QLabel* _cfcExplain = nullptr;
    QLabel* _compressorExplain = nullptr;
    QLabel* _dexpExplain = nullptr;
    QLabel* _eqExplain = nullptr;
    QLabel* _overallExplain = nullptr;
    QLabel* _setupAdvice = nullptr;   // room echo, popping, distance (hl2/audio/tx_mic_checks.hpp)
    QPushButton* _playOriginalButton = nullptr;
    QPushButton* _playProcessedButton = nullptr;
    QPushButton* _stopPlayButton = nullptr;
    QPushButton* _startOverButton = nullptr;
    QCheckBox* _finPop = nullptr;
    QDoubleSpinBox* _finPopThreshold = nullptr;
    QCheckBox* _finOnAir = nullptr;              // play it as the other station hears it (narrow filter and band noise)
    QCheckBox* _finDeEsser = nullptr;
    QDoubleSpinBox* _finDeEsserThreshold = nullptr;
    QCheckBox* _finReverb = nullptr;
    QComboBox* _finReverbPreset = nullptr;
    QDoubleSpinBox* _finDamping = nullptr;
    QDoubleSpinBox* _finDecay = nullptr;
    QDoubleSpinBox* _finMix = nullptr;
    QDoubleSpinBox* _finPredelay = nullptr;
    QPushButton* _finPlayWithout = nullptr;
    QPushButton* _finPlayWith = nullptr;
    QPushButton* _finStop = nullptr;
    QPushButton* _finUse = nullptr;
    QPushButton* _revertButton = nullptr;
    std::vector<float> _rawSamples;
    std::unique_ptr<hl2::audio::WasapiPlayer> _player;
    QTimer* _playTimer = nullptr;
    std::vector<float> _playBuffer;
    size_t _playPos = 0;
    QElapsedTimer _playClock;

    // Batch bandwidth checklist, 2026-09-27 - one QCheckBox per real
    // _txWidthCombo entry (built once from its item list, same list the
    // real Settings > Transmit > TX width control offers) plus its own Hz value,
    // ticked by the operator before Start - the currently-selected width
    // is pre-ticked by default, every other entry unticked.
    QWidget* _bandwidthChecklistGroup = nullptr;
    std::vector<QCheckBox*> _bandwidthChecks;
    std::vector<double> _bandwidthCheckWidthsHz; // parallel array to _bandwidthChecks
    std::vector<QString> _bandwidthBaseText;      // the width's own name, before the "set up" / "not yet" status is added
    QSlider* _toneSliders[3] = {nullptr, nullptr, nullptr};   // bass, middle, treble
    QLabel* _toneLabels[3] = {nullptr, nullptr, nullptr};
    QComboBox* _tonePresetCombo = nullptr;
    void RefreshBandwidthStatus();

    // After a setup, a changed tone or operating style works the result out again from the same recording (a short pause after the last change).
    void ScheduleRework();
    QTimer* _reworkTimer = nullptr;
    QLabel* _reworkLabel = nullptr;
    bool _reworking = false;            // a rework is being worked out, so the next result is the reworked one
    bool _reapplyAfterRework = false;   // the result being replaced had been applied, so the new one is applied the same way
    QComboBox* _styleCombo = nullptr;            // operating style: rag-chew / natural / contest-DX (compression strength)
    QLabel* _quickToneLabels[3] = {nullptr, nullptr, nullptr};
    QPushButton* _learnNoiseButton = nullptr;
    QLabel* _roomNoiseLabel = nullptr;
    BandCompareWidget* _voiceGraph = nullptr;     // your voice before and after, by frequency
    QLabel* _resetFirstNote = nullptr;
    QPushButton* _startButton = nullptr;

    // Phase 1 - noise floor.
    QWidget* _noiseFloorGroup = nullptr;
    QLabel* _noiseFloorStatusLabel = nullptr;
    QProgressBar* _noiseFloorProgress = nullptr;
    QTimer* _noiseFloorCountdownTimer = nullptr;
    int _noiseFloorCountdownMsRemaining = 0;

    // Phase 2 - live level check.
    QWidget* _levelCheckGroup = nullptr;
    QLabel* _levelCheckStatusLabel = nullptr;
    QProgressBar* _levelMeter = nullptr;
    QPushButton* _levelCheckContinueButton = nullptr;

    // Phase 3 - main adaptive recording.
    QWidget* _recordGroup = nullptr;
    QLabel* _recordStatusLabel = nullptr;
    QProgressBar* _recordProgress = nullptr;
    QTimer* _recordCountdownTimer = nullptr;
    int _recordCountdownMsRemaining = 0;

    QWidget* _resultsGroup = nullptr; // hidden until a result exists

    QLabel* _micGainCurrentLabel = nullptr;
    QLabel* _micGainSuggestedLabel = nullptr;
    QCheckBox* _applyMicGainCheck = nullptr;

    QLabel* _compressorCurrentLabel = nullptr;
    QLabel* _compressorSuggestedLabel = nullptr;
    QCheckBox* _applyCompressorCheck = nullptr;

    EqCurveWidget* _eqPreviewCurve = nullptr;
    std::vector<QDoubleSpinBox*> _eqPreviewSpins; // hidden, hold SUGGESTED values only - feed _eqPreviewCurve via the same real widget the actual TX Graphic EQ tab uses
    QDoubleSpinBox* _eqPreviewPreampSpin = nullptr; // hidden, always 0 - this wizard doesn't suggest a preamp change, only per-band shape
    QCheckBox* _applyEqCheck = nullptr;

    // Leveler + CFC, 2026-09-27 - see tx_mic_analysis.hpp's own top remarks
    // for why these are now real suggestions instead of left untouched.
    QLabel* _levelerCurrentLabel = nullptr;
    QLabel* _levelerSuggestedLabel = nullptr;
    QCheckBox* _applyLevelerCheck = nullptr;

    QLabel* _cfcCurrentLabel = nullptr;
    QLabel* _cfcSuggestedLabel = nullptr;
    QCheckBox* _applyCfcCheck = nullptr;

    // DEXP, 2026-09-27 ("ROUND 2") - real noise-gate/downward-expander
    // suggestion from the background noise-floor test (see
    // tx_mic_analysis.hpp's own remarks).
    QLabel* _dexpCurrentLabel = nullptr;
    QLabel* _dexpSuggestedLabel = nullptr;
    QCheckBox* _applyDexpCheck = nullptr;

    QLabel* _nrCurrentLabel = nullptr;
    QLabel* _nrSuggestedLabel = nullptr;
    QCheckBox* _applyNrCheck = nullptr;
    QLabel* _nrExplain = nullptr;

    QLabel* _deEsserCurrentLabel = nullptr;
    QLabel* _deEsserSuggestedLabel = nullptr;
    QCheckBox* _applyDeEsserCheck = nullptr;
    QLabel* _deEsserExplain = nullptr;

    QLabel* _batchProfilesLabel = nullptr; // lists any OTHER bandwidth profiles saved automatically this run

    QPushButton* _applyButton = nullptr;
    QPushButton* _closeButton = nullptr;
    QLabel* _applyStatusLabel = nullptr; // "Applied." confirmation - the button dimming alone (2026-09-01, user: "it just stays in the window with apply selected but dimmed thats it") wasn't a clear enough signal that anything actually happened

    hl2::audio::TxMicSuggestedSettings _lastSuggested;
    hl2::audio::TxMicCurrentSettings _lastCurrent;
    bool _hasResult = false;
};

} // namespace hl2::gui
