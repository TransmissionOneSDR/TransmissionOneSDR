#include "tx_audio_check.hpp"

#include <QAbstractItemView>
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>

namespace hl2::gui {
namespace {

constexpr long long kHoldMs = 1500;

/// True once the condition has held for kHoldMs; `since` is when it started.
bool Held(bool condition, long long& since, long long nowMs) {
    if (!condition) {
        since = -1;
        return false;
    }
    if (since < 0) since = nowMs;
    return nowMs - since >= kHoldMs;
}

QString ModeSettingKey(const QString& modeKey) { return QStringLiteral("tx/profileForMode/") + modeKey; }

}  // namespace

QString TxLevelAdvisor::Update(double micPeakDb, double alcReductionDb, double cfcCompressionDb, long long nowMs) {
    const bool hot = Held(micPeakDb > -1.0, _hotSince, nowMs);
    const bool alc = Held(alcReductionDb > 10.0, _alcSince, nowMs);
    const bool cfc = Held(cfcCompressionDb > 12.0, _cfcSince, nowMs);
    // Quiet is judged over longer: pauses between sentences are not a quiet microphone.
    const bool quiet = Held(micPeakDb < -25.0, _quietSince, nowMs) && nowMs - _quietSince >= 5000;
    if (hot) return QStringLiteral("Mic too hot: turn the mic gain down.");
    if (alc) return QStringLiteral("ALC is working very hard: turn the mic gain or compression down.");
    if (cfc) return QStringLiteral("Compressor (CFC) is working very hard: turn it down.");
    if (quiet) return QStringLiteral("Mic very quiet: turn the mic gain up, or speak closer.");
    return {};
}

void TxLevelAdvisor::Reset() { _hotSince = _alcSince = _cfcSince = _quietSince = -1; }

QString TxProfileModeKey(int txMode) {
    switch (txMode) {   // hl2::wdsp::TxMode
        case 0: case 1: case 2: return QStringLiteral("ssb");
        case 6: case 10: return QStringLiteral("am");
        case 5: return QStringLiteral("fm");
        case 7: case 9: return QStringLiteral("digital");
        default: return {};
    }
}

QString TxProfileForMode(const QString& modeKey) {
    return modeKey.isEmpty() ? QString() : QSettings().value(ModeSettingKey(modeKey)).toString();
}

void SetTxProfileForMode(const QString& modeKey, const QString& profile) {
    if (modeKey.isEmpty()) return;
    if (profile.isEmpty()) QSettings().remove(ModeSettingKey(modeKey));
    else QSettings().setValue(ModeSettingKey(modeKey), profile);
}

TxAudioCheckWindow::TxAudioCheckWindow(TxAudioCheckHost host, QWidget* parent) : QWidget(parent, Qt::Window), _host(std::move(host)) {
    setWindowTitle(QStringLiteral("TX Audio Check"));
    auto* layout = new QVBoxLayout(this);

    auto* intro = new QLabel(QStringLiteral("Record up to 10 seconds, then play it back exactly as it would be sent. Change the profile "
                                            "and play again to compare. Nothing is transmitted."), this);
    intro->setWordWrap(true);
    layout->addWidget(intro);

    auto* buttons = new QHBoxLayout;
    _record = new QPushButton(this);
    _record->setToolTip(QStringLiteral("Records your microphone, without transmitting."));
    _play = new QPushButton(this);
    _play->setToolTip(QStringLiteral("Plays the recording through the whole transmit audio chain to your speakers, at the TX Monitor level."));
    buttons->addWidget(_record);
    buttons->addWidget(_play);
    layout->addLayout(buttons);

    auto* form = new QFormLayout;
    _profile = new QComboBox(this);
    _profile->setToolTip(QStringLiteral("The TX profile in use. Changing it here changes it for transmitting too."));
    form->addRow(QStringLiteral("TX profile"), _profile);
    layout->addLayout(form);

    _status = new QLabel(this);
    _status->setWordWrap(true);
    layout->addWidget(_status);

    layout->addWidget(new QLabel(QStringLiteral("Choose a profile automatically for each mode:"), this));
    auto* modes = new QFormLayout;
    const std::pair<const char*, const char*> kinds[] = {{"ssb", "SSB (USB, LSB, DSB)"}, {"am", "AM"}, {"fm", "FM"}, {"digital", "Digital (DIGU, DIGL)"}};
    for (const auto& [key, name] : kinds) {
        auto* box = new QComboBox(this);
        box->setToolTip(QStringLiteral("The TX profile to switch to when you change to this mode. \"Leave as it is\" changes nothing."));
        const QString modeKey = QString::fromLatin1(key);
        connect(box, &QComboBox::activated, this, [box, modeKey] { SetTxProfileForMode(modeKey, box->currentData().toString()); });
        modes->addRow(QString::fromLatin1(name), box);
        _modeBoxes.emplace_back(modeKey, box);
    }
    layout->addLayout(modes);
    layout->addStretch(1);

    connect(_record, &QPushButton::clicked, this, [this] {
        _problem.clear();
        if (_host.recording()) _host.stopRecording();
        else _problem = _host.record();
        Refresh();
    });
    connect(_play, &QPushButton::clicked, this, [this] {
        _problem.clear();
        if (_host.playing()) _host.stopPlaying();
        else _problem = _host.play();
        Refresh();
    });
    connect(_profile, &QComboBox::activated, this, [this] {
        const QString name = _profile->currentData().toString();
        _problem = name.isEmpty() || _host.applyProfile(name) ? QString() : QStringLiteral("That profile cannot be applied just now.");
        Refresh();
    });
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this] { if (isVisible()) Refresh(); });
    timer->start(250);
    Refresh();
}

void TxAudioCheckWindow::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    QTimer::singleShot(0, this, [this] { resize(width(), layout()->totalHeightForWidth(width())); });
}

void TxAudioCheckWindow::FillProfiles(QComboBox* box, const QString& none, const QString& chosen) {
    if (box->view() && box->view()->isVisible()) return;   // not while it is open
    const QStringList names = _host.profiles();
    const QSignalBlocker block(box);
    bool same = box->count() == names.size() + 1;
    for (int i = 0; same && i < names.size(); ++i) same = box->itemData(i + 1).toString() == names[i];
    if (!same) {
        box->clear();
        box->addItem(none, QString());
        for (const QString& name : names) box->addItem(name, name);
    }
    box->setCurrentIndex(std::max(0, box->findData(chosen)));
}

void TxAudioCheckWindow::Refresh() {
    const bool recording = _host.recording(), playing = _host.playing();
    const double seconds = _host.recordedSeconds();
    _record->setText(recording ? QStringLiteral("Stop recording") : QStringLiteral("Record"));
    _record->setEnabled(!playing);
    _play->setText(playing ? QStringLiteral("Stop") : QStringLiteral("Play"));
    _play->setEnabled(!recording && seconds > 0.0);
    FillProfiles(_profile, QStringLiteral("(current settings)"), _host.currentProfile());
    for (const auto& [key, box] : _modeBoxes) FillProfiles(box, QStringLiteral("Leave as it is"), TxProfileForMode(key));
    QString status;
    if (!_problem.isEmpty()) status = _problem;
    else if (recording) status = QStringLiteral("Recording: %1 s. Speak as you would on air.").arg(seconds, 0, 'f', 1);
    else if (playing) status = QStringLiteral("Playing through the transmit chain (not transmitting).");
    else if (seconds > 0.0) status = QStringLiteral("%1 s recorded.").arg(seconds, 0, 'f', 1);
    else status = QStringLiteral("Nothing recorded yet.");
    _status->setText(status);
    // A longer message, or an extra row, still gets its room.
    if (const int needed = layout()->totalHeightForWidth(width()); isVisible() && needed > height()) resize(width(), needed);
}

void TxAudioCheckWindow::hideEvent(QHideEvent* event) {
    if (_host.recording()) _host.stopRecording();
    if (_host.playing()) _host.stopPlaying();
    QWidget::hideEvent(event);
}

}  // namespace hl2::gui
