// Help menu (2026-09-25): the shipped guides, a Getting started checklist, a shareable diagnostic report and About. Kept in its own
// file because main_window.cpp is already very large; these are ordinary MainWindow members.
#include "main_window.hpp"

#include <QApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QPlainTextEdit>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenuBar>
#include <QComboBox>
#include <QLineEdit>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPushButton>
#include <QSettings>
#include "first_run_wizard.hpp"
#include "settings_window.hpp"
#include "hl2/protocol/metis_discovery.hpp"
#include <QStandardPaths>
#include <QStatusBar>
#include <QSysInfo>
#include <QThread>
#include <QUrl>
#include <QVBoxLayout>

#include "gpu_detection.hpp"
#include "keyboard_shortcuts.hpp"
#include "support_report.hpp"
#include "system_info_dialog.hpp"
#include "translation_service.hpp"
#include "update_check.hpp"
#include "whats_new.hpp"

#ifndef HL2_APP_VERSION
#define HL2_APP_VERSION "0.1.0"
#endif

namespace hl2::gui {

namespace {

QString AppVersion() { return QString::fromLatin1(HL2_APP_VERSION); }

QStringList TailOfFile(const QString& path, int maxLines) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
    QStringList lines = QString::fromUtf8(file.readAll()).split('\n', Qt::SkipEmptyParts);
    if (lines.size() > maxLines) lines = lines.mid(lines.size() - maxLines);
    return lines;
}

QString YesNo(bool value) { return value ? "yes" : "no"; }

} // namespace

void MainWindow::BuildHelpMenu() {
    auto* helpMenu = menuBar()->addMenu("Help");
    // Tooltips on/off lives here (user, 2026-10-11: "move the tool tips to the help menu"); it used to be a tick in Settings > Display.
    _tooltipsAction = helpMenu->addAction("Show tooltips");
    _tooltipsAction->setCheckable(true);
    _tooltipsAction->setChecked(QSettings().value("gui/tooltipsEnabled", true).toBool());
    connect(_tooltipsAction, &QAction::toggled, this, [this](bool on) {
        QSettings().setValue("gui/tooltipsEnabled", on);
        OnTooltipsToggled(on);
    });
    OnTooltipsToggled(_tooltipsAction->isChecked());
    auto* findAction = helpMenu->addAction("Find anything...");
    findAction->setObjectName("findAnythingAction");
    findAction->setShortcut(QKeySequence("Ctrl+K"));
    findAction->setShortcutContext(Qt::ApplicationShortcut);   // from any of the program's windows
    connect(findAction, &QAction::triggered, this, [this] { ShowFindAnything(); });
    auto* healthAction = helpMenu->addAction("Why isn't it working?...");
    connect(healthAction, &QAction::triggered, this, [this] { ShowHealthCheck(); });
    // Kept for that window: the reason the program gave when it last refused or stopped a transmission.
    connect(statusBar(), &QStatusBar::messageChanged, this, [this](const QString& message) {
        if (!IsTransmitRefusal(message)) return;
        _lastTransmitRefusal = message;
        _lastTransmitRefusalAt = QDateTime::currentDateTime();
    });
    auto* shortcutsAction = helpMenu->addAction("Keyboard shortcuts...");
    connect(shortcutsAction, &QAction::triggered, this, [this] {
        auto* dialog = findChild<QDialog*>("keyboardShortcutsDialog", Qt::FindDirectChildrenOnly);
        if (!dialog) dialog = MakeKeyboardShortcutsDialog(this);   // built on first use, then found again
        dialog->show();
        dialog->raise();
        dialog->activateWindow();
    });
    helpMenu->addSeparator();
    auto* wizardAction = helpMenu->addAction("Setup wizard...");
    connect(wizardAction, &QAction::triggered, this, [this] { ShowFirstRunWizard(); });
    auto* whatsNew = helpMenu->addAction("What's new...");
    connect(whatsNew, &QAction::triggered, this, [this] { ShowWhatsNew(0); });
    auto* sysInfo = helpMenu->addAction("System information...");
    connect(sysInfo, &QAction::triggered, this, [this] { ShowSystemInformation(this); });
    auto* report = helpMenu->addAction("Save diagnostic report...");
    connect(report, &QAction::triggered, this, [this] { SaveDiagnosticReport(); });
    auto* reportProblem = helpMenu->addAction("Report a problem...");
    connect(reportProblem, &QAction::triggered, this, [this] { ReportProblem(); });
    auto* updates = helpMenu->addAction("Check for updates...");
    updates->setToolTip("Asks GitHub whether a newer release of this program exists, when you click. It never checks by itself and never downloads or installs anything.");
    connect(updates, &QAction::triggered, this, [this] { CheckForUpdates(); });
    helpMenu->addSeparator();
    auto* about = helpMenu->addAction("About Transmission One SDR");
    connect(about, &QAction::triggered, this, [this] { ShowAbout(); });
}

void MainWindow::OpenShippedDocument(const QString& fileName) {
    const QString path = FindShippedDocument(fileName, QCoreApplication::applicationDirPath());
    if (path.isEmpty()) {
        QMessageBox::information(this, "Document not found",
                                 "The file \"" + fileName + "\" was not found next to the program. Reinstalling the program restores it.");
        return;
    }
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(path))) {
        QMessageBox::information(this, "Could not open the document",
                                 "The document could not be opened. It is here:\n" + QDir::toNativeSeparators(path));
    }
}

// Help > Check for updates: asks GitHub once for the latest release and says whether it is newer than this program. Only on a click; nothing is
// downloaded or installed, a newer release just offers a link to its page. The request carries no personal data.
void MainWindow::CheckForUpdates() {
    const QString repo = QString::fromLatin1(kUpdateRepo);
    const QUrl api = LatestReleaseApiUrl(repo);
    if (api.isEmpty()) {
        QMessageBox::information(this, "Check for updates",
                                 "Update checking is not set up yet: this build does not know where the program is published.");
        return;
    }
    if (_updateCheckBusy) return;
    _updateCheckBusy = true;
    auto* network = new QNetworkAccessManager(this);
    QNetworkRequest request(api);
    request.setRawHeader("User-Agent", "Transmission-One-SDR-update-check");
    request.setRawHeader("Accept", "application/vnd.github+json");
    request.setTransferTimeout(10000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    QNetworkReply* reply = network->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, network, repo] {
        reply->deleteLater();
        network->deleteLater();
        _updateCheckBusy = false;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 404) {
            QMessageBox::information(this, "Check for updates", "No release has been published yet, so there is nothing newer to get.");
            return;
        }
        if (reply->error() != QNetworkReply::NoError) {
            QMessageBox::warning(this, "Check for updates", "Could not reach GitHub:\n" + reply->errorString() + "\n\nCheck the internet connection and try again.");
            return;
        }
        const LatestRelease latest = ParseLatestRelease(reply->readAll());
        if (!latest.valid) {
            QMessageBox::warning(this, "Check for updates", "GitHub's answer could not be read. Try again later.");
            return;
        }
        if (!UpdateIsNewer(AppVersion(), latest.tag)) {
            QMessageBox::information(this, "Check for updates", "You have the newest version (" + AppVersion() + ").\nThe latest release is " + latest.tag + ".");
            return;
        }
        QMessageBox box(QMessageBox::Information, "Check for updates",
                        "A newer version is available: " + latest.tag + "\nYou have " + AppVersion() + ".", QMessageBox::Close, this);
        if (!latest.notes.isEmpty()) box.setDetailedText(latest.notes);
        QPushButton* open = latest.pageUrl.isEmpty() ? nullptr : box.addButton("Open the download page", QMessageBox::AcceptRole);
        box.exec();
        if (open && box.clickedButton() == open) QDesktopServices::openUrl(QUrl(latest.pageUrl));
    });
}

void MainWindow::ShowAbout() {
    QMessageBox box(this);
    box.setWindowTitle("About Transmission One SDR");
    box.setIconPixmap(windowIcon().pixmap(64, 64));
    box.setTextFormat(Qt::RichText);
    box.setText("<b>Transmission One SDR</b> " + AppVersion() +
                "<br>Software for the Hermes Lite 2 SDR transceiver.<br><br>"
                "By 68CT080. Free software under the GNU General Public License, version 3 or later.<br><br>"
                "Built on WDSP (signal processing), whisper.cpp and OpenAI Whisper (speech recognition), sherpa-onnx and Kokoro "
                "(voice), llama.cpp and Google TranslateGemma (translation) and Qt. Full credits and licences are in "
                "CREDITS.md.");
    box.exec();
}

QString MainWindow::GettingStartedHtml() {
    QSettings settings;
    auto line = [](bool ok, const QString& text) {
        return QString("<p>%1 &nbsp;%2</p>").arg(ok ? "<b style='color:#3fb950'>&#10003;</b>" : "<b style='color:#d9483b'>&#10007;</b>", text);
    };
    const bool connected = _connected;
    const bool homeSet = settings.contains("stats/homeLat") && settings.contains("stats/homeLon");
    const bool replay = _replayBuffer.Enabled();
    bool speechModel = false, voice = false, translationModel = false;
    if (_translationService) {
        speechModel = _translationService->ModelInstalled(_translationService->ModelId());
        voice = _translationService->VoiceModelInstalled(_translationService->VoiceModelId());
        translationModel = _translationService->TxModelInstalled(_translationService->TxModelId());
    }

    return
        "<h3>Set-up checklist</h3>"
        "<p>A quick check of what is set up. Anything marked with a cross is optional unless you want that feature.</p>" +
        line(connected, connected ? "The radio is connected." : "Connect the radio with the Connect button on the main window.") +
        line(homeSet, homeSet ? "Your home location is set (used for distance and beam heading)."
                              : "Set your home location in <i>View &gt; Settings</i> to see the distance and beam heading of stations.") +
        line(replay, replay ? "Instant Replay is on: <i>View &gt; Audio and Voice &gt; Instant Replay</i> plays back the last seconds you heard (Ctrl+Shift+R)."
                            : "Instant Replay is off. Switch it on in <i>View &gt; Audio and Voice &gt; Instant Replay</i>.") +
        line(speechModel, speechModel ? "The speech model for live captions is installed."
                                      : "For live captions, download a speech model in <i>View &gt; Audio and Voice &gt; Live Translation</i>.") +
        line(translationModel, translationModel ? "The translation model is installed (better translations of other languages)."
                                                : "For the best translations, download the translation model in <i>View &gt; Audio and Voice &gt; Live Translation</i>.") +
        line(voice, voice ? "The voice is installed (speaks translations and announcements: Ctrl+Shift+F)."
                          : "To hear translations and frequency announcements spoken, download the voice in <i>View &gt; Audio and Voice &gt; Live Translation</i>.");
}

void MainWindow::ShowWhatsNew(int sinceRevision) {
    QDialog dialog(this);
    dialog.setWindowTitle("What's new");
    auto* layout = new QVBoxLayout(&dialog);
    auto* text = new QLabel(&dialog);
    text->setTextFormat(Qt::RichText);
    text->setWordWrap(true);
    text->setText(WhatsNewHtml(sinceRevision));
    layout->addWidget(text);
    auto* closeButton = new QPushButton("Close", &dialog);
    layout->addWidget(closeButton, 0, Qt::AlignRight);
    connect(closeButton, &QPushButton::clicked, &dialog, &QDialog::accept);
    dialog.resize(600, dialog.sizeHint().height());
    dialog.exec();
}

void MainWindow::MaybeShowWhatsNew() {
    if (qEnvironmentVariableIsSet("HL2_GRAB_WINDOW") || qEnvironmentVariableIsSet("HL2_GRAB_EQ_STYLES") || qEnvironmentVariableIsSet("HL2_TOOLTIP_AUDIT")) return;
    QSettings settings;
    const int latest = LatestWhatsNewRevision();
    const int seen = settings.value("whatsNew/seenRevision", 0).toInt();
    const auto since = WhatsNewSince(seen, settings.value("firstRun/completed", false).toBool(), latest);
    if (seen < latest) settings.setValue("whatsNew/seenRevision", latest);   // shown, or deliberately skipped for a fresh install: either way, not again
    if (since) ShowWhatsNew(*since);
}

void MainWindow::ShowFirstRunWizard() {
    FirstRunHooks hooks;
    hooks.radioConnected = [this] { return _connected; };
    hooks.radioAdapterName = [this] { return _connectedAdapterSummary; };
    hooks.connectRadio = [this] { if (!_connected) OnConnectClicked(); };
    hooks.openSettings = [this] { ShowSettingsWindow(); };
    hooks.applyGraphics = [this](bool lowPower, bool gpuSpectrum) {
        if (!_settingsWindow) return;
        if (lowPower) _settingsWindow->SetLowPowerMode(true);
        else _settingsWindow->SetLowPowerMode(false);
        _settingsWindow->SetGpuSpectrum(gpuSpectrum);
    };
    hooks.checklistHtml = [this] { return GettingStartedHtml(); };
    hooks.importSettings = [this] { OnImportOperatorProfileClicked(); };
    hooks.operatorNow = [this] {
        return QStringList{_ft8MyCallEdit ? _ft8MyCallEdit->text() : QString(), _ft8MyGridEdit ? _ft8MyGridEdit->text() : QString()};
    };
    hooks.bandPlans = [this] {
        std::vector<FirstRunChoice> out;
        if (!_bandPlanCombo) return out;
        for (int i = 0; i < _bandPlanCombo->count(); ++i) out.push_back({_bandPlanCombo->itemText(i), QString::number(_bandPlanCombo->itemData(i).toInt()), i == _bandPlanCombo->currentIndex()});
        return out;
    };
    hooks.applyOperator = [this](const QString& call, const QString& grid, const QString& bandPlanId) {
        if (_ft8MyCallEdit && !call.isEmpty()) _ft8MyCallEdit->setText(call);
        if (_ft8MyGridEdit && !grid.isEmpty()) _ft8MyGridEdit->setText(grid);
        if (_bandPlanCombo) {
            const int index = _bandPlanCombo->findData(bandPlanId.toInt());
            if (index >= 0) _bandPlanCombo->setCurrentIndex(index);
        }
    };
    auto deviceList = [](QComboBox* combo) {
        std::vector<FirstRunChoice> out;
        if (!combo) return out;
        for (int i = 0; i < combo->count(); ++i) {
            if (!combo->itemData(i).isValid()) continue;   // the "enumeration failed" placeholder
            out.push_back({combo->itemText(i), combo->itemData(i).toString(), i == combo->currentIndex()});
        }
        return out;
    };
    hooks.outputDevices = [this, deviceList] { return deviceList(_audioOutputCombo); };
    hooks.inputDevices = [this, deviceList] { return deviceList(_audioInputCombo); };
    hooks.applyAudio = [this](const QString& outputId, const QString& inputId) {
        auto choose = [](QComboBox* combo, const QString& id) {
            if (!combo) return;
            const int index = combo->findData(id);
            if (index >= 0 && index != combo->currentIndex()) combo->setCurrentIndex(index);   // the combo's own handler saves the choice
        };
        choose(_audioOutputCombo, outputId);
        choose(_audioInputCombo, inputId);
    };
    FirstRunWizard wizard(std::move(hooks), this);
    wizard.exec();
}

void MainWindow::MaybeShowFirstRunWizard() {
    // Only the first launch of an INSTALLED copy (the installer leaves optional/installed.txt next to the program and clears the done-marker on
    // every install); a development build, a screenshot or audit run, or an operator who has already finished or skipped it never sees it by itself.
    if (qEnvironmentVariableIsSet("HL2_GRAB_WINDOW") || qEnvironmentVariableIsSet("HL2_GRAB_EQ_STYLES") || qEnvironmentVariableIsSet("HL2_TOOLTIP_AUDIT")) return;
    if (!qEnvironmentVariableIsSet("HL2_FORCE_FIRST_RUN")) {
        if (QSettings().value("firstRun/completed", false).toBool()) return;
        if (!QFile::exists(QCoreApplication::applicationDirPath() + "/optional/installed.txt")) return;
    }
    ShowFirstRunWizard();
}

DiagnosticInfo MainWindow::CollectDiagnosticInfo(bool includeCrashLog) {
    DiagnosticInfo info;
    info.appVersion = AppVersion();
    info.buildInfo = QString("built %1 %2, Qt %3").arg(__DATE__, __TIME__, QString::fromLatin1(qVersion()));

    {
        // Graphics detail (2026-10-13): every adapter with make and driver, Direct3D 11, and whether the GPU spectrum could work here.
        const GpuReport graphics = DetectGpus();
        int n = 0;
        int softwareSkipped = 0;
        for (const auto& a : graphics.adapters) {
            if (a.isSoftware && graphics.hasRealAdapter) { ++softwareSkipped; continue; }   // Windows always lists its software renderer, once or twice
            info.facts << QString("Graphics adapter %1: %2 [%3], driver %4, %5, %6 MB own memory, %7 MB shared")
                              .arg(++n).arg(QString::fromStdString(a.name), QString::fromStdString(a.vendor),
                                         a.driverVersion.empty() ? QString("unknown") : QString::fromStdString(a.driverVersion),
                                         a.isSoftware ? QString("software only - NO graphics driver is installed") : (a.isIntegrated ? QString("onboard/integrated") : QString("dedicated card")))
                              .arg(a.dedicatedVideoMemoryBytes / (1024ull * 1024ull)).arg(a.sharedSystemMemoryBytes / (1024ull * 1024ull));
        }
        if (softwareSkipped > 0) info.facts << "(Windows' own software renderer is also present, as on every PC - not a graphics card)";
        if (graphics.adapters.empty()) info.facts << "Graphics adapters: none found";
        info.facts << "Direct3D 11 hardware: " + (graphics.d3d11Hardware ? QString("yes, feature level ") + QString::fromStdString(graphics.d3d11FeatureLevel) : QString("no"));
        const int backend = QSettings().value("gui/rendererBackend", 0).toInt();
        std::string why;
        const bool usable = GpuRenderingUsable(backend, &why);
        const OpenGlProbe& gl = ProbeOpenGl();
        info.facts << "OpenGL: " + (gl.version.empty() ? QString("not available") : QString::fromStdString(gl.version)) +
                          (gl.renderer.empty() ? QString() : QString(" on ") + QString::fromStdString(gl.renderer));
        info.facts << QString("GPU spectrum possible with the %1 renderer: %2")
                          .arg(backend == 1 ? "Direct3D 11" : "OpenGL").arg(usable ? QString("yes") : QString("no - ") + QString::fromStdString(why));
    }
    const GpuInfo gpu = DetectPrimaryGpu();
    info.facts << "System: " + QSysInfo::prettyProductName() + " (" + QSysInfo::currentCpuArchitecture() + "), " +
                      QString::number(QThread::idealThreadCount()) + " logical processors";
    info.facts << "Graphics card: " + (gpu.detected ? QString::fromStdString(gpu.name) : QString("not detected")) + ", " +
                      QString::number(gpu.dedicatedVideoMemoryBytes / (1024ull * 1024ull)) + " MB dedicated memory" +
                      (gpu.detected ? QString(" - treated as ") + (gpu.isIntegrated ? "integrated" : "dedicated") + " (" + QString::fromStdString(gpu.method) + ")" : QString());
    {
        // A crash log from an earlier run (written by main.cpp's last-resort handler), so a tester knows there is something to send.
        const QFileInfo crash(QDir::tempPath() + "/TransmissionOneSDR_crash.txt");
        if (crash.exists()) info.facts << "A crash log from " + crash.lastModified().toString("yyyy-MM-dd HH:mm") + " is in the temp folder (TransmissionOneSDR_crash.txt) - please send it with this report";
    }
    info.facts << "Radio connected: " + YesNo(_connected);
    info.facts << "Radio data packets received since connecting: " + QString::number(_iqPacketsSeen.load()) +
                      (_connected && _iqPacketsSeen.load() == 0 ? QString("  (none - the radio is not sending to this PC)") : QString());
    if (const auto lost = _session ? _session->LostPackets() : std::nullopt) {
        info.facts << "Radio data packets lost since connecting: " + QString::number(*lost);
    }
    // How long the receive chain takes for each block of radio data (noise reduction included) against the time that block lasts.
    // A chain that is often slower than its audio is what stutters and loses packets.
    for (int receiver = 0; receiver < 2; ++receiver) {
        const hl2::wdsp::RxChannel* channel = receiver == 1 ? _rx2.get() : _rx.get();
        if (!channel) continue;
        const auto timing = channel->Timing();
        if (timing.blocks == 0) continue;
        info.facts << QString("Receiver %1 audio processing: average %2 ms, slowest %3 ms for a block that lasts %4 ms; %5 of %6 blocks took longer than that")
                          .arg(receiver + 1).arg(timing.meanMs, 0, 'f', 2).arg(timing.maxMs, 0, 'f', 2).arg(timing.budgetMs, 0, 'f', 1)
                          .arg(timing.overBudget).arg(timing.blocks);
    }
    {
        const QSettings noise;
        info.facts << QString("Neural noise reduction (NNR): %1, model %2, Auto NR %3")
                          .arg(noise.value("rx/nnrEnabled", false).toBool() ? "on" : "off")
                          .arg(noise.value("rx/nnrModel", 0).toInt() == 1 ? "Premium" : "Standard")
                          .arg(noise.value("rx/autoNr", false).toBool() ? "on" : "off");
    }
    if (_radioReportedBusy) info.facts << "The radio last reported that it was in use by another program or computer.";
    if (!_connectedAdapterSummary.isEmpty()) info.facts << "Radio found on network adapter: " + _connectedAdapterSummary;
    {
        QStringList adapters;
        for (const auto& a : hl2::protocol::MetisDiscovery::ListAdapters()) adapters << QString::fromStdString(a.Name()) + (a.IsWireless ? " [Wi-Fi]" : "");   // names only - the report holds no IP address
        info.facts << "Network adapters up: " + (adapters.isEmpty() ? QString("none") : adapters.join("; "));
        const QString chosen = QSettings().value("network/adapterId").toString();
        info.facts << "Network adapter chosen in Settings: " + (chosen.isEmpty() ? QString("Automatic") : QString("a specific adapter"));
    }
    info.facts << "FreeDV on: " + YesNo(_freeDvEnabled.load());
    info.facts << "Instant Replay on: " + YesNo(_replayBuffer.Enabled());
    if (_translationService) {
        const auto& t = *_translationService;
        info.facts << "Captions on: " + YesNo(t.Enabled()) + ", translate to English: " + YesNo(t.TranslateToEnglish()) +
                          ", language: " + t.Language() + ", threads: " + QString::number(t.Threads());
        info.facts << "Speech model: " + t.ModelId() + " (installed: " + YesNo(t.ModelInstalled(t.ModelId())) + ")";
        info.facts << "Voice: " + t.VoiceModelId() + " (installed: " + YesNo(t.VoiceModelInstalled(t.VoiceModelId())) +
                          ", speaking on: " + YesNo(t.SpeakEnabled()) + ", volume " + QString::number(t.VoiceVolumePercent()) + "%)";
        info.facts << "Translation model: " + t.TxModelId() + " (installed: " + YesNo(t.TxModelInstalled(t.TxModelId())) + ")";
        info.facts << "Captions status: " + t.LastStatus().text;
        info.facts << "Voice status: " + t.LastVoiceStatus().text;

        for (const QString& line : TailOfFile(t.LogFilePath(), 150)) info.logLines << SanitizeLogLine(line);
    }
    const QString audioLog = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/audio_open.log";
    const QStringList audioTail = TailOfFile(audioLog, 40);
    if (!audioTail.isEmpty()) {
        info.logLines << "-- audio device log (last lines) --";
        for (const QString& line : audioTail) info.logLines << SanitizeLogLine(line);
    }

    if (includeCrashLog) {
        // The three files main.cpp's crash handlers write to the temp folder; a crash log is short, so 200 lines is the whole of it.
        for (const char* name : {"TransmissionOneSDR_crash.txt", "TransmissionOneSDR_stacktrace.txt", "TransmissionOneSDR_nvidia_crash_diag.txt"}) {
            const QStringList crashTail = TailOfFile(QDir::tempPath() + "/" + name, 200);
            if (crashTail.isEmpty()) continue;
            info.logLines << QString("-- %1 from an earlier run --").arg(name);
            for (const QString& line : crashTail) info.logLines << SanitizeLogLine(line);
        }
    }
    return info;
}

void MainWindow::SaveDiagnosticReport() {
    const DiagnosticInfo info = CollectDiagnosticInfo(/*includeCrashLog=*/false);
    const QString suggested = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) +
                              "/Transmission One SDR diagnostic report " + QDateTime::currentDateTime().toString("yyyy-MM-dd HH-mm-ss") + ".txt";
    const QString path = QFileDialog::getSaveFileName(this, "Save diagnostic report", suggested, "Text file (*.txt)");
    if (path.isEmpty()) return;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        statusBar()->showMessage("Could not save " + path, 8000);
        return;
    }
    file.write(BuildDiagnosticReport(info).toUtf8());
    statusBar()->showMessage("Diagnostic report saved: " + path, 8000);
}

// Help > Report a problem: one step for a tester. They say what happened; the file that comes out holds that, the diagnostic facts, the
// recent logs and the crash log of an earlier run (if there is one), so nobody has to be asked for four separate files.
void MainWindow::ReportProblem() {
    QDialog dialog(this);
    dialog.setWindowTitle("Report a problem");
    dialog.resize(560, 420);
    auto* layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel("What happened? What were you doing, what did you expect, and what did you see instead?", &dialog));
    auto* text = new QPlainTextEdit(&dialog);
    text->setPlaceholderText("For example: I turned on Live Translation while listening to a Polish station and the captions stayed in Polish.");
    layout->addWidget(text, 1);
    auto* crashCheck = new QCheckBox("Include the crash log from an earlier run (if there is one)", &dialog);
    crashCheck->setChecked(true);
    layout->addWidget(crashCheck);
    auto* note = new QLabel("The file is saved on this computer only; nothing is sent. It holds your description exactly as typed, plus system "
                            "details and recent activity logs (callsigns, locations, IP addresses and anything said on the air are removed from the "
                            "logs). Please do not type anything private. Look at it before you send it.", &dialog);
    note->setWordWrap(true);
    layout->addWidget(note);
    // Where to send the saved file (2026-12-01, user request). The link opens the user's own email program; nothing is sent by itself.
    auto* sendTo = new QLabel("Email the saved file to <a href=\"mailto:T1SDR@outlook.com\">T1SDR@outlook.com</a>", &dialog);
    sendTo->setTextInteractionFlags(Qt::TextBrowserInteraction | Qt::TextSelectableByKeyboard);
    sendTo->setOpenExternalLinks(true);
    layout->addWidget(sendTo);
    auto* buttons = new QDialogButtonBox(&dialog);
    auto* save = buttons->addButton("Save report...", QDialogButtonBox::AcceptRole);
    buttons->addButton(QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    save->setDefault(true);
    if (dialog.exec() != QDialog::Accepted) return;

    DiagnosticInfo info = CollectDiagnosticInfo(crashCheck->isChecked());
    info.userDescription = text->toPlainText();
    const QString suggested = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) +
                              "/Transmission One SDR problem report " + QDateTime::currentDateTime().toString("yyyy-MM-dd HH-mm-ss") + ".txt";
    const QString path = QFileDialog::getSaveFileName(this, "Save problem report", suggested, "Text file (*.txt)");
    if (path.isEmpty()) return;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, "Report a problem", "Could not save the file:\n" + QDir::toNativeSeparators(path));
        return;
    }
    file.write(BuildDiagnosticReport(info).toUtf8());
    file.close();
    QMessageBox::information(this, "Report a problem", "Saved:\n" + QDir::toNativeSeparators(path) + "\n\nEmail this file to T1SDR@outlook.com, together with a screenshot if it helps.");
}

} // namespace hl2::gui
