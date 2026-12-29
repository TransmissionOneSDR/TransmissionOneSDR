#include "health_check.hpp"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace hl2::gui {

namespace {

using Findings = std::vector<HealthFinding>;
using L = HealthLevel;
using F = HealthFix;

void Add(Findings& found, L level, const QString& problem, const QString& advice, F fix = F::None) {
    found.push_back({level, problem, advice, fix});
}

// Nothing else is worth saying until the radio is there and talking. True when it is.
bool RadioThere(const HealthState& s, Findings& found) {
    if (!s.connected) {
        Add(found, L::Problem, "The radio is not connected.", "Press Connect on the main window. Check that the radio has power and a network cable.", F::Connect);
        return false;
    }
    if (s.radioBusy) {
        Add(found, L::Problem, "The radio says another program or computer is using it.", "Close the other program, then disconnect and connect again.", F::Connect);
    }
    if (s.noRadioData) {
        Add(found, L::Problem, "Connected, but nothing has arrived from the radio.",
            "A firewall may be blocking it, or another program is using the radio. Check the network, then disconnect and connect again.", F::Connect);
    }
    if (s.packetsLost > 0) {
        const bool many = s.packetsLost * 1000 > s.packetsReceived;   // more than one in a thousand
        Add(found, many ? L::Possible : L::Note, QString("%1 packets from the radio have been lost since connecting.").arg(s.packetsLost),
            "Lost packets are short gaps in what is received. A wired network and fewer busy programs on this PC help.");
    }
    return true;
}

} // namespace

std::vector<HealthFinding> DiagnoseSound(const HealthState& s) {
    Findings found;
    if (!RadioThere(s, found)) return found;
    if (!s.transmittingWith.isEmpty()) {
        Add(found, L::Note, "The radio is transmitting (" + s.transmittingWith + ").", "The receiver is silent while transmitting. This is normal.");
    }
    if (s.volumePercent <= 0) Add(found, L::Problem, "The receive volume is at zero.", "Turn up the volume.", F::Volume);
    else if (s.volumePercent < 8) Add(found, L::Possible, "The receive volume is very low.", "Turn up the volume.", F::Volume);
    if (s.speakerMissing && !s.usingAsio) {
        Add(found, L::Problem, "The speaker chosen in Settings is not on this PC at the moment.",
            "Plug it in, or choose another output. A change takes effect the next time you connect.", F::AudioDevices);
    }
    if (s.keyerRecording) Add(found, L::Problem, "A voice keyer clip is being recorded.", "The speaker is muted until the recording stops.");
    if (s.freeDvOn) {
        Add(found, L::Possible, "FreeDV is switched on.", "Only decoded FreeDV speech is heard: ordinary stations are silent. Switch FreeDV off to hear them.", F::FreeDv);
    }
    const QString squelch = "If the sound is missing or cuts in and out, switch it off, or lower its level.";
    if (s.squelchOn) Add(found, L::Possible, "RX1's squelch is on.", squelch, F::Squelch);
    if (s.amSquelchOn) Add(found, L::Possible, "RX1's AM squelch is on.", squelch, F::AmSquelch);
    if (s.fmSquelchOn) Add(found, L::Possible, "RX1's FM squelch is on.", squelch, F::FmSquelch);
    if (s.rx2On && s.rx2VolumePercent <= 0) Add(found, L::Possible, "RX2's volume is at zero.", "Turn it up to hear the second receiver.", F::Rx2Volume);
    return found;
}

std::vector<HealthFinding> DiagnoseTransmit(const HealthState& s) {
    Findings found;
    if (!RadioThere(s, found)) return found;
    if (s.receiveOnly) {
        Add(found, L::Problem, "This radio is receive only in this program.", "Transmit is not available with it.");
        return found;
    }
    if (!s.transmittingWith.isEmpty()) Add(found, L::Note, "The radio is transmitting now (" + s.transmittingWith + ").", "Other kinds of transmit wait until this ends.");
    else if (!s.pttAvailable) Add(found, L::Problem, "PTT is not available at the moment.", "Something else is using the transmitter, such as an antenna sweep. Wait for it to finish.");
    if (s.antennaLocked) Add(found, L::Note, "Antenna switching is blocked while transmitting.", "The antenna can be changed again as soon as the transmission ends.");
    if (!s.lastRefusal.isEmpty() && s.lastRefusalMinutes <= 30) {
        Add(found, L::Possible, QString("%1 ago the program said: \"%2\"").arg(s.lastRefusalMinutes < 1 ? QString("Less than a minute") : QString("%1 min").arg(s.lastRefusalMinutes), s.lastRefusal),
            "That is the reason it gave at the time.");
    }
    if (s.txPowerPercent <= 0) Add(found, L::Problem, "TX Power is at zero.", "Raise TX Power. Start low, into a dummy load or a checked antenna.", F::TxPower);
    if (s.tunePowerPercent <= 0) Add(found, L::Possible, "TUNE power is at zero.", "TUNE will give no output until it is raised.", F::TunePower);
    if (!s.paEnabled) Add(found, L::Problem, "The radio's power amplifier is switched off (Enable PA).", "Without it there is very little output.", F::PaEnable);
    if (!s.micEnabled) Add(found, L::Problem, "The microphone is switched off.", "Voice will not be sent: tick the Mic box.", F::MicEnable);
    if (s.micMissing && !s.usingAsio) {
        Add(found, L::Problem, "The microphone chosen in Settings is not on this PC at the moment.",
            "Plug it in, or choose another input. A change takes effect the next time you connect.", F::Microphone);
    }
    if (s.voiceInCwMode) Add(found, L::Possible, "The transmit mode is CW.", "For voice, choose USB, LSB, AM or FM.", F::TxMode);
    if (s.virtualCableOn) Add(found, L::Possible, "A virtual audio cable (VAC) is on.", "Sound arriving on the cable is transmitted along with the microphone.");
    if (s.freeDvOn) Add(found, L::Note, "FreeDV is switched on.", "The voice keyer and the other digital modes will not transmit while it is.", F::FreeDv);
    if (s.splitOn) Add(found, L::Note, "Split is on.", "You transmit on a different frequency from the one you are listening to.", F::Split);
    return found;
}

std::vector<HealthFinding> DiagnoseSpots(const HealthState& s) {
    Findings found;
    if (!s.callsignSet) {
        Add(found, L::Problem, "No call sign is set for the DX cluster.", "Servers need one to log in. Type it in the Logbook's DX Cluster panel and save it.", F::DxCluster);
    }
    if (s.savedServers == 0) Add(found, L::Problem, "No DX cluster server is saved.", "Add one in the Logbook's DX Cluster panel.", F::DxCluster);
    if (s.connections == 0) {
        Add(found, L::Problem, "Not connected to any DX cluster server.", "Press Connect All in the Logbook's DX Cluster panel.", F::DxCluster);
    } else if (s.connectionsUp == 0) {
        Add(found, L::Problem, "No DX cluster server has answered yet.", "Wait a moment. If it stays like this, check your internet or try another server.", F::DxCluster);
    }
    if (s.spots == 0) {
        if (s.connectionsUp > 0) Add(found, L::Possible, "No spots have arrived yet.", "Quiet times happen. SH/DX in the DX Cluster panel asks for the latest ones.", F::DxCluster);
    } else if (!s.filterText.isEmpty() && s.spotsPassingFilter == 0) {
        Add(found, L::Problem, "The DX cluster filter hides every spot (" + s.filterText + ").", "Set its Band and Mode back to ALL and clear the call box.", F::DxCluster);
    } else {
        if (!s.filterText.isEmpty()) Add(found, L::Note, "A DX cluster filter is on (" + s.filterText + ").", "The lists and spoken spots show only what passes it.", F::DxCluster);
        if (!s.band.isEmpty() && s.spotsOnBand == 0) {
            Add(found, L::Possible, "There are spots, but none on " + s.band + ", the band RX1 is on.", "The DX Spots window lists only the band each receiver is on.");
        }
    }
    if (!s.spotsOnSpectrum) Add(found, L::Possible, "Spots are not being drawn on the spectrum.", "Right-click the RX1 spectrum and tick Show DX Spots.");
    return found;
}

bool IsTransmitRefusal(const QString& message) {
    static const QRegularExpression refusal(QStringLiteral("(\\bTX\\b|transmi|Voice Keyer).*refused|TX forced off|\\bSWR\\b.*sustained"),
                                            QRegularExpression::CaseInsensitiveOption);
    return refusal.match(message).hasMatch();
}

HealthCheckDialog::HealthCheckDialog(std::function<HealthState()> read, std::function<void(HealthFix)> show, std::function<QString()> testTone, QWidget* parent)
    : QDialog(parent), _read(std::move(read)), _show(std::move(show)) {
    setObjectName("healthCheckDialog");
    setWindowTitle("Why isn't it working?");
    auto* layout = new QVBoxLayout(this);
    _tabs = new QTabWidget(this);
    for (const char* name : {"No sound", "Can't transmit", "No DX spots"}) {
        auto* scroll = new QScrollArea(_tabs);
        scroll->setWidgetResizable(true);
        _tabs->addTab(scroll, name);
        _shown << QString();
    }
    _tabs->setTabToolTip(0, "Why nothing, or too little, is heard.");
    _tabs->setTabToolTip(1, "Why the radio will not transmit, or sends nothing.");
    _tabs->setTabToolTip(2, "Why DX spots do not show.");
    layout->addWidget(_tabs, 1);

    auto* toneStatus = new QLabel(this);
    toneStatus->setWordWrap(true);
    auto* row = new QHBoxLayout();
    auto* tone = new QPushButton("Play a test tone", this);
    tone->setToolTip("<qt>Puts a two-second tone into RX1's receive processing. If you hear it, the sound path from there to your speaker works, and "
                     "the trouble is before it: the antenna, the frequency or the radio. It does not transmit, and will not play while VOX is on. Anything listening to RX1 hears it too.</qt>");
    connect(tone, &QPushButton::clicked, this, [toneStatus, testTone = std::move(testTone)] { toneStatus->setText(testTone ? testTone() : QString()); });
    row->addWidget(tone);
    row->addStretch();
    auto* again = new QPushButton("Check again", this);
    again->setToolTip("Looks again now. The window also looks again by itself every two seconds.");
    connect(again, &QPushButton::clicked, this, [this] { CheckNow(); });
    row->addWidget(again);
    auto* close = new QPushButton("Close", this);
    close->setToolTip("Closes this window.");
    connect(close, &QPushButton::clicked, this, &QDialog::close);
    row->addWidget(close);
    layout->addLayout(row);
    layout->addWidget(toneStatus);

    _timer = new QTimer(this);
    _timer->setInterval(2000);
    connect(_timer, &QTimer::timeout, this, [this] { CheckNow(); });
    resize(760, 620);
    CheckNow();
}

void HealthCheckDialog::showEvent(QShowEvent* event) {
    QDialog::showEvent(event);
    CheckNow();
    _timer->start();
}

void HealthCheckDialog::hideEvent(QHideEvent* event) {
    _timer->stop();
    QDialog::hideEvent(event);
}

void HealthCheckDialog::CheckNow() {
    if (!_read) return;
    const HealthState state = _read();
    const Findings pages[3] = {DiagnoseSound(state), DiagnoseTransmit(state), DiagnoseSpots(state)};
    const char* outside[3] = {
        "Also check outside the program: the system's volume and mixer, the speaker or headphone's own volume and cable, and the antenna. "
        "Play a test tone, below, to try the sound path.",
        "Also check outside the program: the antenna or dummy load, the power supply, and any amplifier or relay in the way.",
        "Also check that this computer's internet connection is working."};
    for (int i = 0; i < 3; ++i) {
        QString signature;
        for (const HealthFinding& f : pages[i]) signature += QString::number(static_cast<int>(f.level)) + f.problem + f.advice + '\n';
        if (signature == _shown[i] && !_shown[i].isNull()) continue;
        _shown[i] = signature.isNull() ? QString("") : signature;

        auto* page = new QWidget;
        auto* column = new QVBoxLayout(page);
        bool anythingWrong = false;
        for (const HealthFinding& f : pages[i]) {
            anythingWrong = anythingWrong || f.level != HealthLevel::Note;
            auto* line = new QWidget(page);
            auto* lineLayout = new QHBoxLayout(line);
            lineLayout->setContentsMargins(0, 0, 0, 0);
            const QString mark = f.level == HealthLevel::Problem ? QStringLiteral("<b style='color:#e5534b'>&#10007;</b>")
                                 : f.level == HealthLevel::Possible ? QStringLiteral("<b style='color:#e0a020'>?</b>")
                                                                    : QStringLiteral("<b style='color:#58a6ff'>i</b>");
            auto* markLabel = new QLabel(mark, line);
            markLabel->setFixedWidth(20);
            lineLayout->addWidget(markLabel, 0, Qt::AlignTop);
            auto* text = new QLabel("<b>" + f.problem.toHtmlEscaped() + "</b><br>" + f.advice.toHtmlEscaped(), line);
            text->setTextFormat(Qt::RichText);
            text->setWordWrap(true);
            text->setObjectName("healthFinding");
            lineLayout->addWidget(text, 1);
            if (f.fix != HealthFix::None) {
                auto* button = new QPushButton("Show me", line);
                button->setToolTip("Shows where this is set. Nothing is changed.");
                connect(button, &QPushButton::clicked, this, [this, fix = f.fix] { if (_show) _show(fix); });
                lineLayout->addWidget(button, 0, Qt::AlignTop);
            }
            column->addWidget(line);
        }
        if (!anythingWrong) {
            auto* clear = new QLabel("<b style='color:#3fb950'>&#10003;</b> Nothing the program can check is stopping it.", page);
            clear->setObjectName("healthAllClear");
            clear->setWordWrap(true);
            column->addWidget(clear);
        }
        auto* tip = new QLabel(outside[i], page);
        tip->setWordWrap(true);
        tip->setObjectName("captionLabel");
        column->addWidget(tip);
        column->addStretch();
        static_cast<QScrollArea*>(_tabs->widget(i))->setWidget(page);   // the old page is deleted with it
    }
}

} // namespace hl2::gui
