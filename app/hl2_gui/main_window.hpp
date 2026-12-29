#pragma once

#include <memory>

#include "quick_swr_state.hpp"
#include "tx_audio_check.hpp"
#include "accessory_addon.hpp"
#include "audio_scope.hpp"

class QBoxLayout;

#include <array>
#include <functional>
#include <limits>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <thread>
#include <vector>
#include <unordered_map>

#include <QHash>
#include <QStringList>
#include <QList>
#include <QDateTime>
#include <QElapsedTimer>
#include <QMainWindow>
#include <QMenuBar>
#include <QPointer>
#include <QVector>

#include "cat_serial_port.hpp"
#include "cat_tcp_server.hpp"
#include "custom_meter_source.hpp"
#include "digital_decodes_window.hpp"
#include "decode_board.hpp"
#include "dx_board.hpp"
#include <map>
#include <string>
#include "tuning_dial_window.hpp"
#include "world_clock.hpp"
#include "loupedeck_layout_window.hpp"
#include "tx_log.hpp"
#include "hl2/hardware/amp_band_follow.hpp"
#include "freedv_auto_tune.hpp"
#include "freedv_sort.hpp"
#include "freedv_mode_follow.hpp"
#include "hl2/audio/filter_fit.hpp"
#include "hl2/audio/rx_assist.hpp"
#include "auto_mode_badges.hpp"
#include "hl2/hardware/station_step.hpp"
#include "hl2/cat/cat_tx_gate.hpp"
#include "hl2/protocol/constant_power_controller.hpp"
#include "logo_window.hpp"
#include "notch_overlay.hpp"
#include "jt_rx_controller.hpp"
#include "psk_map_window.hpp"
#include "qsl_viewer_window.hpp"
#include "slice_overlay.hpp"
#include "slices_window.hpp"
#include "hl2/wdsp/slice_bank.hpp"
#include "shortwave_schedule.hpp"
#include "spectrum_insight_overlay.hpp"
#include "anti_vox.hpp"
#include "health_check.hpp"
#include "agc_lines_overlay.hpp"
#include "gpu_renderer_backend.hpp"
#include "live_streamer.hpp"
#include "profile_store.hpp"
#include "waiting_spot_speech.hpp"

#include "hl2/audio/audio_devices.hpp"
#include "hl2/audio/asio_device.hpp"
#include "hl2/audio/peak_limiter.hpp"
#include "hl2/audio/band_level_meter.hpp"
#include "hl2/audio/replay_buffer.hpp"
#include "hl2/audio/iq_wav.hpp"
#include "hl2/audio/wav_recorder.hpp"
#include "hl2/translate/speech_mixer.hpp"
#include "hl2/translate/voice_commands.hpp"
#include "hl2/audio/tx_mic_analysis.hpp"
#include "hl2/audio/tx_noise_reducer.hpp"
#include "hl2/audio/tx_finishing_chain.hpp"
#include "hl2/audio/wasapi_capture.hpp"
#include "hl2/audio/wasapi_player.hpp"
#include "hl2/dxcluster/spot_parser.hpp"
#include "hl2/swl/calendar_events.hpp"
#include "hl2/hardware/antenna_switch_controller.hpp"
#include "hl2/hardware/atr1000_controller.hpp"
#include "hl2/hardware/juma_controller.hpp"
#include "hl2/hardware/rotator_controller.hpp"
#include "hl2/midi/midi_controller.hpp"
#include "hl2/midi/midi_mapping.hpp"
#include "hl2/tci/tci_server.hpp"
#include "hl2/protocol/auto_attenuate_controller.hpp"
#include "hl2/protocol/hl2_native_swr.hpp"
#include "hl2/protocol/radio_session.hpp"
#include "hl2/beacon/beacon_listener.hpp"
#include "radio_link.hpp"
namespace hl2::gui { class DabWindow; }
namespace hl2::gui { class AircraftWindow; }
#include "hl2/audio/wfm_demod.hpp"
#include "hl2/hf/listener.hpp"
#include "hl2/dv/voice_decoder.hpp"
#include "hl2/protocol/swr_trip_monitor.hpp"
#include "hl2/protocol/tx_frame_sender.hpp"
#include "hl2/protocol/tx_safety_timer.hpp"
#include "hl2/freedv/freedv_modem.hpp"
#include "hl2/freedv/freedv_reporter_client.hpp"
#include "hl2/freedv/rade_codec.hpp"
#include "hl2/freedv/rade_v2_decoder.hpp"
#include "ft4_rx_controller.hpp"
#include "ft8_rx_controller.hpp"
#include "jtty_rx_controller.hpp"
#include "cw_rx_controller.hpp"
#include "cw_skimmer_controller.hpp"
#include "text_mode_rx_controller.hpp"
#include "sstv_rx_controller.hpp"
#include "hl2/textmodes/text_modulators.hpp"
#include "custom_meter_source.hpp"
#include "support_report.hpp"
#include "hl2/cw/morse_keyer.hpp"
#include "ft_qso_tracker.hpp"
#include "pskreporter_uploader.hpp"
#include "wspr_rx_controller.hpp"
#include "wsprnet_uploader.hpp"
#include "hl2/ft8/ft8_qso.hpp"
#include "hl2/wspr/wspr_message.hpp"
#include "hl2/wspr/wspr_modulator.hpp"
#include "hl2/wspr/wspr_tx.hpp"
#include "hl2/wdsp/noise_floor_tracker.hpp"
#include "hl2/wdsp/spectrum_analyzer.hpp"
#include "hl2/wdsp/wdsp_channel.hpp"
#include "hl2/wdsp/puresignal_capture.hpp"
#include "hl2/wdsp/puresignal_control.hpp"
#include "hl2/wdsp/ps_spectrum.hpp"
#include "ps_spectrum_view.hpp"
#include "ps_amp_view.hpp"
#include "ps_graphs.hpp"
#include "ps_badge.hpp"
#include "hl2/wdsp/wdsp_tx_channel.hpp"
#include "operator_profile.hpp"
#include "radio_constants.hpp"
#include "spectrum_spot.hpp"
#include "hl2/audio/rx_denoiser.hpp"
#include "vfo_favorites.hpp"
#include <random>

#include "ft8_tx_sequencer.hpp"
#include "solar_weather_client.hpp"
#include "weather_client.hpp"
#include "weather_popup.hpp"
#include "settings_links.hpp"

class QCheckBox;
class QMessageBox;
class QGraphicsOpacityEffect;
class QStackedWidget;
class QSplitter;
class QCloseEvent;
class QComboBox;
class QDoubleSpinBox;
class QGroupBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QListWidget;
class QListWidgetItem;
class QProgressBar;
class QPushButton;
class QRadioButton;
class QShortcut;
class QSlider;
class QSpinBox;
class QTableWidget;
class QTabWidget;
class QNetworkAccessManager;
class QProcess;
namespace hl2::logbook { struct Qso; }
class QTimer;
class QVBoxLayout;

namespace hl2::gui {
class SpectrumWidget;
class WaterfallWidget;
class Waterfall3DDecor;
enum class Waterfall3DCamera;
class Waterfall3DWidget;
class QRhiWaterfall3DWidget;
class OpenGLSpectrumRenderer;
class QRhiSpectrumRenderer;
class TouchConsoleWindow;
class YouTubeChatWindow;
class GoLiveWindow;
class ObsMic;
class ObsMicWindow;
class CameraWindow;
class TranslationService;
class TranslationWindow;
class LiveMapWidget;
class MeterWidget;
class VfoDisplayWidget;
// GUI-parity Phase 2 (2026-08-13) window regroup - see each class's own
// header for the real window boundary it mirrors (docs/architecture.md and
// this session's own plan have the full content mapping).
class ReceiverPanel;
// RX1/RX2 floating windows, 2026-08-31 - see each class's own header
// remarks. Each owns the already-fully-built _receiverPanel(2)/
// _spectrumGroup(2) widget subtree (ReceiverPanel/BuildUi's own
// construction is unchanged) laid out in its own top-level QMainWindow, so
// RX1/RX2 can be dragged onto separate monitors independently.
class Rx1Window;
class Rx2Window;
class SettingsWindow;
class CfcConfigWindow;
class TxMetersWindow;
class EffectMetersWindow;
class RxMetersWindow;
class VfoFavoritesWindow;
class FreeDvReporterWindow;
class AntennaSwitchWindow;
class AmplifierWindow;
class RotatorWindow;
class RotatorDialWidget;
class RotatorMapWidget;
class KiwiWindow;
class SecondReceiverWindow;
class RigWindow;
class Atr1000Window;
class LogbookWindow;
class WsjtxLink;
class SystemMonitorWindow;
struct RadioTraffic;
class CrossNeedleMeter;
struct CrossNeedlePower;
struct WsjtxLinkMessage;
class RxSpotsPanel;
class RxSpotsWindow;
class AntennaAnalyzerWindow;
class AntennaDesignerWindow;
class TxMicWizardWindow;
class RxEqWizardWindow;
class TxLogWindow;
class LiveCaptionsWindow;   // View > Live Captions
class HeardWindow;    // View > Where I'm Heard (PSK Reporter reports of this station)
class ShortwaveWindow; // View > Shortwave Station List (EiBi schedule)
class CwSkimmerWindow; // View > CW Skimmer
class ReminderService;   // shortwave / contest / own-event reminders
class RemindersWindow;   // View > Reminders and Events
class BeaconWindow;   // View > Beacon Monitor (NCDXF beacon schedule and listener)
class CustomMetersPanel;
class PluginManager;
class OcLedStripWidget;
class CoverageMapWidget;
class Globe3DWidget;
class QRhiGlobe3DWidget;
class WeatherMapWidget;
}

// First GUI milestone (2026-08-01) - a real, minimal Qt main window
// wiring together every core piece built so far: MetisDiscovery/
// RadioSession (protocol), RxChannel/TxChannel (WDSP), WasapiPlayer/
// WasapiCapture (audio). Deliberately scoped like every other milestone
// in this project: RX is fully wired AND tested against real hardware
// (see this class's own remarks on what's hardware-verified vs. not).
// The TX DSP preview (mic -> TxChannel, continuously running once
// connected) is also safe and real-hardware-tested - it never touches
// the radio, exactly like tools/tx_audio_bench. Only the actual "key the
// radio" path (PTT -> RadioSession::StartTx/SendTxChunk/StopTx) is
// code-complete but NOT YET hardware-verified - this project's own
// inherited "no unattended TX" rule means that specific path needs the
// user present to test, same discipline as every other TX-adjacent piece
// built here so far.
namespace hl2::gui {

class MainWindow : public QMainWindow {
    Q_OBJECT

    // GUI-parity Phase 2 (2026-08-13) window regroup - each of these owns a
    // real slice of what used to be one giant BuildUi(), but the widgets it
    // builds must stay wired to MainWindow's own existing private slots
    // (OnAgcSettingsChanged, OnCfcSettingsChanged, ...) so the underlying
    // TxChannel/RxChannel/RadioSession calls those slots make are byte-for-
    // byte unchanged (TX audio is frozen - see a project note
    // frozen). Friending each new class rather than promoting ~150 widget
    // pointers and ~25 slots to public keeps that same "MainWindow alone
    // owns the wiring" discipline the single-file version already had - a
    // deliberate choice over the alternative (a much larger, riskier rewrite
    // of every settings-changed handler to read from other classes'
    // widgets), documented here rather than left implicit.
    friend class ReceiverPanel;
    friend class Rx1Window;
    friend class Rx2Window;
    friend class CatHostAdapter; // CAT (Settings > CAT) reads/drives the radio through the same widgets the UI uses
    friend class SettingsWindow;
    friend class CfcConfigWindow;
    friend class TxMetersWindow;
    friend class RxMetersWindow;
    friend class VfoFavoritesWindow;
    friend class FreeDvReporterWindow;
    friend class AntennaSwitchWindow;
    friend class AmplifierWindow;
    friend class RotatorWindow;
    friend class KiwiWindow;
    friend class SecondReceiverWindow;
    friend class Atr1000Window;
    friend class AntennaAnalyzerWindow;
    friend class AntennaDesignerWindow;
    friend class TxMicWizardWindow;
    friend class RxEqWizardWindow;
    friend class TxLogWindow;
    friend class GoLiveWindow;
    friend class RxSpotsWindow;
    friend class CustomMetersPanel;   // "This HUD's settings..." on a HUD's right-click menu

public:
    QMenuBar* menuBar() const { return _menuBar; } // in the top bar's row, not QMainWindow's own menu line
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    MainWindow(const MainWindow&) = delete;
    MainWindow& operator=(const MainWindow&) = delete;

    // Digital Decodes window (FT8/FT4/WSPR), 2026-10-05 - the bounded
    // session history lives here so decodes made while the window was
    // closed still appear when it is first opened. Public because the
    // window reads/clears it from its own member functions.
    [[nodiscard]] const std::deque<DigitalDecodeRow>& DigitalDecodeHistory() const;
    /// The recent decodes with what the logbook says about each station, for the drawn layouts (decode_board.hpp).
    [[nodiscard]] std::vector<DecodeEntry> DecodeBoardEntries();
    /// The DX spots of one receiver's band, and the other things the drawn layouts need (dx_board.hpp).
    [[nodiscard]] DxHooks MakeDxHooks();
    [[nodiscard]] DxData DxBoardData(int rx);
    void ClearDigitalDecodeHistory();

    // Spot announcements (2026-10-05, user: a spoken notification for new spots, in the "Heart - US woman" voice, with an enable/disable).
    // Called by RxSpotsPanel for each spot that has just arrived on a receiver's band; applies the on/off setting, a minimum gap between
    // announcements and a never-twice rule, then speaks it over the radio audio through the spoken-translation voice.
    void AnnounceNewSpot(const QString& call, double freqKhz, const QString& mode, const QString& spotter, const QString& band);
    // Builds the DX Spots window (hidden) if it does not exist yet, so announcements work without it ever having been opened.
    void EnsureRxSpotsWindow();
    void FetchLatestDxSpots();   // the DX Spots window or a DX spots HUD has been opened
    void EnsureSpotAnnouncementFeed();   // the DX Spots window's panels get the cluster feed and the servers connect, without showing the window (spoken spots need that)
    void SpeakSpot(const QString& call, double freqKhz, const QString& mode, const QString& spotter, const QString& band);   // the one announcement of a group of spots
    void TrySpeakWaitingSpot();   // speaks it if its turn has come; run by _spotSpeechTimer while one waits
    void StopSpotSpeech();        // "Speak new spots" switched off
    bool _spotBatchPending = false;   // a group of spots is being collected (see AnnounceNewSpot)
    hl2::gui::WaitingSpotSpeech _waitingSpot;   // see waiting_spot_speech.hpp
    QTimer* _spotSpeechTimer = nullptr;
    qint64 _spotVoiceStartingMs = 0;   // an announcement was handed to the voice and has not been heard to start yet
    // Spoken spots stay quiet for the first minute after the program starts (user, 2026-11-27).
    static constexpr std::chrono::seconds kSpotSpeechStartDelay{60};
    const std::chrono::steady_clock::time_point _startedAt = std::chrono::steady_clock::now();
    bool _spotVoiceMissingShown = false;

    // Roger beep helpers (2026-10-05) - public because the Settings window's preview/import buttons use them.
    /// Where imported custom roger beeps are kept (one mono 48 kHz .wav each).
    [[nodiscard]] QString RogerBeepFolder() const;
    /// The beep as currently set up (built-in style or imported clip, at the chosen level), 48 kHz mono, with a short lead-in pause.
    [[nodiscard]] std::vector<float> CurrentRogerBeep() const;
    /// Plays the current beep through the PC's speakers (not the radio) so it can be auditioned.
    void PreviewRogerBeep();

    // TX Mic Wizard ROUND 2 (2026-09-27) timing constants - public
    // (rather than private-plus-friend) since TxMicWizardWindow reads
    // them from its own free (non-member) file-scope constant
    // initializers, where C++ friendship doesn't reach (friendship
    // extends to a class's own member functions, not to arbitrary code
    // elsewhere in the same translation unit) - see that window's own
    // remarks (tx_mic_wizard_window.cpp) for why these live here as one
    // shared source of truth instead of being duplicated.
    static constexpr int kMicWizardNoiseFloorSeconds = 3; // "stay silent" - long enough for a stable RMS read, short enough to stay quick
    static constexpr int kMicWizardMinRecordSeconds = 6;  // "a few sentences" - the real floor of the adaptive range
    static constexpr int kMicWizardMaxRecordSeconds = 30; // agreed hard cap - see hl2::audio::ShouldExtendRecording's own remarks

protected:
    /// Real bug found 2026-08-14 (user: "any changes made to the settings
    /// save and reload") - every OTHER window in this app deliberately
    /// hides instead of really closing (ignore()+hide() in its own
    /// closeEvent, e.g. ControlsWindow's own remarks) so a lazily-
    /// constructed window reopened later comes back instantly. MainWindow
    /// itself had NO override at all, relying entirely on Qt's own
    /// `quitOnLastWindowClosed` to notice every window is eventually
    /// hidden and quit automatically - proven NOT to reliably fire here:
    /// closed every window including MainWindow itself (in order, via UI
    /// Automation), and the process kept running invisibly afterward, CPU
    /// climbing the whole time from the still-live radio session, until
    /// force-killed. Since ~MainWindow() is where RestoreWindowLayout's
    /// own save counterpart lives, an app that never really quits means
    /// NOTHING from the save-screen-layout/settings-persistence work
    /// would ever actually persist in real use - this is likely the exact
    /// root cause of the user's own original "not loading in the same
    /// layout on exit" report, from BEFORE any of today's other bugs.
    /// Explicit quit() here removes the dependency on that unreliable
    /// automatic detection - closing MainWindow is now unambiguously
    /// "exit the app," matching what a user actually expects the X button
    /// to do (every other window keeps its own existing hide-not-close
    /// behavior unchanged).
    ///
    /// UPDATE 2026-08-15 (user: "check when i close the app it is not
    /// left running in background") - the 08-14 fix above was NOT actually
    /// sufficient: live-tested with several floating windows open (Settings/
    /// Controls/TxMeters/Amplifier/Antenna Switch/Touch Console), closing
    /// MainWindow left the process running for 10+ seconds with CPU still
    /// climbing and every one of those OTHER windows still fully alive -
    /// same exact symptom the 08-14 fix was supposed to have already
    /// solved. Root cause: qApp->quit() only requests the event loop
    /// return, it does nothing to close OTHER already-open top-level
    /// windows, and Disconnect() (stops the radio session's background
    /// threads) was only ever reached later via ~MainWindow(), whose
    /// timing proved unreliable with multiple windows open. closeEvent now
    /// does the real teardown explicitly instead: calls Disconnect()
    /// itself, explicitly closes every other top-level window this app
    /// owns, THEN calls qApp->quit(), and finally arms a 3-second
    /// QTimer::singleShot(std::_Exit(0)) safety net so the process is
    /// GUARANTEED to actually end shortly after, regardless of whether
    /// some background thread this session's diagnostic never pinpointed
    /// is still refusing to stop cleanly on its own.
    void closeEvent(QCloseEvent* event) override;

    /// Top-bar live-mirror widgets (2026-09-13 - the top bar's own Mic Gain
    /// spinbox mirrors SettingsWindow's real _micGainSpin) need their
    /// enabled state kept in sync with that master widget, which lives in
    /// a different window - same real mechanism as Rx1Window::
    /// MirrorEnabledState/eventFilter (that class's own remarks), just not
    /// reusable across windows since it's a private QDockWidget member
    /// there. `_topBarEnabledMirrors` (master -> mirror) + this override
    /// duplicate that mechanism rather than share it, since this is
    /// currently a single mirror - worth factoring into a shared helper if
    /// a third window ever needs the same trick.
    bool eventFilter(QObject* watched, QEvent* event) override;

    /// Real crash fix, 2026-09-04 - see RestoreWindowLayout's own remarks
    /// (main_window.cpp) for the full investigation. RestoreWindowLayout()
    /// used to run synchronously from the constructor (then, briefly, via
    /// a QTimer::singleShot(0,...) defer that reduced but did not
    /// eliminate the crash - confirmed by a real Debug-build stack trace,
    /// a project note). A
    /// generic "next event-loop tick" timer still races the window's own
    /// first native-handle creation. showEvent() is the Qt-idiomatic
    /// signal that this widget has genuinely become visible on screen -
    /// waiting for it (once, via _windowLayoutRestored) means
    /// RestoreWindowLayout()'s own QMainWindow::restoreState() call (which
    /// can reparent RX1/RX2 into their own top-level window via
    /// QDockWidget::setFloating()) never runs before this window's native
    /// handle has actually settled - conclusively proven to eliminate the
    /// crash by a diagnostic build that skipped restoreState() entirely
    /// and never crashed.
    void showEvent(QShowEvent* event) override;

    /// The control bar stays at the bottom of the main screen while the receivers float (2026-12-11), see main_window_display_mode.cpp.
    void changeEvent(QEvent* event) override;
    bool nativeEvent(const QByteArray& eventType, void* message, qintptr* result) override;
    void SetUpControlBar();
    void ScheduleControlBarFit();
    void FitControlBar();
    void UpdateStatusRow();   // the status row is only there while it has something to say

public:

    // Public so the free CFC default-value constants in main_window.cpp's
    // own anonymous namespace can size their std::array against it.
    // 10, not 5, as of 2026-08-03 - the user's own real, live, on-air-
    // confirmed "SSB 3.3k CFC" reference profile (read from a known-good reference implementation's own
    // settings database) has a genuine 10-node curve, not 5; the CFC
    // table/loop in BuildUi/ConnectWorker is already node-count-driven
    // (same pattern as the 10-band TX EQ), so this is a one-line bump,
    // not a GUI restructure.
    static constexpr int CfcNodeCount = 10;

    // Touch console support, 2026-08-03 - a deliberately narrow public
    // surface so a separate TouchConsoleWindow can drive/observe the
    // SAME live radio/hardware state without this class handing out its
    // actual widgets or duplicating RadioSession/RxChannel/TxChannel/
    // AntennaSwitchController/JumaController ownership - there is
    // exactly one of each in the whole process regardless of how many
    // windows are open. Only covers what the touch console's own
    // mockup actually needs (VFO/mode/volume/PTT/favorites/antenna
    // switch/amplifier) - not a general "expose everything" API.
    // Definitions in the .cpp, not inline here - despite looking like
    // trivial one-liners, several dereference _frequencyEdit/_volumeSlider/
    // _sMeterBar/_pttButton, whose full QLineEdit/QSlider/QProgressBar/
    // QPushButton types are only forward-declared in this header (this
    // project's own established convention, keeping heavy Qt headers
    // out of every file that includes main_window.hpp) - calling a
    // method on a forward-declared type needs the complete type visible
    // at the call site, so these can't be inline here.
    [[nodiscard]] bool IsRadioConnected() const { return _connected; }
    /// The live-translation service (also used by the Logbook's "Dictate note"); never null after construction.
    [[nodiscard]] TranslationService* TranslationServicePtr() const { return _translationService.get(); }
    [[nodiscard]] double CurrentFrequencyMhz() const;
    /// The highest frequency that may be typed in: Settings' Max RX Freq, or the dongle's own top with an RTL-SDR connected.
    [[nodiscard]] double MaxTuneMhz() const;
    /// The top of the display and entry boxes for the connected receiver (60 MHz for everything but the VHF/UHF ones).
    [[nodiscard]] double TuningCeilingMhz() const;
    void ApplyTuningCeiling();
    std::atomic<bool> _wfmRx1{false};   // RX1 is in broadcast FM: its audio comes from _wfmDemod, not WDSP
    hl2::audio::WfmDemodulator _wfmDemod;   // receive thread only
    std::atomic<bool> _fmStereo{false};     // FM stereo wanted (SDRplay); set from the UI once a second
    std::atomic<bool> _fmStereoHeard{false};
    std::vector<float> _wfmSide;            // (L-R)/2 of the block being played; receive thread only
    std::unique_ptr<hl2::audio::WasapiPlayer> _wfmPlayer;   // the speaker feed while stereo plays; receive thread only
    [[nodiscard]] bool EnqueueFmStereo(std::span<const float> middle, std::span<const float> side);
    std::mutex _dvMutex;                    // the decoder is started by the window and fed by the receive thread
    hl2::dv::VoiceDecoder _dvDecoder;       // DMR / D-STAR: while it runs, RX1's audio is the decoded voice
    QDialog* _dvWindow = nullptr;
    void ShowDigitalVoiceWindow();
    hl2::hf::Listener _hfListener;          // weather fax and NAVTEX; fed by the receive thread
    QDialog* _hfWindow = nullptr;
    void ShowHfWeatherWindow();
    // SDRplay: the Wide slider widens the main spectrum (wide_zoom.hpp). The 5 MHz overview is asked for only
    // while zoomed out, as it costs processor time.
    std::vector<float> _wideDb, _wideEased;   // the latest frame, and what the main spectrum draws on its way there
    double _wideEasedCentreHz = 0.0;
    QElapsedTimer _wideSinceEased;
    double _wideCentreHz = 0.0, _wideSpanHz = 0.0;
    double _wideShownLoHz = 0.0, _wideShownHiHz = 0.0;   // what the main spectrum shows while zoomed out
    float _wideLevelShift = 0.0f;
    bool _wideAsked = false, _wideOnScreen = false;
    QElapsedTimer _wideLastWanted;
    int _wideKept = 0;       // the Wide position, kept over a disconnect (the decoder windows disconnect while they run)
    QSlider* _spectrumWideSlider = nullptr;
    QLabel* _spectrumWideLabel = nullptr;
    int _panBeforeWide = 50;
    bool _wideSliderOut = false;
    void OnSpectrumWideChanged(int value);
    void PollWideView();
    bool WideZoomPixels(const std::vector<float>& narrow, std::vector<float>& wide);
    void ShowDabWindow();
    void EnsureDabWindow();
    void ShowTrackWindow(int kind);   // 0 aircraft, 1 ships, 2 aircraft messages, 3 sensors, 4 APRS, 5 VDL2, 6 weather balloons
    [[nodiscard]] double CurrentFrequency2Mhz() const;   // RX2's frequency in MHz (0 when unknown)
    [[nodiscard]] hl2::wdsp::RxMode CurrentRxMode() const;
    [[nodiscard]] int CurrentVolumePercent() const;
    [[nodiscard]] int CurrentSignalPercent() const;
    /// Raw dBm straight off _sMeterBar - TouchConsoleWindow's own signal
    /// meter (2026-10-01) uses this instead of CurrentSignalPercent so it
    /// can feed a real MeterWidget (same real-units/S-unit-text/MeterStyle
    /// treatment RX1/RX2 get) rather than a plain 0-100 progress bar.
    /// Out-of-line like CurrentSignalPercent just above - _sMeterBar is only
    /// forward-declared (class MeterWidget;) at this point in the header.
    [[nodiscard]] double CurrentSignalDbm() const;
    /// RX1's own accent preset name (see ApplyRx1AccentColor's own remarks
    /// for the "gui/accentColorPresetRx1" setting, default = whatever the
    /// global preset is) - TouchConsoleWindow (2026-10-01, user: "have the
    /// accent colours that is set for rx1 used for the console") polls this
    /// to follow RX1's choice specifically rather than the app-wide one.
    [[nodiscard]] QString Rx1AccentPresetName() const;
    [[nodiscard]] bool IsPttEngaged() const { return _pttEngaged.load(); }
    [[nodiscard]] bool IsPttAvailable() const;
    [[nodiscard]] const std::array<VfoFavoriteSlot, VfoFavorites::SlotCount>& VfoFavoritesSlots() const { return _vfoFavorites; }
    [[nodiscard]] hl2::hardware::AntennaSwitchController* AntennaSwitch() const { return _antennaSwitch.get(); }
    [[nodiscard]] hl2::hardware::JumaController* Amplifier() const { return _amplifier.get(); }
    [[nodiscard]] hl2::hardware::RotatorController* Rotator() const { return _rotator.get(); }
    [[nodiscard]] hl2::hardware::Atr1000Controller* Atr1000() const { return _atr1000.get(); }

    void TouchTuneToFrequencyMhz(double mhz);

    /// CAT control (Kenwood TS-2000 style: three serial ports + one loopback-only TCP port) - creates the shared host
    /// adapter and all four the first time it is called (Settings > CAT builds its tab from them, and the enabled
    /// ones open/start listening right away).
    void EnsureCatPorts();
    /// WSJT-X Link (Settings > External Devices): starts or stops the listener to match the saved settings.
    void ApplyWsjtxLinkSettings();
    [[nodiscard]] QString WsjtxLinkStatusText() const;
    /// CAT TX;/RX; from port `port` (0..2 = serial, 3 = TCP). TX goes through the gate; RX always un-keys a CAT transmission.
    bool CatRequestPtt(bool transmit, int port);
    void ApplyCatTxPolicy();   // pushes the switch + limit to the gate (call after the Settings controls change)
    void CatTxWatchdog();      // called every 100 ms alongside RemoteTxWatchdog
    void UpdateCatTxStatus();
    void CatUnkey(hl2::cat::CatTxEnd reason);
    [[nodiscard]] hl2::gui::CatSerialPort* CatPort(int index) const { return index >= 0 && index < 3 ? _catPorts[index] : nullptr; }
    [[nodiscard]] hl2::gui::CatTcpServer* CatTcp() const { return _catTcpServer.get(); }
    void TouchSetRxMode(hl2::wdsp::RxMode mode);
    /// Same, for a DX/map/waterfall spot's mode text - RxModeForSpot (radio_constants.hpp) decides, so a spot never
    /// switches RX1 from USB/LSB into a digital mode (2026-09-25). Used by every spot click and DX Cluster Auto-tune.
    void TouchSetRxModeForSpot(const QString& spotMode);

    /// Public one-line forwarders to the private RX1/RX2 spot-click
    /// handlers just below (OnWaterfallOverlaySpotClicked/2) - same "a
    /// different translation unit needs this, forward rather than widen
    /// the real handler's own access" precedent as this file's own
    /// TouchTuneToFrequencyMhz/TouchSetRxModeForSpot already establish.
    /// Added 2026-09-28 for RxSpotsPanel (rx_spots_panel.hpp) - the new
    /// per-receiver DX-spot table on each RX window's own bottom row -
    /// double-clicking a row there tunes that RX exactly like every other
    /// spot click in this app already does.
    void TuneRx1ToSpot(double freqKhz, const QString& mode) { OnWaterfallOverlaySpotClicked(freqKhz, mode); }
    void TuneRx2ToSpot(double freqKhz, const QString& mode) { OnWaterfallOverlaySpotClicked2(freqKhz, mode); }
    /// Tunes RX1 to the next recent DX cluster spot on the current band whose country has not been worked on that band yet (newest first; each
    /// call moves on to the next one). Says so in the status bar when there is none.
    void TuneToNextNeededSpot();
    /// After a spot was tuned from a list: fills the logbook entry form (radio frequency, band, mode, the spotted call) without raising it.
    void PrefillLogbookForSpot(const std::string& dxCall);
    /// View > World Clocks.
    void ShowWorldClockWindow();
    /// View > TX Audio Check: record the microphone and hear it through the transmit chain, and pick a profile for each mode.
    void ShowTxAudioCheckWindow();
    QString TxTestRecord();   // why not, or empty once recording
    QString TxTestPlay();
    void StartListenThroughTxChain(const std::vector<float>& message);
    /// The station picked from a spot: shows their local time and puts them on the Contact clock.
    void NoteContact(const QString& call, const QString& band);
    void TouchSetVolume(int percent);
    void TouchToggleRxMute();
    void TouchTogglePtt();
    /// Display-monitor mode (2026-09-26, user: a second monitor showing only RX1/RX2 spectrum + waterfall and the TX/RX meters while
    /// the radio is driven from the touch console). Hides every button in the RX1/RX2 windows and arranges them and the meter
    /// windows on the other monitor; turning it off puts everything back. Does nothing that reparents a window (that crashes on
    /// this hardware, see Rx1Window) - it only hides/shows widgets and moves floating windows.
    void SetDisplayMonitorMode(bool on);
    /// Touch console > Console > "Performance mode" (2026-12-11): only the console stays on screen, with the main window's control bar
    /// along the bottom of the same screen. Every other window, and any panel docked in the main window, is hidden until it is turned
    /// off, so none of them is drawn. Not saved: the program always starts with it off.
    void SetConsolePerformanceMode(bool on);
    [[nodiscard]] bool IsConsolePerformanceMode() const { return _consolePerformance; }
    /// A TX bandwidth edge was dragged in the TX spectrum: `offsetHz` is the pointer's offset from the TX frequency. Sets the TX
    /// width (snapped to the nearest TX Width preset) for modes where the width is adjustable.
    void OnTxSpectrumEdgeDragged(double offsetHz, bool highEdge, bool finished);
    void OnTxSpectrumWidthMarkerClicked(int index);
    /// Shows the TX bandwidth on the TX spectrum (bar and the width text), only touching them when it changed.
    void ShowTxBandwidth(double lowOffsetHz, double highOffsetHz);
    bool _txEdgeDragging = false; // a TX bandwidth edge is being dragged: the meter tick leaves the bar alone, the drag previews the snapped width
    double _txShownBarLow = std::numeric_limits<double>::quiet_NaN();
    double _txShownBarHigh = std::numeric_limits<double>::quiet_NaN();
    [[nodiscard]] bool IsDisplayMonitorMode() const { return _displayMode; }
    // Touch console: transmit panel readings and tap-to-tune on its copy of RX1's spectrum.
    struct TouchTx {
        int drivePercent = 0;
        double micGainDb = 0.0;
        bool tuning = false;
        bool tuneAvailable = false;
        int clips = 0;              // voice keyer clips the operator has
        int playingClip = 0;        // being sent, counted from 1; 0 = none
        bool keyerBusy = false;     // sending, or waiting to send again (repeat or second message)
        bool driveAvailable = false;
    };
    [[nodiscard]] TouchTx TouchTxNow() const;
    void TouchConsoleStopVoice() { StopVoiceKeyer(); }                            // also cancels a pending repeat
    void TouchConsoleVoiceClip(int number) { TouchPlayVoiceKeyerClip(number); }   // refuses over another transmission; a second press stops
    void TouchTuneSpectrumFraction(double fractionX) { OnSpectrumTuneRequested(fractionX); }
    void TouchTuneVfoFavorite(int slot) { TuneVfoFavorite(slot); } // TuneVfoFavorite itself stays private - one-line public forwarder

    /// What the kiosk-style Touch Console needs to show on its toggle tiles (2026-09-26): the same widgets' current
    /// values, read in one go. Never changes anything.
    struct TouchSnapshot {
        QStringList bandNames;
        int bandIndex = -1;
        QStringList stepNames;
        int stepIndex = -1;
        bool rit = false;
        bool split = false;
        bool noiseReduction = false;
        bool noiseBlanker = false;
        bool squelch = false;
        bool notch = false;
        hl2::wdsp::AgcMode agc = hl2::wdsp::AgcMode::Medium;
    };
    [[nodiscard]] TouchSnapshot TouchSnapshotNow() const;

    // MIDI controller support, 2026-08-28 - see hl2/midi/midi_command.hpp's
    // own top-of-file remarks for the full feature background. These widen
    // the same Touch* "drive the real widget, let its existing handler
    // fire" convention above rather than being a parallel mechanism - each
    // one is a one-line forwarder, defined in the .cpp for the same
    // forward-declared-widget-type reason documented just above.
    [[nodiscard]] hl2::midi::MidiController* Midi() const { return _midiController.get(); }
    void TouchStepFrequency(int numSteps);
    void TouchSelectBandIndex(int index);
    void TouchSelectTuneStepIndex(int index);
    void TouchSetRitEnabled(bool enabled);
    void TouchSetRitOffsetHz(int offsetHz);
    void TouchSetSplitEnabled(bool enabled);
    void TouchClickQuickSplit();
    void TouchClickVfoSync();
    void TouchSetAgcMode(hl2::wdsp::AgcMode mode);
    void TouchSetRxFilterWidthHz(int widthHz);
    void TouchSetSquelchEnabled(bool enabled);
    void TouchSetSquelchThreshold(double threshold);
    void TouchSetNb1Enabled(bool enabled);
    void TouchSetNb2Enabled(bool enabled);
    void TouchSetNoiseReductionEnabled(bool enabled);
    void TouchSetStepAttenuateEnabled(bool enabled);
    void TouchSetStepAttenuateDb(int stepAttenuateDb);
    void TouchClickAddNotch();
    void TouchClickDeleteNotch();
    void TouchSetMnfEnabled(bool enabled);
    void TouchSetRx2Volume(int percent);
    // RX2 retune/mode for the TCI server (remote operation, 2026-09-19). Both
    // no-op unless RX2 is enabled, and go through the same widgets/handlers as
    // a click so VFO sync etc. behave identically.
    void TouchTuneRx2ToFrequencyMhz(double mhz);
    void TouchSetRx2Mode(hl2::wdsp::RxMode mode);
    void TouchSetTuneEnabled(bool enabled);
    void TouchSetTxPowerPercent(int percent);
    void TouchSetTxMode(hl2::wdsp::TxMode mode);
    void TouchSetMicGainDb(double gainDb);
    void TouchSetLevelerEnabled(bool enabled);
    void TouchSetLevelerTop(double top);
    void TouchSetCompressorEnabled(bool enabled);
    void TouchSetCompressorGainDb(double gainDb);
    void TouchSetPhaseRotatorEnabled(bool enabled);
    void TouchSetCfcEnabled(bool enabled);
    void TouchSetDexpEnabled(bool enabled);
    void TouchSetPureSignalEnabled(bool enabled);
    void TouchToggleAntennaSwitchConnection();
    void TouchToggleAmplifierConnection();

    // Added 2026-08-28 importing thetis_loupedeck_ct.m2c - same one-line
    // forwarder convention as the block just above, just discovered via a
    // real mapping file's coverage instead of the reference implementation's CatCmd list.
    void TouchToggleAgc();
    void TouchStepBand(int direction);
    void TouchStepMode(int direction);
    void TouchStepFilterWidth(int direction);
    void TouchAdjustRxFilterWidthHz(int deltaHz);
    void TouchAdjustRitOffsetHz(int deltaHz);
    void TouchStepFrequency2(int numSteps);
    void TouchCopyVfoAtoB();
    void TouchCopyVfoBtoA();
    void TouchToggleVox();
    void TouchToggleRadioConnection();
    void TouchSelectRxModeDirect(int modeIndex);
    void TouchSelectAgcModeDirect(int agcModeIndex);
    void TouchSetSnbEnabled(bool enabled);
    void TouchSetAnfEnabled(bool enabled);

    // MIDI "full breadth" follow-up pass, 2026-08-28 - TX-chain/RX-DSP
    // secondary controls, hardware per-port/per-band select, and VFO-
    // favorite store/clear. Same one-line-forwarder convention as every
    // Touch* method above.
    void TouchSetAlcDecay(int decayMs);
    void TouchSetAlcMaxGainDb(double gainDb);
    void TouchSetAlcAttack(int attackMs);
    void TouchSetAlcHang(int hangMs);
    void TouchSetVoxThreshold(double threshold);
    void TouchSetVoxHangMs(int hangMs);
    void TouchSetTxBandpassWindow(int windowIndex);
    void TouchSetTxEqEnabled(bool enabled);
    void TouchSetTxEqPreampDb(double gainDb);
    void TouchSetTxEqBandGainDb(int bandIndex, double gainDb);
    void TouchSetRxEqEnabled(bool enabled);
    void TouchSetRxEqPreampDb(int gainDb);
    void TouchSetRxEqBandGainDb(int bandIndex, int gainDb);
    void TouchSetBinauralEnabled(bool enabled);
    void TouchSetMultiPeakEnabled(bool enabled);
    void TouchSetMultiPeakMarkFreqHz(int freqHz);
    void TouchSetMultiPeakSpaceFreqHz(int freqHz);
    void TouchSetMultiPeakBandwidthHz(int bandwidthHz);
    void TouchSetMultiPeakCwApfModeEnabled(bool enabled);
    void TouchSetCtcssEncodeEnabled(bool enabled);
    void TouchSetCtcssEncodeFreqHz(double freqHz);
    void TouchSetCtcssDecodeEnabled(bool enabled);
    void TouchSetCtcssDecodeFreqHz(double freqHz);
    void TouchSetFmSquelchEnabled(bool enabled);
    void TouchSetFmSquelchThreshold(double threshold);
    void TouchSelectAntennaPort(int index); // calls a method on a forward-declared type - defined in .cpp, see remarks above
    void TouchSelectAmplifierBand(int band); // same reason
    // Amplifier and antenna switch from MIDI buttons (2026-11-30). The controllers themselves refuse changes during transmit.
    void TouchSelectAmplifierGain(int gain);
    void TouchToggleAmplifierOperate();
    void TouchStepAmplifierBand(int direction);
    void TouchClearAmplifierAlarms();
    void ShowAmplifierResult(bool sent); // says why when the amplifier refused a change
    void TouchToggleAntennaAuto();
    void TouchStepAntennaPort(int direction);
private:
    hl2::hardware::AntennaStepGate _antennaStepGate;
    // Rotator and voice keyer from MIDI buttons (2026-11-30).
    hl2::hardware::RotatorStepMemory _rotatorStepMemory;
    bool MidiNumberOk(bool ok, const char* allowed);   // says why when a button's number cannot be used
    void TouchRotatorStop();
    void TouchStepRotator(int direction, int degrees);
    void TouchRotatorGoHeading(int degrees);
    void TouchPlayVoiceKeyerClip(int number);   // counted from 1, as the operator sees them
public:
    void TouchSaveVfoFavorite(int slot) { SaveVfoFavorite(slot); } // SaveVfoFavorite itself stays private
    void TouchClearVfoFavorite(int slot) { ClearVfoFavorite(slot); } // ClearVfoFavorite itself stays private
    void TouchSetRx1SpectrumZoom(int percent);
    void TouchSetRx2SpectrumZoom(int percent);

    /// DX Cluster spot spectrum overlay, 2026-08-27 (user: "option to have
    /// live spots on the spectrum display above the signal traces...
    /// callsign/flag shown"). Called directly by DxClusterPanel::
    /// RenderSpotTable (its own already-existing _mainWindow member, the
    /// TouchTuneToFrequencyMhz retune path's pointer, reused here) every
    /// time its spot list changes - a new spot arrives OR one ages out on
    /// its own 5s prune tick - so this always has a current, live
    /// snapshot with no separate getter/signal-connection needed. Stores
    /// the raw list unconditionally (cheap) but only actually resolves
    /// DXCC country + flag emoji and pushes to the spectrum widgets when
    /// _showDxSpotsOnSpectrum is on - see RefreshDxSpotOverlay's own
    /// remarks. Public because DxClusterPanel is a different class/
    /// translation unit, same reasoning as TouchTuneToFrequencyMhz's own
    /// public-forwarder pattern just above.
    void OnDxClusterSpotsUpdated(const std::vector<hl2::dxcluster::Spot>& spots);

private:
    /// DX spot click-to-tune, 2026-08-27 (user: "do the logbook click-to-
    /// tune spectrum spots too") - connected to all four spectrum
    /// widgets' own SpotTuneRequested. Looks the matching Spot back up in
    /// _lastDxClusterSpots by freqHz (an exact match - SpectrumSpot's own
    /// freqHz was derived from this same value, spot.freqKhz*1000.0, with
    /// no rounding in between) so its mode can be set too, not just its
    /// frequency - same TouchTuneToFrequencyMhz/TouchSetRxMode pair
    /// DxClusterPanel::TuneTo already uses for a Logbook-table
    /// double-click, so both paths land on the identical result. A miss
    /// (spot aged out between the click and this running - a real if
    /// narrow race) silently does nothing rather than tuning to a stale
    /// frequency with no mode information.
    void OnSpectrumSpotTuneRequested(double freqHz);

    /// RX2 twin, 2026-09-11 (real bug found live: clicking a spot on RX2's
    /// spectrum was retuning RX1 instead - all four spectrum widgets'
    /// SpotTuneRequested had been wired to the RX1-only handler just above,
    /// unlike TuneRequested/FrequencyStepRequested on these same RX2
    /// widgets, which already had their own "2" twins). Same
    /// _lastDxClusterSpots lookup-by-freqHz as OnSpectrumSpotTuneRequested,
    /// then delegates to OnWaterfallOverlaySpotClicked2's own already-
    /// correct RX2 tune path rather than duplicating it.
    void OnSpectrumSpotTuneRequested2(double freqHz);

    /// Map/Globe waterfall overlay click-to-tune, 2026-08-29 - connected to
    /// both _waterfallOverlayCoverage's and _waterfallOverlayGlobe's own
    /// SpotClicked (identical signal shape on both, see each class's own
    /// remarks). Same real TouchTuneToFrequencyMhz/TouchSetRxMode pair
    /// every other click-to-tune path in this app already uses (see
    /// OnSpectrumSpotTuneRequested's own remarks just above) - reuses this
    /// file's own MapSpotModeToRxMode rather than a fourth copy.
    void OnWaterfallOverlaySpotClicked(double freqKhz, const QString& mode);
    void OnWaterfallOverlaySpotClicked2(double freqKhz, const QString& mode);

private:
    // The level drag on a receiver's spectrum or waterfall (rx 1 or 2), and what is remembered of it.
    void OnSpectrumScaleDragged(int rx, int dyPixels, bool begin);
    void OnWaterfallScaleDragged(int rx, int dyPixels, bool begin);
    void ApplySpectrumScale(int rx, float lowDb, float highDb);
    void ResetSpectrumScale(int rx);
    void SaveWaterfallLevels(int rx);
    void SetUpScaleDrag(int rx);
    std::array<std::pair<float, float>, 2> _spectrumDragFrom{};
    std::array<std::pair<float, float>, 2> _waterfallDragFrom{};
    // The same for the 3D waterfall (made only when it is switched on). Its levels are its own, apart from the flat waterfall's.
    void SetUp3DWaterfall(int rx, QWidget* view, std::function<std::pair<float, float>()> range,
                          std::function<void(float, float)> setRange);
    void Reset3DWaterfallLevels(int rx);
    std::array<Waterfall3DDecor*, 2> _waterfall3DDecor{};
    std::array<std::function<void(float, float)>, 2> _set3DWaterfallRange{};
    std::array<std::pair<float, float>, 2> _waterfall3DDragFrom{};

private slots:
    void OnConnectClicked();
    void ReconnectAfterRadioChange();   // Settings > Radio type picked while connected: Disconnect, then Connect to the new one
    void OnRxModeChanged(int index);
    void OnRxFilterWidthChanged();
    void OnRxFilterWidthPresetChanged(int index);
    void OnAgcSettingsChanged();
    void OnAutoAgcSettingsChanged();
    void OnAutoAttenuateSettingsChanged();
    void OnStepAttenuateSettingsChanged();
    void OnSquelchSettingsChanged();
    void OnAmSamSettingsChanged();
    void OnNoiseReductionSettingsChanged();
    void OnNoiseBlankerSettingsChanged();
    void OnHl2OptionsSettingsChanged();
    void OnI2CReadClicked();
    void OnI2CWriteClicked();
    void OnN2adrFilterSettingsChanged();
    void PushN2adrFilterForFrequency(uint32_t txFreqHz);
    void ReassertN2adrFilterForTx();
    void OnFmSquelchSettingsChanged();
    void OnMatchedCwFilterSettingsChanged();
    void OnFmDemodSettingsChanged();
    // CB FM Settings - see _fmCbSettingsCheck's own header remarks. Real
    // deviation Hz currently in effect (normal or CB, per the toggle).
    [[nodiscard]] double EffectiveFmDeviationHz() const;
    // Real RX/TX FM passband width Hz currently in effect - nullopt means
    // "no override, use each caller's own existing normal-mode value"
    // (OnRxFilterWidthChanged's _rxFilterWidthSpin, OnTxModeChanged's
    // fixed kAmFmHalfWidthHz constant) so CB OFF changes nothing at all
    // about today's behavior.
    [[nodiscard]] std::optional<double> FmCbBandwidthOverrideHz() const;
    /// The FM transmit passband edges for WDSP (symmetric), from the TX AF Filter and the CB FM settings.
    [[nodiscard]] std::pair<double, double> FmTxFilterEdges() const;
    void OnMultiPeakSettingsChanged();
    void OnBinauralSettingsChanged();
    void OnRxAdvancedFilterSettingsChanged();
    void OnRxBandpassWindowChanged2();
    // RX2 mirrors of the FM/Digital/Multi-Peak/Binaural cluster above,
    // 2026-09-18 (continuing the RX1/RX2 symmetry pass - reverses the
    // 2026-08-14 "RX1 only, RX2's own scope is deliberately trimmed"
    // precedent these five groups were built under). Same one-handler-per-
    // widget-cluster shape as RX1's own equivalents just above.
    void OnFmSquelchSettingsChanged2();
    void OnMatchedCwFilterSettingsChanged2();
    void OnFmDemodSettingsChanged2();
    void OnMultiPeakSettingsChanged2();
    void OnBinauralSettingsChanged2();
    void OnTxAdvancedSettingsChanged();
    // NR/ANF/NR2 full tunable surface, 2026-08-28 (user shared a real
    // known-good reference implementation's Setup > DSP > NR/ANF screenshot: Taps/Delay/Gain/Leak for
    // NR and ANF, NR2's Gain Method/NPE Method/AE Filter/Noise Post
    // Proc/Position - "the ability to change the settings that i want").
    // WDSP backend for every one of these already existed (RxChannel::
    // SetNoiseReductionVals/SetNotchFilterVals/SetSpectralNoiseReduction-
    // GainMethod/NpeMethod/ArtifactEliminatorEnabled/PostProcessing/
    // TrainedParams, wdsp_channel.hpp) - only the UI was missing.
    void OnNrAnfValsSettingsChanged();
    void OnNr2SettingsChanged();
    void ApplyExpertDsp(bool rx2);
    void ApplyAutoNrLimits(bool rx2);
    [[nodiscard]] bool QsoRecorderTakingTx() const;   // Auto NR's four limits from Settings > Expert
    void ApplyRxEqShape(hl2::wdsp::RxChannel& rx, int preampDb, std::span<const int> bandGains);
    void OnNnrSettingsChanged(); // NNR (WDSP 2.10 neural noise reduction) model/position/tuning, RX1

    // RX2 - a real second receiver, 2026-08-13 (the project plan).
    // Parallel slot set for RX2's own hand-duplicated ReceiverPanel widgets
    // (_rxModeCombo2 etc, see this class's own member remarks below) -
    // matches the VAC1/VAC2 "hand-duplicate for exactly two real instances"
    // precedent already established in this file, not a generic per-index
    // refactor. Each one is the RX2-targeted mirror of its RX1 namesake
    // just above/below it.
    void OnRxModeChanged2(int index);
    void OnBandSelected2(int index);
    void OnFrequencyEditingFinished2();
    void OnVfoDigitStepRequested2(double newFrequencyHz);
    void OnAgcSettingsChanged2();
    void OnSquelchSettingsChanged2();
    void OnAmSamSettingsChanged2();
    void OnNoiseReductionSettingsChanged2();
    void OnNrAnfValsSettingsChanged2(); // RX2 mirror of OnNrAnfValsSettingsChanged
    void OnAutoAgcSettingsChanged2();   // RX2 mirror of OnAutoAgcSettingsChanged
    void OnNr2SettingsChanged2();       // RX2 mirror of OnNr2SettingsChanged
    void OnNnrSettingsChanged2();       // RX2 mirror of OnNnrSettingsChanged
    // VFO Sync ("VFO B") - lives on RX1's panel only (only enabled on
    // ReceiverIndex==0 with 2+ receivers active) - see
    // ApplyVfoSync's own remarks for the real mechanism (Rx1ToRx2/
    // Rx2ToRx1/Nothing cases).
    void OnVfoSyncToggled(bool enabled);
    void OnRxEqSettingsChanged();
    void OnRxEqSettingsChanged2();
    void OnBandSelected(int index);
    void SyncDxClusterServersToCurrentBand();
    void SyncRx2WaterfallOverlayBand();
public:
    /// The cluster's name for the band a receiver (1 or 2) is tuned to; empty when its frequency is not known. What the DX spot lists show.
    [[nodiscard]] std::string ReceiverBand(int rx) const;
    [[nodiscard]] bool Rx2SwitchedOn() const;
private:
    void OnFrequencyEditingFinished();
    void OnVfoDigitStepRequested(double newFrequencyHz);
    void OnSplitToggled(bool enabled);
    void OnTxFrequencyEditingFinished();
    void OnQuickSplitClicked();
    void OnRitToggled(bool enabled);
    void OnRitOffsetChanged(int value);
    void OnIfShiftChanged(int value);
    void OnMnfSettingsChanged();
    void OnAddNotchClicked();
    void OnDeleteNotchClicked();
    void OnTuneStepChanged();
    void OnTooltipsToggled(bool enabled);
    void OnMetersGradientChanged();
    void OnMeterStyleChanged();
    /// Accent color theme preset, 2026-09-13 (user: "can we add some
    /// themes to the app" -> "a few alternate accent colors") - same
    /// qApp-property-then-persist convention as OnMetersGradientChanged
    /// just above, but this one affects the shared QSS EVERY window in
    /// this app applies (theme.hpp's own BuildFluentStyleSheet), not just
    /// meter widgets, so it calls ApplyAccentColorToAllWindows below
    /// instead of repainting a fixed short list of meter-hosting windows.
    void OnAccentColorChanged();
    /// Re-applies BuildFluentStyleSheet() (theme.hpp) to every top-level
    /// window this app owns, called once from OnAccentColorChanged above
    /// and once from BuildUi's own startup restore. Reaches _logbookWindow's
    /// own _statsWindow/_mapsWindow via LogbookWindow::ReapplyTheme (same
    /// "MainWindow can't see another window's own children" reasoning as
    /// LogbookWindow::CloseOwnedWindows). Safe to call for any window
    /// that hasn't been constructed yet (ReapplyThemeTo no-ops on nullptr).
    void ApplyAccentColorToAllWindows();
    /// Applies RX1's accent colour to every floating panel (see theme.hpp PanelStyleSheet).
    void ApplyPanelAccent();
    /// RX1/RX2's own independent accent color, 2026-09-17 (user: "add a
    /// tab so each rx has the choice of accent colours") - same qApp-
    /// property-then-persist convention as OnAccentColorChanged above, but
    /// scoped to ONE window instead of every window in the app: persists
    /// to its own settings key ("gui/accentColorPresetRx1"/"...Rx2", not
    /// the shared "gui/accentColorPreset"), then calls ApplyRx1AccentColor/
    /// ApplyRx2AccentColor below rather than ApplyAccentColorToAllWindows -
    /// RX1/RX2 are deliberately excluded from that all-windows sweep now
    /// (see ApplyAccentColorToAllWindows's own remarks) so the global
    /// Accent Color combo no longer overrides either window's own choice.
    void OnRx1AccentColorChanged();
    void OnRx2AccentColorChanged();
    /// Applies RX1/RX2's own persisted accent preset (QSettings
    /// "gui/accentColorPresetRx1"/"...Rx2", default = whatever the global
    /// preset currently is, so an existing install looks unchanged until
    /// the user actually picks something different for either window) to
    /// that window's own stylesheet AND its own VfoDisplayWidget/
    /// MeterWidget accent override (see those classes' own
    /// SetAccentPresetOverride remarks) - called from OnRx1AccentColorChanged/
    /// OnRx2AccentColorChanged above and once each from Rx1Window/
    /// Rx2Window's own construction. Safe to call before that window
    /// exists (no-ops via ReapplyThemeTo's own nullptr guard).
    void ApplyRx1AccentColor();
    void ApplyRx2AccentColor();
    void OnSpectrumGradientChanged();
    /// RX2 own colour tabs, 2026-09-22 - same shape as OnSpectrumGradientChanged/OnSpectrumBgGradientChanged/
    /// OnSpectrumTraceColorChanged, but reads _spectrumGradientCombo2/_spectrumBgCombo2/_spectrumTraceCombo2 and
    /// writes the "...Rx2" qApp properties/settings keys - see SpectrumWidget::Rx2AwareProperty's own remarks
    /// (spectrum_widget.hpp) for how the renderers pick these up.
    void OnSpectrumGradientChanged2();
    void OnSpectrumGradientChangedTx();   // TX spectrum own colours, 2026-10-22: same shape, "...Tx" properties/keys, repaints the TX spectrum
    void OnSpectrumTraceColorChangedTx();
    // 3D waterfall gradient, 2026-08-31 - see _waterfall3DGradientCombo's
    // own remarks. Also applies the Quality/MeshStyle/HistoryDepth/
    // Smoothing controls to BOTH _waterfall3DWidget and
    // _waterfall3DWidget2 in one place (ApplyWaterfall3DSettings) rather
    // than repeating five null-guarded if-blocks per control's own
    // individual signal handler.
    void OnWaterfall3DGradientChanged();
    void ApplyWaterfall3DSettings();
    // RX2's own 3D terrain, 2026-09-24 (user: "we need the 3D terrain for RX2 also, both separate" / "give rx2 the
    // same options as rx1"): every 3D Terrain option now exists once per receiver. The un-suffixed pair above
    // drives RX1's widgets only; these drive RX2's, with their own settings keys ("...Rx2") and own qApp
    // properties (Waterfall3DGradient...Rx2).
    void OnWaterfall3DGradientChanged2();
    void ApplyWaterfall3DSettings2();
    void OnSpectrumBgGradientChanged(); // 2026-09-04, replaces OnSpectrumBgChanged - see its own definition remarks (main_window.cpp)
    void OnSpectrumBgGradientChanged2(); // RX2 own colour tabs, 2026-09-22 - see OnSpectrumGradientChanged2's own remarks
    /// The TX spectrum's own background gradient (Settings > Display), 2026-10-16: same shape as the RX2 one, "...Tx" keys.
    void OnSpectrumBgGradientChangedTx();
    /// Shows or hides RX1's (rx 1) / RX2's (rx 2) waterfall and stops/starts feeding it. A waterfall switched back on starts empty.
    void SetWaterfallShown(int rx, bool shown);
    /// Repaints the TX spectrum (TX Meters window), if that window has been built - used when its background picture changes.
    void RepaintTxSpectrum();
    void ApplyTxSpectrumSmoothing();   // reads gui/txSpectrumSmoothing and sets the TX analyzer's averaging
    int _txSpectrumSmoothing = 2;      // 0 Off .. 3 Strong (trace_smoothing.hpp)
    /// The TX spectrum's two display options (Settings > Display, with the background image options): shown as its own floating
    /// panel, and shown only while transmitting. The tick-boxes live in the Settings window; these are what the TX Meters window reads.
    [[nodiscard]] bool TxSpectrumFloatingOption() const { return _txSpectrumFloatCheck ? _txSpectrumFloatCheck->isChecked() : QSettings().value("txMetersWindow/spectrumFloating", false).toBool(); }   // before Settings exists: the saved choice
    [[nodiscard]] bool TxSpectrumAutoShowOption() const { return _txSpectrumAutoShowCheck ? _txSpectrumAutoShowCheck->isChecked() : QSettings().value("txMetersWindow/spectrumAutoShow", false).toBool(); }
    void SetTxSpectrumFloatingOption(bool on) { if (_txSpectrumFloatCheck) _txSpectrumFloatCheck->setChecked(on); }
    /// Called when either tick-box changes: saves them and applies them to the TX Meters window if it exists.
    void OnTxSpectrumOptionsChanged();
    void OnSpectrumTraceColorChanged();
    void OnSpectrumTraceColorChanged2(); // RX2 own colour tabs, 2026-09-22 - see OnSpectrumGradientChanged2's own remarks
    void OnTraceOpacityChanged(int value);
    void OnWindowAutoOpenToggled(const QString& windowName, bool checked);
    void OnFreqReadoutPlacementToggled(bool onSpectrum); // Settings > Display: frequency readout over the spectrum or in the header
    void OnVolumeChanged(int value);
    void OnRx2VolumeChanged(int value);
    void OnTxModeChanged(int index);
    void ToggleFreeDvMode();                   // the FreeDV button beside RX1's mode buttons: on in DIGL/DIGU to suit the frequency, or back to voice
    void FollowFreeDvSideband(uint32_t rx1Hz); // while FreeDV is on, a retune across the LSB/USB boundary changes DIGL/DIGU with it
    void OnFreeDvEnabledToggled(bool enabled); // 2026-09-04 - see its own definition remarks (main_window.cpp)
    void OnFt8EnabledToggled(bool enabled); // 2026-10-02 - see its own definition remarks (main_window.cpp)
    void OnFt8ComposeClicked(int macro); // 0=CQ 1=Reply 2=Report 3=RogerReport 4=RRR 5=73 - see its own definition remarks
    void OnFt8ExportPreviewClicked();
    void OnFt4EnabledToggled(bool enabled);
    void OnFt4ComposeClicked(int macro);
    void OnFt4ExportPreviewClicked();
    // FT8/FT4 TX auto-sequencer (2026-10-03) - see ft8_tx_sequencer.hpp
    // and the _ft8Tx*/_ft4Tx* member remarks (main_window.hpp) for the
    // full design. OnFt8TxEnableToggled/OnFt4TxEnableToggled handle the
    // master safety switch being turned off mid-exchange; Ft8TxSchedulerTick/
    // Ft4TxSchedulerTick are each mode's own ~100ms timer doing three jobs
    // at once (slot-boundary scheduling, the unkey watchdog, and the
    // overall-armed-session time limit) - see their own definition remarks.
    void OnFt8TxEnableToggled(bool enabled);
    void OnFt8StartAutoTxClicked();
    void OnFt8StopAutoTxClicked();
    void Ft8TxSchedulerTick();
    void KeyAndSendFt8(const hl2::ft8::StandardMessageFields& fields);
    void EndFt8Tx(const QString& reason, bool ok);
    void UpdateFt8TxStatusLabel();
    void OnFt4TxEnableToggled(bool enabled);
    void OnFt4StartAutoTxClicked();
    void OnFt4StopAutoTxClicked();
    void Ft4TxSchedulerTick();
    void KeyAndSendFt4(const hl2::ft8::StandardMessageFields& fields);
    void EndFt4Tx(const QString& reason, bool ok);
    void UpdateFt4TxStatusLabel();
    void OnWsprFieldsChanged(); // live preview - no separate compose button, see _wsprMyCallEdit's own remarks
    void OnWsprExportPreviewClicked();
    void OnWsprEnabledToggled(bool enabled); // 2026-10-02 - see OnFt8EnabledToggled's own definition remarks, same pattern
    void OnJttyEnabledToggled(bool enabled); // 2026-10-08 - JTTY receive, same pattern as OnFt8EnabledToggled
    void OnJttyMessage(const hl2::jtty::MessageEvent& event);
    // RTTY / PSK31 decode (Settings > Digital Services > RTTY / PSK31): lines are listed in the Digital Decodes window.
    void ApplyTextModeSettings(const hl2::gui::TextModeConfig& config);
    void ApplySstvReceive(bool on);
    [[nodiscard]] hl2::gui::SstvRxController::Snapshot SstvSnapshot() const;
    [[nodiscard]] QString TextModeStatusText() const;
    void OnTextModeLine(const hl2::gui::TextModeLine& line);
    void OnCwEnabledToggled(bool enabled);   // 2026-10-19 - CW decoder, listed in the Digital Decodes window
    void OnFt4UseRx2Toggled(bool checked);   // FT4, and JT9 / JT65 (one switch for both), can listen to RX2 as well
    void OnJtUseRx2Toggled(bool checked);
    void OnFt8UseRx2Toggled(bool checked);   // 2026-10-20 - FT8 / CW can listen to RX2 instead of RX1
    void OnJttyUseRx2Toggled(bool checked);
    void OnCwUseRx2Toggled(bool checked);
    void OnCwLine(const hl2::gui::CwLine& line);
    void EnsureRx2ForDigitalModes();   // switches RX2 on when a decoder set to Use RX2 is on (2026-10-20)
public:
    /// One line for Settings > Digital Services > CW: is audio reaching the decoder, and what it hears.
    [[nodiscard]] QString CwStatusText() const;
    /// The readings the Custom Meters window can follow (one per meter the app keeps).
    [[nodiscard]] std::vector<hl2::gui::CustomMeterSource> CustomMeterSources() const;
    /// The spectrum area a custom-meter HUD for RX1 (rx = 1) or RX2 (rx = 2) sits on; null while that spectrum is not on screen.
    [[nodiscard]] QWidget* HudAnchorWidget(int rx) const;
    /// "Change to a HUD" on a window's right-click menu: shows the matching HUD over RX1 / RX2 and puts the window away.
    void ChangeWindowToHud(QWidget* target, const QString& key, int rx);
    void ShowSettingsLink(const SettingsLink& link);   // Settings, on the link's page
    // main_window_assist.cpp: the find box (Ctrl+K) and Help > Why isn't it working?
    void ShowFindAnything();
    void ShowControl(QWidget* control);   // brings a control into view, wherever it is, and flashes it; changes nothing
    void ShowHealthCheck();
    [[nodiscard]] hl2::gui::HealthState ReadHealthState();
    void ShowHealthFix(hl2::gui::HealthFix fix);
    QString PlayReceiverTestTone();       // two seconds of tone through RX1's receive processing; returns what to tell the user
    bool _testToneOn = false;
    std::int64_t _testToneEndedMs = 0;   // steady clock, for the moment the tone is still dying away in the room
    QString _lastTransmitRefusal;         // the latest status-bar message saying a transmission was refused or forced off
    QDateTime _lastTransmitRefusalAt;
    void ShowAntennaSwitchSettings();   // Settings, on the page with the antenna switch's address
    /// True while the radio is transmitting (PTT, TUNE or two-tone): the custom meter groups set to show only on transmit / receive follow it.
    [[nodiscard]] bool HudTransmitActive() const;
    /// True while anything of this program's is transmitting: through the fade-out and unkey, and for a short settle time after it.
    [[nodiscard]] bool AnyTransmitActive() const;
    /// Greys the Antenna Switch window's port buttons and Auto while AnyTransmitActive (the controller refuses the commands anyway).
    void RefreshAntennaSwitchLock();
    /// Says why an antenna command did nothing.
    void ShowAntennaLockedMessage();
    /// The band and mode buttons of a HUD (tester build): names, current choice and selection for RX1 / RX2.
    [[nodiscard]] hl2::gui::HudChoiceHooks MakeHudChoiceHooks();
    /// The graphic EQ items of a HUD (RX1, RX2, TX): bound to the same band gains and level meters as the EQ panels in Settings.
    [[nodiscard]] hl2::gui::HudEqHooks MakeHudEqHooks();
    [[nodiscard]] hl2::gui::HudSpectrumHooks MakeHudSpectrumHooks();
    [[nodiscard]] hl2::gui::HudRotatorHooks MakeHudRotatorHooks();
    [[nodiscard]] hl2::gui::HudAntennaHooks MakeHudAntennaHooks();
    [[nodiscard]] hl2::gui::HudAmplifierHooks MakeHudAmplifierHooks();
    [[nodiscard]] hl2::gui::HudBeaconHooks MakeHudBeaconHooks();
    [[nodiscard]] hl2::gui::HudVoiceKeyerHooks MakeHudVoiceKeyerHooks();
    [[nodiscard]] hl2::gui::HudMapHooks MakeHudMapHooks();
    bool _hudMapAutoConnected = false;   // the live map HUD connected the saved cluster servers once this run
    void RenameAntennaPort(int index);
    /// The Digital Decodes, VFO Favorites and DX spots lists of a HUD: the rows, and what a click on one does.
    [[nodiscard]] hl2::gui::HudListHooks MakeHudListHooks();
    [[nodiscard]] QWidget* MeterDockHost(int which);   // 1 = the RX Meters window custom meter row, 2 = the TX Meters window one (built, not shown, when needed)
    void EnsureMeterWindowsForCustomMeters();   // builds (not shows) the TX and RX Meters windows the custom meters follow
    /// Hides (hide = true) or restores the program's own signal meter of RX1 / RX2 - used while a HUD shows the same reading.
    void HideOriginalSignalMeter(int rx, bool hide);
    [[nodiscard]] bool RxMetersWindowShowsSignal(int rx) const;   // RX Meters is open in a drawn layout, showing that receiver
    /// Hides (true) or restores the band buttons and/or mode buttons of RX1 / RX2's own header - used while a HUD shows the same buttons.
    void HideOriginalQuickButtons(int rx, bool bands, bool modes);
    /// The noise floor of a receiver's spectrum is only worked out for the "noise floor" custom meter while one is on screen.
    void SetNoiseFloorMeterWanted(int rx, bool wanted);
    void RestoreCustomMeterGroups();   // at launch: opens the custom meter group windows that are ticked Open at start-up
    void RunCwTestDecode();   // Settings > CW > Test decode
private slots:
    // JTTY transmit (2026-10-08): type a message, Send keys the radio and plays it. Same safety shape as the WSPR/FT8 auto-TX: a master
    // "Enable" switch that is off at every launch, refusal while anything else is transmitting, a Stop button, an unkey watchdog.
    void OnJttyTxEnableToggled(bool enabled);
    void OnJttyTxSendClicked();
    void OnJttyTxStopClicked();
    void OnTextModeTxEnableToggled(bool enabled);
    void OnTextModeTxSendClicked();
    void OnSstvSendClicked();
    void UpdateTextModeTxStatusLabel();
    void BeginDigitalTextTx(const QString& modeName, std::vector<float> audio, const QString& shownText, bool live = false, bool lowerSidebandBelow10Ok = false);
    void OnLiveStartClicked();
    void OnLiveEndClicked();
    void OnLiveTextChanged();
    void TopUpLiveAudio();
    void OnMacroClicked(const QString& macroText);
    void OnJttyTxCqClicked();
    void JttyTxTick();
    void EndJttyTx(const QString& reason, bool ok);
    void UpdateJttyTxStatusLabel();
    void OnCwTxEnableToggled(bool enabled);   // CW transmit (2026-10-20), see the definitions
    void OnCwTxSendClicked();
    void OnCwTxStopClicked();
    void OnCwTxCqClicked();
    void CwTxTick();
    void EndCwTx(const QString& reason, bool ok);
    void UpdateCwTxStatusLabel();
    void MinimizeRx2WindowForWspr(); // hides the RX2 window when WSPR is enabled on RX2 (2026-10-05)
    void OnWsprTuneClicked(); // 2026-10-02 - see its own definition remarks (main_window.cpp)
    void OnWsprUseRx2Toggled(bool checked); // 2026-10-02 - see _wsprUseRx2Check's own header remarks
    // WSPR-15, deep decode and band hopping (2026-10-09).
    void OnWsprModeChanged();
    void OnTciPairingRequested(const QString& phoneName, const QString& code); // a phone asked for the access token: ask the operator
    void ApplyOptionalHardwareVisibility(); // hides the touch-console antenna switch / amplifier rows when those devices are not wanted
    void ApplyWsprRxSettings();      // pushes the mode and deep-decode choices to the RX controller
    void TuneWsprTo(uint32_t dialHz); // the retune OnWsprTuneClicked does, also used by band hopping
    void WsprHopTick();               // 4 times a second: tells the controller the dial frequency, and hops bands near the end of a slot
    // FT8 / FT4 band hopping (which = 0 FT8, 1 FT4): receive-only, hops late in a slot after the signals have ended, never while the TX
    // sequencer is armed or the radio is transmitting. Never saved as on.
    void DigitalHopTick();
    void TuneDigitalTo(uint32_t dialHz);
    void TopUpWsprTxAudio();          // feeds the TX audio buffer from the synthesized message, a few seconds ahead
    [[nodiscard]] int WsprSlotSeconds() const; // 120 for WSPR-2, 900 for WSPR-15
    // WSPR TX auto-beacon (2026-10-03) - see _wsprTx* member remarks.
    void OnWsprTxEnableToggled(bool enabled);
    void OnWsprStartAutoTxClicked();
    void OnWsprStopAutoTxClicked();
    void WsprTxSchedulerTick();
    void KeyAndSendWspr(const hl2::wspr::WsprMessage& message);
    // The messages to send in turn for the operator's call, locator and power (2026-10-08): one standard message, or - for a compound
    // call or a 6-character locator - the type 2 and/or type 3 messages that carry what a standard one cannot. Empty if not encodable.
    [[nodiscard]] std::vector<hl2::wspr::WsprMessage> WsprTxMessagePlan() const;
    void EndWsprTx(const QString& reason, bool ok);
    void UpdateWsprTxStatusLabel();
    void OnTxWidthChanged(int index);
    void OnMicGainSettingsChanged();
    // Real bug fix, 2026-10-03 - see its own definition remarks (main_window.cpp).
    void ApplySynthesizedVoiceInputGain(bool active);
    void OnTxMonitorSettingsChanged();
    void OnLevelerSettingsChanged();
    void OnCompressorSettingsChanged();
    void OnPhaseRotatorToggled(bool checked);
    void OnCtcssSettingsChanged();
    void OnFmPreEmphasisSettingsChanged();
    void OnFmAfFilterSettingsChanged();
    // DSP Buffer Size/Filter Size/Filter Type, 2026-08-23 - see
    // radio_constants.hpp's own DspBufferCategory remarks. OnDspSettingsChanged
    // applies to RX1 (_rx) + TX (_tx), both driven by their own current
    // mode; OnDspSettingsChanged2 applies to RX2 (_rx2) only (RX2 has no
    // TX of its own). Called both from the DSP tab's own combo signals
    // and from OnRxModeChanged/OnRxModeChanged2/OnTxModeChanged (same
    // "re-apply on mode change too" pattern as CTCSS/FM Pre-Emphasis
    // above), matching a known-good reference implementation's own UpdateDSP being invoked on every
    // relevant mode or setting change.
    void OnDspSettingsChanged();
    void OnDspSettingsChanged2();
    void OnTxEqSettingsChanged();
    void OnCfcSettingsChanged();
    void OnDexpSettingsChanged();
    // voice-finishing chain, 2026-08-29 - unlike every other OnXSettingsChanged
    // slot above, this one has no "if (!_tx) return" guard: _txFinishingChain
    // is a plain always-present member (not gated on a live radio
    // connection), so there is nothing to wait for before pushing values in.
    void OnTxFinishSettingsChanged();
    void OnPureSignalSettingsChanged();
    void OnPhaseRotatorSettingsChanged();
    void OnPhaseRotatorAutoResetClicked();
    void OnSpectrumZoomPanChanged();
    void OnSpectrumTuneRequested(double fractionX);
    void OnSpectrumFrequencyStepRequested(int numSteps, double stepHz);
    // MIDI dispatch, 2026-08-28 - a switch over MidiCommandId calling the
    // matching Touch*/TouchSet*/TouchClick* forwarder; see
    // hl2/midi/midi_command.hpp's own top-of-file remarks for the full
    // feature background. This switch IS the command registry's dispatch
    // table - there's no separate lookup structure beyond it.
    void OnMidiCommandTriggered(hl2::midi::MidiCommandId command, int parameter, double value);
    void MidiSwapVfos();
    void MidiNudgeVfo(bool vfoB, double deltaMhz);
    [[nodiscard]] std::optional<bool> MidiCommandState(hl2::midi::MidiCommandId command) const;
    // RX2 spectrum, 2026-08-14 - each one mirrors its RX1 namesake just
    // above, targeting _spectrumAnalyzer2/_frequencyEdit2/_rx2's own real
    // receiver index (2), same "mirror not abstract" precedent as every
    // other RX1/RX2 slot pair in this class (see OnRxModeChanged2 etc.).
    void OnSpectrumZoomPanChanged2();
    void OnSpectrumTuneRequested2(double fractionX);
    void OnSpectrumFrequencyStepRequested2(int numSteps, double stepHz);
    void OnRx2EnabledToggled(bool enabled);
    void OnPttToggled(bool checked);
    /// A Protocol 2 radio refused to transmit: says why and lets the button go again.
    void RefusedTransmit(QAbstractButton* button);
    void OnTuneToggled(bool checked);
    // TUNE drive source, 2026-08-24 - see _tuneDriveSourceCombo's own
    // header remarks for the full design. Not a slot - a plain read-only
    // helper both of OnTuneToggled's own call sites (key-down, key-up
    // fade-out) share.
    [[nodiscard]] int EffectiveTunePowerPercent() const;
    void OnTwoToneToggled(bool checked);
    void OnMeterTimerTick();
    // Spectrum/waterfall repaint - split out of OnMeterTimerTick, see
    // _spectrumTimer's own header remarks for why.
    void OnSpectrumTimerTick();

    // Antenna Switch + Amplifier, 2026-08-03 - see each controller
    // class's own remarks (include/hl2/hardware/) for the real
    // protocols. Unlike the radio (RadioSession, background-thread
    // asio), both of these run their I/O on the GUI thread's own Qt
    // event loop (QWebSocket/QSerialPort are event-loop-based, not
    // thread-based) - their signals fire directly on the UI thread, no
    // queued-connection marshaling needed, unlike OnConnected/
    // OnConnectFailed above.
    void OnAntennaSwitchConnectClicked();
    void OnAntennaSwitchStateUpdated();
    void OnAntennaSwitchConnectionChanged(bool connected);
    void OnAmplifierConnectClicked();
    void OnAmplifierStatusUpdated();
    void OnAmplifierConnectionChanged(bool connected);
    void OnRotatorConnectClicked();
    void OnRotatorStatusUpdated();
    bool RotatorGoTo(int degrees);   // false: outside the rotator's limits, nothing sent
    void UpdateRotatorMap();
    void ApplyRotatorSetup();   // the kind of controller, offset and limits from Settings
    //   // the Rotator window's Go and the HUD rotator's Go: sends it and marks the target on the dial
    void OnRotatorConnectionChanged(bool connected);
    // ATR-1000 automatic antenna tuner, 2026-08-31 - unlike Antenna
    // Switch/Amplifier above, Atr1000Controller's own I/O also runs on the
    // GUI thread's own Qt event loop (QWebSocket), same reasoning. No
    // OnAtr1000ConnectClicked - the controller connects/disconnects
    // directly off the Settings "Show ATR-1000 panel" checkbox instead of
    // a separate Connect button (see SettingsWindow::BuildAtr1000Tab's own
    // remarks for why - there is no IP/port to configure, ws://
    // 127.0.0.1:60001 is fixed).
    void OnAtr1000ConnectionChanged(bool connected);
    void OnAtr1000MeterUpdated();
    void OnAtr1000TuneStateChanged();
    void OnTciStartStopClicked();
    void OnTciClientCountChanged();
    /// Feeds the DX cluster spot list to the TCI server (phone). Connects once, when the logbook window
    /// (which owns the cluster connection) exists; safe to call repeatedly.
    void WireTciSpotFeed();
    void PushTciSpots();
    void OnTciTokenEdited(); // token box edited (Enter/focus-out) or Generate clicked - applies at once, see TciServer::SetAccessToken
    [[nodiscard]] QString TciStatusText() const;

    // Remote TX (see the member block near _remoteTxEnableCheck).
    void OnRemoteTxKeyRequested(bool tune);
    void OnRemoteTxUnkeyRequested(const QString& reason);
    void OnRemoteTxEnableToggled(bool enabled);
    void ApplyRemoteTxPolicy();      // pushes the switch + limits to the server (needs the token state)
    void ApplyRemotePermissions();   // pushes the "controls" permission to the server
    void RefreshRemoteRoster();      // roster table + status-bar banner from the server's client list
    void OnRemoteDisconnectAllClicked();
    void RemoteTxWatchdog();         // the app's own independent cutoff - see its remarks
    void UpdateRemoteTxStatus();
    [[nodiscard]] int RemoteDriveCapApplied(int percent) const; // caps drive while a REMOTE client is transmitting
    void OnWeatherUpdated(hl2::gui::WeatherData data);
    void OnWeatherFetchFailed(QString reason);
    void OnWeatherBadgeClicked();
    void OnSolarWeatherUpdated(hl2::gui::SolarWeatherData data);
    void OnExportOperatorProfileClicked();
    void OnImportOperatorProfileClicked();
    void ChooseSettingsBackupFolder();   // File > Automatic settings backup...
    bool BackUpSettings();               // to that folder, if one is chosen and it is there
    // TX Mic Wizard, 2026-09-01 - runs the actual analysis (reads the
    // filled _micWizardBuffer + the real live TX chain spinboxes, calls
    // hl2::audio::AnalyzeMicSamples/ComputeSuggestedTxSettings) once the
    // mic-capture callback's own recording tap has filled the buffer.
    // Marshaled onto this thread via QMetaObject::invokeMethod (see that
    // tap's own remarks) since it touches QDoubleSpinBox/QCheckBox values,
    // which are GUI-thread-only objects.
    void OnMicWizardRecordingComplete();
    // Works the last setup out again from the same recording with the tone and operating style now chosen in the wizard (nothing is
    // recorded again). False when there is no earlier recording or a setup is running.
    bool ReworkMicWizardResult();
    /// True while a wizard analysis runs on its background thread (a rework waits for it instead of piling a second one on top).
    [[nodiscard]] bool MicWizardAnalysisBusy() const { return _micWizardAnalysisBusy.load(); }

private:
    void RunMicWizardAnalysis(std::vector<float> samples, std::vector<float> noiseFloorSamples, hl2::audio::TxMicCurrentSettings current);
    // RX EQ Wizard's own internal 10-band sequencing (see
    // StartRxEqCalibration's own remarks, main_window.hpp) - not called
    // from RxEqWizardWindow directly, unlike Start/ApplyRxEqWizardSuggestion.
    void AdvanceRxEqCalibrationBand();
    void OnRxEqCalibrationBandComplete();

    // TX Mic Wizard ROUND 2's own internal phase sequencing (see
    // TxMicWizardWindow's own "ROUND 2" header remarks) - not called from
    // that window directly, unlike Start/ContinueMicWizardSequence*/
    // ApplyMicWizardSuggestion.
    void OnMicWizardNoiseFloorComplete();
    void OnMicWizardLevelCheckTick();
    void OnMicWizardAdaptiveRecordingTick();
    // Writes a computed suggestion straight to a named TX profile's
    // registry keys, WITHOUT ever touching a live widget - see this
    // method's own definition remarks (main_window.cpp) for why that
    // matters for the batch-bandwidth feature. Runs on the GUI thread
    // (a background-thread QSettings write was tried first and found to
    // silently fail - see this method's own definition remarks).
    // alcDecayMs/eqPreampDb are passthrough values this module doesn't
    // suggest.
    void SaveMicWizardProfileForWidth(const QString& profileName, double widthHz, const hl2::audio::TxMicSuggestedSettings& suggested,
                                       int alcDecayMs, double eqPreampDb);

    // QRhi rewrite Phase 5 (2026-09-03) - selects whichever of {openglPage,
    // qrhiPage} the caller prefers (preferOpenGL/preferQRhi, mirroring a
    // settings checkbox's checked state), falling back to whichever ONE of
    // the two actually exists if the preferred one is null (Direct3D11
    // backend mode never constructs the raw-OpenGL widgets - see
    // _gpuRendererBackend's own remarks - so a persisted "use OpenGL"
    // preference must still land on the QRhi/Direct3D11 widget rather than
    // silently reverting to the CPU page), and to cpuPage if neither GPU
    // widget exists or neither preference is set. Deliberately takes plain
    // QWidget* (not the specific renderer types) so one helper covers
    // spectrum RX1/RX2 and 3D-waterfall RX1/RX2 - each just passes its own
    // widget pointers. static: no `this` needed, callable from
    // SettingsWindow (a friend class) without an instance.
    static void SelectGpuStackPage(QStackedWidget* stack, QWidget* cpuPage, QWidget* openglPage, QWidget* qrhiPage,
                                    bool preferOpenGL, bool preferQRhi);

    // Lazy GPU-widget construction, 2026-09-04 - every one of these used to
    // be constructed unconditionally in BuildUi() whenever a given
    // renderer BACKEND was selected app-wide, regardless of whether the
    // user's own per-widget "GPU-Accelerated..."/"3D Waterfall.../3D Globe"
    // checkbox was ever checked. That meant a QOpenGLWidget or QRhiWidget
    // existed in this window on every single launch even for the default
    // (everything off) configuration - and Qt's own window-native-handle-
    // change cascade (qSendWindowChangeToTextureChildrenRecursively) forces
    // EVERY such "texture child" to synchronously repaint during early
    // startup, which this app's real crash investigation tied to a
    // timing-sensitive NVIDIA driver race (see
    // a project note).
    // Each Ensure* method is idempotent (no-op if already constructed, or
    // if the wrong backend/stack isn't ready yet) and does exactly what
    // BuildUi() used to do inline: construct, wire signals, addWidget to
    // the relevant stack. Called from the matching Settings checkbox's own
    // toggled(true) handler (settings_window.cpp) and from BuildUi()'s own
    // post-construction persisted-state resync, NEVER unconditionally -
    // the common case (nothing enabled) now never touches OpenGL/QRhi at
    // all during startup.
    /// Docks or floats a receiver window (`move` does it) with that receiver's graphics-card views taken away for the move and built
    /// again afterwards: moving them to another window has crashed the program (2026-11-27).
    void MoveRxDockSafely(int rx, const std::function<void()>& move);
    void EnsureOpenGLSpectrumWidget();
    void EnsureQRhiSpectrumWidget();
    void EnsureOpenGLSpectrumWidget2();
    void EnsureQRhiSpectrumWidget2();
    void EnsureWaterfall3DWidget();
    void EnsureQRhiWaterfall3DWidget();
    void EnsureWaterfall3DWidget2();
    void EnsureQRhiWaterfall3DWidget2();
    void EnsureWaterfallOverlayGlobe();
    void EnsureWaterfallOverlayGlobeQRhi();
    void EnsureWaterfallOverlayGlobe2();
    void EnsureWaterfallOverlayGlobeQRhi2();
    // Auto-positions the Weather Radar floating window over its own
    // waterfall overlay container, 2026-09-11 - see the callers' own
    // remarks (main_window.cpp) for why this needs a real laid-out-size
    // guard: called from a persisted-combo/checkbox restore, this can
    // fire during BuildUi() itself, BEFORE the window is ever shown and
    // real layout has happened - `container`'s reported size is
    // meaningless at that point (Qt hasn't computed it yet), so this
    // falls back to leaving `weatherWindow`'s own existing size/position
    // untouched rather than shrinking it to a bogus near-zero rect.
    void PositionWaterfallOverlayWeatherWindow(QWidget* weatherWindow, QWidget* container);
    void SyncOverlayLiveMap(int rx);

    void BuildUi();
    void ConnectWorker(); // runs on a background thread, see OnConnectClicked
    void OnConnected(hl2::protocol::HermesLite2Info radio); // marshaled back to the UI thread
    QString _connectedAdapterSummary; // the PC network adapter the radio was found on this session (diagnostic report)
    // Connected but no data (2026-10-13, mini PC report: "connected", yet not one audio frame ever arrived): data packets seen since this
    // connect, and whether the radio said it was already in use. A check a few seconds after connecting explains the usual causes.
    std::atomic<std::uint64_t> _iqPacketsSeen{0};
    bool _radioReportedBusy = false;
    QTimer* _noDataTimer = nullptr;
    void CheckForNoRadioData();
    /// "Which radio is this" resolution, 2026-09-22 - honors the manual override in _radioModelOverrideCombo (if
    /// set to anything but "Auto-detect") over the board-id-derived lookup, matching a known-good reference implementation's own H/W Select
    /// mechanism. Called once from OnConnected; see _connectedRadioCapabilities's own remarks for how the result
    /// is used afterward.
    [[nodiscard]] const hl2::protocol::RadioCapabilities& ResolveConnectedRadioCapabilities(hl2::protocol::RadioBoardId discoveredBoardId) const;
    void OnConnectFailed(QString reason);
    void Disconnect();
    void TxSenderLoop(); // dedicated pacing thread, continuous connect-to-disconnect since 2026-08-27 - see its own definition remarks
    void AddAudioScopeStrip(QBoxLayout* layout, QPushButton* button, std::shared_ptr<hl2::gui::AudioScopeBuffer> rx,
                            std::shared_ptr<hl2::gui::AudioScopeBuffer> tx, const QString& settingsSuffix);
    void AddHologramButton(QPushButton* button, int rx);
    [[nodiscard]] QString HologramAccentName(int rx) const;
    void ApplyHologramAccent(int rx);   // the holographic side walls take the receiver's accent colour
    void UpdateHologramDecor(int rx);   // the leaning notch bands and wall figures over a holographic view
    std::array<QRgb, 2> _hologramFigureColour{0xffd7dcf0, 0xffd7dcf0};
    void TxDspLoop(); // dedicated TX DSP pump thread, 2026-08-25 - see _txDspThread's own declaration remarks
    // Extracted from TxDspLoop, 2026-09-04 (FreeDV plan section 4.1) - the
    // part of TxDspLoop's own body that requires exactly TxBufferSize
    // samples (TxChannel::Process's own hard requirement) and does
    // everything downstream of it (wire send/TX spectrum/TX Monitor).
    // Pulled out so the FreeDV TX path (once it lands) can call the exact
    // same code on its own TxBufferSize-sized slices instead of
    // duplicating these gates - see TxDspLoop's own remarks.
    void TxProcessAndSend(std::vector<float>& chunk);
    void MakeFreeDvCodecs(int mode);
    void SwitchFreeDvMode();   // applies the Mode box while connected
    void FreeDvRxLoop(); // dedicated FreeDV decode pump thread, 2026-09-04 - see _freeDvRxThread's own declaration remarks
    // Called (via QMetaObject::invokeMethod/Qt::QueuedConnection from
    // Ft8RxController's own decode thread - see where it's wired up in
    // Connect()) on the GUI thread once per completed 15-second slot.
    void OnFt8Decoded(std::optional<hl2::gui::Ft8Decode> decode);
    void OnFt4Decoded(std::optional<hl2::gui::Ft4Decode> decode);
    // Double-clicking a decoded station fills it in as the composer's DX
    // Call (the sender's own call - see OnFt8Decoded's own remarks on the
    // protocol's addressee/sender convention), so RX and the composer work
    // as one flow instead of requiring the call to be retyped.
    void OnFt8DecodeItemActivated(QListWidgetItem* item);
    void OnFt4DecodeItemActivated(QListWidgetItem* item);
    // Same marshal-to-GUI-thread pattern as OnFt8Decoded, but fired once
    // per completed 120-second WSPR slot by WsprRxController. No item-
    // activated handler - WSPR is a one-way beacon spot, not a QSO, so
    // there's no DX Call field for a decoded line to fill in.
    void OnWsprDecoded(std::vector<hl2::gui::WsprDecode> decodes);
    // Globe/Propagation Map spot-plotting (2026-10-02, user: "Plotting
    // decoded spots as arcs/lines from your grid square to the decoded
    // station's grid... like wsprnet.org's own map") - shared by
    // OnFt8Decoded/OnFt4Decoded/OnWsprDecoded rather than each repeating
    // the same forward to every globe: the OpenGL ones share one list, the
    // RX1/RX2 QRhi overlays are told one by one. A no-op wherever `locator`
    // isn't a real Maidenhead grid.
    void PlotDigitalSpot(const QString& call, const QString& locator, const QString& mode);
    // Spectrum decode markers (2026-10-02, user: "show a small labeled
    // tick at the actual tone frequency where an FT8/FT4/WSPR decode
    // happened, directly on the existing spectrum display") - computes
    // the decode's ABSOLUTE frequency (the VFO reading in effect right
    // now + `toneHz`, same transform OnSpectrumTuneRequested's own
    // click-to-tune already uses) and pushes it onto a small rolling list
    // (kMaxDigitalDecodeSpots, oldest dropped first) for whichever
    // receiver `useRx2` selects - RX1's for FT8/FT4 always, RX1 or RX2
    // for WSPR depending on _wsprUseRx2. Pushed to all three spectrum
    // renderer types (CPU/OpenGL/QRhi) for that receiver, same
    // always-sync convention SetDxSpots already uses - see this method's
    // own .cpp remarks.
    void PlotSpectrumDecodeMarker(double toneHz, const QString& label, bool useRx2);
    // Auto-log (2026-10-02) - shared by OnFt8Decoded/OnFt4Decoded: builds
    // a hl2::logbook::Qso from a completed exchange and inserts it via
    // the Logbook window's own repository (_logbookWindow->Repo()), same
    // band/log-key derivation (hl2::dxcluster::SpotParser::FreqToBand +
    // QsoRepository::LogKeyForBand) the DX Cluster spot pipeline already
    // uses, so a QSO logged here lands in the exact same place a manually
    // entered one would. `modeName` is "FT8" or "FT4" (the Qso::mode field).
    void LogCompletedFtQso(const hl2::gui::FtQsoComplete& qso, const QString& modeName);
    void LogWsjtxLinkContacts(const QByteArray& adif);
    void ShowWsjtxLinkDecode(const hl2::gui::WsjtxLinkMessage& decode, const hl2::gui::WsjtxLinkMessage& status);
    // Sends one logged QSO to the operator's QRZ Logbook when they have switched that on and entered their Logbook API key.
    void UploadQsoToQrz(const hl2::logbook::Qso& qso);
    void UploadQsoToClubLog(const hl2::logbook::Qso& qso);
    void UploadQsoToEqsl(const hl2::logbook::Qso& qso);
    void UploadQsoToLotw(const hl2::logbook::Qso& qso);
    // ClusterDX (CB contacts only): each 11 m contact is saved in a small queue folder and sent to the operator's ClusterDX logbook; one that cannot be sent (no
    // internet) stays in the folder and is tried again with the next contact and at start-up. Needs the operator's own Desktop API token.
    void UploadQsoToClusterDx(const hl2::logbook::Qso& qso);
    void FlushClusterDxQueue();
    void TestClusterDxConnection();
    // ClusterDX spots: the operator's ClusterDX spot feed polled every few seconds into the DX Cluster list, and a dialog that sends a spot out.
    void PollClusterDxSpots();
    void SendSpotToClusterDx();
    bool _clusterDxSpotBusy = false;
    QDateTime _clusterDxSpotNextAt;
    bool _clusterDxSpotErrorShown = false;
    bool _clusterDxSending = false;
    QProcess* _lotwProcess = nullptr;                 // the TQSL run in progress (one at a time)
    std::vector<hl2::logbook::Qso> _lotwPending;      // QSOs logged while it runs
    QNetworkAccessManager* _qrzNetwork = nullptr;
    // Compact always-visible top-bar status strip (2026-10-02, user: "A
    // compact always-visible digital-mode status strip... so I can tell
    // it's working without opening Settings") - recomputes
    // _digitalStatusLabel's text from _ft8Enabled/_ft4Enabled/_wsprEnabled
    // and each mode's own last-spot summary, hiding the label entirely
    // when nothing is enabled (same "don't clutter the top bar" instinct
    // behind _weatherBadgeButton/_touchConsoleButton's own hide() calls
    // just above this one in BuildUi). Called from each decode handler
    // and from each mode's own enabled-toggle handler.
    void UpdateDigitalStatusStrip();
    // Called from OnFreeDvEnabledToggled - see its own definition remarks
    // (main_window.cpp) for the full named exception this implements.
    void ApplyFreeDvTxStageOverrides(bool active);
    void UpdateTxSettingsTabsLock(); // see its own definition remarks (main_window.cpp)
    void PollDigitalTxDspRestore(); // see _digitalTxChunksInFlight's own remarks
    // Blocks (GUI thread - key-up paths only, timeoutMs bounded) until
    // _txFrameSender's own queue genuinely reaches empty, or timeoutMs
    // elapses. 2026-08-27 - see its own definition remarks (main_window.cpp)
    // for the real mechanism this closes: TxSenderLoop's ~105ms jitter
    // cushion means real, already-processed audio can still be queued,
    // un-sent, at the exact moment TxChannel::Stop() returns - the fixed
    // MOX Delay alone was 10x too short to ever cover that gap.
    void WaitForTxSenderDrain(int timeoutMs);

    // Save/restore screen layout, 2026-08-14 (user: "add a save screen
    // layout so on restart of the app all the windows/panels open in the
    // saved state") - each Show*Window method is the SINGLE construct-if-
    // null+show+raise+activate+persist path for that window, replacing
    // what used to be duplicated inline at both its toolbar button AND its
    // View menu action (see BuildUi's own remarks at each call site this
    // replaced). Persists a plain `"<key>/shown"` QSettings bool, written
    // here (true) and in that window's own closeEvent (false) - the same
    // pattern AntennaSwitchWindow/AmplifierWindow's own "Show ... panel"
    // checkboxes already established (settings_window.cpp), just without
    // a checkbox driving it (these are opened by a plain button, closed by
    // the window's own X). RestoreWindowLayout (called once from the
    // constructor, after BuildUi) reads each flag back and re-invokes the
    // matching Show*Window if it was left open - AntennaSwitchWindow/
    // AmplifierWindow need no equivalent here, their own checkbox-driven
    // restore in SettingsWindow's constructor already covers them.
    void RestoreWindowLayout();
    // Auto-connect on launch, 2026-08-14 (user: "have the radio, amplifier
    // and antenna switch default to connect on loading the app"). Radio:
    // RX-only at connect time (StartTx is never called just from
    // connecting - see OnPttToggled/OnTuneToggled/OnTwoToneToggled, the
    // only three places that ever key the radio), matching this project's
    // own standing "RX-only unattended fine" rule. Antenna Switch/
    // Amplifier: only attempted if a saved IP/port exists (see
    // BuildAntennaSwitchTab/BuildAmplifierTab's own new persistence) -
    // nothing to connect TO on a first-ever launch with no saved value.
    void AutoConnectHardware();
    // RX1/RX2 floating windows, 2026-08-31 - unlike every other Show*Window
    // below, ShowRx1Window() has no "shown" persistence check at any call
    // site (RestoreWindowLayout calls it unconditionally) - RX1 is the
    // primary receiver and its own Rx1Window::closeEvent ignores real
    // closes entirely, see that class's own header remarks. ShowRx2Window()
    // is a normal closable/persisted window, additionally gated by
    // _rx2EnabledCheck via OnRx2EnabledToggled (not by this method itself).
    void ShowRx1Window();
    void ShowRx2Window();
    void ApplySdrPlayViews();     // RX1's volume row and the slices' extras while the SDRplay is chosen
    void KeepSdrPlaySlicesInSpan();
    void ApplyReceiverOnlyUi();   // no transmit controls while a receiver-only radio is chosen
    void ShowTxMetersWindow();
    void ShowTxPowerSwrWindow();   // the radio fwd power / SWR (HL2) / amp fwd power meters in their own window
    void ShowRxMetersWindow();
    void ShowDigitalDecodesWindow(); // FT8/FT4/WSPR decode list, 2026-10-05
    void ShowTuningDialWindow();     // on-screen copy of the Loupedeck CT dial
    [[nodiscard]] hl2::gui::DialHost MakeDialHost();
    [[nodiscard]] hl2::gui::DialRadioState TuningDialState() const;
    void TuningDialDetails(hl2::gui::DialView view, hl2::gui::DialRadioState& state);   // what only the showing screen needs
    [[nodiscard]] std::optional<hl2::gui::CtDialScreen> CtDialShown() const;   // the CT dial's screen, if it is on a T1 one
    void ShowCtLayoutWindow();       // what the Loupedeck CT profile puts on each control (read only)
    void EnsureCtLayoutWindow();     // built but not shown: its HUD copies it
    void UpdateCtLiveDial();         // hands the CT's live dial screen to that window
    void RecordDigitalDecode(DigitalDecodeRow row);
    [[nodiscard]] double DialHzForDecode(bool useRx2, double toneHz) const;
    void ShowRxSpotsWindow(); // DX Spots floating window, 2026-09-28 - see RxSpotsWindow's own header remarks
    void ShowSettingsWindow();
    void ShowVfoFavoritesWindow();
    void ShowFreeDvReporterWindow();
    void CloseFreeDvReporterWindow();   // picking another mode puts the Reporter away again
    void AddFreeDvHudMenu(QMenu& menu);   // the FreeDV controls in the right-click menu of the Reporter's HUD
    void AddFreeDvSortMenu(QMenu& menu, bool hud);   // "Sort by" for the Reporter list: its window (hud = false) or its HUD, each remembered separately
    void SortFreeDvReporterTable();   // puts the window's rows in the chosen order
    void ShowLogbookWindow();
    void ShowTouchConsoleWindow();
    /// YouTube live chat mini viewer - see _youTubeChatWindow's own remarks.
    void ShowYouTubeChatWindow();
    /// Webcam panel (View > Camera) - lazily constructed, see CameraWindow.
    void ShowCameraWindow();
    void OnYouTubeChatEnabledToggled(bool enabled); // see _youTubeChatEnabledCheck's own remarks
    /// Live translation / captions window (View menu).
    void ShowTranslationWindow();
    void ShowPropagationMapWindow();
    // Voice control (main_window_voice.cpp): hold F12, say a command; it never transmits.
    void BuildVoiceControl();
    void SpeakToOperator(const QString& text);
    void OnVoiceCommand(const QString& heard);
    void ExecuteVoiceCommand(const hl2::translate::VoiceCommand& command);
    void PlayVoiceCue(bool start);
    void SpeakBandConditions();
    [[nodiscard]] QString VoiceStatusSentence() const;
    bool _voiceControlEnabled = true;
    bool _voiceListening = false;
    QString _lastSpoken;
    int _mutedVolume = -1;
    /// Instant Replay: play the last `seconds` of receive audio again (over the live audio, which is turned down meanwhile).
    /// Says the receiver's frequency, mode and signal strength aloud with the translation voice.
    void AnnounceFrequency();
    // Help menu (main_window_help.cpp).
    void BuildHelpMenu();
    void OpenShippedDocument(const QString& fileName);
    void ShowWhatsNew(int sinceRevision);       // Help > What's new (0 = everything)
    QString GettingStartedHtml();              // the set-up checklist of the first-run wizard
public:
    void ShowFirstRunWizard();                 // Help > Setup wizard
    void MaybeShowFirstRunWizard();            // once, on the first launch of an installed copy
    void MaybeShowWhatsNew();                  // once per new set of notes, after an update
    void SpeakWelcome();   // the callsign in the phonetic alphabet, then the welcome (Settings > Display > Windows and Startup)
    void ApplyDigitalSetupsAtStart();   // after the window is shown: the receiver set-ups of the decoders that were on in the saved settings
    void ShowQslCardsForCall(const QString& call, const QString& qsoDate);   // the logbook's Show QSL card: the QSL Cards window narrowed to this contact's cards
    void AutoShowQslForSpotAtFreq(double freqKhz);   // the same tick, for a spot just tuned to: finds the station by its spot frequency
    void ShowQslCardAutomatically(const QString& call);   // the logbook's auto-show tick: shows the card without taking the keyboard, only if there is one
private:
    void ShowAbout();
    void CheckForUpdates();   // Help > Check for updates: one asked check of the latest GitHub release (update_check.hpp)
    bool _updateCheckBusy = false;
    void SaveDiagnosticReport();
    void ReportProblem();   // Help > Report a problem: asks what happened, then saves one file to send (description, system facts, recent logs, crash log)
    [[nodiscard]] hl2::gui::DiagnosticInfo CollectDiagnosticInfo(bool includeCrashLog);
    void ReplayLast(double seconds);
    void StopReplay();
    /// Asks for a file name and saves the last `seconds` of receive audio as a WAV clip.
    void SaveReplayClip(double seconds);
    /// Receive-audio recorder (File > Record receive audio): a growing WAV in Documents plus a .markers.txt beside it that lists every contact
    /// logged while recording (time into the recording, call, band, mode), so a QSO can be found again.
    void ToggleQsoRecording();
    void AddRecordingMarker(const QString& text);
public:
    void NoteQsoLogged(const QString& call, const QString& band, const QString& mode);   // from the logbook / FT8 auto-log
    /// Sends one newly logged QSO to every upload service the operator switched on (QRZ Logbook, Club Log, eQSL, LoTW via TQSL).
    void UploadQsoToServices(const hl2::logbook::Qso& qso);
private:
    /// Keys the transmitter and sends translated speech (48 kHz mono) instead of the microphone.
    void OnTranslatedSpeechForTransmit(const QVector<float>& speech);
    /// Ends a translated transmission (unkeys through the normal PTT path) and reports why.
    void EndTranslatedTransmit(const QString& reason, bool ok);
    void TranslationTxWatchdog();
    /// Keys the transmitter and plays back voice clip `slot` instead of the microphone - see
    /// _voiceKeyerAudio's own header remarks for the mechanism (a direct copy of
    /// OnTranslatedSpeechForTransmit's own proven shape).
    void OnVoiceKeyerPlayClicked(int slot, bool second = false);   // second = the clip's second message (sent after the tune step)
    // Play from the button or a hotkey: also arms the "repeat" option (or cancels a pending repeat). Repeats call OnVoiceKeyerPlayClicked directly.
    void VoiceKeyerPlayRequested(int slot);
    void CancelVoiceKeyerRepeat(const QString& reason = QString());
    /// Plays a saved clip through the PC speakers (the Instant Replay path) without keying the radio, to check how it sounds.
    void OnVoiceKeyerListenClicked(int slot, bool second = false);
    void StopVoiceKeyerListen(const QString& message);
    void AddVoiceKeyerSlot();
    void DeleteVoiceKeyerSlot(int slot);   // removes the clip and its cell; later clips move up one place
    void ApplyVoiceKeyerSlotCount();       // shows the first _voiceKeyerSlotCount cells, enables Add / Delete
    void UpdateVoiceKeyerSlotWidgets(int slot); // Listen / Play enabled and the status text from the recorded clip
    void EndVoiceKeyerTx(const QString& reason, bool ok);
    void VoiceKeyerWatchdog();
    /// Starts/stops recording clip `slot` from the live microphone (reuses the same post-VAC-mix
    /// capture tap as the TX Mic Wizard - see _voiceKeyerRecording's own header remarks).
    void OnVoiceKeyerRecordClicked(int slot, bool second = false);
    /// Runs on the GUI thread once a recording finishes (either the operator clicked Stop, or the
    /// 30s hard cap was hit) - saves the captured buffer into slot `_voiceKeyerRecordingSlot`,
    /// writes it to disk, and refreshes that row's own UI.
    void OnVoiceKeyerRecordingComplete();
    /// Loads every slot's persisted name (QSettings) and clip (WAV file, hl2::audio::ReadWav16) -
    /// called once at startup and again after a recording completes.
    void LoadVoiceKeyerSlots();
    [[nodiscard]] QString VoiceKeyerClipPath(int slot, bool second = false) const;
    void ShowCfcConfigWindow();
    void ShowAntennaAnalyzerWindow();
    void ShowAntennaDesignerWindow();
    /// The Antenna Analyzer's current sweep as (MHz, SWR) points; empty when it has not been opened or has no sweep.
    [[nodiscard]] std::vector<QPointF> AnalyzerSweepPoints() const;
    /// Every HUD is off while the Antenna Designer or Antenna Analyzer is open and comes back when both are closed (hud_suspend.hpp).
    void UpdateHudSuspension();
    /// Re-checks the suspension once the calling window's show / hide has finished (isVisible is settled one event-loop turn later).
    void QueueHudSuspensionUpdate();
    /// The speaker output buffer in ms (Settings > Audio > Output buffer, default 40).
    [[nodiscard]] static int OutputBufferMs();
    // For the Antenna Analyzer: the Antenna Designer's design frequency and predicted SWR curve (it is created, hidden, if not yet open).
    [[nodiscard]] double DesignerFrequencyMhz();
    [[nodiscard]] std::vector<QPointF> DesignerPredictedCurve(double startMhz, double stopMhz, int points);
    void ShowTxMicWizardWindow();
    void ShowRxEqWizardWindow();
    void ShowTxLogWindow();
    void ShowLiveCaptionsWindow();
    void ShowGoLiveWindow();
    void ApplyTextSize();                       // the text size chosen in Settings > GUI: every window takes its style sheet again at the new size
    void ApplyButtonStyle();                    // the top-bar buttons (Connect / Disconnect, PTT, TUNE, 2-Tone) as text, icon tiles or icon and label (button_icons.hpp)
    void SetConnectButtonLabel(bool connected);   // the Connect button says Connect or Disconnect, in the chosen style
    bool _connectShowsDisconnect = false;
    void ShowObsMicWindow();   // OBS microphone: keeps a mic in OBS Studio muted until the transmitter keys (obs_mic.hpp)
    void EnsureObsMic();       // creates the OBS connection (and connects it when it was switched on)
    /// Shows the YouTube chat window and, when `urlOrId` is not empty, loads that stream's chat in it.
    void OpenYouTubeChat(const QString& urlOrId);
    /// Windows the live stream must leave out of its picture (Settings, YouTube chat and Go Live itself).
    [[nodiscard]] std::vector<const QWidget*> StreamPrivateWidgets(const QWidget* goLive) const;
    void ShowHeardWindow();
    void ShowShortwaveWindow();
    void ShowCwSkimmerWindow();
    void EnsureCwSkimmerWindow();   // made without showing it: the CW Skimmer HUD lists its lines
    // The HUDs that stand in for whole windows (main_window_window_huds.cpp). The Ensure ones make a window without showing it.
    HeardWindow* EnsureHeardWindow();
    void EnsureAtr1000Window();     // its two meters feed the ATR-1000 HUD
    void EnsureLogbookForHud();     // the logbook, linked to the DX spots as when it is opened
    void EnsureTranslationWindow();
    void EnsureCameraWindow();
    [[nodiscard]] hl2::gui::HudListData WindowListHudData(const hl2::gui::HudListQuery& query);
    [[nodiscard]] QStringList WindowListHudActions(int kind);
    void RunWindowListHudAction(int kind, int index);
    void WindowListHudRowMenu(int kind, int id, const QPoint& globalPos);
    [[nodiscard]] hl2::gui::HudViewHooks MakeHudViewHooks();
    qint64 _hudTxLogReadMs = 0;
    std::vector<hl2::gui::TxLogBandRow> _hudTxLogRows;
    qint64 _hudTxLogStamp = 0;      // the log file's time and size when last read
    qint64 _hudRemindersReadMs = 0;
    std::vector<hl2::swl::CalendarEvent> _hudReminderEvents;
    qint64 _hudStatsReadMs = 0;
    std::vector<std::pair<QString, QString>> _hudStatsLines;
    void SetCwSkimmerEnabled(bool enabled);
    void EnsureReminders();
    void ShowRemindersWindow();
    void RaiseReminder(const QString& text, double freqKhz, int receiver);
    /// Creates the EiBi schedule object (once) and loads, or downloads, the schedule file.
    void EnsureShortwaveSchedule();
    BeaconWindow* EnsureBeaconWindow();   // the Beacon Monitor window, made (hidden) on first use: the window and the HUD item both use it
    void ShowBeaconWindow();
    // Beacon Monitor listening (2026-10-22): steps RX1 through the NCDXF beacon frequencies, one 10 s slot each, and notes which beacons it hears.
    void StartBeaconListening();
    void StopBeaconListening(const QString& reason = QString());
    void OnBeaconTick();
    void TuneRx1ForBeacon(double hz, bool setCwMode);
    void TuneRx2ForBeacon(double hz, bool setCwMode);
    void TuneBeaconReceiver(int receiver, double hz, bool setCwMode);   // 1 = RX1, 2 = RX2

    // TX Mic Wizard, 2026-09-01 - see TxMicWizardWindow's own header
    // remarks for the full design/why (suggest-only, never silent-apply,
    // never keys TX). ApplyMicWizardSuggestion is the only path that ever
    // actually writes a real TX chain value, and only ever runs from that
    // window's own explicit Apply button click.
    //
    // ROUND 2 (2026-09-27) - StartMicWizardRecording is superseded by
    // StartMicWizardSequence (kept, still used by this class's own tests/
    // internals) - see TxMicWizardWindow's own "ROUND 2" header remarks
    // for the full 4-phase flow (noise floor -> live level check -> main
    // adaptive recording -> batch bandwidth profiles) these four
    // additional entry points drive, friend-access same as before.
    void StartMicWizardRecording();
    void StartMicWizardSequence(const std::vector<double>& batchWidthsHz);   // always starts from a reset (default) TX audio chain
    // 2026-10-09: put the wizard's whole sequence back to idle (Start over), and put every setting it can change back to what it was
    // when Start Setup was pressed (Revert).
    void CancelMicWizardSequence();
    /// The name the mic wizard gives the TX profile it makes for a transmit width, e.g. "Auto 2.4 kHz".
    [[nodiscard]] static QString MicWizardProfileName(double widthHz);
    // Applies the wizard's profile for this width, microphone and operating style, if it has made one (used when a style is picked in the
    // wizard). True when a profile was applied.
    bool LoadMicWizardProfileForWidthHz(double widthHz);
    // "Learn room noise now" (wizard button): listens for a few seconds and stores a fresh room-noise profile, without running the whole setup.
    void LearnRoomNoiseNow();
    // Quick tone: moves the live TX equaliser bands of one group (0 bass, 1 middle, 2 treble) by deltaDb. Returns the group's average gain afterwards.
    double NudgeTxTone(int group, double deltaDb);
    /// The average gain of one Quick tone group's TX equaliser bands now (dB), without changing anything.
    [[nodiscard]] double TxToneAverage(int group) const;
    /// Writes a Quick tone step, or the voice finishing as set now, into the wizard's profiles for this microphone and operating style.
    /// Returns how many there were.
    int SaveQuickToneToWizardProfiles(int group, double deltaDb);
    int SaveFinishingToWizardProfiles();
    /// `input` (microphone audio after noise reduction and finishing) through the transmit chain with the suggested settings, as on air.
    /// Empty while a result is being worked out.
    [[nodiscard]] std::vector<float> RenderMicWizardChain(const std::vector<float>& input, const hl2::audio::TxMicSuggestedSettings& suggested);
    bool _learnRoomNoiseOnly = false;   // GUI thread only: the noise capture in progress is a Learn-room-noise-now, not part of a setup
    void OnTxNoiseReductionChanged();
    void LoadTxNoiseProfileFromSettings();
    void SetTxNoiseProfile(const std::vector<float>& power);   // stores it (and uses it); empty clears it
    void ApplyMicWizardNoiseReduction(const hl2::audio::TxMicSuggestedSettings& suggested);
    void ApplyMicWizardDeEsser(const hl2::audio::TxMicSuggestedSettings& suggested);
    void RevertMicWizardChanges();
    void ContinueMicWizardSequenceToRecording();
    void ApplyMicWizardSuggestion(const hl2::audio::TxMicSuggestedSettings& suggested, bool applyMicGain, bool applyCompressor,
                                   bool applyEq, bool applyLeveler, bool applyCfc, bool applyDexp);

    // RX EQ Wizard, 2026-09-27 - see RxEqWizardWindow's own header remarks
    // and hl2/audio/rx_eq_analysis.hpp's own top remarks for the full
    // design/why. Same "suggest-only, only this window's own explicit
    // Apply button ever writes a real value" discipline as the TX Mic
    // Wizard above - StartRxEqCalibration/AdvanceRxEqCalibrationBand/
    // OnRxEqCalibrationBandComplete run the actual WASAPI player+capture
    // pair and the 10-band sequencing; ApplyRxEqWizardSuggestion is the
    // only path that ever writes RX1's real Graphic EQ gains.
    void StartRxEqCalibration();
    void ApplyRxEqWizardSuggestion(const std::vector<double>& suggestedGainsDb);
    // RX EQ Wizard "Reset to default": every band of both receivers' Graphic EQ back to 0 dB and the equalisers switched off.
    void ResetRxEqToDefault();

    // Antenna Analyzer sweep engine, 2026-09-01 - see AntennaAnalyzerWindow's
    // own header remarks for the full design (that class is pure UI; this
    // is the actual state machine). StartAntennaSweep/StopAntennaSweep are
    // the only two entry points AntennaAnalyzerWindow itself ever calls
    // (friend access, same as every Show*Window call site in other window
    // classes) - the three Antenna Sweep* methods below are purely
    // self-chaining via QTimer::singleShot, called by nothing else.
    // Deliberately NOT threaded - each step's own retune/key/dwell/unkey
    // sequence runs entirely on the GUI thread via non-blocking chained
    // singleShot timers (not a blocking sleep loop) specifically so
    // StopAntennaSweep can interrupt between any two steps and the chart/
    // Stop button stay responsive throughout - same reasoning
    // _meterTimer/_spectrumTimer already established for this app's other
    // periodic GUI-thread work.
    void StartAntennaSweep(double startMhz, double stopMhz, double stepKhz, int dwellMs, bool quick = false);
    void OnQuickSwrSweepClicked(bool on);
    void SetQuickSwrButtonLit(bool lit);
    void HideQuickSwrChart();
    void ShowQuickSwrWindow();
    void SpeakQuickSwrResult();
    void SetQuickSwrMode(int mode, int rx = 0);
    void AddQuickSwrMenu(QMenu& menu, int current);
    void FillQuickSwrChart(class SwrSweepChartWidget* chart);
    void TuneRx1FromAnalyzer(double mhz);                                     // a click on the analyser's graph; ignored while anything is keyed
    [[nodiscard]] double Rx1Mhz() const;                                      // 0 when not known
    [[nodiscard]] QString DesignerTrimAdvice(double targetMhz, double measuredMhz);   // for the antenna type set in the Antenna Designer
    void StopAntennaSweep();
    void RestoreAntennaSweepFrequency();   // RX1 back to where it was before the sweep, once nothing is keyed
    void AntennaSweepStepFrequency();
    void AntennaSweepKeyAndMeasure();
    void AntennaSweepReadAndUnkey();
    void AntennaSweepAdjustPower();
    [[nodiscard]] double CurrentForwardWatts() const;

    // VFO Favorites, 2026-08-03 (see vfo_favorites.hpp's own
    // remarks). Plain helper methods, not slots - each button/shortcut
    // needs its own slot index, which Qt's signal/slot connect() can't
    // supply on its own without a lambda anyway, so these are just
    // called FROM lambdas rather than being slots themselves.
    void TuneVfoFavorite(int slot);
    // Memory scan: steps through the filled favourites (in the order the VFO Favorites table shows them), stops on a signal above the
    // threshold and carries on a few seconds after it goes. Stops on PTT, disconnect or the Scan button.
    void StartVfoFavoriteScan();
    void StopVfoFavoriteScan(const QString& reason = QString());
    void OnVfoFavoriteScanTick();
    [[nodiscard]] bool VfoFavoriteScanActive() const { return _vfoScanTimer && _vfoScanTimer->isActive(); }
    void SaveVfoFavorite(int slot);
    bool EditVfoFavoriteDialog(int slot, bool prefillCurrent);   // type a frequency, mode and notes for a favourite (the HUD list's new row and Edit...)
    void ClearVfoFavorite(int slot);
    // Manual entry from the VFO Favorites window (typed frequency, mode and notes). Each returns false when the value was not accepted.
    bool SetVfoFavoriteFrequency(int slot, const QString& text);
    void SetVfoFavoriteMode(int slot, int modeValue);
    void SetVfoFavoriteNotes(int slot, const QString& notes);
    void RefreshVfoFavoriteRow(int slot);

    // VFO Sync, 2026-08-13 - keeps RX1 and RX2 in lockstep (this project's
    // own simple mirror, commented 2026-09-25 as such). fromRx1=true copies
    // RX1's current frequency/mode onto RX2 (called after every real RX1
    // retune/mode change, continuous while the toggle is on - not
    // one-shot); fromRx1=false is the reverse (RX2 -> RX1), called from
    // RX2's own parallel slots so a manual RX2 retune while sync is on
    // still keeps both sides honest - the link is symmetric.
    // _applyingVfoSync guards against the obvious infinite
    // bounce (this call sets RX2's combo/edit, which would otherwise fire
    // ITS OWN slot, which would call back here with fromRx1=false).
    // No-ops entirely unless the toggle itself is checked (see
    // _vfoSyncButton's own remarks) - cheap to call unconditionally from
    // every retune path rather than gating each call site individually.
    void ApplyVfoSync(bool fromRx1);

    // Auto RX1/RX2 stereo split (RX1=left/RX2=right when sharing one
    // output device) - ADDED 2026-09-11, REMOVED 2026-09-17 (user: "can
    // you just remove the split audio and put both rx1 and rx2 back to
    // using both speakers") while troubleshooting RX1 sounding
    // consistently different from RX2 - hard-panning to opposite channels
    // meant any real hardware/speaker asymmetry between left and right
    // would look identical to a software bug, so removing the split
    // entirely was the clean way to rule that out. `WasapiPlayer::
    // ChannelRoute` defaults to `Both` (`wasapi_player.hpp`), so no
    // explicit reset was needed anywhere - both players just stay at
    // their natural default now that nothing ever calls
    // `SetChannelRoute` away from it.

    // Rebuilds _antennaPortButtons to match the device's own reported
    // port count (Current().States.size()) - called from
    // OnAntennaSwitchStateUpdated only when that count actually changes,
    // rebuilding the port grid only when the count changes.
    void RebuildAntennaPortButtons();
    // Local display-name override for one antenna port, independent of
    // whatever the hardware itself reports - see this method's own
    // definition remarks (main_window.cpp) for why this is local-only.
    [[nodiscard]] QString AntennaPortDisplayName(int index, const QString& hardwareName) const;
    // Refreshes every antenna port button's own text (name/band/live
    // frequency on whichever is active) without recreating them - see
    // this method's own definition remarks (main_window.cpp).
    void RefreshAntennaPortLabels();
    // Refreshes the Amplifier window's own live-frequency status line -
    // see this method's own definition remarks (main_window.cpp).
    void RefreshAmplifierFrequencyLabel();

    // UI
    // GUI-parity Phase 2 (2026-08-13) window regroup - replaced the old
    // 9-QDockWidget dashboard with mirrored window boundaries: one
    // embedded ReceiverPanel + Spectrum/Waterfall in the central layout,
    // a new top bar (brand/status/icon toolbar) and bottom transport bar
    // (see BuildUi), and the rest as standalone floating windows. See each
    // new class's own header for what it holds and why. ReceiverPanel is
    // Qt-parent-owned (embedded, like _spectrumWidget below); every
    // floating window is owned here via unique_ptr, same pattern
    // TouchConsoleWindow established. SettingsWindow/VfoFavoritesWindow are
    // constructed EAGERLY in BuildUi (not lazily on first toolbar click)
    // because MainWindow::ConnectWorker/the global VFO-favorite hotkeys
    // depend on their widgets existing from startup - see each of those
    // two classes' own header remarks for the full reasoning. Every other
    // floating window here is lazily constructed on first open.
    ReceiverPanel* _receiverPanel = nullptr;
    // RX2 - a real second receiver, 2026-08-13 - a SECOND ReceiverPanel
    // instance (see ReceiverPanel's own isRx2 constructor remarks), stacked
    // directly under _receiverPanel in the same left-hand column (see
    // BuildUi's own leftColumn remarks). Qt-parent-owned, same lifetime
    // treatment as _receiverPanel itself.
    ReceiverPanel* _receiverPanel2 = nullptr;
    // Rx1Window/Rx2Window, 2026-08-31 - eagerly constructed in BuildUi, same
    // as SettingsWindow/VfoFavoritesWindow just below (see each new class's
    // own header remarks for why: both need _receiverPanel(2)/
    // _spectrumGroup(2) to already exist, so they're built AFTER those, near
    // the end of BuildUi - see that method's own remarks at the
    // construction site). Unlike ReceiverPanel itself (Qt-parent-owned,
    // embedded), these are real independent top-level windows, owned here
    // via unique_ptr like every other floating window.
    // Display-monitor mode (2026-09-26) - see SetDisplayMonitorMode.
    QWidget* _zoomPanRow = nullptr;  // the Zoom/Pan/AGC-level/overlay strip under RX1's spectrum (hidden in display mode)
    QWidget* _zoomPanRow2 = nullptr; // RX2's
    struct DisplayModeSaved {
        QRect rx1, rx2, txMeters, rxMeters;
        bool txMetersWasVisible = false;
        bool rxMetersWasVisible = false;
    };
    DisplayModeSaved _displayModeSaved;
    bool _displayMode = false;
    QAction* _displayModeAction = nullptr;
    bool _consolePerformance = false;
    QList<QPointer<QWidget>> _consolePerformanceHidden;
    QByteArray _consolePerformanceMainGeometry;      // both windows go back where they were
    QByteArray _consolePerformanceConsoleGeometry;
    bool _consolePerformanceConsoleFullScreen = false;
    std::unique_ptr<Rx1Window> _rx1Window;
    std::unique_ptr<Rx2Window> _rx2Window;
    std::unique_ptr<SettingsWindow> _settingsWindow;
    std::unique_ptr<VfoFavoritesWindow> _vfoFavoritesWindow;
    std::unique_ptr<FreeDvReporterWindow> _freeDvReporterWindow;
    std::unique_ptr<CfcConfigWindow> _cfcConfigWindow;
    std::unique_ptr<TxMetersWindow> _txMetersWindow;
    bool _receiverOnlyUi = false;                    // see ApplyReceiverOnlyUi
    bool _sdrPlaySlices = false;                     // the slices in use are the SDRplay's own, saved apart from the other radios'
    QTimer* _sliceRetuneTimer = nullptr;
    QWidget* _transmitSettingsPage = nullptr;        // Settings > Transmit
    QList<QPointer<QWidget>> _hiddenForReceiver;     // transmit windows put away while a receiver is chosen
    std::unique_ptr<RxMetersWindow> _rxMetersWindow;
    std::unique_ptr<RxSpotsWindow> _rxSpotsWindow;
    std::unique_ptr<DigitalDecodesWindow> _digitalDecodesWindow;
    std::unique_ptr<hl2::gui::TuningDialWindow> _tuningDialWindow;
    std::unique_ptr<hl2::gui::WorldClockWidget> _worldClockWindow;
    std::unique_ptr<hl2::gui::LoupedeckLayoutWindow> _ctLayoutWindow;
    std::deque<DigitalDecodeRow> _digitalDecodeHistory;
    struct DecodeLogInfo { QString country; bool newCountry = false; bool worked = false; qint64 askedMs = 0; };
    std::map<std::string, DecodeLogInfo> _decodeLogCache;   // by call and band, so the logbook is not asked on every repaint
    DecodeLogInfo LogInfoFor(const std::string& call, const std::string& band);
    bool _dxBoardFeedStarted = false;
    // Opt-in, lazily constructed only when their own "Show ... panel"
    // checkbox in SettingsWindow is turned on - see
    // OnAntennaSwitchConnectionChanged/OnAntennaSwitchStateUpdated/
    // RebuildAntennaPortButtons/OnAmplifierConnectionChanged/
    // OnAmplifierStatusUpdated's own remarks (main_window.cpp) for how
    // those pre-existing slots null-guard these two specifically so a real
    // hardware state update arriving before either window is ever opened
    // can't crash.
    std::unique_ptr<AntennaSwitchWindow> _antennaSwitchWindow;
    std::unique_ptr<AmplifierWindow> _amplifierWindow;
    std::unique_ptr<RotatorWindow> _rotatorWindow;
    std::unique_ptr<KiwiWindow> _kiwiWindow;
    std::unique_ptr<SecondReceiverWindow> _secondReceiverWindow;
    void ShowSecondReceiverWindow();
    std::unique_ptr<RigWindow> _rigWindow;
    void ShowRigWindow();
    void ShowKiwiWindow();
    [[nodiscard]] QString CurrentRxModeName() const;
    // Optional receiver plugins (e.g. a separate SDRplay plugin project),
    // 2026-09-14 - see include/hl2/plugin_api/ireceiver_plugin.hpp's own
    // remarks. Deliberately the only member in this whole class that can
    // reach code this app didn't ship with; does nothing if no plugin DLLs
    // are present next to the exe.
    std::unique_ptr<PluginManager> _pluginManager;
    // ATR-1000 tuner, 2026-08-31 - same opt-in, checkbox-driven, lazily-
    // constructed pattern as the two above (SettingsWindow::
    // BuildAtr1000Tab) - see OnAtr1000ConnectionChanged/
    // OnAtr1000MeterUpdated/OnAtr1000TuneStateChanged's own remarks
    // (main_window.cpp) for the same null-guard reasoning.
    std::unique_ptr<Atr1000Window> _atr1000Window;
    // Logbook Phase 1 (2026-08-13, the project plan) - lazily
    // constructed on first toolbar click, same as TxMetersWindow/
    // RxMetersWindow above. Not friended (unlike those) -
    // LogbookWindow only needs MainWindow's already-public read-only
    // surface (IsRadioConnected/CurrentSignalPercent for its RST auto-
    // fill), no access to private widgets/wiring.
    std::unique_ptr<LogbookWindow> _logbookWindow;
    // Antenna Analyzer, 2026-09-01 - lazily constructed on first open
    // (View menu), same pattern as TxMetersWindow above.
    // Friended (see this class's own friend-list remarks) - its Start/Stop
    // Sweep buttons call StartAntennaSweep/StopAntennaSweep directly.
    std::unique_ptr<AntennaAnalyzerWindow> _antennaAnalyzerWindow;
    std::unique_ptr<AntennaDesignerWindow> _antennaDesignerWindow;
    // TX Mic Wizard, 2026-09-01 (View menu) - same lazily-constructed
    // pattern as every window above. _micWizardRecording/_micWizardBuffer
    // are written from the mic-capture callback's own background audio
    // thread (see that callback's own remarks, main_window.cpp) and read
    // back on the GUI thread once a recording completes - same atomic-
    // flag-plus-mutex-protected-buffer split every other cross-thread
    // handoff in this class already uses (e.g. _txDspQueue). Recording
    // NEVER touches _session/RadioSession/TX-keying in any way - it only
    // ever reads the raw mic chunks that already flow continuously
    // regardless of PTT state.
    std::unique_ptr<TxMicWizardWindow> _micWizardWindow;
    hl2::audio::TxMicSuggestedSettings _micWizardBackup;   // every setting the wizard can change, as it was before Start Setup
    double _micWizardBackupPreamp = 0.0;
    bool _micWizardBackupValid = false;
    int _micWizardRunId = 0;                                // bumped by Start and Start over so a stale background result is ignored
    std::atomic<bool> _micWizardRecording{false};
    std::mutex _micWizardBufferMutex;
    std::vector<float> _micWizardBuffer;
    // Backgrounds ComputeFullChainSuggestedTxSettings, 2026-09-27 (audit
    // finding - see OnMicWizardRecordingComplete's own remarks) - same
    // one-shot-worker lifecycle as _connectThread above: joined before a
    // new recording's analysis starts and in Disconnect().
    std::thread _micWizardAnalysisThread;
    std::atomic<bool> _micWizardAnalysisBusy{false};

    // TX Mic Wizard ROUND 2 (2026-09-27) - see TxMicWizardWindow's own
    // "ROUND 2" header remarks for the full 4-phase flow. Noise floor
    // capture reuses the exact same atomic-flag-plus-mutex-protected-
    // buffer split as the main recording above, just its own separate
    // buffer/flag (both phases never run at once, but keeping them
    // textually separate makes each phase's own intent unambiguous rather
    // than overloading one buffer for two different meanings).
    std::atomic<bool> _micWizardCapturingNoiseFloor{false};
    std::mutex _micWizardNoiseFloorBufferMutex;
    std::vector<float> _micWizardNoiseFloorBuffer;

    // Live level-check (phase 2) - the mic-capture callback only ever
    // writes _micWizardLivePeak (a running max-abs-sample-value since the
    // last poll), gated by _micWizardLevelChecking; _micWizardLevelCheckTimer
    // polls it every 200ms, converts to dBFS, calls AssessMicLevel, resets
    // the running max for the next window. Deliberately NOT a buffer -
    // this phase is live-monitoring only, never accumulated for analysis
    // (see TxMicWizardWindow's own remarks on why the main recording
    // starts fresh at Continue instead of reusing anything from here).
    std::atomic<bool> _micWizardLevelChecking{false};
    std::mutex _micWizardLivePeakMutex;
    float _micWizardLivePeak = 0.0f;
    QTimer* _micWizardLevelCheckTimer = nullptr;

    // Main adaptive recording (phase 3) - replaces the old fixed single-
    // shot countdown with a repeating tick that keeps recording past the
    // real minimum while ShouldExtendRecording says the content so far
    // isn't enough yet, same _micWizardBuffer/_micWizardRecording/
    // _micWizardBufferMutex above.
    QTimer* _micWizardAdaptiveTimer = nullptr;
    int _micWizardRecordElapsedSeconds = 0;

    // Batch bandwidth profiles (phase 4) - the widths ticked in
    // TxMicWizardWindow's own checklist when Start was clicked, carried
    // through to OnMicWizardRecordingComplete's own background analysis.
    std::vector<double> _micWizardBatchWidthsHz;
    // The last setup's recording, room noise and starting settings, kept so a changed tone or operating style can be worked out again.
    std::vector<float> _micWizardLastSamples;
    hl2::audio::TxMicChainContext _micWizardChainContext;   // the chain the last result was worked out for
    QList<std::pair<hl2::gui::TxProfileEntry, QVariant>> _micWizardBackupFinishing;
    std::vector<float> _micWizardLastNoiseFloor;
    hl2::audio::TxMicCurrentSettings _micWizardLastCurrent;

    // RX EQ Wizard, 2026-09-27 (View menu) - see RxEqWizardWindow's own
    // header remarks and hl2/audio/rx_eq_analysis.hpp's own top remarks
    // for the full design. Unlike the TX Mic Wizard above, this opens its
    // OWN temporary WasapiPlayer+WasapiCapture pair (reading the same
    // saved audio/outputDeviceId + audio/inputDeviceId QSettings the main
    // RX player/mic-capture tap use) rather than reusing anything the
    // live radio session owns - it has nothing to do with the radio at
    // all and must work whether or not one is connected. Both are
    // constructed fresh at StartRxEqCalibration and destroyed again at the
    // end of AdvanceRxEqCalibrationBand's own final call (or in
    // Disconnect()/the destructor if the app closes mid-run).
    std::unique_ptr<RxEqWizardWindow> _rxEqWizardWindow;
    LiveStreamer _liveStreamer;   // the audio threads feed it, so it is declared early and outlives them
    std::unique_ptr<GoLiveWindow> _goLiveWindow;
    ObsMic* _obsMic = nullptr;                    // child of this window; null until it is needed (the window opened, or switched on in the saved settings)
    std::unique_ptr<ObsMicWindow> _obsMicWindow;
    bool _obsLastKeyed = false;                   // what OBS was last told (it is told only when this changes, so the window's Test button is not cancelled by the next tick)
    std::unique_ptr<TxLogWindow> _txLogWindow;
    std::unique_ptr<LiveCaptionsWindow> _liveCaptionsWindow;
    std::unique_ptr<HeardWindow> _heardWindow;
    std::unique_ptr<BeaconWindow> _beaconWindow;
    hl2::beacon::BeaconListener _beaconListener;
    QTimer* _beaconTimer = nullptr;
    bool _beaconSaved = false;       // the receiver's frequency/mode/width were noted when listening started, so they can be put back
    int _beaconReceiver = 1;         // the receiver the listener uses (1 = RX1, 2 = RX2)
    double _beaconSavedMhz = 0.0;
    int _beaconSavedMode = 0;
    int _beaconSavedWidthHz = 0;
    CustomMetersPanel* _customMetersPanel = nullptr;   // Settings > Display > Custom Meters (owned by the Settings window)
    bool _signalMeterHiddenByHud[2] = {false, false};   // the original signal meter was hidden because a HUD shows it
    // Readings that only the custom meters show (hidden meters that hold the value): noise floor of each spectrum, and the RX audio level.
    hl2::gui::MeterWidget* _noiseFloorMeter[2] = {nullptr, nullptr};
    hl2::gui::MeterWidget* _rxAudioMeter = nullptr;
    bool _noiseFloorMeterWanted[2] = {false, false};
    std::atomic<float> _rxPlaybackGain{1.0f};   // the AF volume's gain as last sent to the player, so the RX audio level meter shows what the speaker really gets
    std::atomic<float> _rxAudioPeak{0.0f};   // largest linear RX audio peak since the GUI last read it (audio thread raises, GUI resets)
    float _rxAudioShown = 0.0f;              // GUI thread only: that peak with a short decay, what the meter shows
    qint64 _lastTxLogSampleMs = 0;   // one transmit-log sample per second
    std::unique_ptr<hl2::audio::WasapiPlayer> _rxEqCalPlayer;
    std::unique_ptr<hl2::audio::WasapiCapture> _rxEqCalCapture;
    std::atomic<bool> _rxEqCalRecording{false};
    std::mutex _rxEqCalBufferMutex;
    std::vector<float> _rxEqCalBuffer;
    int _rxEqCalBandIndex = 0; // GUI-thread only - which of kRxEqFrequenciesHz is currently under test
    std::vector<double> _rxEqCalMeasuredRmsDb;
    QTimer* _rxEqCalBandTimer = nullptr; // single-shot, restarted per band - see AdvanceRxEqCalibrationBand's own remarks
    // RX1 volume saved by StartRxEqCalibration's own auto-mute, restored
    // in AdvanceRxEqCalibrationBand's finishing branch (or defensively in
    // ~MainWindow() if the app closes mid-run) - -1 means "not currently
    // muted by this feature". Deliberately separate from the voice-
    // control Mute action's own _mutedVolume - see StartRxEqCalibration's
    // own remarks for why.
    int _rxEqCalMutedVolume = -1;

    QPushButton* _connectButton = nullptr;
    QLabel* _statusLabel = nullptr;
    QPushButton* _touchConsoleButton = nullptr;
    // Digital-mode status strip, 2026-10-02 - see UpdateDigitalStatusStrip's
    // own remarks. One summary string per mode (empty until that mode's
    // first decode), recomputed into _digitalStatusLabel's text on every
    // decode and every enabled-toggle.
    QLabel* _digitalStatusLabel = nullptr;
    QString _ft8LastSpotSummary;
    QString _ft4LastSpotSummary;
    QString _wsprLastSpotSummary;
    // Spectrum decode markers - see PlotSpectrumDecodeMarker's own
    // remarks. Separate rolling lists per RECEIVER (not per mode), since
    // FT8/FT4 only ever target RX1's list while WSPR can target either -
    // each list only ever holds decodes that actually came from that
    // receiver's own audio.
    std::vector<hl2::gui::SpectrumSpot> _digitalDecodeSpotsRx1;
    std::vector<hl2::gui::SpectrumSpot> _digitalDecodeSpotsRx2;
    // Weather badge, 2026-08-30 (see weather_client.hpp's own remarks).
    // _weatherClient starts polling immediately in the constructor (no
    // radio session needed - it runs independently of the SDR connection); the popup is
    // lazily constructed on first click, same convention as every other
    // click-to-open window on this toolbar.
    QPushButton* _weatherBadgeButton = nullptr;
    std::unique_ptr<hl2::gui::WeatherClient> _weatherClient;
    std::unique_ptr<hl2::gui::WeatherPopup> _weatherPopup;
    std::optional<hl2::gui::WeatherData> _lastWeatherData;
    // Solar flux index / K-index strip, 2026-10-03 (see
    // solar_weather_client.hpp's own remarks; the day/night terminator
    // half of this same ask already ships via QRhiGlobe3DWidget's
    // UpdateLightDirForNow). Always-visible top-bar label, same idiom as
    // _digitalStatusLabel just above - starts hidden until the first
    // real reading arrives, same reasoning (nothing to show yet).
    std::unique_ptr<hl2::gui::SolarWeatherClient> _solarWeatherClient;
    // Lazily constructed on first click (see OnTouchConsoleButtonClicked)
    // - an independent top-level window (nullptr parent, not a child of
    // this one), so it can be dragged to a separate monitor and stay
    // there. Owned here so its lifetime is tied to MainWindow's own
    // (matches every other "one of these per process" owner in this
    // class), not deleted-on-close - closing it just hides it, clicking
    // the button again re-shows the SAME instance.
    std::unique_ptr<TouchConsoleWindow> _touchConsoleWindow;
    // YouTube live chat mini viewer, 2026-09-17 (user: "add a youtube mini
    // viewer in the app for when i am streaming live on youtube... just
    // for the live chat as i use obs for everything else") - same lazy-
    // construction-on-first-click, hide-not-close ownership as
    // _touchConsoleWindow just above (see ShowYouTubeChatWindow).
    std::unique_ptr<YouTubeChatWindow> _youTubeChatWindow;
    std::unique_ptr<CameraWindow> _cameraWindow;
    // Enable/disable (2026-10-03, user: "not everyone will want it or use
    // it") - default OFF (most operators don't stream), persisted. When
    // off, the View-menu entry is hidden entirely rather than just greyed
    // out, so it doesn't clutter the menu for an operator who'll never
    // use it. _showYouTubeChatAction is the same QAction
    // BuildUi/OnYouTubeChatEnabledToggled both need a handle to.
    QCheckBox* _youTubeChatEnabledCheck = nullptr;
    QAction* _showYouTubeChatAction = nullptr;
    // Live captions for the received audio (2026-09-25, see translation_service.hpp). The service is declared first so
    // it is destroyed after the window that listens to it.
    std::unique_ptr<TranslationService> _translationService;
    // The waveform scope strips' audio (2026-11-29), filled by the receive and transmit audio threads; idle while the strips are off.
    std::shared_ptr<hl2::gui::AudioScopeBuffer> _rx1ScopeBuffer = std::make_shared<hl2::gui::AudioScopeBuffer>();
    std::shared_ptr<hl2::gui::AudioScopeBuffer> _rx2ScopeBuffer = std::make_shared<hl2::gui::AudioScopeBuffer>();
    // Zero beat (tone_finder.hpp): a second of one receiver's audio is kept only while it is being measured.
    hl2::gui::AudioScopeBuffer _zeroBeatBuffer[2];
    int _zeroBeatRunning = 0;   // the receiver being measured, 0 = none
    void ZeroBeat(int rx);
    void FinishZeroBeat(int rx, uint32_t dialHz, int mode);
    std::shared_ptr<hl2::gui::AudioScopeBuffer> _txScopeBuffer = std::make_shared<hl2::gui::AudioScopeBuffer>();
    std::shared_ptr<hl2::gui::AudioScopeBuffer> _txEnvelopeBuffer = std::make_shared<hl2::gui::AudioScopeBuffer>();
    // Instant Replay (2026-09-25): the last few minutes of receive audio, kept in memory only (never saved unless the operator saves a
    // clip). Fed from the receive callback with exactly the audio the speaker gets; played back through a mixer that turns the live
    // audio down while the replay runs (the same mixer design as the spoken translation).
    hl2::audio::ReplayBuffer _replayBuffer{48000, 180};
    hl2::audio::WavRecorder _qsoRecorder;
    QTimer* _qsoRecorderTimer = nullptr;
    QString _qsoRecorderPath;
    QAction* _qsoRecordAction = nullptr;

    // I/Q recording and playback, 2026-11-02 (File menu): the raw RX1 stream at the radio's 192 kHz as a stereo 16-bit WAV (centre
    // frequency in the file name), and a played-back file that replaces what the radio sends (the radio stays connected and just paces
    // the playback; the antenna signal is ignored while it plays).
    void ToggleIqRecording();
    void ToggleIqPlayback();
    void UpdateIqStatus();
    hl2::audio::IqRecorder _iqRecorder;
    hl2::audio::IqPlayer _iqPlayer;
    std::vector<hl2::protocol::IqSample> _iqPlayScratch; // receive thread only
    QTimer* _iqTimer = nullptr;
    QString _iqRecorderPath;
    QString _iqPlayName;
    QAction* _iqRecordAction = nullptr;
    QAction* _iqPlayAction = nullptr;
    // MP3 encodes run one after another on a single worker thread, so stopping a second recording never waits for the first (joined at exit,
    // after setting _mp3Cancel so a long encode is abandoned and its WAV simply kept).
    std::thread _mp3Thread;
    std::mutex _mp3Mutex;
    std::deque<std::pair<QString, bool>> _mp3Jobs;   // WAV path, keep the WAV
    bool _mp3Running = false;                         // a worker owns the queue (guarded by _mp3Mutex)
    std::atomic<bool> _mp3Cancel{false};
    bool _skipMp3ForExit = false;   // set while the window is closing: a recording is kept as WAV and not encoded, so quitting is instant
    void FinishRecordingToMp3(const QString& wavPath);
    // Live band levels of what each receiver plays (2026-10-09), for the animated receiver Graphic EQ views. The audio thread only measures
    // while a view that shows them is visible (the _wanted flags), so this costs nothing otherwise.
    hl2::audio::BandLevelMeter _rx1BandLevels{48000.0, std::vector<double>(kRxEqFrequenciesHz.begin(), kRxEqFrequenciesHz.end())};
    hl2::audio::BandLevelMeter _rx2BandLevels{48000.0, std::vector<double>(kRxEqFrequenciesHz.begin(), kRxEqFrequenciesHz.end())};
    std::atomic<bool> _rx1BandLevelsWanted{false};
    std::atomic<bool> _rx2BandLevelsWanted{false};
    hl2::translate::SpeechMixer _replayMixer{48000, 125};
    std::unique_ptr<TranslationWindow> _translationWindow;
    std::unique_ptr<LiveMapWidget> _propagationMapWindow;   // View > Propagation Map; built the first time it is opened (a web view starts Chromium)
    QComboBox* _rxModeCombo = nullptr;
    // RX filter width, 2026-08-15 (user: "do we have receive filter widths
    // function" - answer was no, this is the real feature) - see
    // RxChannel::SetFilterBandwidth's own header remarks for the real
    // WDSP mechanism. Genuinely separate from TX's own _txWidthCombo
    // (user: "rx bandwidth should be seprate from tx audio bandwitdh") -
    // own control, own persisted setting, own RxChannel call. RX1 only,
    // matching this class's own
    // established "RX2 gets a trimmed control set" precedent (see
    // _rxModeCombo2's own remarks) - not built for RX2 this pass.
    QSpinBox* _rxFilterWidthSpin = nullptr;
    QComboBox* _rxFilterWidthPresetCombo = nullptr;
    QPushButton* _rxFilterFitButton = nullptr;
    QComboBox* _bandCombo = nullptr;
    QLineEdit* _frequencyEdit = nullptr;
    int _rxModeBeforeVhf = -1;   // RX1's mode before a VHF/UHF band switched it to FM
    // Tuning step, 2026-08-15 (user: "add a step option for tuning") -
    // sets the mouse-wheel step size over the spectrum/waterfall (both
    // RX1 and RX2 - a single shared preference, not per-receiver radio
    // state). See SpectrumWidget::SetBaseStepHz's own remarks.
    QComboBox* _tuneStepCombo = nullptr;
    // GUI Settings tab, 2026-08-15 (user: "can you add a tab in settings
    // for GUI" + "also add the option to show tool tips on/off") -
    // tooltip on/off control + window auto-open preference checkboxes.
    QAction* _tooltipsAction = nullptr;   // Help > Show tooltips
    QComboBox* _metersGradientCombo = nullptr;
    QComboBox* _spectrumGradientCombo = nullptr;
    QComboBox* _spectrumGradientComboTx = nullptr;   // TX spectrum own colours, 2026-10-22
    QComboBox* _spectrumTraceComboTx = nullptr;
    QComboBox* _spectrumGradientCombo2 = nullptr; // RX2 own colour tabs, 2026-09-22 - see OnSpectrumGradientChanged2's own remarks
    // Meter style picker, 2026-08-29 (user: "same style for all meters but
    // a choice of styles to select") - MeterWidget is the one shared class
    // behind every meter in the app (S-meter, TX/RX/ALC/mic/DEXP-gate), so
    // one combo here changes all of them at once, same live-apply
    // convention as the gradient combos just above.
    QComboBox* _meterStyleCombo = nullptr;
    // Accent color theme preset, 2026-09-13 - see OnAccentColorChanged's
    // own remarks (main_window.hpp) and theme.hpp's own AccentPreset table.
    QComboBox* _accentColorCombo = nullptr;
    // RX1/RX2's own INDEPENDENT accent color, 2026-09-17 (user: "add a tab
    // so each rx has the choice of accent colours") - see
    // OnRx1AccentColorChanged/OnRx2AccentColorChanged's own remarks.
    // Deliberately separate combos/settings keys from _accentColorCombo
    // above, which still governs every OTHER window in the app.
    QComboBox* _rx1AccentColorCombo = nullptr;
    QComboBox* _rx2AccentColorCombo = nullptr;
    // Spectrum display options, 2026-08-15 - custom gradient/image background
    // + trace color + opacity control for fine-tuning spectrum appearance.
    QComboBox* _spectrumBgCombo = nullptr;
    QComboBox* _spectrumBgComboTx = nullptr; // the TX spectrum's own background gradient, 2026-10-16
    QCheckBox* _txSpectrumFloatCheck = nullptr;    // Settings > Display: TX spectrum in its own window (see TxSpectrumFloatingOption)
    QCheckBox* _txSpectrumAutoShowCheck = nullptr; // Settings > Display: show the TX spectrum only while transmitting
    QComboBox* _spectrumBgCombo2 = nullptr; // RX2 own colour tabs, 2026-09-22 - see OnSpectrumBgGradientChanged2's own remarks
    QComboBox* _spectrumTraceCombo = nullptr;
    QComboBox* _spectrumTraceCombo2 = nullptr; // RX2 own colour tabs, 2026-09-22 - see OnSpectrumTraceColorChanged2's own remarks
    QSlider* _traceOpacitySlider = nullptr;
    // Window auto-open checkboxes - kept as a map so we can iterate them
    // easily on settings load/save without hardcoding the full list twice.
    std::map<QString, QCheckBox*> _windowAutoOpenChecks;
public:
    struct AutoOpenWindowInfo {
        QString name;
        const char* shownKey;
    };
    static const QList<AutoOpenWindowInfo>& AutoOpenWindows(); // every floating window that can open at launch
private:
    // Big click/scroll-tunable VFO display, 2026-08-13 - kept in sync FROM
    // _frequencyEdit (its own textChanged connection in ReceiverPanel's own
    // BuildUi), requests changes back via OnVfoDigitStepRequested. Purely
    // additive alongside the existing typed-entry field, not a replacement
    // of the underlying single-source-of-truth pattern every other retune
    // path in this file already uses.
    hl2::gui::VfoDisplayWidget* _vfoDisplay = nullptr;

    // Split VFO, 2026-08-07 - real reference feature, confirmed directly via
    // the live database's own real keys (`chkVFOSplit` - the basic
    // engage/disengage toggle; `chkQuickSplit`/`nudQuickSplitShift` - a
    // separate one-touch "offset TX by a preset shift" convenience layer
    // on top of the same basic mechanism - both real, distinct real
    // reference-implementation controls, not invented for this feature). The
    // mechanism this app implements (TX operates at a genuinely
    // independent frequency from RX1 while engaged) is functionally the
    // same either way. Uses this app's own already-present-but-never-
    // yet-called `RadioSession::SetTxFrequency` (a real, separate TX NCO
    // register - `CommandControlFrame::SetTxFrequency`, confirmed
    // distinct from `SetRx1Frequency`'s own register - not a UI-only
    // concept invented for this feature). This app has no RIT to
    // mutually exclude Split against (unlike a known-good reference implementation's own real UI, which
    // does) - a genuine scope simplification, not an omission of
    // something that exists elsewhere in THIS codebase.
    QCheckBox* _splitCheck = nullptr;
    QLineEdit* _txFrequencyEdit = nullptr;
    std::optional<uint32_t> _txFrequencyOverrideHz;
    void SyncTxFrequency(uint32_t rx1Hz);

    // RIT (Receive Incremental Tuning), 2026-08-16 (user: "what other
    // controls are we missing" -> picked RIT) - the gap the comment just
    // above used to note ("no RIT to mutually exclude Split against").
    // Nudges RX1 without moving TX: engaging anchors TX at RX1's CURRENT
    // frequency via the SAME _txFrequencyOverrideHz mechanism Split
    // already uses (not a separate concept), then the offset slider
    // retunes RX1 itself through the same real retune path every other
    // tuning control in this file uses (_session->SetReceiverFrequency +
    // SyncTxFrequency + ApplyVfoSync). Disengaging snaps RX1 back to the
    // pre-RIT frequency and clears the TX anchor. Mutually exclusive with
    // Split both ways, via the same real bidirectional
    // guard idea a known-good reference implementation uses - that mechanism's own
    // comment already cross-references it as functionally the same as
    // the reference's (the underlying "TX at a genuinely independent
    // frequency from RX1 while engaged" approach, same as Split above),
    // not re-verified against a fresh reference implementation source clone this session
    // (none available locally) - worth a real double-check if a reference
    // clone becomes available again.
    QCheckBox* _ritCheck = nullptr;
    QSlider* _ritOffsetSlider = nullptr;
    QLabel* _ritOffsetLabel = nullptr;
    bool _ritEnabled = false;
    uint32_t _preRitFrequencyHz = 0;

    // IF/Passband Shift, 2026-08-16 (user: picked this as the second
    // "what other controls are we missing" item, right after RIT) - see
    // RxChannel::SetIfShift's own header remarks for the full real
    // mechanism/sourcing (the sign direction is genuinely unverified, not
    // guessed - see that method's own remarks). Unlike RIT, always live
    // (no enable/disengage state - real WDSP shift.c's own run flag
    // defaults to 1, fshift=0 is a true identity no-op) - just a slider
    // that pushes directly to RxChannel on every change.
    QSlider* _ifShiftSlider = nullptr;
    QLabel* _ifShiftLabel = nullptr;

    // MNF (Manual/fixed Notch Filter), 2026-08-16 (user: "let's build the
    // manual notch filter next") - see RxChannel::AddNotch's own header
    // remarks (wdsp_channel.hpp) for the full real mechanism/sourcing.
    // Genuinely separate from ANF (_notchFilterCheck, adaptive) - a
    // user-curated list of fixed notches at absolute RF frequencies. RX1
    // only, matching this session's own RIT/IF-Shift precedent (and this
    // class's own established "RX2 gets a trimmed control set" pattern,
    // see _rxModeCombo2's own remarks). One entry = one notch; FrequencyHz
    // is the notch's real absolute RF frequency (not an offset), WidthHz
    // defaults to 200 - a reasonable general-purpose notch width.
    struct NotchEntry {
        double FrequencyHz = 0.0;
        double WidthHz = 200.0;
        bool Auto = false; // put there by the whistle hunter: it removes it again, and it is never saved
    };
    std::vector<NotchEntry> _notches;
    QComboBox* _notchCombo = nullptr;
    QCheckBox* _mnfEnabledCheck = nullptr;
    QCheckBox* _mnfAutoIncreaseCheck = nullptr;
    QPushButton* _addNotchButton = nullptr;
    QPushButton* _deleteNotchButton = nullptr;
    void RefreshNotchCombo();
    void SaveNotches();
    void LoadNotches();

    // RX2 independent parity controls, 2026-09-09 (user: "rx2 needs its
    // on volume control, agc tunning steps filter widths etc like rx1") -
    // RX2 already had its own Volume/AGC Mode/Auto AGC/Squelch/Notch-NR;
    // this adds independent Filter Width, Tuning Step, RIT, IF Shift,
    // MNF+dedicated Notch list, and AM Squelch, each a genuinely separate
    // instance from RX1's own (not shared/mirrored) - same real WDSP
    // channel-2 calls RX1's own equivalents use, just against _rx2.
    // Filter Width - see _rxFilterWidthSpin's own remarks for the real
    // WDSP mechanism (unchanged here, just a second independent instance).
    QSpinBox* _rxFilterWidthSpin2 = nullptr;
    QComboBox* _rxFilterWidthPresetCombo2 = nullptr;
    QPushButton* _rxFilterFitButton2 = nullptr;
    // "Fit" (2026-12-03): listens for a few seconds and sets the receive filter to the width of the station (hl2::audio::FilterFit).
    // The receive thread feeds the measurement while the flag is up; one entry per receiver.
    static constexpr int kFilterFitListenMs = 4000;
    static constexpr int kFilterFitFirstMs = 2200;   // a first answer, as soon as there is enough to measure (corrected at the end)
    void ApplyFirstFilterFit(int receiver, int& width, int modeAtStart, const QString& frequencyAtStart);
    void StartFilterFit(int receiver);
    void FinishFilterFit(int receiver, int widthAtStart, int modeAtStart, const QString& frequencyAtStart);
    void FeedFilterFit(int receiver, const std::vector<float>& i, const std::vector<float>& q);
    std::array<std::atomic<bool>, 2> _filterFitListening{};
    std::mutex _filterFitMutex;
    std::array<std::unique_ptr<hl2::audio::FilterFit>, 2> _filterFit;
    /// ComputeRxFilterEdges for the receiver (kept as one place to ask; Auto Fit and its dodged low edge were removed 2026-12-15).
    [[nodiscard]] std::pair<double, double> RxPassband(int receiver, hl2::wdsp::RxMode mode, double widthHz) const;
    // "Whistle hunter", "Auto level" (squelch) and "Auto NR" (2026-12-04), ticked in the NR Group and Squelch dropdowns. They share
    // one running measurement per receiver, apart from Auto Fit's. What they set goes straight to the receiver: the operator's own
    // squelch and NR2 settings are left as they are and come back when these are switched off.
    enum class AssistKind { Whistle, SquelchLevel, NoiseReduction };
    struct AssistState {
        QCheckBox* whistleBox = nullptr;
        QCheckBox* squelchBox = nullptr;
        QCheckBox* noiseBox = nullptr;
        hl2::audio::WhistleTracker whistles;
        hl2::audio::AutoSquelchLevel squelch;
        hl2::audio::AutoNrDecider noise;
        bool listening = false;
        std::chrono::steady_clock::time_point started{};
        QString frequency;             // what the running measurement was started with
        int mode = 0;
        double lowHz = 0.0, highHz = 0.0;
        double meterSum = 0.0;         // receive meter, as power
        int meterCount = 0;
        bool mnfSwitchedOn = false;    // the hunter ticked MNF itself
        bool hunting = false, levelling = false, reducing = false; // at work now, not standing aside
        // Auto NR shows its choice in the NR2 and NNR boxes (2026-12-15); these are what the operator had set, put back when it lets go.
        bool nrTaken = false;
        // What Auto NR last sent to the receiver. Each of those calls takes the channel's DSP lock, which the audio work holds while it
        // runs, so they are only made when the answer changes (and the on/off pair again every two seconds, in case transmit moved it).
        int nrSentKind = -1;
        int nrSinceFull = 0;
        double nrSentStrength = -1.0, nrSentFloor = 1000.0, nrSentGain = 1000.0;
        bool nrHeld = false;   // DFN or NR3 is ticked: Auto NR stands aside so the two do not stack
        bool operatorNr2 = false, operatorNnr = false;
    };
    std::array<AssistState, 2> _assist;
    std::array<std::atomic<bool>, 2> _assistListening{};
    std::array<std::unique_ptr<hl2::audio::FilterFit>, 2> _assistFit; // guarded by _filterFitMutex
    QCheckBox* MakeAssistCheck(int receiver, AssistKind kind, QWidget* parent);
    void RxAssistTick();
    // The lamps left of the frequency on each spectrum: which automatic modes are on.
    std::array<QPointer<hl2::gui::AutoModeBadges>, 2> _autoBadges;
    void UpdateAutoBadges();
    void StopAssistListening(int receiver);
    void ReleaseWhistles(int receiver);
    void ReleaseAutoSquelch(int receiver);
    void ApplyAutoVoiceSquelch(int receiver, bool singleSideband);
    void ReleaseAutoNr(int receiver);
    void ReleaseRxAssist();            // everything, for both receivers (disconnecting)
    void ApplyWhistles(int receiver, const hl2::audio::WhistleTracker::Changes& changes, double tunedHz);
    void RemoveAutoNotch(int receiver, size_t index);
    [[nodiscard]] bool AutoNrOn(int receiver) const;    // Auto NR has NR2 on
    [[nodiscard]] bool AutoNnrOn(int receiver) const;   // Auto NR has the neural noise reduction on
    void ApplyAutoNr(int receiver);                      // sends Auto NR's choice to the receiver and shows it in the boxes
    void RestoreAutoNrBoxes(int receiver);               // the boxes back to what the operator had
    std::array<bool, 2> _filterFitManual{};   // the Fit button's own measurement is running
    QTimer* _assistTimer = nullptr;
    void EnsureAssistTimer();
    /// True while a frequency box holds something typed but not yet entered.
    [[nodiscard]] static bool FrequencyBeingTyped(const QLineEdit* edit);
    void OnRxFilterWidthChanged2();
    void OnRxFilterWidthPresetChanged2(int index);
    // Tuning Step - _tuneStepCombo's own remarks call this "a single
    // shared preference, not per-receiver radio state" - the user's own
    // request here is exactly to make it per-receiver instead. This new
    // combo/handler only ever touches RX2's own spectrum/waterfall/VFO
    // widgets (_spectrumWidget2/_waterfallWidget2/_vfoDisplay2) - RX1's
    // own _tuneStepCombo/OnTuneStepChanged are untouched.
    QComboBox* _tuneStepCombo2 = nullptr;
    void OnTuneStepChanged2();
    // RIT - simpler than RX1's own (_ritCheck's remarks): RX2 has no TX/
    // Split concept to anchor against or mutually exclude, so this just
    // nudges _session's receiver 2 directly, no _txFrequencyOverrideHz
    // equivalent needed.
    QCheckBox* _ritCheck2 = nullptr;
    QSlider* _ritOffsetSlider2 = nullptr;
    QLabel* _ritOffsetLabel2 = nullptr;
    bool _ritEnabled2 = false;
    uint32_t _preRitFrequencyHz2 = 0;
    void OnRitToggled2(bool enabled);
    void OnRitOffsetChanged2(int value);
    // IF/Passband Shift - see _ifShiftSlider's own remarks.
    QSlider* _ifShiftSlider2 = nullptr;
    QLabel* _ifShiftLabel2 = nullptr;
    void OnIfShiftChanged2(int value);
    // MNF + dedicated Notch list - reuses the existing NotchEntry struct
    // (declared just above) - a second, genuinely independent list at
    // RX2's own absolute RF frequencies, not shared with RX1's _notches.
    std::vector<NotchEntry> _notches2;
    QComboBox* _notchCombo2 = nullptr;
    QCheckBox* _mnfEnabledCheck2 = nullptr;
    QCheckBox* _mnfAutoIncreaseCheck2 = nullptr;
    QPushButton* _addNotchButton2 = nullptr;
    QPushButton* _deleteNotchButton2 = nullptr;
    void RefreshNotchCombo2();
    void SaveNotches2();
    void LoadNotches2();
    void OnMnfSettingsChanged2();
    void OnAddNotchClicked2();
    void OnDeleteNotchClicked2();
    // AM Squelch - see _amSquelchEnabledCheck's own remarks; folded into
    // the existing OnAmSamSettingsChanged2 (main_window.cpp) rather than
    // a new handler, matching RX1's own OnAmSamSettingsChanged grouping.
    QCheckBox* _amSquelchEnabledCheck2 = nullptr;
    QDoubleSpinBox* _amSquelchThresholdSpin2 = nullptr;
    QDoubleSpinBox* _amSquelchMaxTailSpin2 = nullptr;

    // Quick Split, 2026-08-07 - real reference field `nudQuickSplitShift`
    // (real live value: 0 - never customized by the user, kept as the
    // real default rather than inventing a "more sensible" non-zero
    // one). One click applies RX1's CURRENT frequency + this shift as
    // the TX frequency AND engages Split in the same action - the real
    // "quick" part a known-good reference implementation's own control name describes (vs. manually
    // checking Split then typing a TX frequency by hand).
    QDoubleSpinBox* _quickSplitShiftSpin = nullptr;
    QPushButton* _quickSplitButton = nullptr;

    QComboBox* _agcModeCombo = nullptr;
    QSpinBox* _agcSlopeSpin = nullptr;
    QSpinBox* _agcHangThresholdSpin = nullptr;
    QSpinBox* _agcMaxGainSpin = nullptr;
    // AGC Threshold, 2026-08-24 (user: reference audit against that other project flagged
    // this as hardcoded/not operator-tunable, same gap that other project's own team
    // flagged in themselves) - the real WDSP AGC ceiling control
    // (RxChannel::SetAgcThreshold), previously a fixed -100.0 dBFS literal
    // pushed once at Connect with no UI at all. See OnAgcSettingsChanged/
    // ConnectWorker's own remarks for the full wiring - _agcThresholdAtomic
    // is the cross-thread-safe value ConnectWorker reads (same pattern as
    // _agcSlopeAtomic etc. just below).
    QDoubleSpinBox* _agcThresholdSpin = nullptr;
    QSpinBox* _agcDecaySpin = nullptr;
    QSpinBox* _agcHangSpin = nullptr;
    QSpinBox* _agcFixedGainSpin = nullptr;
    QSpinBox* _agcAttackSpin = nullptr;
    // RX2's own manual AGC parameter surface, 2026-09-17 (user: "any
    // settings that we have for rx1 we need to have for rx2") - reverses
    // the earlier deliberate "RX2 gets AGC Mode only" scope trim (see
    // OnAgcSettingsChanged2's own remarks for the real history/bug-scar
    // context that trim came from). Deliberately excludes an RX2 Max Gain
    // spinner - RX1's own _agcMaxGainSpin has had NO live WDSP effect
    // since the 2026-08-23 AGC-ceiling architecture change (see that
    // spinbox's own construction-site remarks, settings_window.cpp) so
    // there is no real behavior left to mirror, only dead UI.
    QSpinBox* _agcSlopeSpin2 = nullptr;
    QSpinBox* _agcHangThresholdSpin2 = nullptr;
    QDoubleSpinBox* _agcThresholdSpin2 = nullptr;
    QSpinBox* _agcDecaySpin2 = nullptr;
    QSpinBox* _agcHangSpin2 = nullptr;
    QSpinBox* _agcFixedGainSpin2 = nullptr;
    QSpinBox* _agcAttackSpin2 = nullptr;
    QCheckBox* _autoAgcCheck = nullptr;
    // Auto AGC Shift/Attack, 2026-08-28 (user shared a real reference "AGC
    // with automatic noise floor compensation" screenshot: Auto AGC RX1/
    // RX2 with a "+-Shift" dB offset and a "Noise Floor Attack (ms)"
    // knob - "what im looking for is the ability to reduce the noise
    // floor like i can in thetis"). Real values/ranges/tooltips confirmed
    // directly from a known-good reference implementation's own source (setup.designer.cs:
    // udRX1AutoAGCOffset "dB shift from noise floor" range -60..60
    // default 20; udNoiseFloorAttackRX1 "Time it takes to reach the
    // noise floor" range 0..20000ms default 2000) - this app's own Auto
    // AGC re-enabled alongside these (see OnMeterTimerTick's own
    // 2026-08-23 "FULLY DISABLED" remarks for why it was off, and this
    // change's own remarks for why it's back). Default Shift is 0 (not
    // a known-good reference implementation's own 20) - this app had no shift term at all before today,
    // 0 preserves that exact prior behavior for anyone who already has
    // Auto AGC on; dial in a real shift only if wanted.
    QDoubleSpinBox* _autoAgcShiftSpin = nullptr;
    QDoubleSpinBox* _autoAgcAttackMsSpin = nullptr;
    QCheckBox* _autoAttenuateEnabledCheck = nullptr;
    QCheckBox* _autoAttenuateUndoCheck = nullptr;
    QDoubleSpinBox* _autoAttenuateHoldDelaySpin = nullptr;
    QCheckBox* _stepAttenuateEnabledCheck = nullptr;
    QSpinBox* _stepAttenuateValueSpin = nullptr;
    // Guard RX on TX, 2026-09-16 - our own take on an "ATT-on-TX"
    // RX-ADC-protection idea found in two known-good reference
    // implementations (see GuardRxOnTxStart's own
    // remarks, main_window.cpp, for how this deliberately differs from
    // both references: no per-band/CW/PS awareness, just floor RX gain
    // for the TX duration and restore afterward). Off by default -
    // unverified on this app's real hardware yet. Constructed in
    // SettingsWindow::BuildHl2OptionsTab (moved there 2026-09-17, user
    // request - previously RX1's own Receive panel), same as every other
    // "hidden data model built by whichever window actually shows it"
    // member in this class.
    QCheckBox* _rxGuardOnTxCheck = nullptr;
    QCheckBox* _squelchEnabledCheck = nullptr;
    QDoubleSpinBox* _squelchThresholdSpin = nullptr;
    QCheckBox* _amSamFadeLevelerCheck = nullptr;
    QComboBox* _amSamSidebandCombo = nullptr;
    QCheckBox* _dcBlockCheck = nullptr;
    QCheckBox* _amSquelchEnabledCheck = nullptr;
    QDoubleSpinBox* _amSquelchThresholdSpin = nullptr;
    QDoubleSpinBox* _amSquelchMaxTailSpin = nullptr;
    QCheckBox* _notchFilterCheck = nullptr;
    QCheckBox* _noiseReductionCheck = nullptr;
    QCheckBox* _spectralNrCheck = nullptr;
    QCheckBox* _snbCheck = nullptr;
    // NB1/NB2 (classic time-domain blankers), 2026-08-16 - enable
    // checkboxes live here (ReceiverPanel), full tunable parameter set
    // lives in Settings > Receive > RX (see BuildRxTab's own NB1/NB2 remarks).
    QCheckBox* _nb1Check = nullptr;
    QCheckBox* _nb2Check = nullptr;
    QDoubleSpinBox* _nb1ThresholdSpin = nullptr;
    QDoubleSpinBox* _nb1TauSpin = nullptr;
    QDoubleSpinBox* _nb1HangtimeSpin = nullptr;
    QDoubleSpinBox* _nb1AdvtimeSpin = nullptr;
    QDoubleSpinBox* _nb1BacktauSpin = nullptr;
    QDoubleSpinBox* _nb2ThresholdSpin = nullptr;
    QDoubleSpinBox* _nb2TauSpin = nullptr;
    QDoubleSpinBox* _nb2HangtimeSpin = nullptr;
    QDoubleSpinBox* _nb2AdvtimeSpin = nullptr;
    QDoubleSpinBox* _nb2BacktauSpin = nullptr;
    QComboBox* _nb2ModeCombo = nullptr;
    // FM Squelch + Matched CW filter, 2026-08-14 - originally RX1 only,
    // matching the "secondary control, RX2's own scope is deliberately
    // trimmed" precedent established for AM Squelch/RX EQ above. Mirrored
    // to RX2 2026-09-18 (see _fmSquelchEnabledCheck2's own remarks below)
    // as part of a full reversal of that scope trim across this whole
    // cluster.
    QCheckBox* _fmSquelchEnabledCheck = nullptr;
    QDoubleSpinBox* _fmSquelchThresholdSpin = nullptr;
    QCheckBox* _matchedCwFilterEnabledCheck = nullptr;   // the CW peak filter (all types; the name is from when Matched was the only one)
    QComboBox* _cwPeakTypeCombo = nullptr;
    QSpinBox* _matchedCwFilterCenterSpin = nullptr;
    QSpinBox* _matchedCwFilterBandwidthSpin = nullptr;
    QDoubleSpinBox* _matchedCwFilterGainSpin = nullptr;
    // FM demod completion, 2026-08-14 - originally RX1 only, same
    // scope-trim precedent as FM Squelch/Matched CW just above (mirrored
    // to RX2 2026-09-18, see below). See RxChannel::
    // SetCtcssToneFilterEnabled/SetFmLimiterEnabled/SetFmAudioFilterEdges/
    // SetFmDeviation's own header remarks.
    QCheckBox* _ctcssToneFilterEnabledCheck = nullptr;
    QDoubleSpinBox* _ctcssToneFilterFreqSpin = nullptr;
    QCheckBox* _fmLimiterEnabledCheck = nullptr;
    QDoubleSpinBox* _fmLimiterGainSpin = nullptr;
    QSpinBox* _fmAudioFilterLowSpin = nullptr;
    QSpinBox* _fmAudioFilterHighSpin = nullptr;
    QSpinBox* _fmDeviationSpin = nullptr;
    // CB FM Settings, 2026-09-12 (user request: "the settings for fm
    // mode, can these be set to work correctly with 11m cb radio band...
    // i need to keep the fm settings for other bands... so a toggle may
    // be best") - independent deviation/bandwidth pair the user switches
    // to manually rather than an automatic per-band override, so their
    // normal ham FM settings (_fmDeviationSpin/_rxFilterWidthSpin/the
    // fixed kAmFmHalfWidthHz TX constant) are never disturbed. See
    // OnFmDemodSettingsChanged/OnRxFilterWidthChanged/OnTxModeChanged's
    // own remarks for where each side of this toggle actually applies.
    QCheckBox* _fmCbSettingsCheck = nullptr;
    QSpinBox* _fmDeviationCbSpin = nullptr;
    QSpinBox* _fmBandwidthCbSpin = nullptr;
    // Multi-peak (RTTY mark/space) filter, 2026-08-14 - originally RX1
    // only, same scope-trim precedent as everything else in this cluster
    // (mirrored to RX2 2026-09-18, see below). See RxChannel::
    // SetMultiPeakEnabled's own header remarks.
    QCheckBox* _multiPeakEnabledCheck = nullptr;
    QSpinBox* _multiPeakMarkFreqSpin = nullptr;
    QSpinBox* _multiPeakSpaceFreqSpin = nullptr;
    QSpinBox* _multiPeakBandwidthSpin = nullptr;
    QCheckBox* _multiPeakCwApfModeCheck = nullptr;
    // Binaural/Pan, 2026-08-14 - originally RX1 only, confirmed currently
    // inert (see RxChannel::SetBinauralEnabled's own header remarks) - no
    // audio pipeline changes made, this is the control layer only. Mirrored
    // to RX2 2026-09-18 for the same reason (see below) - still inert on
    // both sides.
    QCheckBox* _binauralEnabledCheck = nullptr;
    QDoubleSpinBox* _audioPanSpin = nullptr;
    // Tier 5 secondary knobs, 2026-08-15 - RX bandpass FIR window +
    // ANR/ANF pre/post-AGC position. See RxChannel::SetBandpassWindow/
    // SetNoiseReductionPosition/SetNotchFilterPosition's own header
    // remarks.
    QSpinBox* _rxBandpassWindowSpin = nullptr;
    QCheckBox* _anrPostAgcCheck = nullptr;
    QCheckBox* _anfPostAgcCheck = nullptr;
    // RX2's own independent Bandpass Window Type, 2026-09-17 (user: "add
    // the bandpass window type to rx2") - RX2's own ANR/ANF post-AGC
    // position ALREADY existed (_anrPostAgcCheck2/_anfPostAgcCheck2,
    // wired into OnNrAnfValsSettingsChanged2) - this was the one genuinely
    // missing piece from RX1's combined OnRxAdvancedFilterSettingsChanged,
    // so it gets its own small handler rather than folding into either
    // existing one. See OnRxBandpassWindowChanged2's own remarks.
    QSpinBox* _rxBandpassWindowSpin2 = nullptr;

    // RX2 mirror of the FM Squelch/Matched CW/CTCSS-FM-demod/Multi-Peak/
    // Binaural cluster, 2026-09-18 (continuing the RX1/RX2 symmetry pass -
    // reverses the 2026-08-14 "RX1 only, RX2's own scope is deliberately
    // trimmed" precedent this whole cluster was built under). Same widget
    // shapes/ranges/defaults as each RX1 counterpart above, just targeting
    // _rx2 - see each OnXxxSettingsChanged2 handler's own remarks
    // (main_window.cpp) and BuildRxTab's own RX2-tab construction
    // (settings_window.cpp).
    QCheckBox* _fmSquelchEnabledCheck2 = nullptr;
    QDoubleSpinBox* _fmSquelchThresholdSpin2 = nullptr;
    QCheckBox* _matchedCwFilterEnabledCheck2 = nullptr;
    QComboBox* _cwPeakTypeCombo2 = nullptr;
    QSpinBox* _matchedCwFilterCenterSpin2 = nullptr;
    QSpinBox* _matchedCwFilterBandwidthSpin2 = nullptr;
    QDoubleSpinBox* _matchedCwFilterGainSpin2 = nullptr;
    QCheckBox* _ctcssToneFilterEnabledCheck2 = nullptr;
    QDoubleSpinBox* _ctcssToneFilterFreqSpin2 = nullptr;
    QCheckBox* _fmLimiterEnabledCheck2 = nullptr;
    QDoubleSpinBox* _fmLimiterGainSpin2 = nullptr;
    QSpinBox* _fmAudioFilterLowSpin2 = nullptr;
    QSpinBox* _fmAudioFilterHighSpin2 = nullptr;
    // No RX2 equivalent of _fmCbSettingsCheck/_fmDeviationCbSpin/
    // _fmBandwidthCbSpin - that toggle is explicitly TX-coupled (see its
    // own remarks above: drives OnTxModeChanged's TX bandwidth, and this
    // app has one shared TX chain, not one per receiver), so it stays
    // RX1-scoped; RX2 gets a plain deviation spinner only.
    QSpinBox* _fmDeviationSpin2 = nullptr;
    QCheckBox* _multiPeakEnabledCheck2 = nullptr;
    QSpinBox* _multiPeakMarkFreqSpin2 = nullptr;
    QSpinBox* _multiPeakSpaceFreqSpin2 = nullptr;
    QSpinBox* _multiPeakBandwidthSpin2 = nullptr;
    QCheckBox* _multiPeakCwApfModeCheck2 = nullptr;
    QCheckBox* _binauralEnabledCheck2 = nullptr;
    QDoubleSpinBox* _audioPanSpin2 = nullptr;

    // NR/ANF/NR2 full tunable surface, 2026-08-28 - see
    // OnNrAnfValsSettingsChanged/OnNr2SettingsChanged's own header remarks.
    // Gain/Leak spins are a known-good reference implementation's own real UI units (1-1000), NOT the raw
    // WDSP double - RxChannel::SetNoiseReductionVals/SetNotchFilterVals
    // scale them (*1e-6 gain, *1e-3 leak) at the call site, matching
    // a known-good reference implementation's own real udLMSNR_ValueChanged/udLMSANF_ValueChanged
    // (setup.cs) scaling exactly, confirmed by direct source read.
    QSpinBox* _nrTapsSpin = nullptr;
    QSpinBox* _nrDelaySpin = nullptr;
    QSpinBox* _nrGainSpin = nullptr;
    QSpinBox* _nrLeakSpin = nullptr;
    QSpinBox* _anfTapsSpin = nullptr;
    QSpinBox* _anfDelaySpin = nullptr;
    QSpinBox* _anfGainSpin = nullptr;
    QSpinBox* _anfLeakSpin = nullptr;
    // NR2 (EMNR) Gain Method - 0=Linear(MMSE-STSA)/1=Log(Log-MMSE)/
    // 2=Gamma(table-driven)/3=Trained - real WDSP emnr.c case numbering,
    // see RxChannel::SetSpectralNoiseReductionGainMethod's own header
    // remarks for the full source-verified mapping. Hand-written radio-
    // group wiring (not a PersistX helper), matching this file's own real
    // precedent for a multi-way exclusive choice (_ocSplit4x3Radio/
    // _ocSplit3x4Radio, settings_window.cpp).
    QRadioButton* _nr2GainMethodLinearRadio = nullptr;
    QRadioButton* _nr2GainMethodLogRadio = nullptr;
    QRadioButton* _nr2GainMethodGammaRadio = nullptr;
    QRadioButton* _nr2GainMethodTrainedRadio = nullptr;
    int _nr2GainMethod = 2; // Gamma - this app's own real live default (main_window.cpp ConnectWorker)
    // NR2 Noise-Power-Estimation method - 0=OSMS(LambdaD)/1=MMSE(LambdaDs)/
    // 2=NSTAT(LambdaDl) - same real WDSP emnr.c source verification.
    QRadioButton* _nr2NpeMethodOsmsRadio = nullptr;
    QRadioButton* _nr2NpeMethodMmseRadio = nullptr;
    QRadioButton* _nr2NpeMethodNstatRadio = nullptr;
    int _nr2NpeMethod = 0; // OSMS - this app's own real live default
    QCheckBox* _nr2AeFilterCheck = nullptr;
    QCheckBox* _nr2PostProcCheck = nullptr;
    QDoubleSpinBox* _nr2PostProcLevelSpin = nullptr;
    QDoubleSpinBox* _nr2PostProcFactorSpin = nullptr;
    QDoubleSpinBox* _nr2PostProcRateSpin = nullptr;
    QSpinBox* _nr2PostProcTaperSpin = nullptr;
    // "Trained" gain method's own two knobs - only meaningful while
    // GainMethod=Trained(3), harmless (and real, per WDSP) to leave set
    // otherwise - see SetSpectralNoiseReductionTrainedParams's own remarks.
    QDoubleSpinBox* _nr2TrainT1Spin = nullptr; // zeta_thresh
    QDoubleSpinBox* _nr2TrainT2Spin = nullptr;
    QDoubleSpinBox* _nr2AeThresholdSpin = nullptr;
    QDoubleSpinBox* _nr2AeReachSpin = nullptr;

    // NNR - Neural Noise Reduction, new in WDSP 2.10 (2026-09-24, user: "bring across all updates the wdsp 2.10
    // offers"). _nnrCheck is the on/off box in the NR Group dropdown; the rest live in Settings > Receive > RX > Noise.
    // Model combo carries WDSP's own slot as itemData (0 Standard, 1 Premium). Defaults are WDSP's own
    // construction defaults (post-AGC, strength 1.0, mask floor -25 dB, max gain 12 dB).
    QCheckBox* _nnrCheck = nullptr;
    QCheckBox* _dfnCheck = nullptr;   // DeepFilterNet3, the same place; only one of the two runs
    QCheckBox* _dfnCheck2 = nullptr;
    QCheckBox* _nr4Check = nullptr;   // spectral noise reduction (libspecbleach); one of NR3, DFN and NR4 runs
    QCheckBox* _nr4Check2 = nullptr;
    std::array<QPointer<QMessageBox>, 2> _dfnStoppedBox;   // "DFN switched off", per receiver, until closed
    QCheckBox* _nr3Check = nullptr;   // RNNoise on the received audio, hl2/audio/rx_denoiser.hpp
    QComboBox* _nnrModelCombo = nullptr;
    QCheckBox* _nnrPostAgcCheck = nullptr;
    QDoubleSpinBox* _nnrStrengthSpin = nullptr;
    QDoubleSpinBox* _nnrMaskFloorSpin = nullptr;
    QDoubleSpinBox* _nnrMaxGainSpin = nullptr;
    // NR2's own Pre/Post-AGC position - genuinely separate from
    // _anrPostAgcCheck/_anfPostAgcCheck above (a known-good reference implementation's own UI groups all
    // three under one shared "NRs/ANF Position" radio; this app keeps them
    // independently switchable, finer-grained than the reference, matching the
    // ANR/ANF split's own existing precedent). Default true (Post-AGC) -
    // this app's own real live value (main_window.cpp ConnectWorker,
    // 2026-08-24 that-other-project-comparison fix), NOT the reference implementation's real Pre-AGC default -
    // see OnNr2SettingsChanged's own remarks for the full story.
    QCheckBox* _nr2PostAgcCheck = nullptr;
    QCheckBox* _nrAgcAllowCheck = nullptr;    // NR2 and NNR behind the AGC take its gain changes into account

    QCheckBox* _rxEqCheck = nullptr;
    QPointer<QCheckBox> _rxEqFreeCheck;   // "Free curve": the operator's own shape in place of the ten bands
    QSpinBox* _rxEqPreampSpin = nullptr;
    std::array<QSpinBox*, 10> _rxEqGainSpins{};
    // RX2's own independent Graphic EQ, 2026-09-17 (user: "i think it
    // would be better if the rx eq settings get applied to both rx1 and
    // rx2" - added after RX Graphic EQ being RX1-exclusive, with no
    // indication of that scope in its own UI, caused a real multi-hour
    // troubleshooting session: the user had it enabled with a customized
    // -11dB preamp, didn't realize it never touched RX2, and mistook the
    // resulting RX1-vs-RX2 difference for a bug). Same widget/persistence/
    // WDSP-call shape as RX1's own, just a fully independent instance -
    // see BuildRxEqTab2 (settings_window.cpp) and OnRxEqSettingsChanged2.
    QCheckBox* _rxEqCheck2 = nullptr;
    QSpinBox* _rxEqPreampSpin2 = nullptr;
    std::array<QSpinBox*, 10> _rxEqGainSpins2{};
    QSlider* _volumeSlider = nullptr;
    hl2::gui::MeterWidget* _sMeterBar = nullptr;

    // RX2 - a real second receiver, 2026-08-13 (the project plan).
    // Hand-duplicated RX2 widget set, embedded in a SECOND ReceiverPanel
    // instance stacked directly under RX1's own (see BuildUi's own middle-
    // row remarks) - matches the VAC1/VAC2 "hand-duplicate for exactly two
    // real instances, don't build a generic abstraction" precedent this
    // file already established (see _vac2EnabledCheck's own remarks
    // above). Deliberately a TRIMMED subset of RX1's own full control
    // surface - no Split/Quick Split (TX-only concept, doesn't apply to a
    // second RECEIVER), no advanced AGC slope/hang/decay/max-gain/fixed-
    // gain spinboxes (RX2 gets AGC Mode only, pushed with the same real
    // live reference defaults RX1 uses at connect - see ConnectWorker's own
    // RX2 remarks), no Auto AGC/Auto Attenuate/AM Squelch/RX EQ (real,
    // but secondary controls - out of scope for this pass, a deliberate
    // scope trim to keep RX2's real first pass focused on the controls
    // that matter most: Mode/Band/Frequency/AGC-mode/Squelch/Notch-NR/
    // AM-SAM-basic/S-meter, plus its own independent audio output device).
    QComboBox* _rxModeCombo2 = nullptr;
    QComboBox* _bandCombo2 = nullptr;
    QLineEdit* _frequencyEdit2 = nullptr;
    hl2::gui::VfoDisplayWidget* _vfoDisplay2 = nullptr;
    QComboBox* _agcModeCombo2 = nullptr;
    QCheckBox* _squelchEnabledCheck2 = nullptr;
    QDoubleSpinBox* _squelchThresholdSpin2 = nullptr;
    QCheckBox* _amSamFadeLevelerCheck2 = nullptr;
    QComboBox* _amSamSidebandCombo2 = nullptr;
    QCheckBox* _dcBlockCheck2 = nullptr;
    QCheckBox* _notchFilterCheck2 = nullptr;
    QCheckBox* _noiseReductionCheck2 = nullptr;
    QCheckBox* _spectralNrCheck2 = nullptr;
    QCheckBox* _snbCheck2 = nullptr;

    // Auto AGC (RX2 mirror), 2026-08-28 - RX2 never had Auto AGC at all
    // before today (Auto AGC was RX1-only since its original 2026-08-07
    // port) - see _autoAgcShiftSpin's own remarks above for the full
    // reference-source-verified Shift/Attack story.
    QCheckBox* _autoAgcCheck2 = nullptr;
    QDoubleSpinBox* _autoAgcShiftSpin2 = nullptr;
    QDoubleSpinBox* _autoAgcAttackMsSpin2 = nullptr;

    // RX2 mirror of the NR/ANF/NR2 tunable surface above - same real
    // widget shapes/ranges/scaling, just targeting _rx2. Settings window's
    // own "RX2" tab (new, 2026-08-28 - RX2 previously had no Settings-
    // window presence at all beyond AGC Mode, per this class's own
    // "deliberate scope trim" remarks further below - this is that
    // trim's real, asked-for follow-up, not a reversal of it).
    QSpinBox* _nrTapsSpin2 = nullptr;
    QSpinBox* _nrDelaySpin2 = nullptr;
    QSpinBox* _nrGainSpin2 = nullptr;
    QSpinBox* _nrLeakSpin2 = nullptr;
    QSpinBox* _anfTapsSpin2 = nullptr;
    QSpinBox* _anfDelaySpin2 = nullptr;
    QSpinBox* _anfGainSpin2 = nullptr;
    QSpinBox* _anfLeakSpin2 = nullptr;
    QCheckBox* _anrPostAgcCheck2 = nullptr;
    QCheckBox* _anfPostAgcCheck2 = nullptr;
    QRadioButton* _nr2GainMethodLinearRadio2 = nullptr;
    QRadioButton* _nr2GainMethodLogRadio2 = nullptr;
    QRadioButton* _nr2GainMethodGammaRadio2 = nullptr;
    QRadioButton* _nr2GainMethodTrainedRadio2 = nullptr;
    int _nr2GainMethod2 = 2;
    QRadioButton* _nr2NpeMethodOsmsRadio2 = nullptr;
    QRadioButton* _nr2NpeMethodMmseRadio2 = nullptr;
    QRadioButton* _nr2NpeMethodNstatRadio2 = nullptr;
    int _nr2NpeMethod2 = 0;
    QCheckBox* _nr2AeFilterCheck2 = nullptr;
    QCheckBox* _nr2PostProcCheck2 = nullptr;
    QDoubleSpinBox* _nr2PostProcLevelSpin2 = nullptr;
    QDoubleSpinBox* _nr2PostProcFactorSpin2 = nullptr;
    QDoubleSpinBox* _nr2PostProcRateSpin2 = nullptr;
    QSpinBox* _nr2PostProcTaperSpin2 = nullptr;
    QDoubleSpinBox* _nr2TrainT1Spin2 = nullptr;
    QDoubleSpinBox* _nr2TrainT2Spin2 = nullptr;
    QDoubleSpinBox* _nr2AeThresholdSpin2 = nullptr;
    QDoubleSpinBox* _nr2AeReachSpin2 = nullptr;

    // RX2's own NNR - mirror of the RX1 block above, own settings keys under rx2/.
    QCheckBox* _nnrCheck2 = nullptr;
    QCheckBox* _nr3Check2 = nullptr;
    QComboBox* _nnrModelCombo2 = nullptr;
    QCheckBox* _nnrPostAgcCheck2 = nullptr;
    QDoubleSpinBox* _nnrStrengthSpin2 = nullptr;
    QDoubleSpinBox* _nnrMaskFloorSpin2 = nullptr;
    QDoubleSpinBox* _nnrMaxGainSpin2 = nullptr;
    QCheckBox* _nr2PostAgcCheck2 = nullptr;
    QCheckBox* _nrAgcAllowCheck2 = nullptr;

    QSlider* _rx2VolumeSlider = nullptr; // AF volume, 2026-08-16 - see ReceiverPanel::BuildUiRx2's own remarks
    hl2::gui::MeterWidget* _sMeterBar2 = nullptr;

    // VFO Sync toggle - lives in MainWindow's own top bar as of 2026-09-13
    // (previously ReceiverPanel::BuildUiRx1's own "Receive (RX1)" form -
    // user: "vfo sync (rx1 rx2) tab remove from rx1 screen and put it in
    // the nn-sdr (c++23) window"), not RX2's panel either way (see
    // OnVfoSyncToggled's own remarks). Enabled/disabled alongside every
    // other connect-gated control in OnConnected/Disconnect - RX2 is always
    // constructed once connected (this app builds a fixed RX1+RX2 pair, no
    // "how many receivers" picker - see this session's own plan's explicit
    // non-goals), so "2 receivers active" here just means "connected."
    QPushButton* _vfoSyncButton = nullptr;
    // Reentrancy guard - see ApplyVfoSync's own remarks.
    bool _applyingVfoSync = false;

    // Enable RX2, 2026-08-14 - originally lived on RX1's own panel next to
    // _vfoSyncButton above; moved into the top bar's own icon toolbar,
    // 2026-09-11 (user: "can we move the rx2 enable tab to the main burger
    // screen menu") - a checkable QPushButton there instead of a QCheckBox,
    // matching _pttButton/_tuneButton/_twoToneButton's own checked-state
    // styling (kFluentStyleSheet's generic QPushButton:checked rule) rather
    // than introducing a checkbox into an all-button toolbar row. See
    // OnRx2EnabledToggled's own remarks for the real mechanism. _rx2Enabled
    // (NOT _rx2EnabledCheck's own isChecked()) is what the audio callback
    // thread actually reads - same cross-thread-primitive-value discipline
    // as _pttEngaged/_tuning/_twoTone (a QPushButton is a Qt object, only
    // safe to touch from the GUI thread; this atomic is the thread-safe
    // mirror the background IO thread checks instead). Starts true -
    // matches the button's own default-checked construction.
    QPushButton* _rx2EnabledCheck = nullptr;
    std::atomic<bool> _rx2Enabled{true};

    // Thread-safe mirrors of the CFC enabled checkboxes, 2026-08-24 - real
    // bug found: ConnectWorker used to push a hardcoded `true` literal for
    // both, ignoring whatever the user's actual persisted setting was
    // (PersistCheck can restore a DIFFERENT value than the BuildUi default
    // these literals assumed). Same "atomic captured before the background
    // connect thread starts, .store()'d from the real UI-thread checkbox
    // whenever it changes" pattern as _rx2Enabled above. Start `true`
    // matching both checkboxes' own default-checked construction.
    std::atomic<bool> _cfcEnabledAtomic{true};
    std::atomic<bool> _cfcPostEqEnabledAtomic{false};

    // Same fix, same pattern, applied to every other TX DSP stage's own
    // enable checkbox that ConnectWorker pushes a literal for - the CFC
    // bug above was never CFC-specific, it was this whole "literal assumes
    // BuildUi default, ignores PersistCheck's real restored value"
    // architecture gap. Initial values match each checkbox's own
    // BuildUi default-checked/unchecked construction.
    std::atomic<bool> _levelerEnabledAtomic{true};
    std::atomic<bool> _compressorEnabledAtomic{true}; // drives BOTH SetCessbEnabled and SetCompressorEnabled - one checkbox, see OnCompressorSettingsChanged's own remarks
    std::atomic<bool> _phaseRotatorEnabledAtomic{false};
    std::atomic<bool> _ctcssEnabledAtomic{false};
    std::atomic<bool> _txEqEnabledAtomic{false};
    std::atomic<bool> _dexpEnabledAtomic{false};
    std::atomic<bool> _dexpFilterEnabledAtomic{true};
    std::atomic<bool> _dexpLookAheadEnabledAtomic{true};

    // Same fix, same pattern, applied to the RX side, 2026-08-24 - audit
    // requested after tonight's TX fix above found the identical gap on
    // the RX side of ConnectWorker: RX1/RX2's own DSP defaults block also
    // pushed hardcoded literals for several enable checkboxes/combos/
    // spinboxes, ignoring whatever PersistCheck/PersistComboData/
    // PersistDoubleSpin actually restored onto the real widget. Unlike the
    // TX case, OnConnected() already re-invokes every one of these
    // widgets' own OnXSettingsChanged handler on the UI thread right after
    // ConnectWorker finishes (has done so since 2026-08-21, see
    // OnConnected's own remarks), so the real-world exposure window here
    // is narrower - only the (brief but real, and reachable by hardware
    // PTT/live audio processing that starts before OnConnected fires) gap
    // between _rx/_rx2 construction and that later re-push - but the
    // mechanism is the identical bug class, so it gets the identical fix.
    // Initial values match each widget's own BuildUi (receiver_panel.cpp)/
    // BuildRxTab (settings_window.cpp) construction-time default.
    std::atomic<bool> _squelchEnabledAtomic{false};
    std::atomic<double> _squelchThresholdAtomic{0.16};
    std::atomic<bool> _amSamFadeLevelerEnabledAtomic{true};
    std::atomic<int> _amSamSidebandModeAtomic{0};
    std::atomic<bool> _dcBlockEnabledAtomic{true};
    std::atomic<bool> _amSquelchEnabledAtomic{false};
    std::atomic<double> _amSquelchThresholdAtomic{-20.0};
    std::atomic<double> _amSquelchMaxTailAtomic{0.1};
    std::atomic<bool> _notchFilterEnabledAtomic{false};
    std::atomic<bool> _noiseReductionEnabledAtomic{false};
    std::atomic<bool> _spectralNrEnabledAtomic{false};
    std::atomic<bool> _nnrEnabledAtomic{false}; // NNR on/off, same pre-connect-store pattern as NR2's
    std::atomic<bool> _snbEnabledAtomic{false};
    std::atomic<bool> _rxEqEnabledAtomic{false};
    std::atomic<bool> _rxEqEnabledAtomic2{false};
    std::atomic<hl2::wdsp::AgcMode> _agcModeAtomic{hl2::wdsp::AgcMode::Medium};
    std::atomic<int> _agcSlopeAtomic{0};
    std::atomic<int> _agcHangThresholdAtomic{0};
    std::atomic<double> _agcThresholdAtomic{-100.0};
    std::atomic<int> _agcDecayAtomic{250};
    std::atomic<int> _agcHangAtomic{250};
    std::atomic<double> _agcFixedAtomic{20.0};
    // RX2's own manual AGC atomics - see _agcSlopeSpin2's own header
    // remarks for why these exist now.
    std::atomic<int> _agcSlopeAtomic2{0};
    std::atomic<int> _agcHangThresholdAtomic2{0};
    std::atomic<double> _agcThresholdAtomic2{-100.0};
    std::atomic<int> _agcDecayAtomic2{250};
    std::atomic<int> _agcHangAtomic2{250};
    std::atomic<double> _agcFixedAtomic2{20.0};

    // RX2 - same pattern, parallel set for OnSquelchSettingsChanged2/
    // OnAmSamSettingsChanged2/OnNoiseReductionSettingsChanged2/
    // OnAgcSettingsChanged2. RX2 has no AM Squelch/RX EQ/advanced-AGC
    // (Slope/HangThreshold/Decay/Hang/Fixed) UI at all (see _rxModeCombo2's
    // own header remarks on the deliberate scope trim) - ConnectWorker's
    // matching pushes for those on the RX2 side are genuine fixed literals
    // with no widget to diverge from, not this bug class, so they're left
    // untouched.
    std::atomic<bool> _squelchEnabledAtomic2{false};
    std::atomic<double> _squelchThresholdAtomic2{0.16};
    std::atomic<bool> _amSamFadeLevelerEnabledAtomic2{true};
    std::atomic<int> _amSamSidebandModeAtomic2{0};
    std::atomic<bool> _dcBlockEnabledAtomic2{true};
    // AM Squelch, 2026-09-09 - RX2's own independent instance, see
    // _amSquelchEnabledCheck2's own remarks.
    std::atomic<bool> _amSquelchEnabledAtomic2{false};
    std::atomic<double> _amSquelchThresholdAtomic2{-20.0};
    std::atomic<double> _amSquelchMaxTailAtomic2{0.1};
    std::atomic<bool> _notchFilterEnabledAtomic2{false};
    std::atomic<bool> _noiseReductionEnabledAtomic2{false};
    std::atomic<bool> _spectralNrEnabledAtomic2{false};
    std::atomic<bool> _nnrEnabledAtomic2{false};
    std::atomic<bool> _snbEnabledAtomic2{false};
    std::atomic<hl2::wdsp::AgcMode> _agcModeAtomic2{hl2::wdsp::AgcMode::Medium};

    // Real receiver-count negotiation, 2026-08-23 - until now this app
    // asked the HL2 hardware for 2 receivers UNCONDITIONALLY at every
    // Connect (see ConnectWorker's own StartReceiving/SetGeneralConfig
    // remarks), regardless of whether "Enable RX2" was even checked -
    // explicitly flagged as "out of scope" when RX2 was first added
    // (2026-08-14, c9cec5c's own commit message). Real hardware
    // consequence found this session: running the HL2's FPGA DDC chain in
    // 2-receiver mode measurably degrades RX1's own achievable
    // signal level even with RX2 fully idle in software (RX1 disabled)
    // - user recalled this exact symptom + fix from a prior session
    // ("we disabled RX2 completely"). Set at Connect, matching
    // _rx2Enabled's own state at that moment - AND updated live by
    // OnRx2EnabledToggled, 2026-09-09 (see that method's own remarks):
    // the HL2 protocol does NOT actually require a reconnect to change
    // receiver count (confirmed - a known-good reference implementation does this live, no disconnect;
    // RadioSession::StopIq/StopReceiving/StartReceiving/StartIq was
    // already designed for exactly this, per those methods' own header
    // remarks, just never wired up to this toggle before). Read by
    // OnHl2OptionsSettingsChanged's own SetGeneralConfig call so every
    // later HL2 Options push (OC bits, Band Volts, etc) keeps repeating
    // the current negotiated count rather than silently reverting to 2.
    int _negotiatedReceiverCount = 2;

    // PureSignal LISTEN-ONLY feedback check (2026-11-07, Settings > PureSignal): runs four receivers and the PureSignal enable bit, records
    // receivers 3 and 4 while the operator keys the existing 2-tone test into a dummy load, reports whether they look right, then restores
    // everything. It applies NO correction and never transmits by itself. See hl2/wdsp/puresignal_capture.hpp.
    void StartPsFeedbackCheck();
    void FinishPsFeedbackCheck(bool completed, const QString& why);
    void SetReceiverCountLive(int count);   // the same stop / reconfigure / restart sequence the RX2 toggle uses
    std::atomic<bool> _psCheckActive{false};
    std::atomic<int> _psPacketsFourRx{0};     // packets that really carried four receivers during the check
    int _connectedFirmwareVersion = -1, _connectedGatewareBuild = -1, _connectedBoardId = -1;   // from discovery, for the check report

    // PureSignal ON (2026-11-07), Settings > PureSignal. While ON: four receivers, the PureSignal bit, receivers 3 (coupler) and 4 (DAC reference) tuned to
    // the transmit frequency, every receive packet fed to WDSP pscc() (receiver 4 = what drives the amplifier, receiver 3 = what comes back), automatic
    // calibration, and the feedback level steering the HL2 TX LNA gain per band (hl2/wdsp/puresignal_control.hpp). Off by default every start.
    void SetPureSignalArmed(bool on);
    void PureSignalTick();              // every 100 ms: mode lock, frequency/band follow, auto attenuation, live status
    void ApplyPsTxGain();               // pushes _psAttDb to the radio as the TX LNA gain
    void ShowPureSignalWindow();
    void PsCalibrateOnce();             // one calibration, then that correction is held (WDSP mancal)
    void PsKeepAdapting();              // calibrates again and again (WDSP automode): what switching PureSignal on does
    void PsSaveCorrectionToFile();
    void PsLoadCorrectionFromFile();    // holds a saved correction
    void ResumePsCalibration();         // (re)starts whichever of the three is chosen
    [[nodiscard]] bool PsReadyForCalibrationControl();
    void SetPsCorrectionPaused(bool paused);   // PureSignal view: stop applying the correction (feedback keeps running) / learn it again
    void FinishPsDisarm();              // completes a switch-off after the reset has had time to take effect
    bool _psDisarming = false;
    qint64 _psDisarmDeadlineMs = 0;
    [[nodiscard]] int PsBandIdForHz(uint32_t hz) const;
    bool _psArmed = false;              // UI thread
    std::atomic<bool> _psArmedAtomic{false};   // read on the receive thread
    std::atomic<bool> _psMoxSent{false};       // the last MOX state told to WDSP (receive thread)
    std::atomic<int> _psFedPackets{0};         // diagnostics for the live line: packets fed to WDSP, whether transmit was seen, receiver 3 and 4 peaks
    std::atomic<bool> _psMoxSeen{false};
    std::atomic<float> _psPeak3{0.0f}, _psPeak4{0.0f};
    hl2::wdsp::PsAutoAttenuator _psAuto;
    int _psAttDb = 0;
    bool _psSettle = false;   // the attenuation just moved: the next reading is skipped
    static constexpr double kPsTxDelaySeconds = 150e-9;   // transmit samples are delayed by this much to line up with the feedback (HL2)
    std::vector<std::pair<QString, bool>> _psKeptBands;   // which bands have a remembered correction (for the PureSignal meter looks)
    int _psKeptTick = 1000;                                // ticks since it was looked up; large = look up on the next tick
    int _psLastAttempts = -1;   // WDSP's calculation counter at the last auto-attenuation reading: only a NEW calculation is a new reading
    int _psBand = 0;
    uint32_t _psTunedHz = 0;
    QLabel* _psLiveLabel = nullptr;
    QCheckBox* _psOnCheck = nullptr;
    QPushButton* _psRowButton = nullptr;   // the same switch, on the RX1 bottom row
    hl2::wdsp::PsSpectrum _psSpectrum;                  // the feedback receiver (3) spectrum for the live view
    hl2::gui::PsSpectrumView* _psSpectrumView = nullptr;
    hl2::gui::PsAmpView* _psAmpView = nullptr;
    hl2::gui::PsFeedbackMeter* _psMeter = nullptr;
    QWidget* _psWindow = nullptr;                       // the PureSignal panel
    enum class PsCalibration { Adaptive, Once, FromFile };
    PsCalibration _psCalibration = PsCalibration::Adaptive;
    QString _psCorrectionFile;                          // the file held while FromFile
    int _psSaveNumber = 0;                              // the latest Save correction, the one being watched
    // The correction kept for each band (2026-12-08), so that switching PureSignal off, or closing the app, does not lose it.
    [[nodiscard]] QString PsKeptFile(int band) const;
    bool LoadKeptPsCorrection();   // holds this band's kept correction, if remembering is on and there is one
    void KeepPsCorrection();       // writes the applied correction for this band
    bool _psWasTransmitting = false;
    int _psCalibrationsAtStart = 0;                     // AmpView shows only calibrations finished since this one was started
    int _psAmpViewTick = 0;
    bool _psCorrectionPaused = false;
    std::atomic<int> _psPacketsTwoTone{0};    // of those, how many arrived while the 2-tone test was on
    std::atomic<int> _psMaxReceiversSeen{0};  // the widest packet seen (what the radio actually sends)
    std::mutex _psCheckMutex;                                       // guards _psCapture (written on the receive thread)
    std::unique_ptr<hl2::wdsp::FeedbackCapture> _psCapture;
    QTimer* _psCheckTimer = nullptr;
    qint64 _psCheckStartedMs = 0;

    // The real per-batch RX processing callback handed to RadioSession::
    // StartReceiving - extracted from ConnectWorker's own inline lambda,
    // 2026-09-09, so OnRx2EnabledToggled can restart receiving with a new
    // negotiated receiver count LIVE using the exact same processing
    // logic, not a duplicated copy. Body unchanged from the original
    // lambda - only the vac*/vac2* locals it captured by value became
    // the *Snapshot members below, so this can be re-invoked from a fresh
    // StartReceiving call without re-capturing anything.
    void ProcessReceivedSamples(const std::vector<std::vector<hl2::protocol::IqSample>>& perReceiver);

    // RX2's own independent audio output device, 2026-08-13 - same
    // "applies on next Connect" pattern as the main Audio tab's own
    // _audioOutputCombo (see PopulateRx2AudioDeviceCombo's own remarks).
    // No corresponding input/mic combo - RX2 is RX-only, there is no
    // second TX chain (TX audio is frozen and stays single, channel 1).
    QComboBox* _rx2AudioOutputCombo = nullptr;
    void PopulateRx2AudioDeviceCombo();

    QComboBox* _txModeCombo = nullptr;
    QComboBox* _txWidthCombo = nullptr;
    QCheckBox* _showTxFilterCheck = nullptr;
    QCheckBox* _micEnabledCheck = nullptr;
    QDoubleSpinBox* _fmMicGainSpin = nullptr;
    QDoubleSpinBox* _micGainSpin = nullptr;
    // Master -> mirror map for the top bar's own live-mirror widgets (2026-
    // 09-13, currently just Mic Gain's top-bar copy of _micGainSpin above) -
    // see this class's own eventFilter override remarks for the mechanism.
    QHash<QWidget*, QWidget*> _topBarEnabledMirrors;
    QCheckBox* _txMonitorEnabledCheck = nullptr;
    QSpinBox* _txMonitorLevelSpin = nullptr;
    QCheckBox* _levelerCheck = nullptr;
    QSpinBox* _levelerDecaySpin = nullptr;
    QDoubleSpinBox* _levelerTopSpin = nullptr;
    QSpinBox* _levelerAttackSpin = nullptr;
    QSpinBox* _levelerHangSpin = nullptr;
    // ALC + TX Bandpass Window, 2026-08-15 (Tier 5 secondary knobs) - see
    // TxChannel::SetAlcAttack/SetBandpassWindow/SetCfcPosition's own
    // header remarks.
    QSpinBox* _alcDecaySpin = nullptr;
    QDoubleSpinBox* _alcMaxGainSpin = nullptr;
    QSpinBox* _alcAttackSpin = nullptr;
    QSpinBox* _alcHangSpin = nullptr;
    // TX audio profile save/load, 2026-08-24 - see profile_store.hpp's
    // own remarks for the full design. TxProfileEntries() (main_window.cpp)
    // is the single source of truth for which widgets a profile actually
    // captures - keep it in sync with any future TX-character control
    // this section grows.
    QComboBox* _txProfileCombo = nullptr;
    QPushButton* _txProfileSaveButton = nullptr;
    QPushButton* _txProfileDeleteButton = nullptr;
    QList<hl2::gui::TxProfileEntry> TxProfileEntries();
    /// The de-esser, reverb and pop filter controls (part of TxProfileEntries).
    QList<hl2::gui::TxProfileEntry> TxFinishingProfileEntries();
    void RefreshTxProfileCombo();
    // The only way a whole profile is put into use. False (with the reason in the status bar) while transmitting or while the wizard runs.
    bool ApplyTxProfile(const QString& name);
    [[nodiscard]] bool TxProfileMatchesLive(const QString& name);
    [[nodiscard]] QString TxProfileSummaryText();
    // TX EQ's 10 bands, 2026-09-01 (user: "is there an option to save these
    // as profiles at different bandwidths") - deliberately NOT plain
    // TxProfileEntry rows (that generic per-widget setProperty() mechanism
    // is exactly what caused the TX Mic Wizard's own Apply-button hang
    // this same session, see ApplyMicWizardSuggestion's own remarks - 10
    // individual calls into OnTxEqSettingsChanged, each a real,
    // critical-section-protected WDSP filter redesign). Save is cheap
    // either way (never fires a handler) but Load isn't, so these two
    // handle the 10 bands as their own single batch, same
    // disconnect-set-reconnect-then-one-real-call pattern.
    void SaveTxEqBandsToProfile(const QString& name);
    void LoadTxEqBandsFromProfile(const QString& name);
    // Width-by-value (not combo index) + CFC's own 10+10 node arrays,
    // 2026-09-27 - see TxProfileEntries's own remarks (main_window.cpp)
    // for why these need dedicated functions rather than plain generic
    // entries, same reasoning as the EQ bands just above.
    void SaveTxWidthToProfile(const QString& name);
    void LoadTxWidthFromProfile(const QString& name);
    void SaveTxCfcToProfile(const QString& name);
    void LoadTxCfcFromProfile(const QString& name);
    QSpinBox* _txBandpassWindowSpin = nullptr;
    QCheckBox* _compressorCheck = nullptr;
    QDoubleSpinBox* _compressorGainSpin = nullptr;
    QCheckBox* _phaseRotatorCheck = nullptr;
    // Phase Rotator full control set + Automatic Optimizer, 2026-08-14 -
    // see TxChannel::SetPhaseRotatorAutoMode/ResetPhaseRotatorAuto/
    // GetPhaseRotatorAsymmetry's own header remarks (wdsp_tx_channel.hpp).
    QDoubleSpinBox* _phaseRotatorCornerSpin = nullptr;
    QSpinBox* _phaseRotatorStagesSpin = nullptr;
    QCheckBox* _phaseRotatorReverseCheck = nullptr;
    QCheckBox* _phaseRotatorAutoModeCheck = nullptr;
    QPushButton* _phaseRotatorAutoResetButton = nullptr;
    QLabel* _phaseRotatorFcLabel = nullptr;
    QCheckBox* _ctcssCheck = nullptr;
    QDoubleSpinBox* _ctcssFreqSpin = nullptr;
    QCheckBox* _fmPreEmphasisCheck = nullptr;
    QDoubleSpinBox* _fmPreEmphasisLowSpin = nullptr;
    QDoubleSpinBox* _fmPreEmphasisHighSpin = nullptr;
    QDoubleSpinBox* _fmTxAfLowSpin = nullptr;
    QDoubleSpinBox* _fmTxAfHighSpin = nullptr;
    QSpinBox* _amCarrierSpin = nullptr;
    QCheckBox* _txEqCheck = nullptr;
    QDoubleSpinBox* _txEqPreampSpin = nullptr;
    std::array<QDoubleSpinBox*, 10> _txEqGainSpins{};

    // voice-finishing chain, 2026-08-29 - see _txFinishingChain's own remarks
    // (this class's private section) and tx_finishing_chain.hpp for the full
    // feature background. Unlike every other TX widget on this page,
    // these are deliberately NOT setEnabled(false)'d pre-connect - the
    // chain they configure has no WDSP/hardware dependency at all.
    QCheckBox* _txFinishDeesserEnabledCheck = nullptr;
    QDoubleSpinBox* _txFinishDeesserFreqSpin = nullptr;
    QDoubleSpinBox* _txFinishDeesserThresholdSpin = nullptr;
    QDoubleSpinBox* _txFinishDeesserRatioSpin = nullptr;
    MeterWidget* _txFinishDeesserMeter = nullptr;
    QCheckBox* _txFinishReverbEnabledCheck = nullptr;
    QCheckBox* _txFinishExciterEnabledCheck = nullptr;
    QDoubleSpinBox* _txFinishExciterFreqSpin = nullptr;
    QDoubleSpinBox* _txFinishExciterDriveSpin = nullptr;
    QDoubleSpinBox* _txFinishExciterMixSpin = nullptr;
    QDoubleSpinBox* _txFinishReverbDampingSpin = nullptr;
    QDoubleSpinBox* _txFinishReverbDecaySpin = nullptr;
    QDoubleSpinBox* _txFinishReverbMixSpin = nullptr;
    QDoubleSpinBox* _txFinishReverbPredelaySpin = nullptr;
    // 2026-11-22: the pop filter (hl2/audio/tx_voice_stages.hpp), also set from the TX Mic Wizard's voice finishing group
    QCheckBox* _txFinishPopEnabledCheck = nullptr;
    QDoubleSpinBox* _txFinishPopThresholdSpin = nullptr;
    QDoubleSpinBox* _txFinishPopDepthSpin = nullptr;

    QCheckBox* _cfcCheck = nullptr;
    QCheckBox* _cfcPostEqCheck = nullptr;
    QDoubleSpinBox* _cfcPrecompSpin = nullptr;
    QDoubleSpinBox* _cfcPrePeqSpin = nullptr;
    QWidget* _cfcTable = nullptr; // hidden holder for the CFC spin boxes until the Configure Curve window claims them
    std::array<QDoubleSpinBox*, CfcNodeCount> _cfcFreqSpins{};
    std::array<QDoubleSpinBox*, CfcNodeCount> _cfcCompSpins{};
    std::array<QDoubleSpinBox*, CfcNodeCount> _cfcPostEqSpins{};
    std::array<QDoubleSpinBox*, CfcNodeCount> _cfcWeightSpins{};

    // TX DEXP ("vox-dexp" - downward expander/noise gate ahead of the
    // whole TXA chain), 2026-08-04 - see TxChannel::SetDexpEnabled's own
    // remarks for the real WDSP/reference ground-truth story and why VOX/
    // anti-vox specifically are NOT wired here.
    QCheckBox* _dexpCheck = nullptr;
    QDoubleSpinBox* _dexpThresholdSpin = nullptr;
    QDoubleSpinBox* _dexpRatioSpin = nullptr;
    QDoubleSpinBox* _dexpHysteresisSpin = nullptr;
    QSpinBox* _dexpAttackSpin = nullptr;
    QSpinBox* _dexpReleaseSpin = nullptr;
    QSpinBox* _dexpHoldSpin = nullptr;
    QSpinBox* _dexpTauSpin = nullptr;
    QCheckBox* _dexpFilterCheck = nullptr;
    QSpinBox* _dexpFilterLowSpin = nullptr;
    QSpinBox* _dexpFilterHighSpin = nullptr;
    QCheckBox* _dexpLookAheadCheck = nullptr;
    QSpinBox* _dexpLookAheadSpin = nullptr;
    hl2::gui::MeterWidget* _dexpPeakBar = nullptr;

    // PureSignal 3.0, 2026-08-14 - see TxChannel::SetPureSignalControl's
    // own header remarks (wdsp_tx_channel.hpp) for the real WDSP module
    // details and this feature's current (control-layer-only, no
    // feedback-RX path yet) status.
    QDoubleSpinBox* _puresignalLoopDelaySpin = nullptr;
    QDoubleSpinBox* _puresignalMoxDelaySpin = nullptr;
    QDoubleSpinBox* _puresignalHwPeakSpin = nullptr;
    QSpinBox* _puresignalFeedbackRateSpin = nullptr;

    QPushButton* _pttButton = nullptr;
    // TX Power, 2026-08-14 (user: "adjust the tx transmit power ...
    // mirroring a known-good reference implementation's own drive-level mechanism, same as TUNE's") -
    // this app previously hardcoded driveLevel=0 for every real PTT/2-Tone
    // StartTx call with no adjustable control at all (see OnPttToggled's
    // own prior remarks). Reuses the SAME real reference 0-100 `Power` UI-
    // scale and the same maths as TUNE power above (ComputeTunePower, this
    // project's own percent -> drive register mapping since 2026-09-25 -
    // the user's own explicit instruction to mirror TUNE's mechanism).
    // Default 0 matches
    // the live active "SSB 3.3k CFC" TXProfile's own real `<Power>0</Power>`
    // value (read directly from database.xml this session - "Default"/
    // "Default DX" profiles show `Power=50`, "AM" also shows 0, so this
    // isn't a universal sentinel, it's genuinely per-profile) - the
    // existing hardcoded 0 was accidentally already correct for THIS
    // profile, just not exposed as an adjustable control until now.
    QSpinBox* _txPowerSpin = nullptr;
    // TUNE mode, 2026-08-08 - real reference mechanism, see
    // TxChannel::SetTuneToneEnabled's own remarks (wdsp_tx_channel.hpp).
    // The TUNE power control is a 0-100 slider position (NOT watts
    // despite the name), turned into a drive register value and tone
    // magnitude by ComputeTunePower (this project's own maths since
    // 2026-09-25) - default 10 matches the live active "SSB
    // 3.3k CFC" profile's own real value. Mutually exclusive with
    // _pttButton (see OnTuneToggled/OnPttToggled's own cross-disabling).
    QPushButton* _tuneButton = nullptr;
    QPushButton* _swrSweepButton = nullptr;   // quick SWR sweep of RX1's band
    bool _quickSwrSweepRun = false;           // the running sweep was started by that button
    QString _antennaSweepQuickBandName;
    int _quickSwrMode = 0;                    // where the SWR chart shows: 0 strip under the spectrum, 1 HUD, 2 small window
    QWidget* _quickSwrStrip = nullptr;
    QTimer* _quickSwrWatch = nullptr;
    QString _quickSwrKey;                     // which band's last sweep is kept (see OnQuickSwrSweepClicked)
    class SwrSweepChartWidget* _quickSwrStripChart = nullptr;
    hl2::gui::QuickSwrState _quickSwrState;
    QWidget* _quickSwrWindow = nullptr;        // small chart window for the SWR button (a child of this window)
    class SwrSweepChartWidget* _quickSwrChart = nullptr;
    QSpinBox* _tunePowerSpin = nullptr;
    // TUNE drive source, 2026-08-24 - item 4/5 of that other project TODO.
    // Real reference implementations offer a 3-way choice for what drive level TUNE
    // actually uses; this app previously only had _tunePowerSpin itself
    // (the "Tune Slider" option, still the default/index 0 - existing
    // behavior unchanged unless the operator picks something else).
    // EffectiveTunePowerPercent() (main_window.cpp) is the single place
    // that reads this combo - both OnTuneToggled's key-down and its own
    // key-up fade-out call it, so the two can never disagree about what
    // percent TUNE is actually running at.
    QComboBox* _tuneDriveSourceCombo = nullptr;
    QSpinBox* _tuneFixedDriveSpin = nullptr;
    std::atomic<bool> _tuning{false};
    double _tuneKeyedMagnitude = 0.0;   // the TUNE tone level set at key-down (UI thread)
    // Antenna Analyzer sweep engine state, 2026-09-01 - see
    // StartAntennaSweep's own header remarks. _antennaSweepActive gates
    // every chained step (AntennaSweepStepFrequency/KeyAndMeasure/
    // ReadAndUnkey each check it first) - flipping it false via
    // StopAntennaSweep() is what makes Stop take effect on the very next
    // check, not a full sweep restart. Plain bool, not atomic - the whole
    // chain runs on the GUI thread only (see StartAntennaSweep's own
    // remarks for why), same as _tuning being read/written GUI-thread-only
    // everywhere except OnMeterTimerTick's own safety-trip check.
    bool _antennaSweepActive = false;
    std::vector<uint32_t> _antennaSweepFreqsHz;
    size_t _antennaSweepIndex = 0;
    int _antennaSweepDwellMs = 0;
    double _antennaSweepBestFreqMhz = 0.0;
    double _antennaSweepBestSwr = 0.0;
    int _antennaSweepSkipped = 0; // steps with no measurable forward power (not plotted)
    std::optional<double> _antennaSweepReturnHz; // RX1 before the sweep; empty once put back
    double _antennaSweepQuickCoarseMhz = 0.0;    // quick sweep still in its coarse pass when above 0
    double _antennaSweepQuickFineMhz = 0.0;
    // Split and RIT, set aside for the sweep so that it transmits on the frequency it is measuring, then put back as they were.
    std::optional<uint32_t> _antennaSweepHeldTxHz;
    bool _antennaSweepHeldRit = false;
    // Constant-power sweep (see AntennaSweepAdjustPower): the controller exists only while a sweep with a power target runs.
    std::unique_ptr<hl2::protocol::ConstantPowerController> _sweepPower;
    hl2::protocol::ConstantPowerDrive _sweepLastDrive;
    int _sweepAppliedLevel = 0;
    double _sweepLastWatts = 0.0;
    // Two-Tone IMD test signal, 2026-08-08 - real reference mechanism (WDSP
    // PostGen, mode 1 - the SAME generator TUNE above uses at mode 0),
    // wired into the UI for the first time (the underlying TxChannel
    // wrapper methods existed since 2026-07-31 but nothing ever called
    // them). Mutually exclusive with both _pttButton and _tuneButton -
    // see OnTwoToneToggled's own remarks.
    QPushButton* _twoToneButton = nullptr;
    std::atomic<bool> _twoTone{false};
    // Mic meter moved into TxMetersWindow (own MeterWidget, see
    // TxMetersWindow::MicMeter()) as part of the GUI-parity Phase 2 window
    // regroup - MainWindow no longer owns a mic meter widget directly.
    QTimer* _meterTimer = nullptr;

    // Dedicated spectrum/waterfall repaint timer, 2026-08-24 - split out
    // of _meterTimer's own 100ms (10Hz) tick, which the spectrum repaint
    // used to piggyback on. Real perf/smoothness finding (another SDR project
    // comparison, later user-confirmed against real reference too): the
    // WDSP analyzer itself already produces frames at its own frameRate,
    // but GetPixels was only ever being POLLED at the meter tick's 10Hz -
    // capping real visible smoothness below what the analyzer was
    // already computing, AND coupling spectrum responsiveness to
    // whatever else _meterTimer's own tick does (S-meters, TX safety
    // timer, Auto-Attenuate, SWR trip monitoring - a large, growing,
    // multi-purpose function). GetPixels's own "try again later" pattern
    // (see its header remarks) makes polling faster than the source
    // rate cheap and safe - most polls just return false quickly.
    // frameRate itself was later raised 15->60Hz same night (the
    // constructor's own "matches the reference implementation" comment was a stale/unverified
    // assumption - the reference implementation actually runs smooth 60fps, user-confirmed) -
    // this timer's own interval was tightened alongside it, 33ms->16ms,
    // to stay matched 1:1 with the new 60Hz source instead of
    // under-sampling it.
    QTimer* _spectrumTimer = nullptr;
    // Spectrum FPS setting, 2026-08-24 (user: 100Hz/HDR-capable monitor,
    // "can we take advantage of this... in the gui settings menu") -
    // frameRate is baked into SpectrumAnalyzer's own construction (affects
    // internal overlap/history buffer sizing, see its own header remarks),
    // not a live-settable property - same "applies on next Connect"
    // treatment as every other construction-time-only setting in this
    // file. Thread-safe mirror read by ConnectWorker (background thread),
    // same pattern as every other atomic in this class. Default 60
    // matches the same-night fix that raised the old hardcoded 15Hz.
    QSpinBox* _spectrumFpsSpin = nullptr;
    std::atomic<int> _spectrumFpsAtomic{60};
    SpectrumWidget* _spectrumWidget = nullptr;
    WaterfallWidget* _waterfallWidget = nullptr;
    OpenGLSpectrumRenderer* _openglSpectrumWidget = nullptr; // Phase 3: Integration GPU renderer (RX1)
    // QRhi rendering rewrite Phase 2 (2026-09-03) - QRhi/D3D11 twin of
    // _openglSpectrumWidget, same public API, added as _spectrumStack's own
    // 3rd index. See qrhi_spectrum_renderer.hpp's own header remarks for
    // why it doesn't need a separate abstraction/interface with the other
    // two - matches this codebase's own established "duplicate rather than
    // force a shared abstraction across genuinely different rendering
    // backends" precedent (opengl_spectrum_renderer.hpp's own remarks).
    QRhiSpectrumRenderer* _qrhiSpectrumWidget = nullptr;
    // QRhi rewrite Phase 5 (2026-09-03) - read once in the constructor,
    // before BuildUi(), from "gui/rendererBackend" (0=OpenGL default,
    // 1=Direct3D11). See gpu_renderer_backend.hpp's own remarks for why
    // this is a single whole-window, restart-required choice: when
    // Direct3D11, BuildUi() skips constructing every raw-OpenGL renderer
    // (OpenGLSpectrumRenderer x2, Waterfall3DWidget x2, Globe3DWidget)
    // entirely, and every QRhi widget is constructed with
    // QRhiWidget::Api::Direct3D11 instead of OpenGL.
    GpuRendererBackend _gpuRendererBackend = GpuRendererBackend::OpenGL;
    [[nodiscard]] bool UsingDirect3D11GpuBackend() const { return _gpuRendererBackend == GpuRendererBackend::Direct3D11; }
    QStackedWidget* _spectrumStack = nullptr; // Safe widget swapping (FIX: was using show/hide which crashed)
    hl2::gui::NotchOverlay* _notchOverlay = nullptr; // on-spectrum MNF / +MNF buttons + notch bands (RX1)
    // Slices: extra receivers on RX1's spectrum (View > Slices). The state is the user's; the audio is a SliceBank made with RX1's channel at connect.
    hl2::gui::SliceOverlay* _sliceOverlay = nullptr;
    std::unique_ptr<hl2::gui::SlicesWindow> _slicesWindow;
    std::unique_ptr<hl2::wdsp::SliceBank> _sliceBank;
    std::array<hl2::gui::SliceState, hl2::gui::kSliceCount> _sliceStates;
    int _selectedSlice = 0;
    int _sliceViewTick = 0;
    void ShowSlicesWindow();
    std::unique_ptr<hl2::gui::PskMapWindow> _pskMapWindow;   // View > PSK Reporter Map (PSK Reporter's own web map), made on first use
    std::unique_ptr<hl2::gui::SystemMonitorWindow> _systemMonitor;   // View > CPU and Network Monitor
    std::unique_ptr<hl2::gui::CrossNeedleMeter> _crossNeedle;       // View > Cross-needle Power and SWR
    void ShowPskMapWindow();
    std::unique_ptr<hl2::gui::QslViewerWindow> _qslViewerWindow;   // View > QSL Cards: a slide show of the QSL card pictures in a folder
    void ShowQslViewerWindow();
    // JT9 / JT65 receive (View > Digital Decodes shows the results): one controller per mode, fed RX1's audio like the WSPR one.
    std::unique_ptr<hl2::gui::JtRxController> _jt9RxController;
    std::unique_ptr<hl2::gui::JtRxController> _jt65RxController;
    std::atomic<bool> _jt9Enabled{false};
    std::atomic<bool> _jt65Enabled{false};
    QCheckBox* _ft4UseRx2Check = nullptr;
    QCheckBox* _jtUseRx2Check = nullptr;   // JT9 and JT65 together
    QCheckBox* _jt9EnabledCheck = nullptr;
    QCheckBox* _jt65EnabledCheck = nullptr;
    QCheckBox* _jtPskReporterUploadCheck = nullptr;   // JT9 / JT65 spots to PSK Reporter (uses the My Call / My Grid of the FT8 tab)
    void OnJtEnabledToggled(int mode, bool enabled);
    void OnJt65SubmodeChanged(int multiplier);
    std::atomic<int> _jt65ToneMultiplier{1};
    void OnJtDecoded(std::vector<hl2::gui::JtRxDecode> decodes);
    void LoadSlices();
    void SaveSlices() const;
    void ApplySlicesToBank();
    void UpdateSliceViews();
    void AddSlice(double atHz);
    void EditSlice(int index, const hl2::gui::SliceState& state);
    void SwapSliceWithMain(int index);
    void ToggleSliceMute(int index);
    [[nodiscard]] double SliceMaxOffsetHz() const;
    [[nodiscard]] hl2::wdsp::SliceSettings SliceSettingsFor(const hl2::gui::SliceState& state) const;
    hl2::gui::SpectrumInsightOverlay* _insightOverlay = nullptr;   // peak markers (RX1), Settings > Display
    hl2::gui::SpectrumInsightOverlay* _insightOverlay2 = nullptr;  // same, RX2
    // AGC knee and hang lines on each spectrum (agc_lines_overlay.hpp), Settings > Display. Off by default.
    hl2::gui::AgcLinesOverlay* _agcLines[2] = {nullptr, nullptr};
    QElapsedTimer _agcLinesRead[2];        // WDSP is asked for the levels ten times a second, not on every frame
    hl2::gui::AgcLinesState _agcLinesState[2];
    double _agcDragStartDb[2] = {0.0, 0.0};   // the AGC Threshold when its line was picked up
    void SetUpAgcLines(int index, QWidget* stack);
    void FeedAgcLines(int index, float minDb, float maxDb);
    hl2::gui::LogoWindow* _logoWindow = nullptr; // user logo overlay window (Settings > Display > Windows and Startup > Logo), created in SettingsWindow
    std::unique_ptr<hl2::cat::ICatHost> _catHost;       // adapter the CAT parsers use (see CatHostAdapter, main_window.cpp)
    // CAT PTT (stage 2): the gate + the app-side bookkeeping. The gate (hl2::cat::CatTxGate) decides; MainWindow keys the
    // radio through the SAME _pttButton the operator uses, so the 3-minute TX timer / SWR trip / interlocks all still apply.
    hl2::cat::CatTxGate _catTxGate;
    bool _catTxKeyed = false;        // GUI thread: a CAT client started the current transmission
    qint64 _catTxKeyedAtMs = 0;
    QCheckBox* _catAllowPttCheck = nullptr; // "Allow CAT PTT" - OFF at every launch, never persisted
    QSpinBox* _catMaxTxSpin = nullptr;      // dead-man time limit, seconds
    QLabel* _catTxStatusLabel = nullptr;
    std::array<hl2::gui::CatSerialPort*, 3> _catPorts{}; // owned by this window via QObject parenting
    hl2::gui::WsjtxLink* _wsjtxLink = nullptr; // child of this window; made the first time it is switched on
    std::unique_ptr<hl2::gui::CatTcpServer> _catTcpServer; // CAT port index 3 - a 4th, network CAT connection, loopback-only
    // 3D Waterfall (experimental, fun/opt-in), 2026-08-24 - see
    // Waterfall3DWidget's own header remarks for the full design.
    // _waterfallStack swaps between the real, always-fed _waterfallWidget
    // (index 0, default) and _waterfall3DWidget (index 1) - same
    // QStackedWidget-swap pattern _spectrumStack already uses for its own
    // QPainter/OpenGL toggle, same "never show/hide, always swap" crash
    // avoidance.
    QStackedWidget* _waterfallStack = nullptr;
    Waterfall3DWidget* _waterfall3DWidget = nullptr;
    // QRhi rewrite Phase 3 (2026-09-03) - QRhi/OpenGL twin of
    // _waterfall3DWidget, added as _waterfallStack's own 3rd index. See
    // qrhi_waterfall_3d_widget.hpp's own header remarks for why this uses
    // QRhiWidget::Api::OpenGL, not Direct3D11.
    QRhiWaterfall3DWidget* _qrhiWaterfall3DWidget = nullptr;
    bool _useQRhiWaterfall3D = false; // mutually exclusive with _waterfall3DEnabledCheck's own OpenGL-3D choice, see the settings-window checkbox wiring
    QCheckBox* _waterfall3DEnabledCheck = nullptr;
    QCheckBox* _qrhiWaterfall3DEnabledCheck = nullptr;   // its Direct3D 11 / QRhi twin
    // Map/Globe waterfall overlay, 2026-08-29 (user: "have the live maps as
    // well as the 3d globe fit inside the waterfall space as an overlay
    // with opacity settings and a enable disable button on the main
    // display... should also display the spots on the maps as they do
    // now"). Own, dedicated CoverageMapWidget/Globe3DWidget instances (NOT
    // the same ones LogbookWindow's MapsWindow uses - see BuildUi's own
    // remarks for why a second pair, sharing the same underlying
    // QsoRepository/DxClusterPanel, is correct here). Both widgets sit
    // inside _waterfallOverlayContainer, itself layered on top of
    // _waterfallStack via a QStackedLayout in StackAll mode (see BuildUi) -
    // that mode keeps BOTH the waterfall AND the overlay actually
    // rendering/visible at once (unlike QStackedWidget's normal
    // show-one-hide-others behavior _waterfallStack itself uses), which is
    // what makes a translucent overlay possible at all.
    QWidget* _waterfallOverlayContainer = nullptr;
    QStackedWidget* _waterfallOverlayModeStack = nullptr; // 0=Coverage, 1=Globe, 2=Globe(QRhi/OpenGL) - which one is actually shown
    CoverageMapWidget* _waterfallOverlayCoverage = nullptr;
    Globe3DWidget* _waterfallOverlayGlobe = nullptr;
    // QRhi rewrite Phase 4 (2026-09-03) - QRhi/OpenGL twin of
    // _waterfallOverlayGlobe, added as _waterfallOverlayModeStack's own 3rd
    // index. See qrhi_globe_3d_widget.hpp's own header remarks for why this
    // uses QRhiWidget::Api::OpenGL, not Direct3D11, and for the specific
    // "does StackAll+QGraphicsOpacityEffect compositing still work with a
    // QRhiWidget in the mix" question this instance exists to answer.
    QRhiGlobe3DWidget* _waterfallOverlayGlobeQRhi = nullptr;
    /// Weather radar mode, 2026-09-10 - see weather_map_widget.hpp's own
    /// class remarks for the full story. Unlike the globe pair above,
    /// this one's built eagerly alongside Coverage (mode data=3), not
    /// lazily on first selection - it's a plain QWidget (no GPU
    /// context/backend-selection concerns the globe modes have).
    WeatherMapWidget* _waterfallOverlayWeather = nullptr;
    class LiveMapWidget* _waterfallOverlayLiveMap = nullptr;   // the "Live Map" overlay choice, its own window (see SyncOverlayLiveMap)
    QGraphicsOpacityEffect* _waterfallOverlayOpacityEffect = nullptr; // on _waterfallOverlayContainer - shared by whichever of the two is current
    QCheckBox* _waterfallOverlayEnabledCheck = nullptr;
    QComboBox* _waterfallOverlayModeCombo = nullptr;
    QSlider* _waterfallOverlayOpacitySlider = nullptr;

    /// RX2 twin of the whole _waterfallOverlay* block just above, 2026-09-
    /// 10 (user: "apply the same maps that are used in the rx1 waterfall
    /// space on the rx2") - exact mirror, own CoverageMapWidget/
    /// Globe3DWidget/QRhiGlobe3DWidget instances layered on _waterfallStack2
    /// the same StackAll way, sharing the SAME underlying LogbookWindow
    /// QsoRepository/DxClusterPanel RX1's overlay already does (still two
    /// independent widget pairs - a QWidget can't have two parents - just
    /// pointed at the same data). See BuildUi's own remarks for the RX2
    /// construction block and SyncRx2WaterfallOverlayBand for how this
    /// follows RX2's own tuned band independently of RX1's.
    QWidget* _waterfallOverlayContainer2 = nullptr;
    QStackedWidget* _waterfallOverlayModeStack2 = nullptr;
    CoverageMapWidget* _waterfallOverlayCoverage2 = nullptr;
    Globe3DWidget* _waterfallOverlayGlobe2 = nullptr;
    QRhiGlobe3DWidget* _waterfallOverlayGlobeQRhi2 = nullptr;
    WeatherMapWidget* _waterfallOverlayWeather2 = nullptr;
    class LiveMapWidget* _waterfallOverlayLiveMap2 = nullptr;
    QGraphicsOpacityEffect* _waterfallOverlayOpacityEffect2 = nullptr;
    QCheckBox* _waterfallOverlayEnabledCheck2 = nullptr;
    QComboBox* _waterfallOverlayModeCombo2 = nullptr;
    QSlider* _waterfallOverlayOpacitySlider2 = nullptr;
    QSlider* _waterfall3DOpacitySlider = nullptr; // 0-100, see Waterfall3DWidget::SetOpacity's own remarks
    // 3D waterfall rework, 2026-08-31 (user's own multi-select answer to
    // "what would better 3D waterfall options mean" - a different render
    // style + dedicated gradient options + history depth/quality controls).
    // RX1's own set - since 2026-09-24
    // RX2 has its own independent copy (the "...2" members further down),
    // these no longer touch _waterfall3DWidget2. See
    // OnWaterfall3DGradientChanged's own remarks and the explicit
    // post-construction sync in BuildUi (right where the starfield/opacity
    // sync already lives) for why that sync exists.
    QComboBox* _waterfall3DGradientCombo = nullptr;   // itemData = library gradient Id (QString) when set, invalid/empty when a built-in preset row - same discriminator as _metersGradientCombo/_spectrumGradientCombo
    QComboBox* _waterfall3DQualityCombo = nullptr;    // itemData = Waterfall3DQuality as int (Waterfall3DQualityFromInt)
    QComboBox* _waterfall3DCameraCombo = nullptr;     // itemData = Waterfall3DCamera as int (Waterfall3DCameraFromInt)
    QComboBox* _waterfall3DMeshStyleCombo = nullptr;  // itemData = Waterfall3DMeshStyle as int (Waterfall3DMeshStyleFromInt)
    QSpinBox* _waterfall3DHistoryDepthSpin = nullptr; // rows, see Waterfall3DWidget::SetHistoryDepthRows's own remarks
    QSlider* _waterfall3DGainSlider = nullptr;        // 10-200 (%), see Waterfall3DWidget::SetHeightScale's own remarks
    QCheckBox* _waterfall3DSmoothingCheck = nullptr;  // see Waterfall3DWidget::SetSmoothingEnabled's own remarks
    QSlider* _waterfall3DFloorLiftSlider = nullptr; // 0-100, holographic floor lift
    QSlider* _waterfall3DHazeSlider = nullptr;      // 0-100, holographic haze
    QCheckBox* _waterfall3DWallsCheck = nullptr;    // holographic side walls with their dB figures, on or off
    // Per-receiver DX Cluster spot table, 2026-09-28 (user: "have a tab
    // just to show the spots... depending on the band in use", then moved
    // into its own floating window per "i dont like where the new spots
    // panel is... make that another floating window like the amplifier
    // panels etc") - see RxSpotsPanel/RxSpotsWindow's own header remarks.
    // NOT constructed in BuildUi - RxSpotsWindow::BuildUi constructs it
    // (lazily, first time the DX Spots window is shown) and assigns
    // directly here (friend access, same as every other floating window's
    // own MainWindow-member widgets). Wired to _logbookWindow's
    // DxClusterPanel lazily, same 3 call sites _waterfallOverlayCoverage
    // already uses (see ShowLogbookWindow/BuildUi's own remarks at each) -
    // plus RxSpotsWindow's own constructor, for the case where DX Spots is
    // opened AFTER Logbook/DX Cluster already exist.
    RxSpotsPanel* _rxSpotsPanel = nullptr;
    // Draggable spectrum/waterfall height control, 2026-08-15 (user: "pull
    // up or down the height of the waterfall display") - see BuildUi's own
    // remarks at construction.
    QSplitter* _spectrumWaterfallSplitter = nullptr;
    // Promoted from a local BuildUi variable to a member, 2026-08-31 (RX1
    // floating-window work) - Rx1Window needs a stable pointer to this
    // group's already-fully-built widget subtree (receiver panel controls
    // build it, this class just relocates where the resulting top-level
    // QGroupBox* gets added to a layout). Exact mirror of _spectrumGroup2's
    // own existing member below, which never had this problem.
    QGroupBox* _spectrumGroup = nullptr;
    QSlider* _spectrumZoomSlider = nullptr;
    bool _useOpenGLRenderer = false; // Toggle between QPainter and OpenGL
    bool _useQRhiRenderer = false; // Toggle between QPainter and QRhi - mutually exclusive with _useOpenGLRenderer, see the settings-window checkbox wiring
    QSlider* _spectrumPanSlider = nullptr;
    QCheckBox* _waterfallAgcCheck = nullptr;
    // Waterfall Update Rate UI control removed 2026-09-17 (user request) -
    // OnMeterTimerTick's own spectrum-repaint now always pushes every
    // frame (see its own remarks) - this counter is what that fixed N=1
    // cadence still runs through.
    int _waterfallFrameCounter = 0;
    /// "Show waterfall" per receiver (Settings > Display > Rendering and Performance), 2026-10-16: off = the waterfall is neither fed nor
    /// drawn (its splitter pane is hidden and the spectrum takes the space). Saves processor and graphics time on slower computers.
    bool _waterfallShown = true;
    bool _waterfallShown2 = true;
    // Active Peak Hold, 2026-08-21 - real reference Waterfall field, see
    // SpectrumWidget::SetPeakHoldEnabled's own remarks for the full
    // real-field/algorithm-provenance story. Wired to BOTH renderers
    // (_spectrumWidget/_openglSpectrumWidget), same "one checkbox drives
    // whichever renderer is active" pattern as _waterfallAgcCheck's own.
    QCheckBox* _peakHoldCheck = nullptr;
    // Show Noise Floor, 2026-08-21 - real reference Panadapter field, see
    // SpectrumWidget::SetNoiseFloorEnabled's own remarks.
    //
    // Real bug fix, 2026-08-21 (user: "the noise floor level line ... is
    // the same height as the peak indicators") - the FIRST version of this
    // fed off Auto AGC's own rolling percentile of RxaMeterType::SAv (the
    // receiver's whole-passband S-meter reading, real range -133..-13dBm
    // per ReceiverPanel's own SetRange). That's a fundamentally DIFFERENT
    // physical quantity from a single panadapter pixel: SAv integrates
    // power across the entire RX filter bandwidth (~2.7kHz for SSB), while
    // one FFT bin/pixel here is ~1.46Hz wide (131072-point FFT) - roughly
    // a ~10*log10(2700/1.46) =~ 32dB systematic gap between "S-meter loud"
    // and "one quiet spectral bin loud", which is exactly why the line
    // rendered up near the visible signal peaks instead of down at the
    // true per-bin noise floor. Fixed by computing the percentile directly
    // from the SAME pixel array already feeding the panadapter trace (see
    // OnMeterTimerTick's own spectrum-repaint remarks) - guaranteed the
    // same reference/scale as everything else drawn on that display,
    // by construction. No longer touches Auto AGC's own SAv history at
    // all (RX2 no longer needs its own separate standalone copy either -
    // both RX1/RX2 now use the identical direct-from-pixels method).
    QCheckBox* _noiseFloorCheck = nullptr;
    // Manual override, 2026-08-21 (user: "can the noise floor level also
    // be manually adjusted by dragging it up and down on the spectrum") -
    // while true, OnMeterTimerTick's own auto-percentile computation skips
    // pushing a new value (so it doesn't fight a value the user just
    // dragged). Set by SpectrumWidget/OpenGLSpectrumRenderer's own
    // NoiseFloorDragged signal; cleared back to auto whenever the
    // checkbox is toggled off then on again (the simplest "reset to auto"
    // affordance - no separate button/menu item for it).
    bool _noiseFloorManualOverride = false;

    // Noise Floor Sensitivity/Shift, 2026-08-23 - the "Show Noise Floor"
    // display line is computed as a straight percentile of the sorted
    // pixels (see _noiseFloorCheck's own 2026-08-21 remarks), which is a
    // different method from the Auto AGC tracker (hl2::wdsp::UpdateNoiseFloor
    // uses a required-quiet-fraction on a 1-19 scale), so this control
    // exposes this app's OWN tunable (the percentile itself, as a %) rather
    // than an invented mapping between the two. Default 15% matches the
    // previously-hardcoded kAutoAgcNoiseFloorPercentile exactly, so
    // existing installs see zero behavior change until touched. Shift was
    // a plain additive dB offset (clamp -12..+12, default 0.0). Deliberately NOT wired
    // to _autoAgcHistory/kAutoAgcNoiseFloorPercentile/RollingNoiseFloorTick
    // at all - those remain Auto AGC's own real audio-affecting threshold
    // computation, completely unrelated to this purely-cosmetic display
    // line despite historically sharing the same constant by coincidence.
    QDoubleSpinBox* _noiseFloorSensitivitySpin = nullptr; // percent, 1-40, default 15
    struct SavedNoiseFloorSensitivity { double percent = 15.0; std::chrono::steady_clock::time_point read{}; };
    std::array<SavedNoiseFloorSensitivity, 2> _savedNoiseFloorSensitivity;
    [[nodiscard]] double NoiseFloorSensitivityPercent(int receiver);   // 0 = RX1, 1 = RX2
    // NF Shift control removed 2026-09-17 (user request) - was a plain
    // additive dB offset on top of the line above; always ran at its own
    // default of 0.0 in practice.

    // RX2 spectrum, 2026-08-14 - the on-screen panadapter RX2 deliberately
    // didn't get in the 2026-08-13 pass (see _rx2/_spectrumAnalyzer's own
    // remarks below: "the underlying SpectrumAnalyzer/SpectrumWidget
    // classes are already proven reusable ... if that's wanted later").
    // Exact mirror of RX1's own five members just above, same reasoning.
    SpectrumWidget* _spectrumWidget2 = nullptr;
    WaterfallWidget* _waterfallWidget2 = nullptr;
    // 3D Waterfall - RX2 mirror, same single shared _waterfall3DEnabledCheck
    // (RX1's own header remarks above) drives both stacks together.
    QStackedWidget* _waterfallStack2 = nullptr;
    Waterfall3DWidget* _waterfall3DWidget2 = nullptr;
    // QRhi rewrite Phase 3 (2026-09-03) - RX2 mirror of _qrhiWaterfall3DWidget.
    QRhiWaterfall3DWidget* _qrhiWaterfall3DWidget2 = nullptr;
    // RX2's own 3D Terrain options, 2026-09-24 - one full set per receiver (user: "give rx2 the same options as
    // rx1"), so RX2 can run 3D while RX1 stays flat (or the other way round) with different looks. Mirrors of
    // the RX1 members above; same itemData conventions. _useQRhiWaterfall3D2 mirrors _useQRhiWaterfall3D.
    QCheckBox* _waterfall3DEnabledCheck2 = nullptr;
    QCheckBox* _qrhiWaterfall3DEnabledCheck2 = nullptr;
    bool _useQRhiWaterfall3D2 = false;
    QSlider* _waterfall3DOpacitySlider2 = nullptr;
    QComboBox* _waterfall3DGradientCombo2 = nullptr;
    QComboBox* _waterfall3DQualityCombo2 = nullptr;
    QComboBox* _waterfall3DMeshStyleCombo2 = nullptr;
    QComboBox* _waterfall3DCameraCombo2 = nullptr;
    QSpinBox* _waterfall3DHistoryDepthSpin2 = nullptr;
    QSlider* _waterfall3DGainSlider2 = nullptr;
    QCheckBox* _waterfall3DSmoothingCheck2 = nullptr;
    QSlider* _waterfall3DFloorLiftSlider2 = nullptr; // 0-100, holographic floor lift
    QSlider* _waterfall3DHazeSlider2 = nullptr;      // 0-100, holographic haze
    QCheckBox* _waterfall3DWallsCheck2 = nullptr;    // RX2: holographic side walls with their dB figures, on or off
    RxSpotsPanel* _rxSpotsPanel2 = nullptr; // RX2 twin of _rxSpotsPanel - see its own remarks
    QSlider* _spectrumZoomSlider2 = nullptr;
    QSlider* _spectrumPanSlider2 = nullptr;
    QCheckBox* _waterfallAgcCheck2 = nullptr;
    int _waterfallFrameCounter2 = 0; // Waterfall Update Rate UI control removed 2026-09-17 - see RX1's own remarks
    QCheckBox* _peakHoldCheck2 = nullptr; // same real reference field as RX1's own _peakHoldCheck
    // Show Noise Floor RX2 - see RX1's own _noiseFloorCheck remarks
    // (including the 2026-08-21 fix - both RX1/RX2 now compute directly
    // from their own pixel array, no Auto AGC/SAv involved for either).
    QCheckBox* _noiseFloorCheck2 = nullptr;
    bool _noiseFloorManualOverride2 = false; // see RX1's own remarks
    // Noise Floor Sensitivity RX2 - see RX1's own _noiseFloorSensitivitySpin remarks.
    QDoubleSpinBox* _noiseFloorSensitivitySpin2 = nullptr;

    // Phase 4: RX2 OpenGL GPU renderer, 2026-08-15 (user: finish remaining
    // phases before credit runs out). Exact mirror of RX1's _openglSpectrumWidget.
    OpenGLSpectrumRenderer* _openglSpectrumWidget2 = nullptr;
    // QRhi rewrite Phase 2 (2026-09-03) - RX2 mirror of _qrhiSpectrumWidget.
    QRhiSpectrumRenderer* _qrhiSpectrumWidget2 = nullptr;
    QStackedWidget* _spectrumStack2 = nullptr; // Safe widget swapping for RX2 (FIX: was using show/hide which crashed)
    hl2::gui::NotchOverlay* _notchOverlay2 = nullptr; // same, RX2
    QSplitter* _spectrumWaterfallSplitter2 = nullptr; // RX2 mirror of _spectrumWaterfallSplitter
    bool _useOpenGLRenderer2 = false; // Independent toggle for RX2
    bool _useQRhiRenderer2 = false; // Independent toggle for RX2 - mutually exclusive with _useOpenGLRenderer2
    // Enable RX2, 2026-08-14 - the whole group's own container, hidden by
    // OnRx2EnabledToggled so RX1's own spectrumGroup (same rightColumn
    // QVBoxLayout) naturally reclaims the freed space - a hidden widget
    // takes no layout space in Qt, no separate stretch-factor bookkeeping
    // needed (see OnRx2EnabledToggled's own remarks).
    QGroupBox* _spectrumGroup2 = nullptr;

    // DX Cluster spot spectrum overlay, 2026-08-27 - see
    // OnDxClusterSpotsUpdated's own public-section remarks for the full
    // feature story. _lastDxClusterSpots is the raw feed (kept even while
    // the checkbox is off, so toggling on shows the CURRENT spot list
    // immediately rather than waiting for the next spot/prune tick);
    // RefreshDxSpotOverlay does the DXCC-lookup+flag-emoji work and
    // pushes to every spectrum widget, but only actually builds real
    // labels (an empty list clears the overlay) when the checkbox is on.
    void RefreshDxSpotOverlay();
    hl2::gui::NewSpots _newDxSpots;   // which DX spots are new enough to pulse
    /// Shortwave station labels from the EiBi schedule (View > Shortwave Stations): switches them on or off and loads or downloads the schedule.
    void SetShortwaveSpotsEnabled(bool enabled);
    /// Called from the meter timer: refreshes the shortwave labels when the minute changes or the tuning has moved well away.
    void UpdateShortwaveSpotsIfNeeded();
    std::unique_ptr<ShortwaveSchedule> _shortwave;
    std::unique_ptr<ShortwaveWindow> _shortwaveWindow; // after _shortwave: it holds a pointer to it
    // CW skimmer (View > CW Skimmer): the controller is created and dropped on the GUI thread, but the receive thread feeds it, so it is
    // handed over under a mutex as a shared_ptr (the receive thread keeps its own copy for the length of one batch).
    std::unique_ptr<hl2::gui::CwSkimmerWindow> _cwSkimmerWindow;
    std::shared_ptr<hl2::gui::CwSkimmerController> _cwSkimmer;
    std::mutex _cwSkimmerMutex;
    std::atomic<bool> _cwSkimEnabled{false};
    std::unique_ptr<ReminderService> _reminders;          // after _shortwave: it reads the schedule through a lookup
    std::unique_ptr<RemindersWindow> _remindersWindow;
    bool _alertIsReminder = false;   // the alert line is a reminder (a click tunes only when it names a frequency)
    std::atomic<std::int64_t> _qsoRecorderTxAtMs{0};   // when the recorder last took transmit audio: receive audio is left out while it is recent
    std::atomic<bool> _qsoRecorderUseRx2{false};   // the receive-audio recorder takes RX2's audio instead of RX1's (a scheduled recording of RX2)
    int _spotAlertReceiver = 1;                    // the receiver a shortwave reminder's click tunes
    bool _scheduledRecordingActive = false;   // the receive-audio recording running now was started by a scheduled slot
    bool _showShortwaveSpots = false;
    qint64 _swlRefreshMs = 0;
    double _swlRefreshCentreKhz = 0.0;
    double _swlRefreshCentre2Khz = 0.0;
    bool _showDxSpotsOnSpectrum = false;
    std::vector<hl2::dxcluster::Spot> _lastDxClusterSpots;
    int _neededSpotCursor = 0;   // which needed spot TuneToNextNeededSpot offers next
    // Spot alerts (File > Alerts): a status-bar message (and a beep) when a DX cluster spot appears for a country not yet worked on the band the
    // radio is on, and when a band suddenly gets busy. Both off until switched on.
    void CheckSpotAlerts(const std::vector<hl2::dxcluster::Spot>& spots);
    void RaiseAlert(const QString& text, const hl2::dxcluster::Spot* spot = nullptr);
    std::unordered_map<std::string, qint64> _alertedCalls;      // call+band -> when it was last announced
    std::unordered_map<std::string, qint64> _bandOpenAlertedAt;  // band -> when "busy" was last announced
    qint64 _lastAlertMs = 0;
    QString _spotAlertText;      // the latest needed-spot / busy-band alert, shown under the DX spots HUD list
    qint64 _spotAlertMs = 0;
    qint64 _hudDxReadMs = 0;   // when a DX spots HUD last read its list
    double _spotAlertFreqKhz = 0.0;   // the spot a needed-spot alert was about (0 = none, e.g. a busy-band alert), so a click on the alert line tunes to it
    QString _spotAlertMode, _spotAlertCall;
    bool _alertNeededOn = false;   // File > Alerts choices, kept here so a spot arriving does not read the registry
    bool _alertBusyOn = false;
    bool _alertSound = true;
    QCheckBox* _showDxSpotsCheck = nullptr;

    // VFO Favorites - see TuneVfoFavorite's own remarks. Loaded from
    // QSettings at construction, saved back immediately whenever a slot
    // changes (no separate "save file" action - matches this app's own
    // "live-apply" convention for everything else). _vfoFavoritesTable's
    // rows are index-parallel with _vfoFavorites (row i <-> slot i).
    std::array<VfoFavoriteSlot, VfoFavorites::SlotCount> _vfoFavorites;
    QTableWidget* _vfoFavoritesTable = nullptr;
    // Which favourite slot each table row currently shows (identity until the operator sorts by a column heading). Hotkeys and the stored
    // order always follow the slot; sorting only changes what is shown where.
    std::array<int, VfoFavorites::SlotCount> _vfoFavoritesRowSlot{};
    std::vector<QShortcut*> _vfoFavoriteShortcuts;
    QTimer* _vfoScanTimer = nullptr;
    int _vfoScanRow = -1;        // table row currently tuned by the scan
    int _vfoScanSettleTicks = 0; // ticks left before judging the channel after a retune
    double _vfoScanThresholdDbm = -85.0;   // read from the settings when a scan starts and when the window's boxes change (not every tick)
    double _vfoScanHoldSeconds = 4.0;
    int _vfoScanHoldTicks = 0;   // ticks left to stay on a channel after its signal drops
    bool _vfoScanHolding = false;
    bool _vfoScanMoveOn = true;   // leave after "Wait" seconds even if the signal is still there (broadcast stations never stop)
    bool _vfoScanSkip = false;    // the Next button
    QPushButton* _vfoScanButton = nullptr;
    // Range scan (2026-12-22): the same scan stepping through frequencies instead of favourites, mainly for VHF/UHF.
    void StartRangeScan(double fromMhz, double toMhz, double stepKhz);
    bool AddVfoFavoriteRange(double fromMhz, double toMhz, double stepKhz);   // false when the values are wrong or every row is in use
    QPushButton* _rangeScanButton = nullptr;
    bool _rangeScan = false;
    hl2::gui::DabWindow* _dabWindow = nullptr;
    hl2::gui::AircraftWindow* _aircraftWindow = nullptr;
    hl2::gui::AircraftWindow* _shipWindow = nullptr;
    hl2::gui::AircraftWindow* _acarsWindow = nullptr;
    hl2::gui::AircraftWindow* _sensorWindow = nullptr;
    hl2::gui::AircraftWindow* _aprsWindow = nullptr;
    hl2::gui::AircraftWindow* _vdl2Window = nullptr;
    hl2::gui::AircraftWindow* _balloonWindow = nullptr;
    double _rangeFromHz = 0.0, _rangeToHz = 0.0, _rangeStepHz = 0.0, _rangeAtHz = 0.0;

    // Antenna Switch (ESP32) - independent of the radio's own
    // connection, constructed unconditionally at MainWindow startup
    // (unlike _rx/_tx/_session, which only exist after ConnectWorker
    // succeeds) - see AntennaSwitchController's own remarks.
    std::unique_ptr<hl2::hardware::AntennaSwitchController> _antennaSwitch;
    /// The four optional accessories, in the order Settings lists them and start-up connects them.
    std::vector<hl2::gui::AccessoryAddon> _accessories;
    void BuildAccessoryAddons();
    QLineEdit* _antennaSwitchIpEdit = nullptr;
    QPushButton* _antennaSwitchConnectButton = nullptr;
    QLabel* _antennaSwitchStatusLabel = nullptr;
    QCheckBox* _antennaSwitchAutoCheck = nullptr;
    QWidget* _antennaPortButtonsContainer = nullptr;
    QVBoxLayout* _antennaPortButtonsLayout = nullptr;
    std::vector<QPushButton*> _antennaPortButtons; // rebuilt to match Current().States.size()
    QLabel* _antennaSwitchWifiLabel = nullptr;

    // Amplifier (Juma PA100D) - same "independent of the radio"
    // reasoning as the antenna switch above.
    std::unique_ptr<hl2::hardware::JumaController> _amplifier;
    QComboBox* _amplifierPortCombo = nullptr;
    QComboBox* _amplifierBaudCombo = nullptr;
    QPushButton* _amplifierConnectButton = nullptr;
    QLabel* _amplifierStatusLabel = nullptr;
    QPushButton* _amplifierOperateButton = nullptr;
    std::array<QPushButton*, 9> _amplifierBandButtons{}; // 160m..10m - matches AmplifierPanel's own real scope (no 11m button, though the protocol supports band 10)
    // Live-frequency status line, 2026-09-12 (user: "and i think the
    // amplifier can do the same" - same request as Antenna Switch's own
    // RefreshAntennaPortLabels). A separate label rather than embedding
    // into the active band button's own text - these 9 buttons sit in a
    // single row (unlike Antenna Switch's own vertically-stacked, already-
    // multi-line ones), so only one of nine turning multi-line would throw
    // the whole row's height out of alignment.
    QLabel* _amplifierFrequencyLabel = nullptr;
    std::array<QPushButton*, 4> _amplifierGainButtons{};
    QPushButton* _amplifierClearAlarmsButton = nullptr;
    // "Follow the radio's band" (Amplifier window): the program sets the amplifier's band from the transmit frequency.
    QCheckBox* _amplifierFollowCheck = nullptr;
    QLabel* _amplifierFollowWarning = nullptr;
    hl2::hardware::AmplifierBandFollower _amplifierFollower;
    void FollowAmplifierBand();
    void ShowAmplifierFollowWarning(const QString& text);
    void CheckAmplifierStillAnswering();
    void SetAmplifierFollow(bool on);
    QString _amplifierFollowText;          // the warning now in force, empty = none
    qint64 _amplifierLastStatusMs = 0;     // when the amplifier was last heard from
    // MeterWidget, 2026-08-29 (user: "can the meter styles we just added
    // also work with the amplifier") - these three were plain QProgressBar
    // instances (Power/SWR/Temp), the one part of the app's meter surface
    // that didn't share MeterWidget's own style-picker mechanism. SWR/Temp
    // also each had a separate QLabel just to show the real decimal value
    // next to the progress bar's own integer position - MeterWidget's
    // built-in value readout + SetValueFormat covers that natively, so
    // both labels are gone, not just recolored.
    MeterWidget* _amplifierPowerBar = nullptr;

    // Antenna rotator (2026-09-28) - Yaesu GS-232B over a plain serial
    // port, same "independent of the radio, constructed eagerly at
    // startup, connect lifecycle opt-in via a Settings Connect button"
    // pattern as Amplifier above (not ATR-1000's checkbox-driven connect -
    // a rotator, like the amplifier, has a real user-facing Connect/
    // Disconnect action worth its own button). See
    // hl2/hardware/rotator_controller.hpp's own remarks for the protocol.
    std::unique_ptr<hl2::hardware::RotatorController> _rotator;
    QComboBox* _rotatorPortCombo = nullptr;
    QComboBox* _rotatorBaudCombo = nullptr;
    QCheckBox* _rotatorDemoCheck = nullptr; // demo mode: a simulated rotator, no hardware
    QPushButton* _rotatorConnectButton = nullptr;
    QLabel* _rotatorStatusLabel = nullptr;
    // RotatorWindow-owned widgets (lazily constructed, opt-in via
    // Settings' "Show Rotator panel" checkbox) - same null-guard-on-use
    // convention as every other opt-in hardware panel's own widgets.
    RotatorDialWidget* _rotatorDial = nullptr;
    RotatorMapWidget* _rotatorMap = nullptr;
    QPushButton* _rotatorParkButton = nullptr;
    QLabel* _rotatorAzimuthLabel = nullptr; // big numeric readout - the OTHER of the two independently toggleable display modes
    QCheckBox* _rotatorShowDialCheck = nullptr;
    QCheckBox* _rotatorShowNumericCheck = nullptr;
    QCheckBox* _rotatorShowMapCheck = nullptr;
    QSpinBox* _rotatorTargetSpin = nullptr;
    QPushButton* _rotatorGoButton = nullptr;
    QPushButton* _rotatorCwButton = nullptr;
    QPushButton* _rotatorCcwButton = nullptr;
    QPushButton* _rotatorStopButton = nullptr;
    bool _rotatorHasTarget = false;   // a Go has been sent this session (the target marker is drawn)

    // ATR-1000 automatic antenna tuner (2026-08-31) - same "independent of
    // the radio, constructed eagerly at startup, connect lifecycle opt-in"
    // reasoning as Antenna Switch/Amplifier above, except connect/
    // disconnect is driven directly by the Settings "Show ATR-1000 panel"
    // checkbox rather than a separate Connect button - see
    // hl2/hardware/atr1000_controller.hpp's own remarks for the real
    // vendor (ATR_Control.exe) WebSocket protocol, and this file's own
    // Atr1000MeterReading-adjacent naming remarks for why every symbol
    // here says "Atr1000"/"Tuner" rather than a bare Swr/ForwardPower -
    // this app has two OTHER, genuinely different SWR/forward-power
    // readings elsewhere (HL2-native onboard ADC, Juma amplifier bridge).
    std::unique_ptr<hl2::hardware::Atr1000Controller> _atr1000;
    QLabel* _atr1000StatusLabel = nullptr;
    MeterWidget* _atr1000PowerBar = nullptr;
    MeterWidget* _atr1000SwrBar = nullptr;
    QPushButton* _atr1000TuneButton = nullptr;
    QPushButton* _atr1000AbortButton = nullptr;

    // MIDI controller (2026-08-28) - same "independent of the radio
    // connection, constructed unconditionally at startup" reasoning as
    // Antenna Switch/Amplifier above; a physical controller needs to be
    // listening from app launch, not only after the Settings window's
    // MIDI tab has been opened at least once. See hl2/midi/midi_command.hpp
    // for the full feature background. OnMidiCommandTriggered itself is
    // declared with the other private slots (see that section).
    std::unique_ptr<hl2::midi::MidiController> _midiController;
    MeterWidget* _amplifierSwrBar = nullptr; // real 1.0-3.0 decimal range natively - see _amplifierPowerBar's own remarks
    MeterWidget* _amplifierTempBar = nullptr;
    QLabel* _amplifierVoltsLabel = nullptr;
    QLabel* _amplifierCurrentLabel = nullptr;
    QLabel* _amplifierFanLabel = nullptr;

    // TCI v2.0 server, 2026-08-04 - same "independent of the radio's own
    // Metis connection" reasoning as Antenna Switch/Amplifier above (an
    // external TCI client should be able to connect and see this app's
    // last-known state even before the radio itself is connected). See
    // hl2::tci::TciServer's own remarks for the real wire protocol
    // (confirmed directly against a known-good reference implementation's own TCIServer.cs).
    std::unique_ptr<hl2::tci::TciServer> _tciServer;
    // Combined "Bind IP:Port" entry (e.g. "0.0.0.0:50001"), 2026-09-07 -
    // matches real reference's own Setup > Serial/Network/Midi CAT > Network
    // > TCI Server field (user pasted a screenshot of it) rather than a
    // bare port spinbox. See MainWindow::OnTciStartStopClicked's own
    // remarks for how the two halves get parsed back apart.
    QLineEdit* _tciBindEdit = nullptr;
    // Optional access token for phone/remote clients (tci_access_policy.hpp),
    // persisted as "tci/accessToken". Blank = none required.
    QLineEdit* _tciTokenEdit = nullptr;
    QPointer<QMessageBox> _tciPairingBox;           // the Allow / Deny question for a waiting phone pairing request
    QCheckBox* _tciAnswerDiscoveryCheck = nullptr; // Settings > Devices > TCI Server: answer the phone app's find-my-PC broadcast
    QCheckBox* _tciAllowTailscaleCheck = nullptr; // Settings > Devices > TCI Server: accept Tailscale (VPN) peers, needs a token

    // ---- Remote TX (a phone/TCI client transmitting through THIS app), 2026-09-19 ----
    // The rules live in hl2::tci::RemoteTxGate (tci_remote_tx_gate.hpp) and are enforced by
    // TciServer; this app only PRESSES ITS OWN PTT/TUNE BUTTONS on the server's request, so the
    // 3-minute TX timer, the SWR trip and every local interlock stay underneath. The master switch
    // is deliberately NOT persisted: it is OFF at every launch and must be re-enabled by the
    // operator (and it can only be enabled while an access token is set).
    QCheckBox* _remoteTxEnableCheck = nullptr;
    QCheckBox* _remoteTxNoTokenCheck = nullptr;    // testing only, never saved
    QSpinBox* _remoteTxMaxPttSpin = nullptr;       // seconds
    QSpinBox* _remoteTxMaxTuneSpin = nullptr;      // seconds
    QSpinBox* _remoteTxHeartbeatSpin = nullptr;    // milliseconds
    QSpinBox* _remoteTxDriveCapSpin = nullptr;     // percent
    QLabel* _remoteTxStatusLabel = nullptr;
    // Remote access (2026-11-07): what a remote (token-authenticated) client may do besides listen,
    // who is connected, a kill switch, and a banner on the main window while anyone remote is connected.
    QCheckBox* _remoteControlsCheck = nullptr;     // allow tuning and receiver controls (persisted; on by default, as the phone always could)
    QTableWidget* _remoteRosterTable = nullptr;
    QPushButton* _remoteDisconnectAllButton = nullptr;
    QLabel* _remoteBannerLabel = nullptr;          // permanent status-bar banner, hidden while no remote client is connected
    /// Remote audio handed over by the TCI server (network thread) and consumed by the microphone
    /// callback (audio thread). While a remote PTT runs it REPLACES the microphone entirely.
    hl2::tci::RemoteTxAudioBuffer _remoteTxAudio;
    std::atomic<bool> _remoteTxAudioActive{false};
    bool _remoteTxKeyed = false;    // UI thread: a remote client is transmitting through our PTT/TUNE
    // Translated transmit (2026-09-25, see translation_service.hpp and OnTranslatedSpeechForTransmit): synthesised speech in the
    // operator's chosen language REPLACES the microphone for one PTT transmission, keyed and unkeyed through the same
    // PTT button and safety layers as the operator's own key, exactly like the phone remote above.
    hl2::tci::RemoteTxAudioBuffer _translationTxAudio{48000 * 45};
    std::atomic<bool> _translationTxActive{false};
    bool _translationTxKeyed = false;   // UI thread
    qint64 _translationTxKeyedAtMs = 0;
    qint64 _translationTxExpectedMs = 0;
    QTimer* _translationTxTimer = nullptr;
    bool _remoteTxIsTune = false;
    qint64 _remoteTxKeyedAtMs = 0;

    // Voice Keyer (2026-10-02, user: "add a voice keyer") - record a few
    // short voice clips ahead of time (e.g. "CQ CQ CQ, this is [call]"),
    // play one back later at the press of a button. Playback reuses the
    // exact same proven mechanism as the translated-transmit feature
    // just above: a pre-loaded buffer REPLACES the microphone for one
    // PTT cycle, keyed/unkeyed through the real _pttButton (see
    // OnVoiceKeyerPlayClicked/EndVoiceKeyerTx/VoiceKeyerWatchdog's own
    // remarks, main_window.cpp) - never a separate, less-safe TX path.
    static constexpr int kVoiceKeyerSlotCount = 40;   // the most clips the Voice Keyer can hold; _voiceKeyerSlotCount of them are shown
    struct VoiceKeyerSlot {
        QString name;
        std::vector<float> samples; // 48000 Hz mono; empty = nothing recorded yet
        std::vector<float> samples2; // the optional second message, sent after the "Then tune to" step; empty = none
    };
    std::array<VoiceKeyerSlot, kVoiceKeyerSlotCount> _voiceKeyerSlots;
    hl2::tci::RemoteTxAudioBuffer _voiceKeyerAudio{48000 * 40}; // 40s cap: a 30 s clip plus the 0.2 s lead and 0.3 s tail
    std::atomic<bool> _voiceKeyerAudioActive{false};
    std::atomic<bool> _voiceKeyerListening{false}; // Listen: the clip runs through the TX chain and out to the speakers, never to the radio
    qint64 _voiceKeyerListenStartedMs = 0;
    qint64 _voiceKeyerListenExpectedMs = 0;
    // Roger beep (2026-10-05, user request): a short beep sent at the end of a voice transmission. Its audio replaces the microphone for the
    // moment between the operator letting go of PTT and the transmitter actually unkeying - see PlayRogerBeepBeforeUnkey.
    hl2::tci::RemoteTxAudioBuffer _rogerBeepAudio{48000 * 2};
    std::atomic<bool> _rogerBeepAudioActive{false};
    std::atomic<qint64> _rogerBeepLastLoudMs{0}; // last time the processed TX audio was above the quiet threshold while the beep played
    std::vector<std::uint8_t> _rogerPreviewWav; // must outlive the asynchronous preview playback
    QCheckBox* _rogerBeepEnabledCheck = nullptr;
    QSpinBox* _spotAnnounceGapSpin = nullptr;
    qint64 _lastSpotAnnounceMs = 0;
    std::unordered_map<std::string, qint64> _announcedSpots;
    QComboBox* _rogerBeepStyleCombo = nullptr;
    QSpinBox* _rogerBeepPitchSpin = nullptr;
    QSpinBox* _rogerBeepLevelSpin = nullptr;
    [[nodiscard]] bool RogerBeepApplicable() const;
    void PlayRogerBeepBeforeUnkey();
    // Unkeys for the SWR or time limit: no roger beep, and nothing that sends by itself may key again afterwards.
    void SafetyUnkey(QAbstractButton* active);
    bool _safetyUnkeying = false;
    int _voxHoldoffTicks = 0;   // after a safety unkey: VOX waits for this many quiet meter ticks
    bool _voiceKeyerKeyed = false; // UI thread
    qint64 _voiceKeyerKeyedAtMs = 0;
    qint64 _voiceKeyerExpectedMs = 0;
    QTimer* _voiceKeyerTimer = nullptr;

    // Recording - same tap-point pattern as the TX Mic Wizard's own
    // _micWizardRecording/_micWizardBuffer (see that member's own
    // declaration remarks): captures the SAME post-VAC-mix txSource the
    // mic capture callback is about to hand to TxDspLoop, while armed.
    // _voiceKeyerRecordingSlot is GUI-thread-only (set before arming,
    // read only by the GUI-thread completion handler once capture
    // stops) - the audio thread callback itself never needs to know
    // which slot it's recording into, only whether to append.
    std::atomic<bool> _voiceKeyerRecording{false};
    int _voiceKeyerRecordingSlot = -1;
    bool _voiceKeyerRecordingSecond = false;   // the recording in progress is the clip's second message
    std::mutex _voiceKeyerRecordBufferMutex;
    std::vector<float> _voiceKeyerRecordBuffer;
    // TX Audio Check: its own take of the microphone, never a voice keyer clip.
    std::atomic<bool> _txTestRecording{false};
    std::atomic<bool> _txTestPlaying{false};   // the listen under way is this take, so the finishing effects apply to it too
    std::mutex _txTestMutex;
    std::vector<float> _txTestClip;
    std::unique_ptr<hl2::gui::TxAudioCheckWindow> _txAudioCheckWindow;
    hl2::gui::TxLevelAdvisor _txLevelAdvisor;
    QString _txProfileModeSeen;   // the mode group a profile was last chosen for
    // kVoiceKeyerMaxRecordSamples itself lives further down, right after
    // SampleRate's own declaration (kMicWizardMaxSamples's own neighbor)
    // - an in-class constexpr initializer can't reference a member
    // declared later in the same class, unlike a function body.

    // Voice Keyer settings-tab widgets, one row per slot - built in
    // SettingsWindow::BuildVoiceKeyerTab, same "MainWindow owns every
    // widget, SettingsWindow just lays them out" convention as every
    // other settings tab in this app.
    std::array<QLineEdit*, kVoiceKeyerSlotCount> _voiceKeyerNameEdits{};
    std::array<QComboBox*, kVoiceKeyerSlotCount> _voiceKeyerModeCombos{};   // per clip: mode RX1 is switched to with the tune (data -1 = keep)
    std::array<QDoubleSpinBox*, kVoiceKeyerSlotCount> _voiceKeyerTuneSpins{};   // per clip: MHz to tune RX1 to once the clip has played (0 = stay put)
    std::array<QPushButton*, kVoiceKeyerSlotCount> _voiceKeyerRecord2Buttons{};   // second message: Record
    std::array<QPushButton*, kVoiceKeyerSlotCount> _voiceKeyerListen2Buttons{};   // second message: Listen
    std::array<QLabel*, kVoiceKeyerSlotCount> _voiceKeyerStatus2Labels{};         // second message: length
    std::array<QSpinBox*, kVoiceKeyerSlotCount> _voiceKeyerSecondDelaySpins{};    // second message: seconds of pause on the new frequency (default 5)
    QTimer* _voiceKeyerSecondTimer = nullptr;   // single shot: starts the second message a moment after the first one has unkeyed and the radio has retuned
    int _voiceKeyerSecondSlot = -1;
    int _voiceKeyerSecondTries = 0;
    bool _voiceKeyerPlayingSecond = false;      // the transmission in progress is a second message
    std::array<QPushButton*, kVoiceKeyerSlotCount> _voiceKeyerRecordButtons{};
    std::array<QPushButton*, kVoiceKeyerSlotCount> _voiceKeyerPlayButtons{};
    std::array<QPushButton*, kVoiceKeyerSlotCount> _voiceKeyerListenButtons{};
    std::array<QLabel*, kVoiceKeyerSlotCount> _voiceKeyerStatusLabels{};
    QTableWidget* _voiceKeyerTable = nullptr;   // one line per clip; the lines after _voiceKeyerSlotCount are hidden rows
    std::array<QPushButton*, kVoiceKeyerSlotCount> _voiceKeyerDeleteButtons{};
    // Repeat (CQ calling): after a clip finishes, play it again every N seconds, at most M times. Never saved as on (it keys the radio
    // unattended); cancelled by any PTT press, a failed play, a disconnect, unticking, or pressing the clip's Play/hotkey again.
    QTimer* _voiceKeyerRepeatTimer = nullptr;
    int _voiceKeyerRepeatSlot = -1;
    int _voiceKeyerRepeatDone = 0;
    double _voiceKeyerRepeatMhz = 0.0;       // the frequency the repeat was armed on: a retune cancels it
    double _voiceKeyerBusyDbm = -85.0;       // signal level above which the channel counts as busy (setting voiceKeyer/busyDbm)
    int _voiceKeyerRepeatBusyChecks = 0;     // 2 s waits used up while the channel was busy
    int _voiceKeyerPlayingSlot = -1;         // the clip being transmitted (its Play button reads "Stop" meanwhile)
    void StopVoiceKeyer();                   // stops a clip that is playing and cancels a pending repeat (Ctrl+Alt+S)
    std::string DialRotatorCommand(const hl2::tci::HardwareCommand& command);   // the CT dial moves or stops the rotator; returns "" if done, else why not
    [[nodiscard]] hl2::tci::HardwareState BuildDialHardwareState();
    QCheckBox* _voiceKeyerRepeatCheck = nullptr;
    QSpinBox* _voiceKeyerRepeatSecs = nullptr;
    QSpinBox* _voiceKeyerRepeatMax = nullptr;
    QPushButton* _voiceKeyerAddButton = nullptr;
    int _voiceKeyerSlotCount = 1;    // how many clips the operator has (Add / Delete in the Voice Keyer), saved as voiceKeyer/slotCount
    // See TciServer::SetEmulateExpertSdr3Protocol/SetEmulateSunSdr2Pro's
    // own remarks (tci_server.hpp) for why these exist.
    QCheckBox* _tciEmulateExpertSdr3Check = nullptr;
    QCheckBox* _tciEmulateSunSdr2ProCheck = nullptr;
    QPushButton* _tciStartStopButton = nullptr;
    QLabel* _tciStatusLabel = nullptr;
    bool _tciSpotFeedWired = false; // see WireTciSpotFeed

    // Audio device selection, 2026-08-06 - see PopulateAudioDeviceCombos's
    // own remarks for why this is "applies on next Connect", not live.
    QComboBox* _audioOutputCombo = nullptr;
    QComboBox* _audioInputCombo = nullptr;
    void PopulateAudioDeviceCombos();

    // ASIO backend selection, 2026-08-16 (see asio_device.hpp's own
    // remarks) - itemData on _audioBackendCombo is the ASIO driver name
    // (AsioDriverInfo::id), or an empty/invalid QVariant for the "WASAPI"
    // row. The IN/OUT pair combos and MIC source radios only matter (and
    // are only populated/enabled) when an ASIO row is selected - see
    // SettingsWindow::BuildAudioTab's own remarks. Same "applies on next
    // Connect" treatment as the WASAPI combos just above.
    QComboBox* _audioBackendCombo = nullptr;
    QComboBox* _asioInputPairCombo = nullptr;
    QComboBox* _asioOutputPairCombo = nullptr;
    QRadioButton* _asioMicSourceLeftRadio = nullptr;
    QRadioButton* _asioMicSourceRightRadio = nullptr;
    QRadioButton* _asioMicSourceBothRadio = nullptr;

    // VAC (Virtual Audio Cable), 2026-08-07 - real reference feature
    // (VAC1_*, confirmed via the live database), a SECOND, independent
    // WASAPI device pair (real user confirmation: "when using vac i
    // would be using windows wasapi" - no virtual-cable driver
    // abstraction needed, just this app's own existing WasapiPlayer/
    // WasapiCapture pointed at a different device) that duplicates RX
    // audio out to external digital-mode software (WSJT-X etc.) and
    // mixes its TX audio back in - a real, currently-relied-upon
    // capability (user: "vac is in use as i am not using my audio
    // interfaces asio driver"). Same "applies on next Connect" pattern
    // as the main Audio tab's own real device selection - see
    // PopulateAudioDeviceCombos's own remarks. PTT-override
    // (the reference implementation's real VAC1_PTT_OverRide - audio-level-triggered auto-PTT
    // from the VAC input) deliberately NOT built this pass - this app
    // has no existing VOX-style auto-PTT mechanism at all to wire it
    // into, and user explicitly chose "skip it for this pass" once that
    // real scope was made clear (a NEW auto-PTT-triggering class of
    // behavior, not just enabling an already-proven switch).
    QCheckBox* _vacEnabledCheck = nullptr;
    QComboBox* _vacOutputCombo = nullptr; // RX audio -> here (digital-mode software's own "speaker")
    QComboBox* _vacInputCombo = nullptr;  // TX audio <- here (digital-mode software's own "mic")
    QDoubleSpinBox* _vacRxGainSpin = nullptr;
    QDoubleSpinBox* _vacTxGainSpin = nullptr;
    // Buffer Size, 2026-08-23 - real reference VAC "Buffer Size" field
    // equivalent (comboAudioBuffer2, Setup > VAC), see WasapiPlayer/
    // WasapiCapture's own bufferMs constructor parameter remarks for the
    // full real-field provenance. Exposed in ms (this app's own real
    // WASAPI unit) rather than the reference implementation's literal 8-2048 sample-count scale.
    // Applies next Connect, same convention as every other VAC setting.
    QSpinBox* _vacBufferMsSpin = nullptr;
    // Auto Enable for Digital modes, 2026-08-17 (real reference field
    // VAC1_Auto_On, confirmed via the live reference settings DB this
    // session) - when checked, switching RX1 into DigU/DigL auto-checks
    // _vacEnabledCheck; switching to any other mode auto-unchecks it.
    // Purely a convenience toggle on top of the existing manual Enable
    // checkbox - never fights a manual toggle outside of a genuine mode
    // change, and never touches PTT/TX (matches the existing VAC hint
    // label's own "PTT is NOT auto-triggered by VAC audio" guarantee -
    // this only ever flips the Enable checkbox, the same thing a user
    // could click themselves).
    QCheckBox* _vacAutoEnableCheck = nullptr;

    // FreeDV, 2026-09-04 - Settings tab widgets (SettingsWindow::
    // FreeDvReporterWindow). _freeDvEnabledCheck mirrors _vacEnabledCheck's own
    // "manual checkbox, force-cleared on leaving a digital mode" design;
    // _freeDvAutoEnableCheck mirrors _vacAutoEnableCheck's own "convenience
    // toggle only" design exactly - see OnRxModeChanged/OnTxModeChanged's
    // own FreeDV remarks.
    // FT8 (2026-10-02) - Settings tab widgets (SettingsWindow::BuildFt8Tab).
    // _ft8EnabledCheck mirrors _freeDvEnabledCheck's own "manual checkbox"
    // design, but FT8 TAPS the RX audio rather than diverting it (see the
    // RX callback's own FT8 remarks) - unlike FreeDV, the demodulated
    // audio here is still ordinary SSB audio the user likely still wants
    // to hear.
    QCheckBox* _ft8EnabledCheck = nullptr;
    QCheckBox* _ft8FollowBandCheck = nullptr;   // 2026-10-19: band buttons land on that band's FT8 frequency (USB)
    QListWidget* _ft8DecodeList = nullptr;
    // Composer (2026-10-02) - builds and previews one of the six standard
    // QSO messages. "Export preview WAV..." saves it to hear via any
    // media player without touching the radio; "Start Auto TX" (2026-10-03,
    // see _ft8TxEnableCheck's own remarks below) instead hands it to
    // _ft8TxSequencer as that exchange's own starting point and arms real
    // transmission.
    QComboBox* _bandPlanCombo = nullptr;   // Settings > Radio Options > Band Plan (set by SettingsWindow)
    QLineEdit* _ft8MyCallEdit = nullptr;
    QLineEdit* _ft8MyGridEdit = nullptr;
    QLineEdit* _ft8DxCallEdit = nullptr;
    QLineEdit* _ft8ReportEdit = nullptr;
    QLabel* _ft8ComposedPreview = nullptr;
    QPushButton* _ft8ExportButton = nullptr;
    std::optional<hl2::ft8::StandardMessageFields> _ft8ComposedMessage;
    int _ft8ComposedMacro = -1; // which of the 6 compose buttons built _ft8ComposedMessage - see OnFt8StartAutoTxClicked
    // Auto-log completed QSOs to the Logbook (2026-10-02, user: "auto-log
    // FT8 QSOs"), opt-in (default OFF). No longer dormant now that FT8 TX
    // (just below) actually exists - a real two-way exchange run through
    // this app can genuinely complete and fire this.
    QCheckBox* _ft8AutoLogCheck = nullptr;
    hl2::gui::FtQsoTracker _ft8QsoTracker;
    // PSK Reporter upload (2026-10-02) - opt-in, default OFF, shares one
    // PskReporterUploader instance (_pskReporterUploader, below the WSPR
    // block) with FT4. See pskreporter_uploader.hpp's own remarks.
    QCheckBox* _ft8PskReporterUploadCheck = nullptr;

    // Shared by FT8/FT4/WSPR TX (2026-10-03, bug-audit fix) - found in a
    // bug audit: ApplyFreeDvTxStageOverrides(false) used to run the
    // instant _ft8TxAudio/_ft4TxAudio/_wsprTxAudio's own ring buffer
    // drained, but that only means the mic-capture callback has PULLED
    // every sample out - the separate downstream _txDspQueue (consumed by
    // TxDspLoop, a different thread, at its own pace) could still hold
    // the last chunk or two of genuine digital audio un-processed.
    // Restoring ALC/Leveler/Compressor/etc immediately could let those
    // tail chunks reach _tx->ProcessInto with voice DSP already back on.
    // One shared pair (not per-mode): all three modes are mutually
    // exclusive (OnFt8StartAutoTxClicked's own cross-mode checks) and
    // restore the SAME global WDSP toggle either way.
    //
    // _digitalTxChunksInFlight: incremented once per digital-TX chunk the
    // mic-capture callback enqueues into _txDspQueue, decremented once per
    // ANY chunk TxDspLoop finishes processing. Safe without a per-chunk
    // tag: strict FIFO + single producer/single consumer means every
    // chunk counted here is necessarily consumed before any later,
    // untagged (voice) chunk - decrementing unconditionally (clamped at
    // 0) on every dequeue can never miscount.
    // _digitalTxDspRestorePending: UI thread only. Set instead of calling
    // ApplyFreeDvTxStageOverrides(false) directly; PollDigitalTxDspRestore
    // (called every ~100ms from all three TX scheduler ticks) performs the
    // real restore only once the count above reaches zero.
    std::atomic<int> _digitalTxChunksInFlight{0};
    bool _digitalTxDspRestorePending = false;

    // FT8 TX auto-sequencer (2026-10-03, user: "lets get the tx done") -
    // see ft8_tx_sequencer.hpp's own remarks for the full Tx1-Tx6 state
    // chart this drives. _ft8TxEnableCheck is the master safety switch:
    // OFF every launch, NEVER PERSISTED (same pattern as
    // _remoteTxEnableCheck just above, and for the same reason - this
    // keys the real transmitter automatically, on a schedule, without a
    // button press per transmission, so the operator must deliberately
    // re-arm it every session; see SettingsWindow::BuildFt8Tab's own
    // construction remarks for the setChecked(false) itself).
    QCheckBox* _ft8TxEnableCheck = nullptr;
    QPushButton* _ft8StartAutoTxButton = nullptr;
    QPushButton* _ft8StopAutoTxButton = nullptr;
    QLabel* _ft8TxStatusLabel = nullptr;
    hl2::gui::Ft8TxSequencer _ft8TxSequencer;
    // Guards against re-sending within the same 15 s slot's own detection
    // window (Ft8TxSchedulerTick runs every ~100 ms).
    int64_t _ft8TxLastSentSlotEpochSeconds = -1;
    // Audio hand-off into the real TX chain - identical mechanism to
    // _voiceKeyerAudio just above (a pre-built buffer REPLACES the
    // microphone for one PTT cycle). 16 s covers FT8's own longest
    // message (79 symbols * 0.160 s =~ 12.6 s) with room to spare.
    hl2::tci::RemoteTxAudioBuffer _ft8TxAudio{48000 * 16};
    std::atomic<bool> _ft8TxAudioActive{false};
    // hl2::ft8::GenerateFt8Audio synthesizes at 12000 Hz (Ft8RxController::
    // kDecodeSampleRateHz) - upsampled to this app's own 48000 Hz AF rate
    // with the same real filtered upsampler TCI remote TX audio already
    // uses (tci_tx_audio.hpp), not a new/approximate one.
    hl2::tci::AudioUpsampler _ft8TxUpsampler{12000};
    bool _ft8TxKeyed = false; // UI thread
    qint64 _ft8TxKeyedAtMs = 0;
    qint64 _ft8TxExpectedMs = 0;
    QTimer* _ft8TxTimer = nullptr; // one ~100ms tick: slot-boundary scheduler + unkey watchdog + session time limit
    int64_t _ft8DecodedThroughSlot = -1;   // newest slot the FT8 decoder has been through (automatic TX waits for the one before its own)
    qint64 _ft8TxArmedAtMs = 0; // see Ft8TxSchedulerTick's own overall-session time-limit remarks

    // FT4 (2026-10-02) - sibling of everything FT8 just above, same
    // scope including TX (2026-10-03). FT4 uses 7.5s slots (half of
    // FT8's 15), so it gets its own controller type (Ft4RxController)
    // rather than trying to share Ft8RxController's own 15s-only slot
    // bookkeeping, and its own TX scheduler tick below works in
    // milliseconds throughout for the same reason (see Ft4RxController's
    // own header remarks on why 7.5s slots don't land on whole seconds).
    QCheckBox* _ft4EnabledCheck = nullptr;
    QListWidget* _ft4DecodeList = nullptr;
    QLineEdit* _ft4MyCallEdit = nullptr;
    QLineEdit* _ft4MyGridEdit = nullptr;
    QLineEdit* _ft4DxCallEdit = nullptr;
    QLineEdit* _ft4ReportEdit = nullptr;
    QLabel* _ft4ComposedPreview = nullptr;
    QPushButton* _ft4ExportButton = nullptr;
    std::optional<hl2::ft8::StandardMessageFields> _ft4ComposedMessage;
    int _ft4ComposedMacro = -1; // see _ft8ComposedMacro's own remarks
    // See _ft8AutoLogCheck/_ft8QsoTracker's own remarks just above - same thing, FT4's own tracker instance.
    QCheckBox* _ft4AutoLogCheck = nullptr;
    hl2::gui::FtQsoTracker _ft4QsoTracker;
    QCheckBox* _ft4PskReporterUploadCheck = nullptr; // see _ft8PskReporterUploadCheck's own remarks
    std::unique_ptr<hl2::gui::PskReporterUploader> _pskReporterUploader; // shared by FT8 and FT4

    // FT4 TX auto-sequencer - see every _ft8Tx*/Ft8TxSequencer remark just
    // above for the full design; this is the identical mechanism against
    // FT4's own 7.5s slots.
    QCheckBox* _ft4TxEnableCheck = nullptr;
    QPushButton* _ft4StartAutoTxButton = nullptr;
    QPushButton* _ft4StopAutoTxButton = nullptr;
    QLabel* _ft4TxStatusLabel = nullptr;
    hl2::gui::Ft8TxSequencer _ft4TxSequencer;
    int64_t _ft4TxLastSentSlotEpochMillis = -1;
    hl2::tci::RemoteTxAudioBuffer _ft4TxAudio{48000 * 8}; // FT4's longest message is ~6s - 8s leaves headroom
    std::atomic<bool> _ft4TxAudioActive{false};
    hl2::tci::AudioUpsampler _ft4TxUpsampler{12000}; // Ft4RxController::kDecodeSampleRateHz, same reasoning as FT8's own
    bool _ft4TxKeyed = false; // UI thread
    qint64 _ft4TxKeyedAtMs = 0;
    qint64 _ft4TxExpectedMs = 0;
    QTimer* _ft4TxTimer = nullptr;
    int64_t _ft4DecodedThroughSlotMillis = -1;   // newest slot the FT4 decoder has been through (automatic TX waits for the one before its own)
    qint64 _ft4TxArmedAtMs = 0;

    // WSPR (2026-10-02) - compose/preview + RX (2026-10-02, second pass).
    // RX uses a beam-search (M-algorithm) decoder, not the Fano sequential
    // decoder real wsprd uses - see hl2/wspr/wspr_rx.hpp's own remarks on
    // why, and on the real sensitivity tradeoff that choice makes. Only
    // one TX message shape exists (callsign + grid + power, no QSO-
    // sequence macros like FT8/FT4's CQ/Reply/Report/RRR/73), so the
    // preview just updates live as the fields change rather than needing
    // a set of compose buttons. _wsprEnabledCheck/_wsprDecodeList mirror
    // _ft8EnabledCheck/_ft8DecodeList exactly, except there's no item-
    // activated handler (see OnWsprDecoded's own header remarks).
    QCheckBox* _wsprEnabledCheck = nullptr;
    QCheckBox* _jttyEnabledCheck = nullptr;
    QCheckBox* _cwEnabledCheck = nullptr;
    QCheckBox* _ft8UseRx2Check = nullptr;
    QCheckBox* _cwUseRx2Check = nullptr;
    QCheckBox* _jttyUseRx2Check = nullptr;
    QCheckBox* _jttyTxEnableCheck = nullptr; // master safety switch - OFF every launch, never persisted
    QLineEdit* _jttyTxMessageEdit = nullptr;
    QSpinBox* _jttyTxToneSpin = nullptr;     // audio frequency of the lowest tone
    QPushButton* _jttyTxSendButton = nullptr;
    QPushButton* _jttyTxStopButton = nullptr;
    QPushButton* _jttyTxCqButton = nullptr;
    QLabel* _jttyTxStatusLabel = nullptr;
    QTimer* _jttyTxTimer = nullptr;
    hl2::tci::RemoteTxAudioBuffer _jttyTxAudio{48000 * 125}; // 16 JTTY frames of 1.888 s, or an SSTV Martin M1 picture (115 s), plus the tail of silence
    std::atomic<bool> _jttyTxAudioActive{false};
    bool _jttyTxKeyed = false; // UI thread
    qint64 _jttyTxKeyedAtMs = 0;
    qint64 _jttyTxExpectedMs = 0;
    qint64 _jttyTxEnabledAtMs = 0;
    QString _jttyTxModeName = "JTTY"; // which mode the shared JTTY-style transmit path is sending: JTTY, RTTY or PSK31
    // RTTY / PSK31 transmit (2026-11-03), sent through the JTTY keying path above.
    QCheckBox* _textModeTxEnableCheck = nullptr; // master safety switch - OFF every launch, never persisted
    QLineEdit* _textModeTxMessageEdit = nullptr;
    QPushButton* _textModeTxSendButton = nullptr;
    QPushButton* _textModeTxStopButton = nullptr;
    QLabel* _textModeTxStatusLabel = nullptr;
    qint64 _textModeTxEnabledAtMs = 0;
    // Live typing and macros (2026-11-03): the keyed transmission is kept topped up from a streaming modulator while the operator types.
    QPlainTextEdit* _liveTxEdit = nullptr;       // what is typed here is sent as it is typed (only while a live transmission runs)
    QPushButton* _liveStartButton = nullptr;
    QPushButton* _liveEndButton = nullptr;
    QLineEdit* _macroTheirCallEdit = nullptr;
    QLineEdit* _macroRstEdit = nullptr;
    QLineEdit* _macroNameEdit = nullptr;
    QLineEdit* _macroQthEdit = nullptr;
    std::unique_ptr<hl2::textmodes::RttyStreamModulator> _liveRtty;
    std::unique_ptr<hl2::textmodes::Psk31StreamModulator> _livePsk;
    std::vector<float> _jttyTxFeed;              // UI thread: the part of a long transmission (SSTV PD160 and up) not yet in _jttyTxAudio
    size_t _jttyTxFeedPos = 0;
    bool _jttyTxLive = false;                    // UI thread: a live transmission is running (the audio is generated as it goes)
    int _liveSentLen = 0;                        // characters of _liveTxEdit already queued
    QCheckBox* _cwTxEnableCheck = nullptr;   // master safety switch - OFF every launch, never persisted
    QLineEdit* _cwTxMessageEdit = nullptr;
    QSpinBox* _cwTxSpeedSpin = nullptr;
    QSpinBox* _cwTxWeightSpin = nullptr;
    QSpinBox* _cwTxSidetoneSpin = nullptr;
    QSpinBox* _cwTxSidetoneLevelSpin = nullptr;
    QSpinBox* _cwTxHangSpin = nullptr;
    QSpinBox* _cwTxRfDelaySpin = nullptr;
    QPushButton* _cwTxSendButton = nullptr;
    QPushButton* _cwTxStopButton = nullptr;
    QPushButton* _cwTxCqButton = nullptr;
    QLabel* _cwTxStatusLabel = nullptr;
    QTimer* _cwTxTimer = nullptr;
    std::mutex _cwKeyMutex;                  // the keyer is read by the transmit thread and set up by the GUI thread
    hl2::cw::MorseKeyer _cwKeyer;
    std::vector<uint8_t> _cwKeyScratch;      // key flags for one chunk (transmit thread only)
    std::atomic<bool> _cwTxActive{false};    // a CW send is under way: silence replaces the microphone, key flags ride the samples
    bool _cwTxKeyed = false;                 // UI thread
    qint64 _cwTxKeyedAtMs = 0;
    qint64 _cwTxExpectedMs = 0;
    qint64 _cwTxEnabledAtMs = 0;
    qint64 _cwTxDoneAtMs = 0;
    QListWidget* _wsprDecodeList = nullptr;
    // "Tune to WSPR", 2026-10-02 (user: "add a tune to WSPR button") - a
    // band picker (the standard global WSPR dial frequencies - see
    // OnWsprTuneClicked's own remarks) plus a button that retunes RX1/TX
    // there, sets USB (not DigU - see OnWsprTuneClicked's own remarks on
    // why), and turns decode on, so a user can go from "nothing" to
    // "watching for spots" in one click instead of hand-tuning first.
    QComboBox* _wsprBandCombo = nullptr;
    QPushButton* _wsprTuneButton = nullptr;
    QComboBox* _wsprModeCombo = nullptr;       // WSPR-2 (data 2) or WSPR-15 (data 15)
    QSpinBox* _wsprDeepDepthSpin = nullptr;    // how hard deep decode tries, 0-5
    QCheckBox* _wsprDeepDecodeCheck = nullptr; // ordered-statistics decoding of very weak signals from stations already heard
    // Band hopping: steps the radio through the ticked bands, one every N slots, retuning near the end of a slot. Never saved as on.
    QCheckBox* _wsprHopCheck = nullptr;
    QCheckBox* _wsprHopTxCheck = nullptr;      // allow Auto TX to transmit while hopping (off: receive only)
    QListWidget* _wsprHopBandList = nullptr;
    QSpinBox* _wsprHopSlotsSpin = nullptr;
    QLabel* _wsprHopStatusLabel = nullptr;
    QTimer* _wsprHopTimer = nullptr;
    struct DigitalHop {
        QCheckBox* check = nullptr;
        QListWidget* bandList = nullptr;
        QSpinBox* dwellMinutes = nullptr;
        QLabel* statusLabel = nullptr;
        qint64 bandSinceMs = 0;     // when the radio last arrived on a hop band (0 = not yet)
        int64_t lastHopSlot = -1;
    };
    std::array<DigitalHop, 2> _digitalHop;
    QTimer* _digitalHopTimer = nullptr;
    int64_t _wsprHopLastSlot = -1;
    int _wsprHopSlotsOnBand = 0;
    // "Use RX2" (2026-10-02, user: "can i set wspr to use rx2 and let it
    // work on its own while i use rx1 for normal transmitting and
    // receiving") - when checked, OnWsprTuneClicked retunes RX2 instead
    // of RX1/TX (leaving RX1 untouched), and the RX audio tap (see the
    // RX1/RX2 callback's own WSPR remarks, main_window.cpp) feeds
    // _wsprRxController from RX2's own demodulated audio instead of
    // RX1's - the two taps are mutually exclusive, never both at once,
    // so one slot buffer is never fed from two different receivers.
    QCheckBox* _wsprUseRx2Check = nullptr;
    QLineEdit* _wsprMyCallEdit = nullptr;
    QLineEdit* _wsprMyGridEdit = nullptr;
    QComboBox* _wsprPowerCombo = nullptr;
    QLabel* _wsprComposedPreview = nullptr;
    QPushButton* _wsprExportButton = nullptr;
    // WSPRnet.org spot upload (2026-10-02) - opt-in, default OFF (a real,
    // shared, public database other operators rely on - never upload
    // without explicit consent). See wsprnet_uploader.hpp's own remarks.
    QCheckBox* _wsprUploadCheck = nullptr;
    std::unique_ptr<hl2::gui::WsprnetUploader> _wsprnetUploader;

    // WSPR TX (2026-10-03, user: "now do the tx chain for wspr") - a
    // one-way beacon, not a QSO exchange like FT8/FT4, so no Ft8TxSequencer
    // is needed: just "transmit the composed beacon on a schedule". Real
    // WSPR operating convention (the same one WSJT-X's own "% Tx" WSPR
    // control follows): every eligible 120s UTC slot is an INDEPENDENT
    // coin-flip at the chosen duty-cycle percentage, not an alternating-
    // parity half-duplex scheme like FT8/FT4 - WSPR has no two-way
    // exchange to avoid colliding with, so there's nothing to alternate
    // against.
    QCheckBox* _wsprTxEnableCheck = nullptr; // master safety switch - OFF every launch, never persisted
    QPushButton* _wsprStartAutoTxButton = nullptr;
    QPushButton* _wsprStopAutoTxButton = nullptr;
    QLabel* _wsprTxStatusLabel = nullptr;
    QSpinBox* _wsprTxDutyCycleSpin = nullptr; // percent of eligible 120s slots actually transmitted
    QSpinBox* _wsprTxFreqSpin = nullptr;      // audio frequency of the middle of the four tones (1400-1600 Hz)
    size_t _wsprTxPlanIndex = 0;              // which message of the plan goes out next
    bool _wsprTxArmed = false; // true from Start click until Stop/disarm/timeout - see UpdateTxSettingsTabsLock's own remarks
    int64_t _wsprTxLastSentSlotEpochSeconds = -1;
    hl2::tci::RemoteTxAudioBuffer _wsprTxAudio{48000 * 40}; // fed a few seconds ahead from _wsprTx12k (a WSPR-15 message is 885 s long)
    std::vector<float> _wsprTx12k;   // the whole synthesized message at 12 kHz
    size_t _wsprTx12kPos = 0;        // how much of it has gone to _wsprTxAudio
    std::atomic<bool> _wsprTxAudioActive{false};
    hl2::tci::AudioUpsampler _wsprTxUpsampler{12000}; // hl2::wspr::SynthesizeWsprAudio's own synthesis rate
    bool _wsprTxKeyed = false; // UI thread
    qint64 _wsprTxKeyedAtMs = 0;
    qint64 _wsprTxExpectedMs = 0;
    QTimer* _wsprTxTimer = nullptr;
    qint64 _wsprTxArmedAtMs = 0;
    // Slot-eligibility coin flip only - not security-sensitive, a plain
    // PRNG (not a CSPRNG) is the right tool here.
    std::mt19937 _wsprTxDutyCycleRng{std::random_device{}()};

    QCheckBox* _freeDvEnabledCheck = nullptr;
    // RX1 noise/notch/EQ/squelch checkboxes FreeDV switched off when it was enabled; switched back on when it is disabled.
    QList<QPointer<QCheckBox>> _digitalDisabledRxFilters;
    static constexpr int kDigitalRxOwnerFreeDv = 1;
    static constexpr int kDigitalRxOwnerJtty = 2;
    int _digitalRxOwners = 0;          // bit mask of the digital modes currently holding the RX filters off
    int _digitalSavedFilterWidth = 0;  // RX1 filter width before they opened it (0 = nothing saved)
    void SetDigitalRxSetup(int owner, bool active, int widthHz = 3000);
    // The same for RX2, and the digital services (FT8, FT4, WSPR, JT9, JT65), 2026-11-03: each owner asks for a filter width, the widest wins.
    static constexpr int kDigitalRxOwnerServices = 8;
    int _digitalRxOwnerWidth[4] = {0, 0, 0, 0};      // by owner bit position (FreeDV, JTTY, text modes, services)
    int _digitalRx2OwnerWidth[4] = {0, 0, 0, 0};
    int _digitalRx2Owners = 0;
    QList<QPointer<QCheckBox>> _digitalRx2Disabled;   // the RX2 filters that were on and were switched off
    int _digitalRx2SavedWidth = 0;                    // RX2's filter width before it was opened (0 = not changed)
    void SetDigitalRx2Setup(int owner, bool active, int widthHz = 3000);
    [[nodiscard]] int TextModeFilterWidthHz() const;
    void UpdateDigitalServiceSetup();
    // The receiver mode while digital decoders are on (2026-11-03): the original mode is saved by the first owner and put back when the last one lets go.
    static constexpr int kModeOwnerServices = 1;   // FT8, FT4, WSPR, JT9, JT65
    static constexpr int kModeOwnerText = 2;       // RTTY, PSK, SSTV
    static constexpr int kModeOwnerJtty = 4;
    struct DigitalModeState {
        int owners = 0;
        int savedMode = -1;                        // an RxMode value, -1 = the mode was not changed
        uint32_t savedHz = 0;                      // where the receiver was then (see RxModeToRestore)
    };
    DigitalModeState _digitalModeState[2];         // RX1, RX2
    bool _modeChangeByDecoder = false;             // set while a built-in decoder, not the operator, changes a receiver's mode: VAC auto enable stays out of it
    void AcquireDigitalMode(int rx, int owner, int wantedMode);   // wantedMode -1 = DIGU
    void ReleaseDigitalMode(int rx, int owner);
    void UpdateJttyMode();                 // JTTY holds DIGU on the receiver it listens to, and gives it back
    void KeepDigitalSideband(int rx);      // after a band change: a receiver FT8, FT4, JTTY etc. listen to stays on the upper sideband
    [[nodiscard]] uint32_t ReceiverHz(int rx) const;
    [[nodiscard]] bool TxSidebandSuitsDigital() const;   // USB or DIGU
    // FT8 / WSPR listening on RX2 transmit on RX2's dial (2026-11-28): for the length of one transmission the transmit frequency (and with it
    // the filter board and band outputs) moves to RX2 and the transmit mode becomes DIGU; both come back once the radio is receiving again.
    struct DigitalRx2Tx {
        bool active = false;
        uint32_t hz = 0;
        int savedTxModeIndex = -1;                 // -1 = the transmit mode already suited
        int setTxModeIndex = -1;
    };
    DigitalRx2Tx _digitalRx2Tx;
    [[nodiscard]] QString DigitalRx2TxProblem() const;                            // empty = may transmit on RX2
    [[nodiscard]] QString DigitalAutoTxProblem(bool useRx2, bool keyed) const;    // empty = automatic transmit may go on
    bool BeginDigitalRx2Tx();
    void EndDigitalRx2Tx();
    void RestoreDigitalRxSetupAfterCrash();
    // RTTY / PSK / SSTV (2026-11-03): which receiver they listen to, and the one-click set-up of that receiver (digital mode, filters off, wide
    // filter; put back when the decoders are switched off). RX1 uses SetDigitalRxSetup above (owner bit 4); RX2 has its own copy of the logic.
    static constexpr int kDigitalRxOwnerTextModes = 4;
    std::atomic<bool> _textUseRx2{false};
    bool _textAutoSetup = true;
    int _textSetupRx = 0;                          // 0 = nothing set up, 1 = RX1, 2 = RX2: the receiver that is set up now
    QComboBox* _textRxCombos[2] = {nullptr, nullptr};   // the Receiver choice on the RTTY / PSK tab and on the SSTV tab (kept in step)
    QCheckBox* _textAutoSetupChecks[2] = {nullptr, nullptr};
    void SetTextModeReceiver(bool useRx2);
    void SetTextModeAutoSetup(bool on);
    void ApplyTextModeReceiverSetup();
    void RestoreTextModeSetupAfterCrash();
    void TuneTextModeToCallingFrequency();
    void TuneSstvToBand(int bandIndex);   // 0 = 80 m ... 4 = 10 m: the chosen receiver goes to that band's SSTV frequency, in the sideband SSTV uses there
    // Scanning the SSTV bands (2026-11-03): steps the chosen receiver through the ticked bands, staying on each for the dwell time, and staying put while a
    // picture is arriving. Never remembered as on, and never while transmitting.
    void SetSstvScan(bool on, int dwellSeconds, int bandMask);
    void SstvScanTick();
    QTimer* _sstvScanTimer = nullptr;
    bool _sstvScanOn = false;
    int _sstvScanDwellSeconds = 20;
    int _sstvScanMask = 0x1F;                    // bit 0 = 80 m ... bit 4 = 10 m
    int _sstvScanCurrent = -1;                   // the band the receiver was last put on by the scan or the Tune button (-1 = none yet)
    qint64 _sstvScanMovedAtMs = 0;
    [[nodiscard]] QList<QCheckBox*> DigitalRx2FilterBoxes() const;
    [[nodiscard]] QList<QCheckBox*> DigitalRxFilterBoxes() const;
    QCheckBox* _freeDvAutoEnableCheck = nullptr;
    QComboBox* _freeDvModeCombo = nullptr; // one item today (FreeDV 1600) - present so a future mode is an item add, not a schema change
    QDoubleSpinBox* _freeDvTxLevelSpin = nullptr; // dB, -> FreeDvEncoder::SetOutputGain - the sole TX level control while FreeDV is active
    QLabel* _clockLabel = nullptr; // UTC and local time on the main panel
    QMenuBar* _menuBar = nullptr;
    QLabel* _freeDvReporterSyncLabel = nullptr; // decoder lock, on the FreeDV Reporter window
    void SetFreeDvReporterStatusText(const QString& text);
    QLabel* _freeDvReporterSnrLabel = nullptr;
    // Settings tab pages ApplyFreeDvTxStageOverrides greys out while FreeDV
    // is active (SettingsWindow::BuildUi/BuildTxTab/BuildTxProcessingTab) -
    // editing either while FreeDV is transmitting would silently re-push a
    // value the override just forced off/unity, corrupting the modem
    // waveform. voice finishing is nested inside the TX Processing page
    // (BuildTxFinishTab), so one tab covers both.
    QTabWidget* _settingsTabs = nullptr;
    QWidget* _txSettingsTabPage = nullptr;
    QWidget* _txProcessingSettingsTabPage = nullptr;
    QWidget* _txFinishSettingsTabPage = nullptr;

    // FreeDV Reporter (qso.freedv.org), 2026-09-15 - live station-activity
    // table + click-to-tune (same TouchTuneToFrequencyMhz path DX Cluster/
    // Coverage Map spots already use), plus optionally reporting this
    // station's own frequency/TX state - see freedv_reporter_client.hpp's
    // own remarks for the real protocol. _freeDvReporterReportActivityCheck
    // is the "or view-only" half of that: unchecked, the client still
    // connects and shows every other station (role "view" in the real
    // protocol), it just never publishes this station's own callsign/grid/
    // frequency.
    std::unique_ptr<hl2::freedv::FreeDvReporterClient> _freeDvReporterClient;
    QLineEdit* _freeDvReporterCallsignEdit = nullptr;
    QLineEdit* _freeDvReporterGridSquareEdit = nullptr;
    QCheckBox* _freeDvReporterEnabledCheck = nullptr;
    QCheckBox* _freeDvReporterReportActivityCheck = nullptr;
    QCheckBox* _freeDvAutoTuneCheck = nullptr;          // tune to a station when it starts transmitting
    QCheckBox* _freeDvAutoTuneAnyBandCheck = nullptr;   // ... on other bands too
    QCheckBox* _freeDvFollowModeCheck = nullptr;        // switch the FreeDV version to the one the station uses
    void FollowFreeDvStationMode(const QString& reporterMode, bool chosenByHand = false);
    hl2::gui::FreeDvAutoTune _freeDvAutoTune;
    void AutoTuneToFreeDvStation(const hl2::freedv::FreeDvReporterStation& station);
    QLabel* _freeDvReporterStatusLabel = nullptr;
    QTableWidget* _freeDvReporterTable = nullptr;
    quint64 _digitalDecodeCount = 0;     // decodes since the program started, and FreeDV Reporter news: the lists that show them flash as these go up
    quint64 _freeDvReporterNews = 0;
    qint64 _freeDvReporterQuietUntilMs = 0;   // just after connecting, the stations already there are not news
    QHash<QString, int> _hudFreeDvIds;   // the FreeDV Reporter HUD list: a stable number per station (its sid) handed back when a row is clicked
    QHash<int, QString> _hudFreeDvSids;
    int _hudFreeDvNextId = 0;
    int _freeDvHudSort = -1;      // FreeDvSortOrder of the HUD list, -1 = not read from the settings yet
    int _freeDvWindowSort = -1;   // the same for the Reporter window
    QTimer* _freeDvReporterPollTimer = nullptr;
    // Last frequency/TX state actually sent, so PollFreeDvReporterState only
    // emits freq_change/tx_report on a real change, not every poll tick.
    uint64_t _freeDvReporterLastReportedHz = 0;
    bool _freeDvReporterLastReportedTx = false;

    void OnFreeDvReporterSettingsChanged();
    void OnFreeDvReporterConnectionStateChanged(bool connected);
    void OnFreeDvReporterStationUpdated(const hl2::freedv::FreeDvReporterStation& station);
    void OnFreeDvReporterStationRemoved(const QString& sid);
    void OnFreeDvReporterTableDoubleClicked(int row, int column);
    // Polls current frequency/PTT state every 2s and reports a change to
    // the network, rather than hooking every individual frequency-change
    // call site (VFO knob, band select, spot click, VFO favorites, TCI...)
    // - real FreeDV GUI itself reports on a similar cadence, not per
    // micro-event, so a couple of seconds of latency here is normal for
    // this kind of spotting network, not a shortcut.
    void PollFreeDvReporterState();

    // Exclusive In/Out mode, 2026-08-17 (real reference fields
    // VAC1_Exclusive_In/VAC1_Exclusive_Out) - opens the VAC output/input
    // WASAPI stream in EXCLUSIVE mode instead of the default SHARED mode.
    // Real Windows Core Audio distinction: exclusive mode gives this app
    // sole ownership of the device (lower latency, but no other app can
    // use it simultaneously, and opening fails outright if another app
    // already holds it exclusively) - see WasapiPlayer/WasapiCapture's
    // own constructor remarks for how this gets threaded through.
    QCheckBox* _vacExclusiveOutCheck = nullptr;
    QCheckBox* _vacExclusiveInCheck = nullptr;

    // Direct I/Q, 2026-08-21 (real reference fields VAC1_IQ_Output/
    // VAC1_IQ_Swap/VAC1_RX2, `Audio.VACOutputIQ`/`_swap_iq_vac1`/
    // `VACUseRX2` in the real console.cs/audio.cs - fetched directly from
    // a known-good reference implementation, no local clone existed on this machine).
    // A genuinely different signal than the normal demodulated-audio VAC
    // path above: routes the RECEIVER'S OWN RAW WIRE-RATE complex
    // baseband (this app's own `in.I`/`in.Q` fed into RxChannel::Process,
    // the SAME tap point the spectrum analyzer reads - NOT the
    // demodulated `out.I` the normal VAC/speaker path uses) as a
    // genuinely independent two-channel stream, for external panadapter/
    // digital-mode software that wants raw I/Q rather than demodulated
    // audio. Requires WasapiPlayer's own sourceChannels=2 extension (see
    // its own header remarks) - _vacPlayer gets constructed with
    // RxWireSampleRate/2-channel instead of SampleRate/mono when this is
    // checked, and fed via EnqueueInterleaved instead of Enqueue. Read
    // once at connect time, same as every other VAC checkbox here -
    // toggling while connected has no effect until the next Connect
    // (matches _vacEnabledCheck's own established precedent).
    QCheckBox* _vacDirectIqCheck = nullptr;
    // I/channel-0 vs Q/channel-1 swap - some external software expects
    // the opposite polarity from this app's own real wire convention.
    QCheckBox* _vacSwapIqCheck = nullptr;
    // Sources this VAC's Direct I/Q from RX2's own raw wire I/Q instead
    // of RX1's - independent per-VAC choice, matches real reference
    // (VACUseRX2/VAC2UseRX2 are two separate real properties, either VAC
    // can independently point at either receiver). Meaningless (and
    // disabled in the UI) unless RX2 itself is enabled.
    QCheckBox* _vacUseRx2Check = nullptr;
    void PopulateVacDeviceCombos();

    // VAC2, 2026-08-07 - a SECOND, independent VAC path, real reference
    // feature confirmed live: the running reference session showed VAC2
    // genuinely active (real-time non-zero ring-buffer traffic) even
    // though its saved-profile data looked unconfigured - a case of live
    // state disagreeing with saved defaults, resolved by trusting the
    // live state per this session's own established precedent. Real
    // live VAC2 config differs from VAC1's own: generic Windows default
    // devices (not a dedicated hardware pair), TX Gain=0dB (unity, not
    // VAC1's +13dB), and tied to a known-good reference implementation's own real `chkVAC2onSplit`
    // feature (see the Split members below and OnSplitToggled's own
    // remarks for the real auto-enable link - confirmed via the live
    // database that Split itself was OFF while VAC2 was still actively
    // flowing, meaning this is a one-way "Split turning on also turns
    // VAC2 on" convenience trigger, not a strict "only while Split is
    // engaged" gate). Same architecture as VAC1 throughout - device
    // combos, gains, WasapiPlayer/Capture pair - literally duplicated,
    // not a shared/generalized implementation, matching this app's own
    // established "don't build an abstraction for exactly two real
    // instances" discipline.
    QCheckBox* _vac2EnabledCheck = nullptr;
    QComboBox* _vac2OutputCombo = nullptr;
    QComboBox* _vac2InputCombo = nullptr;
    QDoubleSpinBox* _vac2RxGainSpin = nullptr;
    QDoubleSpinBox* _vac2TxGainSpin = nullptr;
    // Buffer Size RX2 - see VAC1's own _vacBufferMsSpin remarks.
    QSpinBox* _vac2BufferMsSpin = nullptr;
    // Same real reference fields as VAC1's own (VAC2_Auto_On, VAC2_Exclusive_In/Out) - see _vacAutoEnableCheck/_vacExclusiveOutCheck/_vacExclusiveInCheck's own remarks.
    QCheckBox* _vac2AutoEnableCheck = nullptr;
    QCheckBox* _vac2ExclusiveOutCheck = nullptr;
    QCheckBox* _vac2ExclusiveInCheck = nullptr;
    // Direct I/Q - see VAC1's own _vacDirectIqCheck/_vacSwapIqCheck/
    // _vacUseRx2Check remarks. real reference fields VAC2_IQ_Output/
    // VAC2_IQ_Swap/VAC2_RX2.
    QCheckBox* _vac2DirectIqCheck = nullptr;
    QCheckBox* _vac2SwapIqCheck = nullptr;
    QCheckBox* _vac2UseRx2Check = nullptr;
    void PopulateVac2DeviceCombos();

    // Radio/DSP/audio state - all null until a successful connect.
    std::unique_ptr<hl2::gui::RadioLink> _session;
    std::unique_ptr<hl2::wdsp::RxChannel> _rx;
    // RX output limiter, 2026-08-16 - see PeakLimiter's own header remarks
    // for the full user-reported/instrumentation-confirmed clipping story.
    // One instance per receiver (own persistent gain-envelope state, never
    // shared between RX1/RX2).
    std::unique_ptr<hl2::audio::PeakLimiter> _rxLimiter;
    void ApplyDfnTuning(int rx);                 // the saved DFN dials, to that receiver's noise reduction
    hl2::audio::StreamDenoiser _rxDenoiser[2];   // RX1, RX2
    std::atomic<int> _rxDenoiseMode[2]{static_cast<int>(hl2::wdsp::RxMode::Usb), static_cast<int>(hl2::wdsp::RxMode::Usb)};
    void OnRxDenoiserChanged(int rx);   // 0 = RX1, 1 = RX2
    void OnAgcSpeedPicked(int rx);                     // each AGC speed keeps its own decay and hang times
    int _agcTimesSpeed[2]{0, 0};                       // the speed whose times are in the two boxes now
    int _rxDenoiserKind[2]{0, 0};                      // 0 none, 1 NR3, 2 DFN, 3 NR4: what each receiver is running
    // RNNoise on the microphone (user, 2026-12-13), ahead of the room-noise reducer; off unless ticked.
    hl2::audio::StreamDenoiser _txRnnoise;
    hl2::audio::NoiseCutLevel _micCut;                  // what both microphone noise reductions take out together
    std::atomic<qint64> _micEffectsAtMs{0};             // when microphone audio last went through the effects
    std::atomic<bool> _micOn{true};                     // the "Mic:" box, for the TX DSP thread: off, its meters show nothing
    QCheckBox* _txRnnoiseCheck = nullptr;
    bool _micWizardBackupRnnoise = false;
    void OnTxRnnoiseChanged();
    EffectMetersWindow* _effectMeters = nullptr;
    void ShowEffectMeters();
    void ShowSystemMonitor();
    [[nodiscard]] hl2::gui::RadioTraffic RadioTrafficNow();
    void ShowCrossNeedleMeter();
    [[nodiscard]] hl2::gui::CrossNeedlePower CrossNeedleNow();
    [[nodiscard]] std::vector<hl2::gui::EffectMeterSource> EffectMeterSources();   // for the window and the HUD
    [[nodiscard]] hl2::gui::InterfacePanelHooks InterfacePanelSources(hl2::gui::PanelStyle style, std::function<int()> receiver);   // the audio interface panel HUDs
    std::unique_ptr<hl2::wdsp::TxChannel> _tx;
    // voice-finishing chain, 2026-08-29 - native, from-scratch TX processing
    // (gate/EQ/de-esser/auto-leveler/multiband compressor/reverb) that
    // runs in TxDspLoop right before _tx->Process(chunk). Unlike _tx
    // (WDSP-backed, only exists once connected), this is a plain member
    // constructed at app launch - it has no hardware/session dependency
    // at all, so its settings can be configured before ever connecting.
    // Constructed with SampleRate directly - see that constant's own
    // remarks just below for why it's safe to reference here despite
    // being declared later in this same class (NSDMIs see the complete
    // class regardless of textual member order).
    hl2::audio::TxFinishingChain _txFinishingChain{SampleRate};
    // Live band levels of the transmit audio for the animated TX Graphic EQ (2026-10-10); measured only while that view is visible.
    hl2::audio::BandLevelMeter _txBandLevels{SampleRate, std::vector<double>(kTxEqFrequenciesHz.begin(), kTxEqFrequenciesHz.end())};
    std::atomic<bool> _txBandLevelsWanted{false};
    // Transmit noise reduction (2026-10-09): takes the room noise out of the microphone audio ahead of the finishing chain and the rest of the
    // TX chain, using the noise profile the TX Mic Wizard learned. See tx_noise_reducer.hpp.
    hl2::audio::NoiseReducer _txNoiseReducer;
    QCheckBox* _txNoiseReductionCheck = nullptr;
    QDoubleSpinBox* _txNoiseReductionDepthSpin = nullptr;
    QLabel* _txNoiseReductionStatus = nullptr;
    bool _micWizardBackupNrEnabled = false;
    bool _micWizardBackupDeEsserEnabled = false;
    bool _micWizardBackupExciterEnabled = false;
    bool _micWizardExciterHeld = false;   // switched off by a wizard run that is still recording
    void RestoreMicWizardExciter();
    double _micWizardBackupDeEsserThreshold = -24.0;
    double _micWizardBackupNrDepth = 12.0;
    QByteArray _micWizardBackupNrProfile;

    // TX spectrum, 2026-08-16 (user: "No TX spectrum analyzer exists in
    // this app at all — address that", matching a known-good reference implementation's own real
    // Display > TX panel). disp=2 - a THIRD unique index in the same
    // dMAX_DISPLAYS=72 space as RX1's disp=0/RX2's disp=1 above/below,
    // never reused. Fed from _tx->Process()'s own real out.I/out.Q
    // (TXA's complex-baseband output, the exact same tap point RX
    // Feed()s its own RxChannel::Process output from - see the mic-
    // capture callback's own remarks in main_window.cpp) - genuinely the
    // TRANSMITTED signal's own spectrum, not a re-analysis of the raw
    // mic input. sampleRate=SampleRate (48000, this app's real TX DSP
    // rate - TxChannel is constructed against SampleRate, NOT
    // RxWireSampleRate, see _tx's own construction call). fftSize=16384
    // deliberately chosen to match the reference implementation's real TX bin width (2.930Hz,
    // reference_thetis_display_rx1_panel_20260816 memory) computed
    // against THIS app's own real 48kHz TX rate (48000/16384=2.9297Hz) -
    // NOT a blind copy of a known-good reference implementation's own raw "32768" FFT-size number, which
    // was computed against a known-good reference implementation's own different internal TX DSP rate
    // (its real bin width implies ~96kHz there) - matching the actual
    // Hz/bin resolution is the correct comparison, not the raw FFT size.
    // bufferSize=TxBufferSize (64) - Feed()'d once per mic-capture
    // callback, same per-call granularity _tx->Process() itself already
    // runs at (WDSP's own analyzer accumulates internally across many
    // small Feed() calls up to fftSize, same as RX's own usage).
    std::unique_ptr<hl2::wdsp::SpectrumAnalyzer> _txSpectrumAnalyzer;

    std::unique_ptr<hl2::wdsp::SpectrumAnalyzer> _spectrumAnalyzer;
    std::unique_ptr<hl2::audio::WasapiPlayer> _player;
    std::unique_ptr<hl2::audio::WasapiCapture> _capture;

    // ASIO device support, 2026-08-16 (user: "go ahead and wire it up" -
    // see asio_device.hpp's own remarks for the full WDSP-compliance
    // reasoning). Mutually exclusive with _player/_capture, never both at
    // once - ASIO is one duplex device covering the same roles those two
    // separate WASAPI objects cover, chosen at Connect time by
    // ConnectWorker() based on the "audio/useAsio" setting (Settings >
    // Audio). Every call site that used to unconditionally reach through
    // _player now goes through EnqueueRxPlayback/SetRxPlaybackVolume
    // below instead, which route to whichever of the two is actually
    // active - _capture's own callback lambda is shared verbatim between
    // both backends (see ConnectWorker's own remarks), so nothing about
    // the TX audio chain itself changes based on which backend is live.
    std::unique_ptr<hl2::audio::AsioDuplexDevice> _asioDevice;
    void EnqueueRxPlayback(std::span<const float> samples);
    void SetRxPlaybackVolume(float volume);

    std::thread _connectThread;
    std::atomic<bool> _connectWorkerDone{true};   // false while ConnectWorker runs; Disconnect waits on it WITH events pumping (the worker hops to the GUI thread)

    std::atomic<int> _connectGeneration{0};   // Disconnect moves it on, so a "connected" still waiting in the queue is ignored
    int _connectedRadioType = 0;   // radio/type as it was when Connect was last pressed
    // Last-used frequency restore, 2026-08-16 (user: "have the radio when
    // the app is closed down and later loaded that it defaults back to the
    // last used frequency") - set on the GUI thread in OnConnectClicked()
    // (a plain read of _frequencyEdit's already-restored startup value, see
    // ReceiverPanel::BuildUiRx1's own remarks) BEFORE _connectThread is
    // spawned, then read by ConnectWorker() on that background thread.
    // Deliberately a plain uint32_t, not a direct _frequencyEdit read from
    // the worker thread - Qt widgets aren't thread-safe to touch off the
    // GUI thread, which is also why SyncTxFrequency's old hardcoded
    // 14'074'000 literal existed in the first place.
    uint32_t _pendingConnectFrequencyHz = 14'074'000;

    // RX2 - a real second receiver, 2026-08-13. SAFETY-CRITICAL: constructed
    // at WDSP channel index 2 (see ConnectWorker's own RX2 remarks) - NEVER
    // 1, which is TX's own channel AND (unlike RX1/RX2) also TX's DEXP id
    // in WDSP's separate, unchecked pdexp[4] id space (docs/architecture.md:
    // 2806-2841, third_party/wdsp/Source/dexp.c). No _capture2/_tx2 - RX2 is
    // RX-only, there is no second TX chain (TX audio stays frozen/single).
    // RX2 spectrum, 2026-08-14 - the scope trim noted above is now lifted:
    // disp=1 (RX1's own analyzer already owns disp=0 - see
    // SpectrumAnalyzer's own remarks, a separate index space from RX/TX
    // channel indices, dMAX_DISPLAYS=72 in WDSP so plenty of room).
    std::unique_ptr<hl2::wdsp::SpectrumAnalyzer> _spectrumAnalyzer2;
    std::unique_ptr<hl2::wdsp::RxChannel> _rx2;
    // RX2's own limiter - see _rxLimiter's own remarks just above.
    std::unique_ptr<hl2::audio::PeakLimiter> _rx2Limiter;
    // Guards _player2 itself (construct/reset/read), 2026-08-23 - needed
    // once OnRx2EnabledToggled started opening/closing this live while
    // connected (see that method's own remarks): that runs on the GUI
    // thread, while the background receive loop's own `if (_player2)
    // _player2->Enqueue(...)` (ConnectWorker) can run concurrently - a
    // real data race on the unique_ptr itself, not just what it points to.
    // Same per-resource dedicated-mutex idiom as _vacMixMutex/
    // _vac2MixMutex above.
    std::mutex _player2Mutex;
    std::unique_ptr<hl2::audio::WasapiPlayer> _player2;

    // RX2 accumulate-then-process state - same reasoning as _rxAccumI/
    // _rxAccumQ's own remarks just below, a genuinely separate/parallel
    // pair (RX2's own incoming multi-receiver sample batches don't share
    // RX1's accumulation buffer).
    std::vector<float> _rx2AccumI, _rx2AccumQ;

    // VAC audio state, 2026-08-07 - null/empty unless VAC is enabled at
    // connect time (see ConnectWorker's own VAC remarks). _vacRxGainLinear/
    // _vacTxGainLinear are atomics (not read straight from the GUI-thread
    // spinboxes) because they're read from two DIFFERENT background
    // threads each (RadioSession's own IO thread for RX gain, the main
    // mic WasapiCapture's own callback thread for TX gain) - same
    // cross-thread-primitive-value discipline _pttEngaged already uses
    // elsewhere in this file. _vacLatestTxChunk is the VAC capture
    // thread's own most-recently-received chunk, mixed into the main mic
    // capture's own callback (see that callback's own remarks) - the two
    // captures run on independent hardware clocks/threads with no sample-
    // accurate sync, so this is a simple "mix in whatever's freshest"
    // design, not perfectly phase-locked - a real, acceptable
    // simplification matching how actual separate USB audio interfaces
    // aren't millisecond-synchronized either.
    std::unique_ptr<hl2::audio::WasapiPlayer> _vacPlayer;
    std::unique_ptr<hl2::audio::WasapiCapture> _vacCapture;
    std::atomic<double> _vacRxGainLinear{1.0};
    std::atomic<double> _vacTxGainLinear{1.0};
    std::mutex _vacMixMutex;
    std::vector<float> _vacLatestTxChunk;

    // VAC2 audio state - same treatment as VAC1's own state directly
    // above, a genuinely separate/parallel instance, not a shared one.
    std::unique_ptr<hl2::audio::WasapiPlayer> _vac2Player;
    std::unique_ptr<hl2::audio::WasapiCapture> _vac2Capture;
    std::atomic<double> _vac2RxGainLinear{1.0};
    std::atomic<double> _vac2TxGainLinear{1.0};
    std::mutex _vac2MixMutex;
    std::vector<float> _vac2LatestTxChunk;

    // Snapshot of VAC Direct I/Q routing settings, taken once at Connect -
    // same "applies next Connect" convention as every other VAC setting
    // (see ConnectWorker's own VAC remarks). Moved out of ConnectWorker's
    // own local variables into members, 2026-09-09, purely so
    // ProcessReceivedSamples can be a real member function instead of an
    // inline lambda capturing them by value - values/semantics unchanged,
    // never rewritten outside ConnectWorker.
    bool _vacDirectIqSnapshot = false;
    bool _vacSwapIqSnapshot = false;
    bool _vacUseRx2Snapshot = false;
    bool _vac2DirectIqSnapshot = false;
    bool _vac2SwapIqSnapshot = false;
    bool _vac2UseRx2Snapshot = false;

    // Guards UI-thread access to _rx/_tx/_player/_capture/_session: those
    // members are CONSTRUCTED on the background _connectThread (see
    // ConnectWorker), while OnMeterTimerTick reads them from the UI
    // thread on an unconditional 100ms QTimer tick - not gated by widget
    // enabled-state like the other slots are. Only ever written on the UI
    // thread (true at the end of OnConnected, false at the start of
    // Disconnect) - the actual cross-thread safety comes from
    // QMetaObject::invokeMethod's own queued-connection delivery, which
    // provides a happens-before edge between everything ConnectWorker
    // wrote before posting OnConnected and OnConnected itself running on
    // the UI thread; this flag just ensures OnMeterTimerTick never reads
    // the pointers before that edge exists.
    bool _connected = false;

    // Guards RestoreWindowLayout() so showEvent() only calls it once - see
    // showEvent's own declaration remarks just above (this header) for why
    // it's called from there at all rather than the constructor.
    bool _windowLayoutRestored = false;
    bool _controlBarShaped = false;   // the window was last sized as a bar, see FitControlBar

    // Distinguishes a real user-initiated Connect click from
    // AutoConnectHardware's own silent startup attempt - both share the
    // exact same OnConnectClicked/ConnectWorker/OnConnectFailed path (see
    // AutoConnectHardware's own remarks), so this is the only way
    // OnConnectFailed can tell them apart. Only ever read/written on the UI
    // thread. See OnConnectFailed's own remarks for why this exists.
    bool _autoConnecting = false;

    // RX accumulate-then-process state - only ever touched from
    // RadioSession's own background callback thread, see
    // radio_smoke_test's own identical pattern for why this accumulation
    // step exists (a single incoming Metis frame's 126 samples isn't a
    // clean multiple of RxBufferSize).
    std::vector<float> _rxAccumI, _rxAccumQ;
    // Process()/VAC scratch buffers, 2026-09-13 perf fix - reused across
    // calls via RxChannel::ProcessInto and manual resize/assign instead of
    // a fresh IqBuffers/vector allocated every buffer (~every 21ms per
    // receiver, doubled with RX2 active) - see ProcessInto's own header
    // remarks (wdsp_channel.hpp) for why this is safe (resize/assign don't
    // reallocate once a buffer already has sufficient capacity from a
    // prior call). Same "only touched from RadioSession's own background
    // callback thread" scope as _rxAccumI/_rxAccumQ above, so no extra
    // synchronization needed. VAC1/VAC2 interleave scratch is shared
    // between the RX1-sourced and RX2-sourced Direct I/Q feed sites for a
    // given VAC (ProcessReceivedSamples, main_window.cpp) - only one of
    // those two code paths ever runs per tick for a given VAC (mutually
    // exclusive on _vacUseRx2Snapshot/_vac2UseRx2Snapshot), so there's
    // never a concurrent-use conflict over the shared buffer.
    hl2::wdsp::IqBuffers _rxInScratch, _rxOutScratch;
    hl2::wdsp::IqBuffers _rx2InScratch, _rx2OutScratch;
    std::vector<float> _vacInterleavedScratch, _vac2InterleavedScratch;
    std::vector<float> _vacGainedScratch, _vac2GainedScratch;
    static constexpr int SampleRate = 48000; // audio/DSP rate - TX, RX demod/playback, mic capture. NOT the RX wire rate, see RxWireSampleRate.
    // TX Mic Wizard recording length, 2026-09-01, ADAPTIVE since 2026-09-27
    // ("ROUND 2" - see TxMicWizardWindow's own header remarks) - used to be
    // a single fixed 6s target; now kMicWizardMinRecordSeconds is only the
    // FLOOR (OnMicWizardAdaptiveRecordingTick keeps going past it while
    // hl2::audio::ShouldExtendRecording says the content so far isn't
    // enough yet), and kMicWizardMaxRecordSeconds is the agreed hard cap -
    // also the mic-capture callback's own safety bound (a stuck/forgotten
    // recording still can't grow unbounded, same original purpose this
    // constant always served, just resized to the new cap). Public-ish via
    // friend access (TxMicWizardWindow) rather than duplicated as a second,
    // separately-hardcoded copy in that window's own UI code - one source
    // of truth for a number both sides need to agree on.
    static constexpr size_t kMicWizardMaxSamples = static_cast<size_t>(SampleRate) * 30;
    static constexpr size_t kVoiceKeyerMaxRecordSamples = static_cast<size_t>(SampleRate) * 30; // 30s hard safety cap (a clip can be stopped sooner) - see _voiceKeyerRecording's own remarks above
    // RX wire (DDC) sample rate, 2026-08-04 - real live reference config
    // (Setup > General > F/W Set: "RX1/RX2 Sample Rate: 192000") - per the
    // user's own confirmation, this is NOT an audio rate (RX/TX audio DSP
    // stays 48000, per RadioChannel's own remarks) - it widens the raw
    // I/Q bandwidth available to the SPECTRUM/WATERFALL display (~±24kHz
    // around the tuned frequency at 48kHz vs ~±96kHz at 192kHz). WDSP's
    // own built-in ratio-based resampler (third_party/wdsp/Source/
    // channel.c's pre_main_build, confirmed by direct source read) already
    // supports an input rate that differs from the internal DSP rate, so
    // RxChannel::Process can be fed the full 192kHz-rate raw I/Q directly
    // - WDSP itself decimates it down to 48kHz for demod, no manual
    // resampling code needed here.
    static constexpr int RxWireSampleRate = 192000;
    // Raw wire-rate samples per RxChannel::Process()/SpectrumAnalyzer::Feed()
    // call - 4096 = 1024 * (192000/48000), chosen to preserve the exact
    // same ~21.3ms real-time cadence per call this project has always used
    // (was 1024 samples @ 48000Hz; WDSP's own out_size formula then
    // derives RxChannel's own 1024-sample, 48kHz-rate OUTPUT chunk size
    // automatically from this and AudioSampleRate - see RxChannel's own
    // remarks).
    static constexpr int RxBufferSize = 4096;
    static constexpr int TxBufferSize = 64;
    static constexpr int TxDspSize = 4096;  // deliberately separate from TxBufferSize, see TxChannel's own remarks
    // Settings > Receive > DSP Buffer Size/Filter Size as chosen when Connect was clicked (read on the GUI thread, used by
    // ConnectWorker before any audio flows - the only moment these are safe to change, see OnDspSettingsChanged's remarks).
    // A buffer of 0 means "leave WDSP's own size alone": the combos show the factory default (64) but the channels really
    // run at RxBufferSize/TxDspSize, so only a value the operator has changed away from the default is applied.
    struct DspConnectSettings {
        int rxBuffer = 0;
        int rxTaps = 4096;
        int rx2Buffer = 0;
        int rx2Taps = 4096;
        int txBuffer = 0;
        int txTaps = 0; // 0 = leave as is
        int spectrumPixels = 1280;   // RX1/RX2 spectrum and waterfall width in pixels (the widest screen), read on the GUI thread
    };
    DspConnectSettings _dspConnect;
    // TX Monitor batch size, 2026-08-09 - see the Enqueue call site's own
    // remarks (main_window.cpp) for why this is its OWN, smaller constant
    // rather than reusing RxBufferSize above. 512 is a proven batch
    // size/latency (~10.7ms) - RxBufferSize
    // here is 8x bigger (4096 vs 512) for
    // reasons unrelated to TX Monitor, and reusing it for TX Monitor's own
    // batching added ~85ms of self-monitoring delay, not just ~10.7ms.
    static constexpr int TxMonitorChunkSize = 512;

    // RX front-end gain baseline, 2026-08-25 - real hardware gain fix,
    // cross-checked against another SDR project, this
    // project's own hardware-confirmed-working reference on the SAME
    // HL2 - per the user's own standing instruction, now the PRIMARY
    // reference for anything meter/gain-related, not the other one). Register 0x0a full-range mode's real AD9866
    // encoding (command_control_frame.hpp's own SetRxGainFullRange
    // remarks, independently verified against the official protocol
    // wiki): `gainValue - 12 = real dB`, range -12dB (gainValue=0) to
    // +48dB (gainValue=60) - the SAME hardware, so the SAME formula in
    // both apps, confirmed by reading that other project's own real hl2_stream.h
    // (`lnaGainDb` Q_PROPERTY doc comment: "Range −12…+48; C4 = 0x40 |
    // ((dB+12)&0x3F)"). that other project's own real, hardware-tuned DEFAULT
    // operating point is +31dB actual gain ("that project's old
    // practical-max set point", lnaGainDb_{31} in hl2_stream.h). This app ran +31dB
    // (08-25 through 09-11) to fix "local stations a lot lower in
    // signal than normal" at the cost of RX noise floor being audibly
    // worse than the main reference implementation. 09-11/12 A/B (live, via Step Attenuate as a
    // no-rebuild dial): user confirmed +19dB - that reference implementation's own real
    // operating point, and this app's own pre-08-25 default - sounds
    // better (lower noise), so it's back to the permanent baseline.
    // If "local stations too quiet" resurfaces, that's the tradeoff to
    // revisit, not a new bug. kRxGainValueDb12 encodes the AD9866's own
    // fixed +12dB register-to-dB offset (not this app's choice, the
    // hardware's), so `kRxGainBaseline - kRxGainValueDb12 = 19`.
    static constexpr int kRxGainValueDb12 = 12;
    static constexpr int kRxGainBaseline = 19 + kRxGainValueDb12; // gainValue=31 -> +19dB real, matches a known-good reference implementation's own baseline

    // TX sending path - code-complete, NOT YET hardware-verified (see
    // class remarks). Only ever driven while _pttEngaged is true.
    hl2::protocol::TxFrameSender _txFrameSender;
    std::mutex _txFrameSenderMutex;
    std::thread _txSenderThread;
    std::atomic<bool> _pttEngaged{false};
    std::atomic<bool> _stoppingTxSender{false};
    // Real bug fix, 2026-08-27 (user-reported: TX release burst STILL
    // there, live-reconfirmed after the 08-24 down-slew fix had already
    // shipped) - the 2026-08-25 TxDspLoop rewrite silently defeated that
    // fix: TxDspLoop now runs continuously regardless of PTT (so the mic
    // meter stays live), gated only at the send step by _pttEngaged/
    // _tuning/_twoTone. Every key-up path used to flip its own gate flag
    // false BEFORE calling TxChannel::Stop()'s own blocking down-slew -
    // so the faded tail WDSP computed WHILE that call blocked (TxDspLoop
    // keeps calling Process() throughout, since it never stops) got
    // silently dropped by that same now-false gate before ever reaching
    // _txFrameSender. The radio still saw a hard, unfaded cutoff even
    // though WDSP genuinely produced a real fade internally. Fix: hold
    // this flag true for exactly the Stop() call's own blocking duration
    // (set true immediately before, false immediately after, in every
    // key-up path), ORed into TxDspLoop's own send-gate alongside
    // _pttEngaged/_tuning/_twoTone - see TxDspLoop's own remarks.
    std::atomic<bool> _txFadingOut{false};
    QElapsedTimer _sinceUnkey;   // GUI thread: restarted as each PTT, TUNE or two-tone transmission is unkeyed

    // TX DSP pump thread, 2026-08-25 - real architecture fix, replacing
    // the old "call TxChannel::Process() directly on the WASAPI/ASIO
    // mic-capture driver callback thread" design. See TxChannel's own
    // constructor remarks (wdsp_tx_channel.hpp/.cpp, bfo=1) for the full
    // root-cause story: fexchange2 now BLOCKS until real output is
    // ready rather than ever returning a placeholder gap, which means
    // it must never be called from the audio driver's own callback
    // thread (a transient WDSP hiccup would stall the driver itself).
    // Cross-checked against another SDR project's own real, hardware-confirmed
    // architecture (N8SDR1/another SDR project) - mic audio arrives via a thin
    // driver-thread producer, gets handed off, and only a SEPARATE
    // dedicated pump thread ("cm_main TX" in that other project's own real console
    // port) ever calls into the blocking WDSP exchange. TxDspLoop is
    // this project's own equivalent: the mic-capture callback
    // (ConnectAsync's own micCaptureCallback lambda) now only computes
    // VOX level + VAC mixing (cheap, must stay on the driver thread) and
    // pushes the resulting mono mic chunk into _txDspQueue; TxDspLoop
    // owns everything downstream of TxChannel::Process itself (wire
    // packing into _txFrameSender, TX spectrum feed, TX Monitor) -
    // exactly the code this callback used to run inline. Runs
    // continuously from CONNECT to DISCONNECT (started right after _tx
    // is constructed, stopped right before _tx is destroyed) - NOT tied
    // to PTT/TUNE/2-Tone engagement, matching TxChannel::Process's own
    // pre-existing "always running so the mic meter stays live" design
    // (see the old callback's own remarks, still true) - only the
    // wire-send/spectrum-feed/monitor steps inside TxDspLoop itself
    // stay gated on _pttEngaged/_tuning/_twoTone, same as before.
    std::deque<std::vector<float>> _txDspQueue;
    std::mutex _txDspQueueMutex;
    std::condition_variable _txDspQueueCv;
    std::thread _txDspThread;
    std::atomic<bool> _stoppingTxDsp{false};

    // FreeDV RX decode pump thread, 2026-09-04 - same architecture, and
    // the same reason, as _txDspQueue/_txDspThread just above: RxChannel's
    // own callback runs on RadioSession's asio io thread
    // (radio_session.hpp's own _ioThread), which pumps the wire socket
    // and must never be blocked by codec2's demodulator. Bounded (unlike
    // _txDspQueue) - see FreeDvRxLoop's own remarks for why: the mic
    // driver is rate-locked to WDSP so the TX queue self-limits, but the
    // FreeDV decoder has no equivalent guarantee during sync acquisition
    // or a CPU spike, so this drops oldest-first on overflow instead.
    std::deque<std::vector<float>> _freeDvRxQueue;
    std::mutex _freeDvRxQueueMutex;
    std::condition_variable _freeDvRxQueueCv;
    std::thread _freeDvRxThread;
    std::atomic<bool> _stoppingFreeDvRx{false};
    static constexpr size_t kFreeDvRxQueueMaxChunks = 32; // ~680ms at 1024 samples/48kHz
    std::atomic<uint64_t> _freeDvRxDroppedChunks{0};

    // IVoiceDecoder/IVoiceEncoder (freedv_modem.hpp), not the concrete
    // FreeDvDecoder/FreeDvEncoder types - RADE V1 (rade_codec.hpp) is the
    // other real implementation, chosen at construction time by
    // _freeDvModeCombo's own current selection (see the FreeDvRxLoop/
    // TxDspLoop construction sites' own remarks) - every other call site
    // is unchanged either way, just going through the interface.
    std::unique_ptr<hl2::freedv::IVoiceDecoder> _freeDvDecoder; // decode thread only
    std::unique_ptr<hl2::freedv::IVoiceEncoder> _freeDvEncoder; // TxDspLoop thread only
    std::mutex _freeDvEncoderMutex;   // held by TxDspLoop while it uses the encoder, and while the encoder is replaced
    int _freeDvModeInUse = -1;        // the mode the codecs were made for

    // Set by OnPttToggled's key-down path (GUI thread) whenever the queue
    // is flushed; consumed and cleared by FreeDvRxLoop on ITS OWN thread,
    // which is the only thread allowed to call _freeDvDecoder->Reset() -
    // see OnPttToggled's own remarks for why a direct cross-thread Reset()
    // call would race against a Process() already in flight.
    std::atomic<bool> _freeDvPendingReset{false};
    // Same cross-thread-Reset hazard, TX side - set by
    // OnFreeDvEnabledToggled (GUI thread), consumed by TxDspLoop on ITS
    // OWN thread before the next _freeDvEncoder->Process() call.
    std::atomic<bool> _freeDvPendingTxReset{false};

    // Published from the decode thread, read by OnMeterTimerTick on the
    // GUI thread - same cross-thread atomic convention as _voxLevelRms.
    std::atomic<bool> _freeDvSynced{false};
    std::atomic<float> _freeDvSnrDb{0.0f};

    // Mirrored from a future _freeDvEnabledCheck so the audio threads
    // never touch a QWidget - same _cfcEnabledAtomic pattern used
    // elsewhere in this class.
    std::atomic<bool> _freeDvEnabled{false};

    // FT8 RX (2026-10-02) - owns its own decode thread internally (see
    // Ft8RxController's own remarks), created at Connect() and torn down
    // at Disconnect() just like _freeDvDecoder/_freeDvEncoder just above,
    // but it runs continuously regardless of _ft8Enabled - only the RX
    // callback's audio TAP is gated by that flag, so turning FT8 off and
    // back on never needs a reconnect.
    std::unique_ptr<hl2::gui::Ft8RxController> _ft8RxController;
    std::unique_ptr<hl2::gui::JttyRxController> _jttyRxController; // created at Connect(), same lifecycle as the FT8 one
    // _cwRxController is created and destroyed by the connect/teardown thread but read by the GUI thread (status line, test decode, toggles):
    // those GUI-thread reads and the create / reset take this lock. (The audio thread's PushAudio calls are stopped before the reset.)
    mutable std::mutex _cwControllerMutex;
    std::unique_ptr<hl2::gui::CwRxController> _cwRxController;
    std::unique_ptr<hl2::gui::TextModeRxController> _textModeController; // under _cwControllerMutex like the CW one
    hl2::gui::TextModeConfig _textModeConfig;                             // GUI thread; applied to the controller when it exists
    std::atomic<bool> _textModeActive{false};
    std::unique_ptr<hl2::gui::SstvRxController> _sstvController; // under _cwControllerMutex like the others
    std::atomic<bool> _sstvActive{false};
    bool _sstvWanted = false;                                     // GUI thread: the tick box, applied when the controller exists
    std::atomic<bool> _ft8Enabled{false};
    std::unique_ptr<hl2::gui::Ft4RxController> _ft4RxController;
    std::atomic<bool> _ft4Enabled{false};

    // WSPR RX (2026-10-02) - same lifecycle/tap pattern as FT8/FT4 just
    // above, its own controller because of the 120-second (not 15s/7.5s)
    // slot timing (see WsprRxController's own header remarks).
    std::unique_ptr<hl2::gui::WsprRxController> _wsprRxController;
    std::atomic<bool> _wsprEnabled{false};
    std::atomic<bool> _jttyEnabled{false};
    std::atomic<bool> _cwEnabled{false};
    std::atomic<bool> _ft4UseRx2{false};   // FT4 decodes RX2's audio instead of RX1's (its transmit then goes out on RX2's frequency, as FT8's does)
    std::atomic<bool> _jtUseRx2{false};    // JT9 and JT65 decode RX2's audio instead of RX1's
    std::atomic<bool> _ft8UseRx2{false};   // FT8 decodes RX2's audio instead of RX1's
    std::atomic<bool> _cwUseRx2{false};
    std::atomic<bool> _jttyUseRx2{false};
    std::atomic<bool> _wsprUseRx2{false}; // see _wsprUseRx2Check's own remarks

    // TX Monitor, 2026-08-07 - real reference feature (Console.panelOptions.
    // chkMON enable + Setup.tcSetup.tpTransmit.grpTXMonitor.udTXAF level,
    // both confirmed via Finder.xml, this app's real UI-control-name
    // catalog) that plays the operator's OWN processed TX audio back
    // through the normal speaker output while transmitting - a
    // self-monitoring/sidetone feature, not a modulation-chain stage (no
    // WDSP call involved at all, matching why an earlier gain.c search
    // found pSetTXOutputLevel unwired into TXA's channel chain). Reuses
    // TxChannel::Process's own I output directly as mono monitor audio -
    // the same "I channel is the audio-representable signal" convention
    // RxChannel::Process's own output already uses on the RX side (see
    // the main mic capture callback's own remarks for where this is
    // enqueued). Atomics for the same cross-thread reason _vacRxGainLinear
    // etc. are - read from the mic WasapiCapture callback thread, written
    // from the UI thread. Real live defaults: Enable=false (a known-good reference implementation's own
    // chkMON is currently unchecked in the user's live config - this
    // feature exists in the reference implementation but isn't actually turned on there right
    // now), Level=0.5 (50%, the real live TX_AF_Level in the user's active
    // "SSB 3.3k CFC" TX Profile - the "Default" profile instead has 100%,
    // but this app follows its own established "use the real ACTIVE
    // profile's value" precedent, same as FM Mic Gain's own 6dB default).
    // Deliberately NOT ported: Setup's own
    // chkIgnoreMasterAFChangeForMonitor (real live value also False) - a
    // secondary linkage nuance (whether changing the main RX volume also
    // retunes this level) that doesn't even engage in the user's real
    // config today since TX Monitor itself is off there; out of scope for
    // this pass, not a fabricated omission.
    std::atomic<bool> _txMonitorEnabled{false};
    std::atomic<double> _txMonitorGainLinear{0.5};
    // TX Monitor clicking fix, 2026-08-09 - see the Enqueue call site's
    // own remarks (main_window.cpp) for the full real diagnosis. Only
    // ever touched from the TX processing callback's own thread, no lock
    // needed (same single-writer discipline this file already uses for
    // _lastRealTuneI/etc).
    std::vector<float> _txMonitorAccum;

    // TX Process()/Pack() scratch buffers, 2026-09-13 perf fix - reused
    // across calls via TxChannel::ProcessInto/TxIqFrame::PackInto instead
    // of a fresh IqBuffers/vector allocated every buffer (~750x/sec while
    // transmitting) - see ProcessInto/PackInto's own header remarks. Only
    // ever touched from TxProcessAndSend, itself only ever called from
    // TxDspLoop's own thread - same single-writer discipline as
    // _txMonitorAccum above.
    hl2::wdsp::IqBuffers _txOutScratch;
    std::vector<uint8_t> _txPackedScratch;

    // FreeDV TX, 2026-09-04 - only ever touched from TxDspLoop's own
    // thread, same single-writer discipline as _txMonitorAccum just
    // above. _freeDvTxModem is FreeDvEncoder::Process's own scratch
    // output buffer (cleared and refilled each call); _freeDvTxAccum
    // absorbs the mismatch between the encoder's bursty ~40ms-frame
    // output and TxChannel::Process's own fixed TxBufferSize requirement -
    // see TxDspLoop's own FreeDV branch remarks.
    std::vector<float> _freeDvTxModem;
    std::vector<float> _freeDvTxAccum;

    // TX safety layer, 2026-08-04 - two independent monitors ported (and
    // unit-tested) back on 2026-08-01 but never actually wired into a
    // live PTT path until now. Both constructed unconditionally
    // rather than gated on connect - cheap, stateless until OnTxStarted.
    // Polled directly from OnMeterTimerTick (already UI-thread, already
    // ticking every 100ms while connected) rather than registering
    // TxSafetyTimer's own background-thread callback - both classes'
    // own header remarks call this the safe, intended usage ("Pollable
    // check - safe to call from a UI tick... without waiting for it"),
    // and it avoids adding a second cross-thread marshaling path this
    // class doesn't otherwise need. 3-minute limit is a
    // software timeout independent of the HL2's own hardware watchdog
    // (which only protects against lost connectivity, not a healthy
    // connection left keyed by accident). SwrTripMonitor is fed the
    // Amplifier panel's own live JumaStatus::Swr reading (nullopt if no
    // amplifier connected - Evaluate() never trips in that case, a
    // deliberate "no amp, no protection" contract) -
    // isTune is always false here, since this app has no separate TUNE
    // mode/button yet to pass true for.
    hl2::protocol::TxSafetyTimer _txSafetyTimer{std::chrono::minutes(3)};
    hl2::protocol::SwrTripMonitor _swrTripMonitor;

    // Auto Attenuate RX, 2026-08-04 - AutoAttenuateController (rewritten
    // 2026-09-25 as this project's own design, see its header). Off by
    // default, following this app's own established "new feature defaults
    // off" convention.
    // _rxAttenuation is this app's first RX attenuation state at all
    // (no manual control existed before this) - 0 (minimum attenuation/
    // maximum gain) matches WDSP/HL2's
    // own natural "fully up" starting point. _lastAdcOverloaded is
    // updated from RadioSession::OnAdcOverloadChanged (fires on its own
    // background IO thread, same as every other RadioSession callback -
    // a plain bool read/write is safe here, a simple
    // "plain field, no lock" choice for the identical use). Throttled to
    // ~400ms internally (OnMeterTimerTick runs every 100ms) - matches
    // a known-good reference implementation's own real overload-poll cadence, not this app's own UI
    // tick rate.
    hl2::protocol::AutoAttenuateController _autoAttenuateController;
    bool _autoAttenuateRxEnabled = false;
    std::atomic<bool> _lastAdcOverloaded{false};
    int _rxAttenuation = 0;
    std::chrono::steady_clock::time_point _lastAutoAttenuateTick;

    // AGC hold during TX, 2026-08-30 - real user report: AGC takes longer
    // to return to its pre-TX level after releasing PTT. Root cause: RX DSP
    // (_rx->Process/_rx2->Process) runs unconditionally through TX to keep
    // the chain warm (see the RX-mute block's own remarks in the audio
    // callback), so WDSP's own adaptive AGC spends the whole TX period
    // chasing near-silence (antenna disconnected from RX during TX on this
    // single-antenna board) and winds gain up toward its ceiling - normal
    // AGC decay then has to walk that inflated gain back down once real
    // signal returns, which is the delay being reported. OnMeterTimerTick
    // snapshots the live AgcGain meter and holds it via SetAgcFixed+
    // AgcMode::Off for the duration of TX, then restores the operator's
    // real AGC mode on release - the AGC never actually drifts, so there's
    // nothing to walk back.
    bool _agcFrozenForTx = false;
    bool _agcFrozenForTx2 = false;

    // NR2 (EMNR) hold during TX, 2026-09-02 - real user report: with NR2
    // on, RX audio takes a long time to sound normal again after
    // releasing PTT. Same root cause as the AGC hold just above: RX DSP
    // runs unconditionally through TX, feeding NR2 the antenna-
    // disconnected leakage/noise for the whole TX period. NR2's own noise-
    // power estimate (`lambda_d`, emnr.c) is a continuously-smoothed
    // recursive average, updated every frame it runs - fed TX-period
    // garbage for several seconds, it drifts away from the real noise
    // floor and then needs several of its own smoothing time-constants to
    // decay back down once real signal returns, which is the reported
    // delay. Fix: same edge-triggered hold pattern as AGC - verified via
    // WDSP source (emnr.c's own `xemnr`) that `SetRXAEMNRRun(0)` is a pure
    // bypass (falls through to a plain memcpy, never touches `lambda_d`
    // or any other internal state) - so freezing NR2 for the duration of
    // TX doesn't need any own reset/re-convergence on resume, the noise
    // estimate is simply never touched.
    bool _nr2FrozenForTx = false;
    bool _nr2FrozenForTx2 = false;
    // NNR gets the same hold for the same reason (its recurrent network state would otherwise be fed TX-period
    // leakage), and it also frees the neural network's CPU while transmitting. Run(0) is a plain bypass; turning it
    // back on flushes the network's streaming state, so resuming after TX is a clean restart.
    bool _nnrFrozenForTx = false;
    bool _nnrFrozenForTx2 = false;

    // Hardware PTT (real external switch/footswitch), 2026-08-16 - see
    // ConnectWorker's own OnHardwarePttChanged remarks for the full real
    // bug this fixes. _lastHardwarePtt is written from the background IO
    // thread (RadioSession's own receive callback); everything else here
    // is UI-thread-only bookkeeping (read/written exclusively inside
    // OnMeterTimerTick, no atomic needed).
    //
    // Real safety fix, 2026-08-16 (repeated STATUS_HEAP_CORRUPTION crashes
    // found in Windows Event Viewer, all starting immediately after this
    // feature's own first build) - the original version acted on every
    // single hardware-PTT transition unconditionally. If this radio's C0
    // bit 0 is floating/noisy with no physical switch actually wired in
    // (unconfirmed - the user hadn't connected one yet when this shipped),
    // that meant the app could have been silently, repeatedly toggling
    // real PTT (spawning/joining _txSenderThread and keying the actual
    // radio) on its own, many times a second - both a plausible source of
    // the crash (rapid thread churn) and, more seriously, a real
    // unattended-TX safety issue (this project's own standing "no
    // unattended TX" rule). Fixed with two independent layers: (1) opt-in
    // via _hwPttInputEnabledCheck, OFF by default, so this is fully inert
    // for every user who hasn't deliberately confirmed their own wiring;
    // (2) debounced even when enabled - kHwPttDebounceTicks consecutive
    // IDENTICAL readings required before acting, so a floating/bouncing
    // line can't trigger anything no matter how it enables the checkbox.
    std::atomic<bool> _lastHardwarePtt{false};
    bool _lastHardwarePttEdge = false;
    bool _hwPttDebounceCandidate = false;
    int _hwPttDebounceCount = 0;
    // Tightened 2026-09-01 (user, after enabling this with a real confirmed
    // switch wired in: "tighten up the lag on PTT press") from the original
    // 3 ticks (~300ms). real reference source (console.cs PollPTT, compared
    // this session) has NO debounce at all on this same line, so 2 ticks
    // (~100-200ms) is still strictly more cautious than the reference implementation while
    // cutting the lag noticeably - comfortably covers ordinary mechanical
    // switch bounce (settles in single-digit ms) without reintroducing the
    // original 08-16 unconditional-toggle failure mode outright (1 tick
    // would mean acting on the very first sample of a change, i.e. no
    // actual debounce left).
    static constexpr int kHwPttDebounceTicks = 2; // ~100-200ms at this timer's own 100ms cadence
    QCheckBox* _hwPttInputEnabledCheck = nullptr;

    // VOX (voice-operated TX), 2026-08-24 - item 2/5 of that other project
    // TODO. Same OnMeterTimerTick 100ms cadence as hardware PTT's own
    // debounce just above, but a genuinely different shape: hardware PTT
    // debounces a noisy digital line (same threshold either direction);
    // VOX needs FAST engage (any tick over threshold keys immediately -
    // that's the whole point, don't clip the start of a word) but a real
    // HANG time before releasing (so it doesn't chop mid-sentence pauses,
    // _voxHangMsSpin's own value, converted to ticks at this timer's
    // 100ms cadence). _voxLevelRms is written from the mic-capture
    // callback thread (RMS of the raw, pre-VAC-mix mic chunk, computed
    // unconditionally every callback regardless of PTT state - see the
    // callback's own remarks, main_window.cpp) and read here, same
    // cross-thread atomic pattern as _lastHardwarePtt above.
    // _voxKeyedTx tracks whether the CURRENT transmission was started by
    // VOX itself, specifically so VOX only ever releases what it keyed -
    // a manually-started PTT (button clicked directly) is never touched
    // by VOX's own release logic, even while VOX is enabled.
    std::atomic<float> _voxLevelRms{0.0f};
    bool _voxKeyedTx = false;
    int _voxSilenceTicks = 0;
    QCheckBox* _voxEnabledCheck = nullptr;
    QDoubleSpinBox* _voxThresholdSpin = nullptr;
    QSpinBox* _voxHangMsSpin = nullptr;
    QDoubleSpinBox* _antiVoxSpin = nullptr;        // 0 = off (anti_vox.hpp)
    hl2::gui::SpeakerLevel _speakerLevel[2];       // what RX1's and RX2's speaker outputs have been playing
    std::atomic<float> _rx2PlaybackGain{1.0f};

    // HL2 Options (reference parity), 2026-08-16 (user shared a known-good
    // reference implementation's screenshot of its own "HL2 Options" tab, asked to replicate it -
    // user's real use case is PureSignal's own feedback-path hardware
    // wired to the IO Board, see a project note).
    // TX Latency/PTT Hang (register 0x17) and Reset On Disconnect
    // (register 0x3a) already had verified RadioSession methods
    // (RadioSession::SetTxLatencyAndPttHang/SetResetOnDisconnect) with
    // zero UI anywhere - same "backend wired, no button" pattern as
    // NB1/NB2 earlier this session. Band Volts/Disable PS Sync/output
    // pins were hiding as already-implemented PARAMETERS of the existing
    // SetGeneralConfig call (register 0x00, used for receiver count/
    // sample rate) - previously always called with their defaults
    // (false/false/0), even though the user's own live reference config has
    // Band Volts checked ON - a real, previously invisible mismatch
    // between the two apps. Output pins were originally exposed as 7 raw
    // always-on/off checkboxes (o1-o7, NOT 8 like a known-good reference implementation's own UI shows -
    // CommandControlFrame::SetGeneralConfig's own real bit layout only
    // has room for 7 bits between the openCollectorOutputs field (shifted
    // <<17) and the sample-rate field at bit 24, confirmed by reading the
    // existing bit-packing code directly - an 8th bit would collide with
    // sample rate) - 2026-08-17: replaced by the real OC Control panel
    // below (band/RX-TX/PA-gate/TX-action aware, matching a known-good reference implementation's own
    // real mechanism), which now owns this field - see _ocCurrentBits's
    // own remarks. Ext 10MHz (CL1)/Enable CL2+frequency/Swap Audio
    // Channels and the I2C control panel are DELIBERATELY NOT included
    // here - zero verified protocol/register reference exists anywhere
    // in this repo for those, and guessing at raw
    // register bytes for real hardware commands is not an acceptable
    // risk - flagged to the user as needing a real source before
    // building, not silently skipped.
    QSpinBox* _hl2TxLatencySpin = nullptr;
    QSpinBox* _hl2PttHangSpin = nullptr;
    QCheckBox* _hl2ResetOnDisconnectCheck = nullptr;
    QCheckBox* _hl2BandVoltsCheck = nullptr;
    QCheckBox* _hl2DisablePsSyncCheck = nullptr;

    // Max RX Frequency, 2026-09-04 (user: a reference implementation's
    // H/W Select screenshot showing a "HERMES-LITE Options" group with a "MaxRXFreq: 38.40"
    // spinbox - "it also show[s] the hermes lite 2 max RX frequency of
    // 38.40 [so] our app needs that so we dont try tunning on 60mhz etc").
    // App-side-only value (no HL2 register involved) - pushed into
    // RadioSession::SetMaxReceiveFrequencyHz, the single choke point every
    // SetReceiverFrequency() call already funnels through, so it protects
    // every tuning path (band select, click-to-tune, VFO sync, RIT
    // restore, TCI, MIDI, DX cluster) without a check at each call site.
    // MHz, matching the units a known-good reference implementation's own spinbox displays.
    QDoubleSpinBox* _hl2MaxRxFreqSpin = nullptr;

    // "Which radio is this" picker, 2026-09-22 - multi-radio support's own H/W-Select-style manual override,
    // matching a known-good reference implementation's own real mechanism: the discovered board id alone cannot always tell apart every radio
    // it supports (RadioBoardId's own remarks - e.g. board id 1 covers both the ANAN-10 and ANAN-100, which use
    // different power-calibration constants), so this lets the operator confirm which one is actually connected
    // instead of the app silently guessing. Data is a RadioBoardId int, or -1 for "Auto-detect" (the default and
    // only correct choice for this app's own actual radio, HL2 - changing this away from Auto while connected to a
    // real HL2 makes the power meter read using the WRONG model's calibration constants, so BuildHl2OptionsTab's
    // own construction carries an explicit warning about that). See ResolveConnectedRadioCapabilities's own remarks
    // (main_window.cpp) for how a selection here actually takes effect.
    QComboBox* _radioModelOverrideCombo = nullptr;
    // The capability descriptor OnConnected resolved for the CURRENTLY connected session (nullptr when not
    // connected) - resolved once at connect time (same as a known-good reference implementation's own H/W Select: a model change takes effect on
    // the next connect, not retroactively mid-session), and what the live TX-power formula call sites
    // (OnMeterTimerTick, AntennaSweepAdjustPower, PA Settings' "Capture Current Reading") now actually read instead
    // of silently defaulting to kHermesLite2Capabilities regardless of what is connected.
    const hl2::protocol::RadioCapabilities* _connectedRadioCapabilities = nullptr;

    // HL2 I/O Board present, 2026-09-03 - see this checkbox's own
    // construction remarks (settings_window.cpp, BuildHl2OptionsTab) for
    // the full story. Gates the OC Control section's visibility only
    // (folded into this same tab as a QGroupBox, 2026-09-11 - was its
    // own top-level tab before) - no audio/DSP-thread code reads this,
    // so a plain QCheckBox* (no atomic mirror needed, unlike
    // FreeDV/CFC/etc.).
    QCheckBox* _hl2IoBoardEnabledCheck = nullptr;

    // RF Delay, 2026-08-20 (user: "complete all the porting" of reference
    // settings, tied to a TX carrier-quality investigation this session).
    // A genuinely DIFFERENT concept from _hl2TxLatencySpin/_hl2PttHangSpin
    // just above (those write HL2 register 0x17, a firmware-level value) -
    // this is a known-good reference implementation's own SOFTWARE key-up
    // sequencing delay (its real `rf_delay` field, read directly - no
    // local reference implementation source clone existed on this
    // machine, fetched from that reference implementation's own source to
    // confirm the exact real ordering rather than guess):
    // on key-up, the reference implementation flips the hardware MOX/PA state FIRST, THEN sleeps
    // rf_delay ms, THEN starts the actual TX audio DSP/wire feed - giving
    // the antenna relay/PA time to physically settle before RF drive
    // begins, protecting against switching under load every single
    // key-up. OnPttToggled's own key-up path previously had NO such gap
    // at all (spawned the audio sender thread and called StartTx with no
    // ordering guarantee between them) - reordered there to match this
    // real sequence. Real live value from the user's own HL2 reference
    // profile database (`udRFDelay`) is 10ms - a known-good reference implementation's own compiled
    // default (30ms) is NOT used, matching this project's own "always
    // prefer the live DB value" convention.
    //
    // 2026-08-20 UPDATE, REVISED 2026-08-27: this comment used to say
    // a known-good reference implementation's own `mox_delay` was deliberately NOT ported, reasoning
    // that `_txSenderThread.join()`'s own drain already served the same
    // purpose. That reasoning conflated two different things: join()
    // only proves every chunk has been handed to the OS network stack
    // (a UDP send() call returns immediately, fire-and-forget, no ack) -
    // NOT that the radio has actually received and processed it. User
    // re-confirmed LIVE (2026-08-27) that the release burst was still
    // there even after separately fixing a real TxDspLoop send-gate bug
    // that WAS silently discarding the down-slew's own faded output -
    // i.e. the fade genuinely reaches the wire now, but
    // _session->StopTx() (fired immediately after join() returns) can
    // still race it over the network and drop MOX before the last
    // packets physically arrive. See _hl2MoxDelaySpin just below - the
    // real fix this comment previously talked itself out of.
    QSpinBox* _hl2RfDelaySpin = nullptr;
    // MOX Delay - a known-good reference implementation's own real `mox_delay` field (console.cs),
    // ported for real 2026-08-27 (see _hl2RfDelaySpin's own remarks just
    // above for why the 2026-08-20 decision to skip this was wrong).
    // Applied in every key-up path (PTT/TUNE/2-Tone), AFTER
    // _txSenderThread.join() drains the sender's own queue but BEFORE
    // _session->StopTx() drops MOX - covers the real network transit
    // time between "handed to the OS" and "the radio actually got it",
    // which join() alone can't account for. a known-good reference implementation's own compiled
    // default is 10ms (no live DB override found, same "prefer live DB,
    // else compiled default" fallback as _hl2PttOutDelaySpin above).
    QSpinBox* _hl2MoxDelaySpin = nullptr;

    // PTT Out Delay, 2026-08-20 (same "complete all the porting" session
    // as _hl2RfDelaySpin just above). real reference console.cs key-DOWN
    // (RX-return) order, confirmed directly from source: turn off TX WDSP
    // channel -> sleep mox_delay (redundant here, see _hl2RfDelaySpin's
    // own remarks) -> AudioMOXChanged(RX) -> HdwMOXChanged (flip hardware
    // back to RX) -> sleep `ptt_out_delay` ("time for HW to switch") ->
    // THEN turn the RX WDSP channels back on. That last gap is a genuine,
    // currently-missing piece here: RadioSession::StopTx() (radio_session.
    // cpp) fires the antenna/PA-off register packet and returns
    // immediately (SendFrameFireAndForget, no ack, no wait) - nothing
    // gives the antenna relay time to physically settle before RX audio
    // resumes, unlike key-up's own now-fixed rf_delay gap. No live DB
    // override exists for this one (grepped the user's own live reference DB
    // XML - no `udPTTOutDelay`/similar key present at all, only `ptt_out_
    // delay`'s own compiled default of 20 shows up in console.cs's field
    // declaration) - falls back to that real reference compiled default per
    // this project's own "prefer live DB, else real reference default"
    // convention (same fallback rule already used for e.g. TX Latency/PTT
    // Hang above). Applied in OnPttToggled's key-down path, after
    // StopTx() returns.
    QSpinBox* _hl2PttOutDelaySpin = nullptr;

    // OC Control panel, 2026-08-17 (user: "build the oc control panel the
    // same as what is in thetis") - real mechanism ported directly from
    // a known-good reference implementation's own Penny.cs/setup.cs (a known-good reference implementation), read
    // directly rather than guessed. real reference has 3 tabs (HF/VHF/SWL) -
    // VHF dropped entirely here (HL2 is HF+6m only, no VHF bands exist to
    // switch filters for) per explicit user scope choice; HF uses this
    // project's own existing kBands table (12 real ham bands including
    // this app's own "11m CB" 12th entry, NOT the reference implementation's literal "2m" 12th
    // row - deliberately kept consistent with every OTHER band-aware
    // feature in this app, e.g. N2ADR auto-switching, rather than
    // introducing a VHF band nothing else here understands); SWL uses the
    // new kSwlBands table (radio_constants.hpp) for 14 standard shortwave
    // broadcast bands.
    //
    // Deliberately SIMPLIFIED vs a known-good reference implementation's own real Penny.cs in two ways,
    // both flagged rather than silently done:
    // 1. No Split-Pins mode (the reference: separate VFOA/VFOB band masks
    //    OR'd together during split TX) - this app's own Split feature
    //    (_splitCheck/_txFrequencyOverrideHz) only overrides the TX
    //    NCO frequency, it has no equivalent "which band is VFOB on"
    //    concept feeding into a second OC mask lookup - a real feature
    //    gap vs the reference, not implemented, band/pin selection here always
    //    follows RX1's own current frequency only (same for RX and TX).
    // 2. No RX2/dual-RX-spanning-bands special case (a known-good reference implementation's own real
    //    HERMESLITE-specific branch in UpdateExtCtrl picks whichever of
    //    RX1/RX2's bands is higher when they differ) - RX2 here is
    //    scoped entirely separately (see its own remarks elsewhere in
    //    this file), OC Control only ever looks at RX1.
    //
    // Everything else matches a known-good reference implementation's own real logic exactly: per
    // (band, RX-or-TX) 7-bit checkbox mask -> ANDed with a per-pin
    // "requires Ext PA" gate -> ANDed with a per-pin TX-action gate
    // (Mox/Tune/2Tone/combinations, TX only, no action concept for RX) ->
    // only actually sent to hardware (via _ocCurrentBits, see
    // OnHl2OptionsSettingsChanged's own remarks) when the computed 7-bit
    // result changes from what was last sent - see UpdateOcExtCtrl's own
    // .cpp remarks for the real formula, ported from Penny.cs's own
    // UpdateExtCtrl/adjustForRX/adjustForTXAction. kOcPinCount itself is
    // namespace-scope now (radio_constants.hpp), not a class member -
    // SettingsWindow needs it too.
    std::array<uint8_t, 11> _ocHfRxMask{}, _ocHfTxMask{}; // one 7-bit mask per kBands entry
    std::array<uint8_t, 14> _ocSwlRxMask{}, _ocSwlTxMask{}; // one 7-bit mask per kSwlBands entry
    // Per-pin "requires Ext PA to be checked" gate - a known-good reference implementation's own real
    // chkPin{n}{RX,TX}PA{HF,SWL} concept (setup.designer.cs), NOT the
    // same thing as _hl2PaEnabledCheck just below (that's this app's own
    // internal-PA TX dry-run toggle, a materially different real concept
    // from the reference implementation's separate external-PA-keyed button) - a dedicated
    // _ocExternalPaCheck (below) is the real analogue instead.
    std::array<bool, kOcPinCount> _ocHfPaGateRx{}, _ocHfPaGateTx{};
    std::array<bool, kOcPinCount> _ocSwlPaGateRx{}, _ocSwlPaGateTx{};
    // Per-pin TX action - see the real OcTxPinAction enum (radio_constants.hpp,
    // namespace-scope since SettingsWindow needs it too) for the value
    // order. Stored as plain int (matches this file's own
    // QComboBox::currentData() convention elsewhere) - see
    // UpdateOcExtCtrl's own .cpp remarks for the real per-value gating
    // formula.
    std::array<int, kOcPinCount> _ocHfTxAction{}, _ocSwlTxAction{};
    // Split-Pins, 2026-08-17 (user: "port 1 and 2 anyway") - real reference
    // HF-only feature (setup.cs's own chkSplitPins/radSplitPins3x4/
    // radSplitPins4x3, Penny.cs's own SplitPins/RxABitMask/BandBBitMask) -
    // a SECOND per-HF-band mask table for "VFO B", partitioned against
    // the main table by pin range rather than fully independent. This
    // app has no always-present "VFO B" the way a known-good reference implementation does - VFO B's
    // frequency here is only meaningful while Split is engaged
    // (_txFrequencyOverrideHz), see UpdateOcExtCtrl's own .cpp remarks
    // for how that's reconciled (falls back to VFOA's own frequency when
    // Split isn't active, which correctly degenerates this whole feature
    // to plain single-VFO behavior).
    std::array<uint8_t, 11> _ocHfRxMaskB{}, _ocHfTxMaskB{};
    QCheckBox* _ocSplitPinsCheck = nullptr;
    // true=4x3 split (pins 1-4 from the A table, RxABitMask=0xf; pins 5-7
    // from the B table, BandBBitMask=0x70), false=3x4 (pins 1-3 from A,
    // RxABitMask=0x7; pins 4-7 from B, BandBBitMask=0x78) - real reference
    // constants, read directly from Penny.cs.
    bool _ocSplit4x3 = true;
    QRadioButton* _ocSplit4x3Radio = nullptr;
    QRadioButton* _ocSplit3x4Radio = nullptr;
    QCheckBox* _ocExtCtrlCheck = nullptr; // master enable - a known-good reference implementation's own real chkPennyExtCtrl ("Ext Control")
    QCheckBox* _ocExternalPaCheck = nullptr; // a known-good reference implementation's own real chkExternalPA ("Ext PA") - the PA-gate condition above
    // Allow Hot Switching, 2026-08-17 (user: "is there anything related to
    // this that needs ported over") - real reference safety feature
    // (setup.cs's own chkAllowHotSwitching/UpdateForHotSwitch, read
    // directly): while transmitting, every TX-column pin checkbox (main
    // grid AND the Split-Pins B-table) plus the Ext Control master
    // checkbox itself get DISABLED, preventing the operator from
    // toggling an output pin under live RF/load (real relay-arcing/
    // damage risk) - unless this checkbox is checked, unchecked
    // (locked) by default matching a known-good reference implementation's own real default. Pure UI
    // interaction lock - does NOT change what UpdateOcExtCtrl computes
    // or sends, only whether the user can edit the source checkboxes
    // while transmitting. Applied in UpdateOcExtCtrl itself (already the
    // choke point for every real TX-state-change call site).
    QCheckBox* _ocAllowHotSwitchingCheck = nullptr;
    // Top-level OC Control settings tab - kept only so OnConnected/
    // Disconnect can enable/disable every generated checkbox/combo inside
    // it in one shot via findChildren, rather than tracking ~450
    // individually-named pointers the way every other settings tab in
    // this file does (that convention doesn't scale to a per-band-per-pin
    // grid this size).
    QWidget* _ocControlTab = nullptr;
    hl2::gui::OcLedStripWidget* _ocHfLedStrip = nullptr;
    hl2::gui::OcLedStripWidget* _ocSwlLedStrip = nullptr;
    // The actual value last computed by UpdateOcExtCtrl() and handed to
    // OnHl2OptionsSettingsChanged's own SetGeneralConfig call (register
    // 0x00's openCollectorOutputs field) - -1 (not a valid 7-bit value)
    // so the very first real computation always counts as "changed" and
    // gets sent, matching a known-good reference implementation's own real m_nOldBits initialization
    // intent (Penny.cs).
    int _ocCurrentBits = -1;
    void UpdateOcExtCtrl();
    [[nodiscard]] static int OcBandIndexForFreq(std::span<const Band> bands, uint32_t freqHz);

    // Guard RX on TX - see _rxGuardOnTxCheck's own header remarks and
    // GuardRxOnTxStart's own definition (main_window.cpp) for the real
    // mechanism. Called from all three TX-start/TX-stop paths (PTT, TUNE,
    // 2-Tone) rather than tripling this logic inline in each handler.
    void GuardRxOnTxStart();
    void GuardRxOnTxStop();

    // PA Control (a known-good reference implementation's own "Other H/W > PA" sub-tab), 2026-08-16 -
    // user shared a screenshot asking to replicate it. "Enable PA" maps
    // directly onto RadioSession::StartTx's own ALREADY-VERIFIED paEnabled
    // parameter (a real dry-run mode - "full TX chain runs, no RF leaves
    // the radio" - previously hardcoded true at every PTT/TUNE/2-Tone
    // StartTx call site, never exposed as a persistent setting). "Enable
    // Full Duplex" is DELIBERATELY NOT included - zero protocol/register
    // reference exists anywhere in this project for it, AND it's unclear
    // it even applies to this specific hardware: this whole session has
    // repeatedly relied on the real, hardware-confirmed fact that the
    // HL2's single-antenna board physically disconnects RX from the
    // antenna while transmitting (see the RX-mute-during-TX fixes above) -
    // unlike Hermes-family boards with separate TX/RX antenna ports,
    // where "full duplex" is a meaningful, real capability.
    QCheckBox* _hl2PaEnabledCheck = nullptr;
    // Full Duplex - register 0x00 bit 2 ("Duplex mode"), confirmed
    // 2026-08-16 against the official Hermes-Lite2 GitHub wiki's own
    // Protocol page (see CommandControlFrame::SetGeneralConfig's own
    // remarks) - was mistakenly told to the user as "no reference exists"
    // before that lookup, corrected once actually found.
    QCheckBox* _hl2FullDuplexCheck = nullptr;

    // Generic I2C control panel, 2026-08-16 - real registers 0x3c/0x3d,
    // confirmed against the official Hermes-Lite2 wiki's own I2C Control
    // documentation (RadioSession::SendI2C's own remarks have the full
    // real device-address table: bus1/0xd4 clock generator, bus2/0x20
    // N2ADR filter board, bus2/0x1d generic IO board, bus2/0x2c digital
    // POT). Manual/raw access for experimentation - N2ADR's own automatic
    // band-based switching (below) is the safer, purpose-built path for
    // that SPECIFIC board.
    QComboBox* _i2cBusCombo = nullptr;
    QSpinBox* _i2cAddressSpin = nullptr;
    QSpinBox* _i2cControlByteSpin = nullptr;
    QSpinBox* _i2cDataByteSpin = nullptr;
    QLabel* _i2cResponseLabel = nullptr;

    // N2ADR filter board automatic band switching, 2026-08-16 - real bit
    // mapping confirmed directly by reading the board's own schematic
    // (n2adr.sch): U1 is a real MCP23008 I2C GPIO expander (address 0x20,
    // matching the Hermes-Lite2 wiki's own device table) driving relays
    // K1-K7 through a ULN2003 Darlington array. GP0=Band1(160m LPF)
    // through GP5=Band6(12/10m LPF), GP6=Band7(3MHz Rx HPF). GP6 SET =
    // HPF IN LINE - polarity corrected 2026-09-19 against real reference's own
    // N2ADR preset and the user's live database (an earlier silkscreen-based
    // reading had it backwards): on for receive from 120m up, off on 160m,
    // off while transmitting. See ComputeN2adrGpioValue (radio_constants.hpp).
    // MCP23008 register map (public
    // Microchip datasheet, standard chip): register 0x00 = IODIR (pin
    // direction, must write 0x00 = all outputs once before first use -
    // powers up defaulting to 0xFF = all inputs), register 0x09 = GPIO
    // (write sets the actual output latch on this chip). ON by default
    // since 2026-09-19 (user request for the installer's defaults); can be
    // turned off for users without this companion board ("HL2 external
    // hardware must be optional" standing rule).
    QCheckBox* _n2adrFilterEnabledCheck = nullptr;
    QCheckBox* _n2adrRxHpfCheck = nullptr;
    bool _n2adrIoDirConfigured = false; // tracks whether IODIR=0x00 has been written this connection
    // Real bug fix, 2026-09-18 (user-reported "sometimes when i use the
    // tune button i get high swr readings but when i load thetis and tune
    // on the same frequency the swr is perfect... check the tune isnt
    // going stale") - see PushN2adrFilterForFrequency's own remarks
    // (main_window.cpp) for the real root cause (a dropped one-shot UDP
    // packet strands the MCP23008 relay on the previous frequency's
    // filter) and fix (a couple of short-delay resends). Tracks the most
    // recently REQUESTED GPIO value so a resend scheduled by an older,
    // now-superseded frequency change can detect that and skip itself,
    // rather than clobbering a newer correct value back to a stale one.
    uint8_t _n2adrLatestGpioValue = 0;

    // Forward power meter, 2026-08-15 (user: "add a forward power meter
    // into the NN-SDR tx meters panel"). Raw ADC counts arrive via
    // RadioSession::OnForwardPowerRawUpdated (register RADDR=0x01, the
    // HL2's own onboard forward-power sensor - IqPacketParser::
    // TryDecodeForwardPowerRaw's own remarks), same "background IO thread
    // writes, UI thread reads, plain atomic, no lock" pattern as
    // _lastAdcOverloaded just above. Converted to Watts in
    // OnMeterTimerTick via the SAME physics-based formula (bridge
    // impedance 1.5ohm, 6-count ADC offset, 3.3V/4095-count ADC)
    // - a physics-based model of the HL2's onboard bridge, NOT yet
    // independently verified against a real external wattmeter.
    //
    // Peak-hold-with-decay, 2026-09-01 (real hardware test this session,
    // same investigation that found the reflected-power byte-position bug
    // - see IqPacketParser::TryDecodeReflectedPowerRaw's own remarks) -
    // real reference source (netInterface.c's PeakFwdPower/PeakRevPower)
    // never uses the bare instantaneous per-frame raw value directly: it
    // jumps UP immediately to a new value if it's higher, otherwise decays
    // the held value by a real, sourced factor (kPowerMeterPeakDecay,
    // main_window.cpp) on every single incoming frame. Live packet
    // captures confirmed the raw per-frame value genuinely cycles between
    // several close-but-different readings frame-to-frame (real ADC/RF
    // sampling jitter, not a bug) - without this same filter a byte-
    // correct reflected-power reading would still flicker unreadably.
    // float, not int, specifically so the decay multiply keeps fractional
    // precision across many small steps rather than collapsing to 0
    // after a few integer-truncated multiplies.
    std::atomic<float> _forwardPowerPeakRaw{0.0f};
    // HL2-native reflected power, 2026-08-31 - RADDR=0x02/AIN2, same
    // "raw ADC count updated on the receive thread, converted on the GUI
    // thread in OnMeterTimerTick" split as _forwardPowerPeakRaw just
    // above, including the same 2026-09-01 peak-hold-with-decay filter
    // (see its own remarks). Feeds Hl2NativeSwrCalculator::ComputeFromRawAdc
    // alongside _forwardPowerPeakRaw - a genuinely different measurement
    // point from both the Juma-sourced _amplifier->Current().Swr
    // (downstream, at the amp) and the ATR-1000 tuner's own bridge
    // (further downstream still, near the antenna) - see hl2_native_swr.hpp's
    // own remarks.
    std::atomic<float> _reflectedPowerPeakRaw{0.0f};

    // PA Settings, 2026-08-21 (real reference Setup > PA Settings tab) - see
    // radio_constants.hpp's own RawForwardPowerWatts/CorrectedForwardPowerWatts
    // remarks for the real formula/adaptation story. Loaded from QSettings
    // at BuildUi time (SettingsWindow::BuildUi), read live every
    // OnMeterTimerTick tick alongside the raw forward-power formula -
    // plain members (not a qApp property) since this feeds a real
    // measurement value, not a display preference, same reasoning as
    // _rxAttenuation's own plain-member state.
    double _wattMeterTrimFactor = 1.0;
    std::array<double, 11> _paGainByBandDb{}; // indices match kBands (radio_constants.hpp) exactly
    // PA Settings UI, 2026-08-21 - SettingsWindow::BuildUi's own PA
    // Settings tab controls, kept as MainWindow members (not local to
    // BuildUi) so the "Capture Current Reading" button's own lambda can
    // read the live _forwardPowerPeakRaw/_txPowerSpin state at click time.
    std::array<QDoubleSpinBox*, 11> _paGainByBandSpins{}; // indices match kBands exactly
    QDoubleSpinBox* _wattMeterRefPowerSpin = nullptr;
    QLabel* _wattMeterTrimStatusLabel = nullptr;

    // DSP Buffer Size/Filter Size/Filter Type, 2026-08-23 (real reference
    // Setup > DSP tab) - see radio_constants.hpp's own DspBufferCategory
    // remarks for the 4-category (Phone/Cw/Digital/Fm) grouping and real
    // reference default values. SettingsWindow::BuildDspTab's own controls,
    // indexed by `static_cast<int>(DspBufferCategory)` - same per-category-
    // array pattern as _paGainByBandSpins above. No backing state members:
    // unlike a known-good reference implementation's own console.cs (which tracks dsp_buf_phone_rx etc as
    // separate fields), OnDspSettingsChanged/2 read these combos' own
    // currentData() directly (PersistComboData already keeps them restored
    // from QSettings before _rx/_tx/_rx2 exist). [Cw][Tx] entries stay
    // nullptr - the reference implementation has no CW TX Buffer/Filter Size/Type control at all
    // (console.cs's own UpdateDSP: "Firmware handles this. So we can just
    // use current values" - TX simply isn't touched when entering CW).
    std::array<QComboBox*, kDspCategoryCount> _dspBufSizeRxCombos{};
    std::array<QComboBox*, kDspCategoryCount> _dspBufSizeTxCombos{};
    std::array<QComboBox*, kDspCategoryCount> _dspFilterSizeRxCombos{};
    std::array<QComboBox*, kDspCategoryCount> _dspFilterSizeTxCombos{};
    std::array<QComboBox*, kDspCategoryCount> _dspFilterTypeRxCombos{};
    std::array<QComboBox*, kDspCategoryCount> _dspFilterTypeTxCombos{};
    QCheckBox* _dspLowDelayAllCheck = nullptr;   // dsp/lowDelayAll: every filter minimum phase, whatever Filter Type says

    // Real spectral "Auto AGC", 2026-08-07 (see main_window.cpp's own
    // OnMeterTimerTick remarks - this mechanism was FULLY DISABLED
    // 2026-08-23). Rolling low-percentile (15th) of S-meter (SAv)
    // readings feeds RxChannel::SetAgcThreshold - same WDSP call the reference implementation's
    // own real "AGC-T"/Auto AGC feature uses (`SetRXAAGCThresh`,
    // confirmed in wcpAGC.c), but via a deliberately different algorithm
    // kNoiseFloorLineDefaultPercentile removed 2026-09-17 - its one caller
    // (the "Show Noise Floor" display line's fallback when
    // _noiseFloorSensitivitySpin doesn't exist) now reads the user's real
    // persisted "gui/noiseFloorSensitivityPercent[2]" value directly
    // instead of a hardcoded literal - see that read site's own remarks
    // for the real bug this fixes (the "NF Sens:" control's removal same
    // day was silently discarding real customizations, not just falling
    // back to its own harmless default).

    // Auto AGC design (rewritten 2026-09-25 as this project's own code and description; the behaviour the operator
    // is used to is unchanged). The noise floor is derived SPATIALLY, per spectrum frame, from the live bin array:
    // hl2::wdsp::UpdateNoiseFloor (include/hl2/wdsp/noise_floor_tracker.hpp) averages only the bins quieter than a
    // running estimate, requires a minimum fraction of the display to be quiet before trusting a new reading, and
    // smooths the result with an attack-time exponential approach (with a short "fast attack" window for quick
    // reconvergence right after Auto AGC is (re-)enabled or the RX mode changes). SpectrumNoiseFloorTick below is
    // the adapter for both RX1 and RX2; it replaced an earlier rolling low-percentile of the S-meter reading over
    // time (see git history).
    //
    // The operator's dB shift from the noise floor is limited to +/-12 dB (see _autoAgcShiftSpin's construction
    // site, receiver_panel.cpp). Sensitivity reuses the existing _noiseFloorSensitivitySpin control (shared with the
    // unrelated "Show Noise Floor" display line, a 1-40 percentile there) rather than re-ranging it: the value is
    // clamped to 1-19 (a required-quiet-fraction of 5%-95%) at the point of use, so the shared control's other
    // consumer is unaffected.
    //
    // Ceiling behaviour: the pushed threshold is kept inside a generic sanity range (kAutoAgcThresholdClampLowDb /
    // HighDb) and is NOT tied to any user-configurable ceiling. After each push the app reads back the ceiling WDSP
    // actually derived (GetAgcTop, clamped to -20..120) and writes it into the Max Gain spinner (or Fixed Gain in
    // FIXD mode) so the controls always show what the AGC is really using. See the push site in OnSpectrumTimerTick
    // (main_window.cpp).
    //
    // REAL BUGS FOUND AND FIXED 2026-09-05 (code-review audit, right after
    // this rewrite shipped, before the user's own live test could have
    // caught them under quiet/stable band conditions):
    // 1. This mechanism runs inside OnSpectrumTimerTick (gated on
    //    SpectrumAnalyzer::GetPixels' own fresh-frame flag), NOT
    //    OnMeterTimerTick as originally assumed - real cadence is the
    //    user's own Spectrum FPS setting (15-100, default 60), not a fixed
    //    100ms/10Hz. SpectrumNoiseFloorTick's attack-time lerp now takes a
    //    real elapsed-ms parameter (measured via steady_clock at each call
    //    site) instead of assuming a fixed tick rate.
    // 2. SetAgcThreshold was being pushed on every spectrum frame (up to
    //    100/sec) with no rate limit at all - the exact re-quantization
    //    mechanism the now-deleted kAutoAgcMinPushDeltaDb hysteresis
    //    existed to prevent (2026-08-17's "gritty RX distortion"
    //    investigation). Fixed by gating the actual push (not the
    //    continuous noise-floor estimate) to real elapsed time via
    //    kAutoAgcPushIntervalMs (about 500 ms) instead of reintroducing a
    //    magnitude-based hysteresis.
    // 3. `_agcMaxGainSpin->setValue(agcTop)`/`_agcFixedGainSpin->setValue`
    //    fired that spinner's own valueChanged -> OnAgcSettingsChanged,
    //    which unconditionally re-pushes the UNRELATED static
    //    _agcThresholdSpin value via SetAgcThreshold, silently clobbering
    //    the Auto-AGC push just made moments earlier in the same call
    //    stack - Auto AGC's real effect on RX1 audio was close to zero
    //    whenever AGC Mode wasn't Off. Fixed with QSignalBlocker around
    //    both setValue calls.
    static constexpr int kAutoAgcFastAttackTicks = 10; // frames of fast attack after (re-)enable / mode change (about a second at typical frame rates)
    static constexpr double kAutoAgcPushIntervalMs = 500.0; // push the threshold to WDSP at most this often (avoids re-quantising its AGC envelope)
    static constexpr double kAutoAgcThresholdClampLowDb = -160.0;  // lowest threshold ever pushed
    static constexpr double kAutoAgcThresholdClampHighDb = 2.0;    // highest threshold ever pushed
    double _agcBinAverageDb = -200.0;   // NoiseFloorState::quietPowerDb - the running quiet-bin estimate
    double _agcLerpAverageDb = -200.0;  // NoiseFloorState::smoothedDb - the smoothed estimate actually pushed
    int _agcFastAttackTicksRemaining = 0;
    bool _autoAgcWasEnabled = false;
    std::chrono::steady_clock::time_point _agcLastEstimateTime; // for the elapsed-ms attack-time lerp
    std::chrono::steady_clock::time_point _agcLastPushTime;     // for the ~500ms push rate-limit
    // RX2 mirror - Auto AGC re-enabled + extended to RX2, 2026-08-28.
    double _agcBinAverageDb2 = -200.0;
    double _agcLerpAverageDb2 = -200.0;
    int _agcFastAttackTicksRemaining2 = 0;
    bool _autoAgcWasEnabled2 = false;
    std::chrono::steady_clock::time_point _agcLastEstimateTime2;
    std::chrono::steady_clock::time_point _agcLastPushTime2;

    // Per-frame spectrum-bin noise floor estimate: an adapter around hl2::wdsp::UpdateNoiseFloor
    // (noise_floor_tracker.hpp, this project's own module - see it for the algorithm). `pixels` is this tick's live
    // spectrum trace (dB per display column, the same array GetPixels() hands the renderers);
    // `sensitivityFraction` is the required quiet fraction, 0-1 (UI range 1-19 divided by 20); `elapsedMs` is the
    // REAL wall-clock time since the previous call, measured by the caller (frames arrive at the Spectrum FPS rate,
    // not a fixed tick); `fastAttack` widens the per-frame creep from 1 dB to 3 dB and snaps the smoothing.
    static void SpectrumNoiseFloorTick(
        const std::vector<float>& pixels, double sensitivityFraction, double attackMs, double elapsedMs, bool fastAttack,
        double& binAverageDb, double& lerpAverageDb);
};

} // namespace hl2::gui
