// Voice control for hands-free / eyes-free operation (2026-09-26). Hold F12 (or press Ctrl+Shift+V to start and again to stop), say a
// command, and the program does it and answers aloud. Every answer is also sent to the operator's screen reader (when one is running)
// and to the status bar. It never transmits: see hl2::translate::ParseVoiceCommand.
#include "main_window.hpp"

#include <QAccessible>
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDateTime>
#include <QEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QSettings>
#include <QSlider>
#include <QStatusBar>

#include <cmath>

#include "band_conditions.hpp"
#include "band_conditions_service.hpp"
#include "hl2/translate/announcement.hpp"
#include "meter_widget.hpp"
#include "vfo_display.hpp"
#include "hl2/translate/voice_commands.hpp"
#include "translation_service.hpp"

namespace hl2::gui {

using hl2::translate::VoiceAction;
using hl2::translate::VoiceCommand;

namespace {

// F12 (hold) and Ctrl+Shift+V (press to start, press to stop), seen anywhere in the program.
class VoiceKeyFilter final : public QObject {
public:
    std::function<bool()> enabled;
    std::function<void()> press;      // start listening
    std::function<void()> release;    // stop listening
    std::function<void()> toggle;
    bool eventFilter(QObject* watched, QEvent* event) override {
        Q_UNUSED(watched);
        if (event->type() != QEvent::KeyPress && event->type() != QEvent::KeyRelease) return false;
        auto* key = static_cast<QKeyEvent*>(event);
        if (!enabled || !enabled()) return false;
        const bool isF12 = key->key() == Qt::Key_F12 && key->modifiers() == Qt::NoModifier;
        const bool isToggle = key->key() == Qt::Key_V && key->modifiers() == (Qt::ControlModifier | Qt::ShiftModifier);
        if (isF12) {
            if (key->isAutoRepeat()) return true;   // holding the key repeats it: only the first press and the release count
            if (event->type() == QEvent::KeyPress) { if (press) press(); }
            else if (release) release();
            return true;
        }
        if (isToggle && event->type() == QEvent::KeyPress && !key->isAutoRepeat()) {
            if (toggle) toggle();
            return true;
        }
        return false;
    }
};

// A short beep so the operator knows it is listening (rising) or has stopped (falling), even with no voice installed.
std::vector<float> Cue(bool start) {
    constexpr int kRate = 48000;
    const int samples = kRate * 110 / 1000;
    std::vector<float> tone(static_cast<std::size_t>(samples));
    for (int i = 0; i < samples; ++i) {
        const double t = static_cast<double>(i) / kRate;
        const double progress = static_cast<double>(i) / samples;
        const double freq = start ? 700.0 + 500.0 * progress : 1200.0 - 500.0 * progress;
        const double envelope = std::sin(3.14159265358979 * progress);   // fade in and out: no click
        tone[static_cast<std::size_t>(i)] = static_cast<float>(0.35 * envelope * std::sin(2.0 * 3.14159265358979 * freq * t));
    }
    return tone;
}

QString Metres(double m) { return QString::number(static_cast<int>(std::lround(m))) + " metres"; }

} // namespace

void MainWindow::BuildVoiceControl() {
    _voiceControlEnabled = QSettings().value("voiceControl/enabled", true).toBool();

    // Screen readers: the hand-painted displays get names, and a Tab stop so they can be reached and read.
    if (_vfoDisplay) {
        _vfoDisplay->setAccessibleName("Receiver 1 frequency");
        _vfoDisplay->setFocusPolicy(Qt::TabFocus);
    }
    if (_vfoDisplay2) {
        _vfoDisplay2->setAccessibleName("Receiver 2 frequency");
        _vfoDisplay2->setFocusPolicy(Qt::TabFocus);
    }
    if (_sMeterBar) _sMeterBar->setAccessibleName("S meter");

    auto* filter = new VoiceKeyFilter();
    filter->setParent(this);
    filter->enabled = [this] { return _voiceControlEnabled && _translationService != nullptr; };
    filter->press = [this] { if (_translationService && _translationService->BeginVoiceCommand()) PlayVoiceCue(true); };
    filter->release = [this] { if (_translationService) _translationService->EndVoiceCommand(); };
    filter->toggle = [this] {
        if (!_translationService) return;
        if (_voiceListening) _translationService->EndVoiceCommand();
        else if (_translationService->BeginVoiceCommand()) PlayVoiceCue(true);
    };
    qApp->installEventFilter(filter);

    if (_translationService) {
        connect(_translationService.get(), &TranslationService::VoiceCommandListening, this, [this](bool listening) {
            _voiceListening = listening;
            if (!listening) PlayVoiceCue(false);
        });
        connect(_translationService.get(), &TranslationService::VoiceCommandHeard, this, [this](const QString& text) { OnVoiceCommand(text); });
        connect(_translationService.get(), &TranslationService::VoiceCommandStatus, this, [this](const QString& text, bool failed) {
            if (!failed) return;
            // "Nothing clear was heard" and friends: keep the answer short and the same each time.
            const bool problemWithSetup = text.startsWith("No microphone") || text.startsWith("The microphone") || text.startsWith("Download") ||
                                          text.startsWith("The speech model") || text.startsWith("Transmit translation");
            SpeakToOperator(problemWithSetup ? text : QString("I did not catch that. Please try again."));
        });
    }

    auto* voiceMenu = menuBar()->findChild<QMenu*>("viewMenu");
    QMenu* target = voiceMenu;
    if (!target) {
        for (QAction* action : menuBar()->actions()) {
            if (action->text().remove('&') == "View" && action->menu()) target = action->menu();
        }
    }
    if (!target) return;
    auto* menu = target->addMenu("Voice Control");
    auto* enabled = menu->addAction("Voice control on (hold F12 and speak a command)");
    enabled->setCheckable(true);
    enabled->setChecked(_voiceControlEnabled);
    connect(enabled, &QAction::toggled, this, [this](bool on) {
        _voiceControlEnabled = on;
        QSettings().setValue("voiceControl/enabled", on);
        SpeakToOperator(on ? "Voice control on. Hold F12 and say a command." : "Voice control off.");
    });
    auto* listen = menu->addAction("Listen for one command (Ctrl+Shift+V)");
    connect(listen, &QAction::triggered, this, [this] {
        if (!_translationService) return;
        if (_voiceListening) _translationService->EndVoiceCommand();
        else if (_translationService->BeginVoiceCommand()) PlayVoiceCue(true);
    });
    auto* help = menu->addAction("What can I say?...");
    connect(help, &QAction::triggered, this, [this] {
        QMessageBox::information(this, "Voice control", QString::fromStdString(hl2::translate::VoiceCommandHelpText()));
        if (_translationService && _translationService->VoiceModelInstalled(_translationService->VoiceModelId())) {
            SpeakToOperator(QString::fromStdString(hl2::translate::VoiceCommandHelpText()));
        }
    });

    // Tell a screen-reader user how to get started, the first time one connects.
    if (QAccessible::isActive()) {
        SpeakToOperator("Transmission One S D R. Voice control is " + QString(_voiceControlEnabled ? "on: hold F12 and say a command, or say help." : "off."));
    }
}

void MainWindow::PlayVoiceCue(bool start) {
    if (!_voiceControlEnabled) return;
    _replayMixer.SetVoiceGain(1.0f);
    _replayMixer.SetDuckAmount(0.5f);
    _replayMixer.Push(Cue(start));
}

void MainWindow::SpeakToOperator(const QString& text) {
    if (text.isEmpty()) return;
    _lastSpoken = text;
    statusBar()->showMessage(text, 10000);
    // The operator's own screen reader (NVDA, JAWS, Narrator) says it too.
    if (QAccessible::isActive()) {
        QAccessibleAnnouncementEvent announcement(this, text);
        announcement.setPoliteness(QAccessible::AnnouncementPoliteness::Assertive);
        QAccessible::updateAccessibility(&announcement);
    }
    // And the program's own natural voice, when it has been downloaded.
    if (_translationService && _translationService->VoiceModelInstalled(_translationService->VoiceModelId())) _translationService->Announce(text);
}

void MainWindow::OnVoiceCommand(const QString& heard) {
    ExecuteVoiceCommand(hl2::translate::ParseVoiceCommand(heard.toStdString()));
}

QString MainWindow::VoiceStatusSentence() const {
    const QString mode = _rxModeCombo ? _rxModeCombo->currentText() : QString();
    const bool haveSignal = _connected && _sMeterBar;
    QString text = QString::fromStdString(hl2::translate::BuildAnnouncement(CurrentFrequencyMhz(), mode.toStdString(), haveSignal ? _sMeterBar->Value() : -140.0, haveSignal));
    if (_bandCombo && !_bandCombo->currentText().isEmpty()) text += " Band " + _bandCombo->currentText() + ".";
    return text;
}

void MainWindow::SpeakBandConditions() {
    const SolarData solar = BandConditionsService::Instance().Data();
    if (!solar.valid) {
        SpeakToOperator("There are no band conditions yet.");
        return;
    }
    SpeakToOperator(BandAdvice(solar, IsNightAtHome()));
}

void MainWindow::ExecuteVoiceCommand(const VoiceCommand& command) {
    using hl2::wdsp::RxMode;
    auto needsRadio = [this]() -> bool {
        if (_connected) return false;
        SpeakToOperator("The radio is not connected.");
        return true;
    };

    switch (command.action) {
    case VoiceAction::None:
        SpeakToOperator("I did not understand that. Say help for a list of commands.");
        break;
    case VoiceAction::RefusedTransmit:
        SpeakToOperator("Voice control never transmits. Use your normal push to talk.");
        break;
    case VoiceAction::TuneFrequency:
        if (needsRadio()) break;
        TouchTuneToFrequencyMhz(command.number);
        SpeakToOperator(QString::fromStdString(hl2::translate::SpokenFrequency(CurrentFrequencyMhz())) + ".");
        break;
    case VoiceAction::SelectBand: {
        if (needsRadio()) break;
        int found = -1;
        for (int i = 0; _bandCombo && i < _bandCombo->count(); ++i) {
            if (_bandCombo->itemText(i).startsWith(QString::number(static_cast<int>(command.number)) + "m")) { found = i; break; }
        }
        if (found < 0) { SpeakToOperator(Metres(command.number) + " is not available on this radio."); break; }
        TouchSelectBandIndex(found);
        SpeakToOperator(Metres(command.number) + ", " + QString::fromStdString(hl2::translate::SpokenFrequency(CurrentFrequencyMhz())) + ".");
        break;
    }
    case VoiceAction::StepBand:
        if (needsRadio()) break;
        TouchStepBand(static_cast<int>(command.number));
        SpeakToOperator((_bandCombo ? _bandCombo->currentText() : QString("Band")) + ", " + QString::fromStdString(hl2::translate::SpokenFrequency(CurrentFrequencyMhz())) + ".");
        break;
    case VoiceAction::SetMode: {
        if (needsRadio()) break;
        const QString m = QString::fromStdString(command.text);
        const RxMode mode = m == "USB" ? RxMode::Usb : m == "LSB" ? RxMode::Lsb : m == "CW" ? RxMode::CwU : m == "AM" ? RxMode::Am
                            : m == "FM" ? RxMode::Fm : m == "SAM" ? RxMode::Sam : RxMode::DigU;
        TouchSetRxMode(mode);
        SpeakToOperator(QString::fromStdString(hl2::translate::SpokenMode(m.toStdString())) + ".");
        break;
    }
    case VoiceAction::StepFrequency: {
        if (needsRadio()) break;
        const double mhz = CurrentFrequencyMhz() + command.number / 1'000'000.0;
        TouchTuneToFrequencyMhz(mhz);
        SpeakToOperator(QString::fromStdString(hl2::translate::SpokenFrequency(CurrentFrequencyMhz())) + ".");
        break;
    }
    case VoiceAction::VolumeSet:
        TouchSetVolume(static_cast<int>(std::lround(command.number)));
        SpeakToOperator(QString("Volume %1 percent.").arg(_volumeSlider ? _volumeSlider->value() : static_cast<int>(command.number)));
        break;
    case VoiceAction::VolumeChange:
        if (_volumeSlider) TouchSetVolume(_volumeSlider->value() + static_cast<int>(std::lround(command.number)));
        SpeakToOperator(QString("Volume %1 percent.").arg(_volumeSlider ? _volumeSlider->value() : 0));
        break;
    case VoiceAction::Mute:
        if (!_volumeSlider) break;
        if (command.flag) {
            if (_volumeSlider->value() > 0) _mutedVolume = _volumeSlider->value();
            TouchSetVolume(0);
            SpeakToOperator("Muted.");
        } else {
            TouchSetVolume(_mutedVolume > 0 ? _mutedVolume : 50);
            SpeakToOperator(QString("Unmuted. Volume %1 percent.").arg(_volumeSlider->value()));
        }
        break;
    case VoiceAction::NoiseReduction:
        TouchSetNoiseReductionEnabled(command.flag);
        SpeakToOperator(command.flag ? "Noise reduction on." : "Noise reduction off.");
        break;
    case VoiceAction::NoiseBlanker:
        TouchSetNb1Enabled(command.flag);
        SpeakToOperator(command.flag ? "Noise blanker on." : "Noise blanker off.");
        break;
    case VoiceAction::AutoNotch:
        TouchSetAnfEnabled(command.flag);
        SpeakToOperator(command.flag ? "Auto notch on." : "Auto notch off.");
        break;
    case VoiceAction::FilterWider:
        TouchStepFilterWidth(+1);
        SpeakToOperator("Filter wider.");
        break;
    case VoiceAction::FilterNarrower:
        TouchStepFilterWidth(-1);
        SpeakToOperator("Filter narrower.");
        break;
    case VoiceAction::ReadFrequency: {
        const QString mode = _rxModeCombo ? _rxModeCombo->currentText() : QString();
        SpeakToOperator(QString::fromStdString(hl2::translate::SpokenFrequency(CurrentFrequencyMhz())) + ", " +
                        QString::fromStdString(hl2::translate::SpokenMode(mode.toStdString())) + ".");
        break;
    }
    case VoiceAction::ReadSignal:
        if (needsRadio()) break;
        SpeakToOperator("Signal " + QString::fromStdString(hl2::translate::SpokenSignal(_sMeterBar ? _sMeterBar->Value() : -140.0)) + ".");
        break;
    case VoiceAction::ReadStatus:
        SpeakToOperator(VoiceStatusSentence());
        break;
    case VoiceAction::ReplayLast:
        ReplayLast(command.number);   // the confirmation is the replay itself
        break;
    case VoiceAction::StopReplay:
        StopReplay();
        break;
    case VoiceAction::ReadBandConditions: {
        auto& service = BandConditionsService::Instance();
        if (service.Data().valid && service.FetchedAt().secsTo(QDateTime::currentDateTime()) < 6 * 3600) { SpeakBandConditions(); break; }
        // Nothing recent: fetch quietly and read the advice when it arrives.
        SpeakToOperator("Fetching band conditions.");
        connect(&service, &BandConditionsService::Updated, this, [this] { SpeakBandConditions(); }, Qt::SingleShotConnection);
        connect(&service, &BandConditionsService::Failed, this, [this](const QString& why) {
            SpeakToOperator(BandConditionsService::Instance().Data().valid ? QString("I could not get fresh figures.") : why);
        }, Qt::SingleShotConnection);
        service.FetchIfNeeded(true);
        break;
    }
    case VoiceAction::ReadCaptions: {
        const QStringList lines = _translationService ? _translationService->RecentCaptionLines(3) : QStringList();
        SpeakToOperator(lines.isEmpty() ? QString("There are no captions yet. Live captions may be off.") : lines.join(" ... "));
        break;
    }
    case VoiceAction::ReadStations: {
        const QStringList lines = _translationService ? _translationService->RecentStationLines(5) : QStringList();
        SpeakToOperator(lines.isEmpty() ? QString("No stations heard yet.") : "Heard: " + lines.join(". ") + ".");
        break;
    }
    case VoiceAction::CaptionsOnOff:
        if (_translationService) _translationService->SetEnabled(command.flag);
        SpeakToOperator(command.flag ? "Captions on." : "Captions off.");
        break;
    case VoiceAction::SpokenTranslationOnOff:
        if (_translationService) _translationService->SetSpeakEnabled(command.flag);
        SpeakToOperator(command.flag ? "Spoken translation on." : "Spoken translation off.");
        break;
    case VoiceAction::Help:
        SpeakToOperator(QString::fromStdString(hl2::translate::VoiceCommandHelpText()));
        break;
    case VoiceAction::Repeat:
        SpeakToOperator(_lastSpoken.isEmpty() ? QString("There is nothing to repeat.") : _lastSpoken);
        break;
    case VoiceAction::StopSpeaking:
        if (_translationService) _translationService->StopSpeech();
        break;
    }
}

} // namespace hl2::gui
