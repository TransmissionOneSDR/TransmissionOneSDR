#include "tx_mic_wizard_window.hpp"
#include "window_options_menu.hpp"

#include <QCheckBox>
#include <QGuiApplication>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QDateTime>
#include <QPainter>
#include <QPaintEvent>
#include <QCloseEvent>
#include <QShowEvent>
#include <QGridLayout>
#include <QSlider>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <algorithm>

#include "hl2/audio/tx_noise_reducer.hpp"

#include "auto_height_window.hpp"
#include "hl2/audio/tx_mic_checks.hpp"
#include "hl2/audio/tx_mic_explain.hpp"
#include "profile_store.hpp"
#include "tx_profile_names.hpp"
#include "eq_curve_widget.hpp"
#include "main_window.hpp"
#include "voice_finishing_preview.hpp"
#include <tuple>
#include "radio_constants.hpp"
#include "theme.hpp"

namespace hl2::gui {

namespace {
// Single source of truth for these three numbers lives on MainWindow
// (kMicWizardNoiseFloorSeconds/kMicWizardMinRecordSeconds/
// kMicWizardMaxRecordSeconds, main_window.hpp) - this window is a friend
// class, so reads them directly rather than duplicating separately-
// hardcoded copies that could drift out of sync with MainWindow's own
// actual timing decisions (OnMicWizardAdaptiveRecordingTick).
constexpr int kNoiseFloorSeconds = MainWindow::kMicWizardNoiseFloorSeconds;
constexpr int kMinRecordSeconds = MainWindow::kMicWizardMinRecordSeconds;
constexpr int kMaxRecordSeconds = MainWindow::kMicWizardMaxRecordSeconds;
QString FormatDb(double v) { return QString("%1 dB").arg(v, 0, 'f', 1); }
} // namespace

// Before/after picture of the voice: how loud each frequency band is in the raw recording and after the suggested chain.
class BandCompareWidget : public QWidget {
public:
    explicit BandCompareWidget(QWidget* parent) : QWidget(parent) { setMinimumHeight(150); }
    void SetData(std::vector<double> freqs, std::vector<double> before, std::vector<double> after) {
        _freqs = std::move(freqs); _before = std::move(before); _after = std::move(after);
        update();
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF area = QRectF(rect()).adjusted(34, 8, -8, -34);
        p.setPen(QColor("#3a3d45"));
        p.drawRect(area);
        const size_t n = std::min({_freqs.size(), _before.size(), _after.size()});
        if (n < 2) { p.setPen(QColor("#9a9ca3")); p.drawText(rect(), Qt::AlignCenter, "No data yet"); return; }
        double lo = 1e9, hi = -1e9;
        for (size_t i = 0; i < n; i++) { lo = std::min({lo, _before[i], _after[i]}); hi = std::max({hi, _before[i], _after[i]}); }
        lo = std::floor(lo / 5.0) * 5.0 - 5.0;
        hi = std::ceil(hi / 5.0) * 5.0 + 5.0;
        const double fLo = std::log10(_freqs.front()), fHi = std::log10(_freqs.back());
        auto xy = [&](size_t i, double db) {
            return QPointF(area.left() + (std::log10(_freqs[i]) - fLo) / (fHi - fLo) * area.width(), area.bottom() - (db - lo) / (hi - lo) * area.height());
        };
        p.setPen(QColor("#9a9ca3"));
        p.drawText(QRectF(0, area.top() - 6, 32, 14), Qt::AlignRight, QString::number(static_cast<int>(hi)));
        p.drawText(QRectF(0, area.bottom() - 8, 32, 14), Qt::AlignRight, QString::number(static_cast<int>(lo)));
        for (size_t i = 0; i < n; i++) {
            const QPointF pt = xy(i, lo);
            const QString label = _freqs[i] >= 1000.0 ? QString("%1k").arg(_freqs[i] / 1000.0, 0, 'g', 2) : QString::number(static_cast<int>(_freqs[i]));
            p.drawText(QRectF(pt.x() - 20, area.bottom() + 3, 40, 14), Qt::AlignCenter, label);
        }
        auto drawLine = [&](const std::vector<double>& v, const QColor& color, double width) {
            QPen pen(color); pen.setWidthF(width); p.setPen(pen);
            for (size_t i = 1; i < n; i++) p.drawLine(xy(i - 1, v[i - 1]), xy(i, v[i]));
        };
        drawLine(_before, QColor("#9a9ca3"), 2.0);
        drawLine(_after, QColor("#4fc3f7"), 2.5);
        p.setPen(QColor("#9a9ca3"));
        p.drawText(QPointF(area.left() + 8, area.top() + 14), "grey: your recording");
        p.setPen(QColor("#4fc3f7"));
        p.drawText(QPointF(area.left() + 8, area.top() + 28), "blue: after the suggested settings");
    }
private:
    std::vector<double> _freqs, _before, _after;
};

TxMicWizardWindow::TxMicWizardWindow(MainWindow* mainWindow, QWidget* parent) : QMainWindow(parent), _mainWindow(mainWindow) {
    EnableWindowOptionsMenu(this, {false, {}, {}, true});   // right-click: Settings and close (its controls are only worked in the window)
    BuildUi();

    // Auto-height, 2026-09-06 - see auto_height_window.hpp's own remarks.
    // Seeds an initial 640px width (matches the old fallback default)
    // before EnableAutoHeight, which itself only overrides width if a
    // persisted one already exists - height is always auto from here.
    // The window has outgrown the screen once the results show, so it scrolls vertically (2026-10-09, user: "needs a vertical scroll bar").
    // Saved width and position are restored as before; the height fits the content up to 90% of the screen and the rest scrolls.
    QSettings settings;
    if (settings.contains("txMicWizardWindow/pos")) move(settings.value("txMicWizardWindow/pos").toPoint());
    resize(std::clamp(settings.value("txMicWizardWindow/width", 640).toInt(), 640, 1100), height());
    FitHeightToContent();
}

bool TxMicWizardWindow::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::LayoutRequest && _fitTimer && isVisible()) _fitTimer->start();
    return QMainWindow::eventFilter(watched, event);
}

namespace {
// The names as the TX Profile list shows them.
QStringList ShownProfileNames(const QStringList& storedNames) {
    QStringList shown;
    const QString micTag = hl2::gui::TxMicTag(QSettings().value("audio/inputDeviceId").toString());
    for (const auto& item : hl2::gui::BuildTxProfileList(storedNames, micTag)) shown << item.label;
    return shown;
}
} // namespace

void TxMicWizardWindow::FitHeightToContent() {
    auto* scroll = qobject_cast<QScrollArea*>(centralWidget());
    if (!scroll || !scroll->widget()) return;
    // The screen the window is on (not always the primary one), less the title bar and borders. Never taller than what can be seen, and
    // moved up if growing would push its bottom off the screen (2026-11-28, user: "the tx mic wizard page needs vertical scroll bars").
    const QScreen* shownOn = screen() ? screen() : QGuiApplication::primaryScreen();
    const QRect usable = shownOn ? shownOn->availableGeometry() : QRect(0, 0, 1000, 1000);
    const int frameExtra = std::max(0, frameGeometry().height() - height());
    const int cap = std::max(300, std::min(static_cast<int>(usable.height() * 0.9), usable.height() - frameExtra));
    const int wanted = scroll->widget()->sizeHint().height() + 8;
    resize(width(), std::clamp(wanted, 300, cap));
    KeepOnAScreen(this);
    const int overhang = pos().y() + height() + frameExtra - (usable.y() + usable.height());
    if (overhang > 0) move(pos().x(), std::max(usable.y(), pos().y() - overhang));
}

void TxMicWizardWindow::closeEvent(QCloseEvent* event) {
    StopPlayback();
    SaveAutoHeightGeometry(this, "txMicWizardWindow");
    // Hide-not-destroy, same as every other floating window in this app -
    // "shown" persisted in MainWindow's own closeEvent, not here.
    event->ignore();
    hide();
}

void TxMicWizardWindow::BuildUi() {
    setWindowTitle("Transmission One SDR TX Mic Wizard");
    MarkAsPanel(this);   // floating panels follow RX1's accent colour (see theme.hpp)
    setStyleSheet(PanelStyleSheet());

    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);
    layout->setContentsMargins(14, 14, 14, 14);
    layout->setSpacing(12);

    _introLabel = new QLabel(
        "Runs a complete TX audio setup in one go: a quiet background-noise check, a live microphone level check "
        "with on-screen guidance, then a real recording of a few normal sentences - all run through the complete TX "
        "chain, in order (DEXP, Mic Gain, Graphic EQ, Leveler, CFC, Compressor, ALC), measuring the real result "
        "after each stage to SUGGEST the next one. Keys nothing and transmits nothing throughout. Nothing on the "
        "real radio changes until you review the suggestions below and click Apply.",
        central);
    _introLabel->setWordWrap(true);
    _introLabel->setStyleSheet("color: #9a9ca3;");
    layout->addWidget(_introLabel);

    _overallLabel = new QLabel("Ready - press Start Setup.", central);
    _overallLabel->setStyleSheet("font-weight: 600;");
    layout->addWidget(_overallLabel);
    _overallProgress = new QProgressBar(central);
    _overallProgress->setRange(0, 5);
    _overallProgress->setValue(0);
    _overallProgress->setTextVisible(false);
    layout->addWidget(_overallProgress);

    // Batch bandwidth checklist, 2026-09-27 (user: "the profiles for
    // different bandwidths should... have their own tests... one after
    // the other and a profile created accordingly") - built from the SAME
    // real _txWidthCombo entries Settings > Transmit > TX offers, so this list can
    // never drift out of sync with what widths actually exist.
    _bandwidthChecklistGroup = new QGroupBox("Set up every transmit width in this run (each gets its own profile in the TX Profile list)", central);
    auto* bandwidthLayout = new QGridLayout(_bandwidthChecklistGroup);   // a grid, three across, so the window is not forced very wide
    for (int i = 0; i < _mainWindow->_txWidthCombo->count(); i++) {
        auto* check = new QCheckBox(_mainWindow->_txWidthCombo->itemText(i), _bandwidthChecklistGroup);
        check->setChecked(true);   // every width is ticked by default (2026-10-09): one run sets them all up
        _bandwidthBaseText.push_back(_mainWindow->_txWidthCombo->itemText(i));
        bandwidthLayout->addWidget(check, i / 3, i % 3);
        _bandwidthChecks.push_back(check);
        _bandwidthCheckWidthsHz.push_back(_mainWindow->_txWidthCombo->itemData(i).toDouble());
    }
    layout->addWidget(_bandwidthChecklistGroup);

    // Voice tone (2026-10-09, user: "some people may want more low end bass, mid and highs"): the wizard evens your voice out, then adds
    // this much more (or less) bass, middle and treble on top of the equaliser. Saved, and used by every width in the run.
    auto* toneGroup = new QGroupBox("Voice tone (optional)", central);
    auto* toneLayout = new QGridLayout(toneGroup);
    _tonePresetCombo = new QComboBox(toneGroup);
    struct TonePreset { const char* name; int low, mid, high; };
    static const TonePreset kTonePresets[] = {{"Natural (evened out)", 0, 0, 0}, {"Warm (more bass)", 3, 0, -1}, {"Punchy (more middle)", 0, 3, 1},
                                              {"Bright (more treble)", 0, 0, 3}, {"Full (bass and treble)", 3, 0, 2}, {"Custom", 0, 0, 0}};
    for (const auto& preset : kTonePresets) _tonePresetCombo->addItem(preset.name);
    toneLayout->addWidget(new QLabel("Style:", toneGroup), 0, 0);
    toneLayout->addWidget(_tonePresetCombo, 0, 1, 1, 2);
    static const char* kToneNames[3] = {"Bass", "Middle", "Treble"};
    static const char* kToneKeys[3] = {"txMicWizard/tone/low", "txMicWizard/tone/mid", "txMicWizard/tone/high"};
    for (int i = 0; i < 3; ++i) {
        toneLayout->addWidget(new QLabel(QString("%1:").arg(kToneNames[i]), toneGroup), i + 1, 0);
        _toneSliders[i] = new QSlider(Qt::Horizontal, toneGroup);
        _toneSliders[i]->setRange(-6, 6);
        _toneSliders[i]->setTickPosition(QSlider::TicksBelow);
        _toneSliders[i]->setTickInterval(3);
        _toneSliders[i]->setValue(static_cast<int>(std::lround(QSettings().value(kToneKeys[i], 0.0).toDouble())));
        toneLayout->addWidget(_toneSliders[i], i + 1, 1);
        _toneLabels[i] = new QLabel(toneGroup);
        _toneLabels[i]->setMinimumWidth(56);
        toneLayout->addWidget(_toneLabels[i], i + 1, 2);
    }
    // Operating style (2026-10-09): how hard the setup compresses. Rag-chew compresses least, Contest / DX most.
    _styleCombo = new QComboBox(toneGroup);
    _styleCombo->addItem("Rag-chew", -1.0);
    _styleCombo->addItem("Natural", 0.0);
    _styleCombo->addItem("Contest / DX", 1.0);
    _styleCombo->setAccessibleName("Operating style");   // how its tooltip is found: its label sits in a grid
    {
        const double saved = QSettings().value("txMicWizard/compressionBias", 0.0).toDouble();
        _styleCombo->setCurrentIndex(saved < -0.5 ? 0 : (saved > 0.5 ? 2 : 1));
    }
    connect(_styleCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        QSettings().setValue("txMicWizard/compressionBias", _styleCombo->currentData().toDouble());
        // Each style keeps its own saved setups: switching to one you already made just loads it, otherwise it is worked out from the last recording.
        const double widthHz = _mainWindow->_txWidthCombo->currentData().toDouble();
        const bool saved = hl2::gui::ListTxProfiles().contains(MainWindow::MicWizardProfileName(widthHz));
        if (saved && !_mainWindow->LoadMicWizardProfileForWidthHz(widthHz)) {
            _reworkLabel->setText(QString("Your saved \"%1\" setup could not be applied just now (see the status bar). It has not been changed.").arg(_styleCombo->currentText()));
        } else if (saved) {
            _reworkLabel->setText(QString("Switched to your saved \"%1\" setup for this microphone and width.").arg(_styleCombo->currentText()));
            RefreshBandwidthStatus();
            if (_applyButton) _applyButton->setEnabled(false);   // the results shown belong to the style before
        } else {
            ScheduleRework();
        }
    });
    toneLayout->addWidget(new QLabel("Operating style:", toneGroup), 4, 0);
    toneLayout->addWidget(_styleCombo, 4, 1, 1, 2);
    _reworkTimer = new QTimer(this);
    _reworkTimer->setSingleShot(true);
    _reworkTimer->setInterval(700);
    connect(_reworkTimer, &QTimer::timeout, this, [this] {
        if (!_hasResult) return;
        if (_mainWindow->MicWizardAnalysisBusy()) {   // the last one is still being worked out: try again shortly instead of overlapping it
            _reworkTimer->start();
            return;
        }
        _reapplyAfterRework = !_applyButton->isEnabled();
        if (_mainWindow->ReworkMicWizardResult()) {
            _reworking = true;
            _reworkLabel->setText("Working your new choice out from the same recording...");
        } else {
            _reapplyAfterRework = false;
            _reworkLabel->setText("A setup is running - the new choice is used by the next one.");
        }
    });
    _reworkLabel = new QLabel("After a setup you can still change these: the result is worked out again from the same recording, nothing to record again.", toneGroup);
    _reworkLabel->setWordWrap(true);
    _reworkLabel->setStyleSheet("color: #9a9ca3;");
    toneLayout->addWidget(_reworkLabel, 5, 0, 1, 3);
    auto refreshToneLabels = [this]() {
        for (int i = 0; i < 3; ++i) _toneLabels[i]->setText(QString("%1 dB").arg(_toneSliders[i]->value(), 0, 10).replace("-", QString::fromUtf8("\u2212")).prepend(_toneSliders[i]->value() > 0 ? "+" : ""));
    };
    auto matchPreset = [this]() {
        int found = static_cast<int>(sizeof(kTonePresets) / sizeof(kTonePresets[0])) - 1;   // "Custom"
        for (int p = 0; p < found; ++p) {
            if (kTonePresets[p].low == _toneSliders[0]->value() && kTonePresets[p].mid == _toneSliders[1]->value() && kTonePresets[p].high == _toneSliders[2]->value()) {
                found = p;
                break;
            }
        }
        QSignalBlocker blocker(_tonePresetCombo);
        _tonePresetCombo->setCurrentIndex(found);
    };
    for (int i = 0; i < 3; ++i) {
        connect(_toneSliders[i], &QSlider::valueChanged, this, [this, i, refreshToneLabels, matchPreset](int value) {
            QSettings().setValue(kToneKeys[i], static_cast<double>(value));
            refreshToneLabels();
            matchPreset();
            ScheduleRework();
        });
    }
    connect(_tonePresetCombo, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (index < 0 || index >= static_cast<int>(sizeof(kTonePresets) / sizeof(kTonePresets[0])) - 1) return;   // "Custom" leaves the sliders alone
        _toneSliders[0]->setValue(kTonePresets[index].low);
        _toneSliders[1]->setValue(kTonePresets[index].mid);
        _toneSliders[2]->setValue(kTonePresets[index].high);
    });
    refreshToneLabels();
    matchPreset();
    layout->addWidget(toneGroup);

    // Quick tone (2026-10-09): nudge the live transmit equaliser by 1 dB at a time, no need to run the setup again.
    auto* quickGroup = new QGroupBox("Quick tone (changes your TX equaliser now)", central);
    auto* quickLayout = new QGridLayout(quickGroup);
    static const char* kQuickNames[3] = {"Bass", "Middle", "Treble"};
    for (int i = 0; i < 3; ++i) {
        quickLayout->addWidget(new QLabel(QString("%1:").arg(kQuickNames[i]), quickGroup), i, 0);
        auto* down = new QPushButton(QString::fromUtf8("\u2212 1 dB"), quickGroup);
        auto* up = new QPushButton("+ 1 dB", quickGroup);
        _quickToneLabels[i] = new QLabel("", quickGroup);
        quickLayout->addWidget(down, i, 1);
        quickLayout->addWidget(up, i, 2);
        quickLayout->addWidget(_quickToneLabels[i], i, 3);
        auto nudge = [this, i](double delta) {
            const double avg = _mainWindow->NudgeTxTone(i, delta);
            const int saved = _mainWindow->SaveQuickToneToWizardProfiles(i, delta);
            _quickToneLabels[i]->setText(QString("now %1%2 dB on average%3").arg(avg > 0.05 ? "+" : "").arg(avg, 0, 'f', 1)
                                             .arg(saved > 0 ? ", saved in the wizard's profiles" : ""));
        };
        connect(down, &QPushButton::clicked, this, [nudge] { nudge(-1.0); });
        connect(up, &QPushButton::clicked, this, [nudge] { nudge(1.0); });
    }
    quickLayout->setColumnStretch(3, 1);
    layout->addWidget(quickGroup);

    // Learn room noise now (2026-10-09): a fresh room-noise profile on its own, without the rest of the setup.
    auto* noiseRow = new QWidget(central);
    auto* noiseRowLayout = new QHBoxLayout(noiseRow);
    noiseRowLayout->setContentsMargins(0, 0, 0, 0);
    _learnNoiseButton = new QPushButton("Learn room noise now", noiseRow);
    _roomNoiseLabel = new QLabel(noiseRow);
    _roomNoiseLabel->setWordWrap(true);
    _roomNoiseLabel->setStyleSheet("color: #9a9ca3;");
    {
        QSettings s;
        const QString when = s.value("tx/noiseReduction/learnedAt").toString();
        _roomNoiseLabel->setText(when.isEmpty() ? QString("No room noise learned yet.")
                                                 : QString("Last learned %1 (%2 dBFS).").arg(when).arg(s.value("tx/noiseReduction/learnedLevelDb").toDouble(), 0, 'f', 0));
    }
    connect(_learnNoiseButton, &QPushButton::clicked, this, [this] {
        _learnNoiseButton->setEnabled(false);
        _startButton->setEnabled(false);
        _roomNoiseLabel->setText(QString("Stay quiet for %1 seconds...").arg(kNoiseFloorSeconds));
        _mainWindow->LearnRoomNoiseNow();
    });
    noiseRowLayout->addWidget(_learnNoiseButton);
    noiseRowLayout->addWidget(_roomNoiseLabel, 1);
    layout->addWidget(noiseRow);
    RefreshBandwidthStatus();

    // 2026-10-08 (user: "a reset check box to reset to defaults for auto mic setup is best way to go"): when ticked, Start Setup first puts every
    // control the wizard suggests back to a neutral value, so the tests begin from a flat chain. The choice is remembered.
    // Always (2026-10-09, user: "always reset all the tx audio chain before a new setup is made, I think that would save errors"): the setup
    // starts from a flat, default chain every time, so the tests never run through leftovers of earlier settings. Revert undoes it.
    _resetFirstNote = new QLabel(
        "Every setup starts by putting the whole TX audio chain back to a flat, default state (mic gain 0 dB, EQ flat, leveler, CFC, "
        "compressor, noise gate and noise reduction off), so the tests are not thrown off by old settings. \"Revert to previous settings\" "
        "puts yours back.",
        central);
    _resetFirstNote->setWordWrap(true);
    _resetFirstNote->setStyleSheet("color: #9a9ca3;");
    layout->addWidget(_resetFirstNote);

    _startButton = new QPushButton("Start Setup", central);
    connect(_startButton, &QPushButton::clicked, this, &TxMicWizardWindow::OnStartClicked);
    layout->addWidget(_startButton);

    // Phase 1 - noise floor.
    _noiseFloorGroup = new QGroupBox("1. Background Noise", central);
    auto* noiseFloorLayout = new QVBoxLayout(_noiseFloorGroup);
    _noiseFloorStatusLabel = new QLabel("Stay silent - measuring room noise...", _noiseFloorGroup);
    noiseFloorLayout->addWidget(_noiseFloorStatusLabel);
    _noiseFloorProgress = new QProgressBar(_noiseFloorGroup);
    _noiseFloorProgress->setRange(0, kNoiseFloorSeconds * 1000);
    _noiseFloorProgress->setTextVisible(false);
    noiseFloorLayout->addWidget(_noiseFloorProgress);
    _noiseFloorGroup->setVisible(false);
    layout->addWidget(_noiseFloorGroup);

    _noiseFloorCountdownTimer = new QTimer(this);
    _noiseFloorCountdownTimer->setInterval(100);
    connect(_noiseFloorCountdownTimer, &QTimer::timeout, this, [this] {
        _noiseFloorCountdownMsRemaining = std::max(0, _noiseFloorCountdownMsRemaining - 100);
        _noiseFloorProgress->setValue(kNoiseFloorSeconds * 1000 - _noiseFloorCountdownMsRemaining);
        if (_noiseFloorCountdownMsRemaining <= 0) _noiseFloorCountdownTimer->stop();
    });

    // Phase 2 - live level check.
    _levelCheckGroup = new QGroupBox("2. Microphone Level", central);
    auto* levelCheckLayout = new QVBoxLayout(_levelCheckGroup);
    _levelCheckStatusLabel = new QLabel("Speak normally in your usual voice...", _levelCheckGroup);
    _levelCheckStatusLabel->setStyleSheet("font-weight: 600;");
    levelCheckLayout->addWidget(_levelCheckStatusLabel);
    _levelMeter = new QProgressBar(_levelCheckGroup);
    _levelMeter->setRange(-60, 0); // dBFS - matches AssessMicLevel's own real thresholds (tx_mic_analysis.cpp)
    _levelMeter->setValue(-60);
    _levelMeter->setFormat("%v dBFS");
    levelCheckLayout->addWidget(_levelMeter);
    _levelCheckContinueButton = new QPushButton("Continue", _levelCheckGroup);
    _levelCheckContinueButton->setEnabled(false); // enabled once a live reading actually arrives - see OnLevelCheckUpdate
    connect(_levelCheckContinueButton, &QPushButton::clicked, this, &TxMicWizardWindow::OnLevelCheckContinueClicked);
    levelCheckLayout->addWidget(_levelCheckContinueButton);
    _levelCheckGroup->setVisible(false);
    layout->addWidget(_levelCheckGroup);

    // Phase 3 - main adaptive recording.
    _recordGroup = new QGroupBox("3. Recording", central);
    auto* recordLayout = new QVBoxLayout(_recordGroup);
    _recordStatusLabel = new QLabel("Speak a few normal sentences...", _recordGroup);
    recordLayout->addWidget(_recordStatusLabel);
    _recordProgress = new QProgressBar(_recordGroup);
    _recordProgress->setRange(0, kMaxRecordSeconds * 1000);
    _recordProgress->setValue(0);
    _recordProgress->setTextVisible(false);
    recordLayout->addWidget(_recordProgress);
    _recordGroup->setVisible(false);
    layout->addWidget(_recordGroup);

    _recordCountdownTimer = new QTimer(this);
    _recordCountdownTimer->setInterval(100);
    connect(_recordCountdownTimer, &QTimer::timeout, this, [this] {
        _recordCountdownMsRemaining = std::max(0, _recordCountdownMsRemaining - 100);
        _recordProgress->setValue(kMinRecordSeconds * 1000 - _recordCountdownMsRemaining);
        if (_recordCountdownMsRemaining <= 0) _recordCountdownTimer->stop();
    });

    // Results group - hidden until a real recording has actually been
    // analyzed, so an empty/zeroed comparison can never be mistaken for a
    // real result.
    _resultsGroup = new QWidget(central);
    auto* resultsLayout = new QVBoxLayout(_resultsGroup);
    resultsLayout->setContentsMargins(0, 0, 0, 0);
    resultsLayout->setSpacing(10);

    // What to expect and listen back (2026-10-09): the numbers before and after, and the recording played original / processed.
    auto* expectGroup = new QGroupBox("What to expect", _resultsGroup);
    auto* expectLayout = new QVBoxLayout(expectGroup);
    _overallExplain = new QLabel(expectGroup);
    _overallExplain->setWordWrap(true);
    expectLayout->addWidget(_overallExplain);
    _setupAdvice = new QLabel(expectGroup);
    _setupAdvice->setWordWrap(true);
    _setupAdvice->setToolTip("Your microphone position and room, judged from the recordings: echo, popping and distance. The app "
                             "cannot correct these, so move the microphone or yourself and run the setup again.");
    expectLayout->addWidget(_setupAdvice);
    auto* listenRow = new QWidget(expectGroup);
    auto* listenLayout = new QHBoxLayout(listenRow);
    listenLayout->setContentsMargins(0, 0, 0, 0);
    _playOriginalButton = new QPushButton("Play original", listenRow);
    _playProcessedButton = new QPushButton("Play processed", listenRow);
    _stopPlayButton = new QPushButton("Stop", listenRow);
    connect(_playOriginalButton, &QPushButton::clicked, this, [this] { PlaySamples(_rawSamples); });
    connect(_playProcessedButton, &QPushButton::clicked, this, [this] { PlaySamples(_lastSuggested.previewAudio); });
    connect(_stopPlayButton, &QPushButton::clicked, this, [this] { StopPlayback(); });
    listenLayout->addWidget(_playOriginalButton);
    listenLayout->addWidget(_playProcessedButton);
    listenLayout->addWidget(_stopPlayButton);
    listenLayout->addStretch(1);
    expectLayout->addWidget(listenRow);
    resultsLayout->addWidget(expectGroup);
    BuildFinishingGroup(_resultsGroup, resultsLayout);
    _playTimer = new QTimer(this);
    _playTimer->setInterval(20);
    connect(_playTimer, &QTimer::timeout, this, [this] { FeedPlayback(); });

    // Each result row: tick to apply, current vs suggested, and a plain-words line saying what it is and why.
    auto makeCompareRow = [&](const QString& title, QLabel*& currentLabel, QLabel*& suggestedLabel, QCheckBox*& applyCheck, QLabel*& explainLabel) {
        auto* group = new QGroupBox(title, _resultsGroup);
        auto* groupLayout = new QVBoxLayout(group);
        auto* rowWidget = new QWidget(group);
        auto* rowLayout = new QHBoxLayout(rowWidget);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        applyCheck = new QCheckBox("Apply", rowWidget);
        applyCheck->setChecked(true);
        rowLayout->addWidget(applyCheck);
        rowLayout->addWidget(new QLabel("Current:", rowWidget));
        currentLabel = new QLabel("-", rowWidget);
        currentLabel->setStyleSheet("color: #9a9ca3;");
        rowLayout->addWidget(currentLabel);
        rowLayout->addWidget(new QLabel("Suggested:", rowWidget));
        suggestedLabel = new QLabel("-", rowWidget);
        suggestedLabel->setStyleSheet(QString("color: %1; font-weight: 600;").arg(AccentLightColorFor(this).name()));
        rowLayout->addWidget(suggestedLabel);
        rowLayout->addStretch(1);
        groupLayout->addWidget(rowWidget);
        explainLabel = new QLabel(group);
        explainLabel->setWordWrap(true);
        explainLabel->setStyleSheet("color: #9a9ca3;");
        groupLayout->addWidget(explainLabel);
        resultsLayout->addWidget(group);
    };

    makeCompareRow("Mic Gain", _micGainCurrentLabel, _micGainSuggestedLabel, _applyMicGainCheck, _micGainExplain);
    makeCompareRow("Leveler", _levelerCurrentLabel, _levelerSuggestedLabel, _applyLevelerCheck, _levelerExplain);
    makeCompareRow("CFC", _cfcCurrentLabel, _cfcSuggestedLabel, _applyCfcCheck, _cfcExplain);
    makeCompareRow("Compressor + ALC Max Gain", _compressorCurrentLabel, _compressorSuggestedLabel, _applyCompressorCheck, _compressorExplain);
    makeCompareRow("DEXP (Noise Gate)", _dexpCurrentLabel, _dexpSuggestedLabel, _applyDexpCheck, _dexpExplain);
    makeCompareRow("Noise Reduction", _nrCurrentLabel, _nrSuggestedLabel, _applyNrCheck, _nrExplain);
    makeCompareRow("De-esser (softens harsh 's' sounds)", _deEsserCurrentLabel, _deEsserSuggestedLabel, _applyDeEsserCheck, _deEsserExplain);

    auto* graphGroup = new QGroupBox("Your voice before and after", _resultsGroup);
    auto* graphLayout = new QVBoxLayout(graphGroup);
    _voiceGraph = new BandCompareWidget(graphGroup);
    graphLayout->addWidget(_voiceGraph);
    resultsLayout->addWidget(graphGroup);
    auto* eqGroup = new QGroupBox("TX Graphic EQ (suggested shape)", _resultsGroup);
    auto* eqGroupLayout = new QVBoxLayout(eqGroup);
    auto* eqHeaderRow = new QWidget(eqGroup);
    auto* eqHeaderLayout = new QHBoxLayout(eqHeaderRow);
    eqHeaderLayout->setContentsMargins(0, 0, 0, 0);
    _applyEqCheck = new QCheckBox("Apply", eqHeaderRow);
    _applyEqCheck->setChecked(true);
    eqHeaderLayout->addWidget(_applyEqCheck);
    eqHeaderLayout->addStretch(1);
    eqGroupLayout->addWidget(eqHeaderRow);
    _eqExplain = new QLabel(eqGroup);
    _eqExplain->setWordWrap(true);
    _eqExplain->setStyleSheet("color: #9a9ca3;");
    eqGroupLayout->addWidget(_eqExplain);
    // Reuses the SAME EqCurveWidget the real TX Graphic EQ settings tab
    // uses (2026-09-01 redesign, same session) - fed by hidden spinboxes
    // holding only the SUGGESTED values, never the real ones, so this
    // preview can render with zero risk of touching live settings.
    _eqPreviewCurve = new EqCurveWidget(eqGroup);
    std::vector<double> txEqFreqs(kTxEqFrequenciesHz.begin(), kTxEqFrequenciesHz.end());
    _eqPreviewCurve->SetFrequencies(txEqFreqs);
    _eqPreviewCurve->setMinimumHeight(180);
    eqGroupLayout->addWidget(_eqPreviewCurve);
    _eqPreviewPreampSpin = new QDoubleSpinBox(eqGroup);
    _eqPreviewPreampSpin->setVisible(false);
    _eqPreviewPreampSpin->setValue(0.0);
    _eqPreviewCurve->SetPreampSpin(_eqPreviewPreampSpin);
    _eqPreviewSpins.clear();
    for (size_t i = 0; i < kTxEqFrequenciesHz.size(); i++) {
        auto* spin = new QDoubleSpinBox(eqGroup);
        spin->setVisible(false);
        spin->setRange(-20.0, 20.0);
        _eqPreviewSpins.push_back(spin);
    }
    _eqPreviewCurve->SetGainSpins(_eqPreviewSpins);
    resultsLayout->addWidget(eqGroup);

    _batchProfilesLabel = new QLabel(_resultsGroup);
    _batchProfilesLabel->setWordWrap(true);
    _batchProfilesLabel->setStyleSheet("color: #9a9ca3;");
    resultsLayout->addWidget(_batchProfilesLabel);

    _resultsGroup->setVisible(false);
    layout->addWidget(_resultsGroup, 1);
    layout->addStretch(1);

    auto* buttonRow = new QWidget(central);
    auto* buttonLayout = new QHBoxLayout(buttonRow);
    buttonLayout->setContentsMargins(0, 0, 0, 0);
    _startOverButton = new QPushButton("Start over", buttonRow);
    connect(_startOverButton, &QPushButton::clicked, this, &TxMicWizardWindow::OnStartOverClicked);
    buttonLayout->addWidget(_startOverButton);
    _revertButton = new QPushButton("Revert to previous settings", buttonRow);
    _revertButton->setEnabled(false);
    connect(_revertButton, &QPushButton::clicked, this, &TxMicWizardWindow::OnRevertClicked);
    buttonLayout->addWidget(_revertButton);
    buttonLayout->addStretch(1);
    _applyButton = new QPushButton("Apply Selected", buttonRow);
    _applyButton->setEnabled(false);
    connect(_applyButton, &QPushButton::clicked, this, &TxMicWizardWindow::OnApplyClicked);
    buttonLayout->addWidget(_applyButton);
    _closeButton = new QPushButton("Close", buttonRow);
    connect(_closeButton, &QPushButton::clicked, this, &TxMicWizardWindow::close);
    buttonLayout->addWidget(_closeButton);
    layout->addWidget(buttonRow);

    _applyStatusLabel = new QLabel(central);
    _applyStatusLabel->setStyleSheet("color: #2ecc71; font-weight: 600;");
    _applyStatusLabel->setAlignment(Qt::AlignRight);
    layout->addWidget(_applyStatusLabel);

    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    scroll->setWidget(central);
    setCentralWidget(scroll);
    // Each phase (noise check, level check, recording, results) shows or hides groups: grow or shrink the window to fit, as it always did.
    _fitTimer = new QTimer(this);
    _fitTimer->setSingleShot(true);
    _fitTimer->setInterval(0);
    connect(_fitTimer, &QTimer::timeout, this, [this] { FitHeightToContent(); });
    central->installEventFilter(this);
}

std::vector<double> TxMicWizardWindow::BatchWidthsHzTicked() const {
    std::vector<double> out;
    for (size_t i = 0; i < _bandwidthChecks.size(); i++) {
        if (_bandwidthChecks[i]->isChecked()) out.push_back(_bandwidthCheckWidthsHz[i]);
    }
    return out;
}

void TxMicWizardWindow::ScheduleRework() {
    if (_hasResult && _reworkTimer) _reworkTimer->start();   // restarts on every change, so dragging a slider works it out once at the end
}

// Each width's tick box says whether the wizard has already made a profile for it.

void TxMicWizardWindow::RefreshBandwidthStatus() {
    const QStringList profiles = hl2::gui::ListTxProfiles();
    for (size_t i = 0; i < _bandwidthChecks.size() && i < _bandwidthBaseText.size(); i++) {
        const bool done = profiles.contains(MainWindow::MicWizardProfileName(_bandwidthCheckWidthsHz[i]));
        _bandwidthChecks[i]->setText(_bandwidthBaseText[i] + (done ? "  -  set up" : "  -  not yet"));
    }
}

void TxMicWizardWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    {
        // The style may have been changed in Settings > Transmit while this window was closed.
        const double saved = QSettings().value("txMicWizard/compressionBias", 0.0).toDouble();
        QSignalBlocker blocker(_styleCombo);
        _styleCombo->setCurrentIndex(saved < -0.5 ? 0 : (saved > 0.5 ? 2 : 1));
    }
    RefreshBandwidthStatus();
}

void TxMicWizardWindow::SetStep(int step, const QString& text) {
    _overallProgress->setValue(step);
    _overallLabel->setText(text);
}

void TxMicWizardWindow::OnStartOverClicked() {
    StopPlayback();
    _mainWindow->CancelMicWizardSequence();
    _noiseFloorCountdownTimer->stop();
    _recordCountdownTimer->stop();
    _noiseFloorGroup->setVisible(false);
    _levelCheckGroup->setVisible(false);
    _recordGroup->setVisible(false);
    _resultsGroup->setVisible(false);
    _levelCheckContinueButton->setEnabled(false);
    _startButton->setEnabled(true);
    _startButton->setText("Start Setup");
    _bandwidthChecklistGroup->setEnabled(true);
    _applyButton->setEnabled(false);
    _hasResult = false;
    _applyStatusLabel->clear();
    SetStep(0, "Ready - press Start Setup.");
}

void TxMicWizardWindow::OnRevertClicked() {
    _mainWindow->RevertMicWizardChanges();
    _revertButton->setEnabled(false);
    _applyStatusLabel->setText("Reverted: your TX audio settings are back to what they were before the setup.");
    if (_hasResult) _applyButton->setEnabled(true);   // the suggestions can still be applied again
}

// Voice finishing: the de-esser and the plate reverb of the transmit chain, tried on your recording. "Play without finishing" is the recording as the setup above leaves it; "Play with
// finishing" is the same with the options below, worked out again each time it is pressed, so every change can be heard at once. Nothing changes on the radio until "Use these options".
void TxMicWizardWindow::BuildFinishingGroup(QWidget* parent, QVBoxLayout* into) {
    auto* group = new QGroupBox("Voice finishing (optional): hear how the options sound", parent);
    auto* layout = new QVBoxLayout(group);
    auto* intro = new QLabel("\"Without\" plays your recording as the settings above would leave it. \"With\" plays it again with the options below. Change an option and press \"With\" again to hear the difference. "
                             "Nothing changes on the radio until you press \"Use these options\".", group);
    intro->setWordWrap(true);
    layout->addWidget(intro);

    const auto addStageRow = [&](QCheckBox*& check, const QString& text, const QString& /*tip: the tooltip catalogue supplies it*/, std::initializer_list<std::tuple<QString, QDoubleSpinBox**, double, double, double, double, int, QString, QString>> boxes) {
        auto* row = new QHBoxLayout();
        check = new QCheckBox(text, group);
        row->addWidget(check);
        for (const auto& [label, target, lo, hi, value, step, decimals, suffix, boxTip] : boxes) {
            auto* box = new QDoubleSpinBox(group);
            box->setRange(lo, hi);
            box->setSingleStep(step);
            box->setDecimals(decimals);
            box->setSuffix(suffix);
            box->setValue(value);
            *target = box;
            if (!label.isEmpty()) row->addWidget(new QLabel(label, group));
            row->addWidget(box);
        }
        row->addStretch(1);
        layout->addLayout(row);
    };
    addStageRow(_finDeEsser, "De-esser (softens harsh 's' sounds), from", "Turns the loud 's' and 'sh' sounds down. A lower number works harder.",
                {{QString(), &_finDeEsserThreshold, -60.0, 0.0, -24.0, 1.0, 0, " dB", "The 's' sounds must be louder than this before they are turned down."}});
    addStageRow(_finPop, "Pop filter (takes the thump out of 'p' and 'b'), from", "Takes the low thump out of plosives and breath. It only acts while the low end is much too loud.",
                {{QString(), &_finPopThreshold, -60.0, 0.0, -24.0, 1.0, 0, " dB", "The low end must be louder than this before the filter acts."}});
    auto* reverbRow = new QHBoxLayout();
    _finReverb = new QCheckBox("Reverb", group);
    _finReverbPreset = new QComboBox(group);
    _finReverbPreset->addItem("My current settings");
    for (const auto& preset : kReverbPresets) _finReverbPreset->addItem(QString::fromLatin1(preset.name));
    _finReverbPreset->addItem("Custom");
    reverbRow->addWidget(_finReverb);
    reverbRow->addWidget(_finReverbPreset);
    reverbRow->addStretch(1);
    layout->addLayout(reverbRow);

    auto* fineRow = new QHBoxLayout();
    const auto addBox = [&](const QString& label, QDoubleSpinBox*& box, double lo, double hi, double step, int decimals, const QString& suffix, const QString& /*tip: the tooltip catalogue supplies it*/) {
        box = new QDoubleSpinBox(group);
        box->setRange(lo, hi);
        box->setSingleStep(step);
        box->setDecimals(decimals);
        box->setSuffix(suffix);
        fineRow->addWidget(new QLabel(label, group));
        fineRow->addWidget(box);
    };
    addBox("Mix", _finMix, 0.0, 1.0, 0.05, 2, "", "How much reverb is mixed in with your voice.");
    addBox("Decay", _finDecay, 0.0, 1.0, 0.05, 2, "", "How long the reverb takes to die away.");
    addBox("Damping", _finDamping, 0.0, 1.0, 0.05, 2, "", "Higher is darker and softer.");
    addBox("Pre-delay", _finPredelay, 0.0, 100.0, 1.0, 0, " ms", "A short pause before the reverb starts.");
    fineRow->addStretch(1);
    layout->addLayout(fineRow);

    _finOnAir = new QCheckBox("Play it as the other station hears it (only my transmit passband, with some band noise)", group);
    layout->addWidget(_finOnAir);

    auto* buttons = new QHBoxLayout();
    _finPlayWithout = new QPushButton("Play without finishing", group);
    _finPlayWith = new QPushButton("Play with finishing", group);
    _finStop = new QPushButton("Stop", group);
    _finUse = new QPushButton("Use these options", group);
    buttons->addWidget(_finPlayWithout);
    buttons->addWidget(_finPlayWith);
    buttons->addWidget(_finStop);
    buttons->addStretch(1);
    buttons->addWidget(_finUse);
    layout->addLayout(buttons);
    into->addWidget(group);

    connect(_finPlayWithout, &QPushButton::clicked, this, [this] { PlaySamples(FinishingForPlayback(false)); });
    connect(_finPlayWith, &QPushButton::clicked, this, [this] {
        const std::vector<float> audio = FinishingForPlayback(true);
        if (audio.empty()) _applyStatusLabel->setText("The setup is still working the result out - try again in a moment.");
        else PlaySamples(audio);
    });
    connect(_finStop, &QPushButton::clicked, this, [this] { StopPlayback(); });
    connect(_finUse, &QPushButton::clicked, this, [this] { UseFinishingOptions(); });
    connect(_finReverbPreset, &QComboBox::activated, this, [this](int index) { FinishingPresetChosen(index); });
    for (QDoubleSpinBox* box : {_finMix, _finDecay, _finDamping, _finPredelay})   // a number changed by hand: the room is "Custom" now
        connect(box, &QDoubleSpinBox::valueChanged, this, [this] {
            if (_finReverbPreset->currentIndex() != _finReverbPreset->count() - 1 && (_finMix->hasFocus() || _finDecay->hasFocus() || _finDamping->hasFocus() || _finPredelay->hasFocus()))
                _finReverbPreset->setCurrentIndex(_finReverbPreset->count() - 1);
        });
}

std::vector<float> TxMicWizardWindow::FinishingBaseAudio() const { return _lastSuggested.previewAudio.empty() ? _rawSamples : _lastSuggested.previewAudio; }

VoiceFinishingSettings TxMicWizardWindow::FinishingChoice() const {
    VoiceFinishingSettings s;
    s.deEsser = _finDeEsser->isChecked();
    s.deEsserThresholdDb = _finDeEsserThreshold->value();
    if (_mainWindow->_txFinishDeesserFreqSpin) s.deEsserFreqHz = _mainWindow->_txFinishDeesserFreqSpin->value();   // (the sibilance frequency and ratio stay as in Settings)
    if (_mainWindow->_txFinishDeesserRatioSpin) s.deEsserRatio = _mainWindow->_txFinishDeesserRatioSpin->value();
    s.popFilter = _finPop->isChecked();
    s.popThresholdDb = _finPopThreshold->value();
    if (_mainWindow->_txFinishPopDepthSpin) s.popDepth = _mainWindow->_txFinishPopDepthSpin->value();
    // The exciter has no choice of its own here: it plays as Settings has it.
    s.exciter = _mainWindow->_txFinishExciterEnabledCheck && _mainWindow->_txFinishExciterEnabledCheck->isChecked();
    if (_mainWindow->_txFinishExciterFreqSpin) s.exciterFreqHz = _mainWindow->_txFinishExciterFreqSpin->value();
    if (_mainWindow->_txFinishExciterDriveSpin) s.exciterDrive = _mainWindow->_txFinishExciterDriveSpin->value();
    if (_mainWindow->_txFinishExciterMixSpin) s.exciterMix = _mainWindow->_txFinishExciterMixSpin->value() / 100.0;
    s.reverb = _finReverb->isChecked();
    s.reverbDamping = _finDamping->value();
    s.reverbDecay = _finDecay->value();
    s.reverbMix = _finMix->value();
    s.reverbPredelayMs = _finPredelay->value();
    return s;
}

// The recording without the finishing (the setup above only) or with it, and - when "as the other station hears it" is ticked - through the transmit passband with band noise.
std::vector<float> TxMicWizardWindow::FinishingForPlayback(bool withFinishing) const {
    std::vector<float> audio = FinishingBaseAudio();
    if (withFinishing && !_rawSamples.empty()) {
        // In the order used on air: noise reduction, then the finishing, then the transmit chain (2026-12-03: the finishing was played
        // after the compressor and ALC, where its thresholds meet a far louder signal than on air).
        std::vector<float> mic = _rawSamples;
        hl2::audio::NoiseProfile noise;
        if (_lastSuggested.suggestNoiseReduction) noise.power = _lastSuggested.noiseProfilePower;
        if (_lastSuggested.suggestNoiseReduction && noise.Valid()) mic = hl2::audio::ApplyNoiseReduction(mic, noise, _lastSuggested.noiseReductionDepthDb);
        audio = _mainWindow->RenderMicWizardChain(RenderWithFinishing(mic, MainWindow::SampleRate, FinishingChoice()), _lastSuggested);
    }
    if (_finOnAir->isChecked()) {
        const double width = _mainWindow->_txWidthCombo && _mainWindow->_txWidthCombo->currentData().toDouble() > 0.0 ? _mainWindow->_txWidthCombo->currentData().toDouble() : 2700.0;
        audio = AsHeardOnTheAir(audio, MainWindow::SampleRate, 150.0, 150.0 + width);   // (an SSB signal's passband starts about 150 Hz above the carrier)
    }
    return audio;
}

void TxMicWizardWindow::FinishingPresetChosen(int index) {
    if (index == 0) {   // what Settings has now
        if (_mainWindow->_txFinishReverbDampingSpin) _finDamping->setValue(_mainWindow->_txFinishReverbDampingSpin->value());
        if (_mainWindow->_txFinishReverbDecaySpin) _finDecay->setValue(_mainWindow->_txFinishReverbDecaySpin->value());
        if (_mainWindow->_txFinishReverbMixSpin) _finMix->setValue(_mainWindow->_txFinishReverbMixSpin->value());
        if (_mainWindow->_txFinishReverbPredelaySpin) _finPredelay->setValue(_mainWindow->_txFinishReverbPredelaySpin->value());
        return;
    }
    const int presetIndex = index - 1;
    if (presetIndex < 0 || presetIndex >= static_cast<int>(kReverbPresets.size())) return;   // "Custom": the numbers are left as they are
    const ReverbPreset& preset = kReverbPresets[static_cast<size_t>(presetIndex)];
    _finDamping->setValue(preset.damping);
    _finDecay->setValue(preset.decay);
    _finMix->setValue(preset.mix);
    _finPredelay->setValue(preset.predelayMs);
    _finReverb->setChecked(true);   // choosing a room to try means hearing it
}

void TxMicWizardWindow::ResetFinishingFromResult() {
    // The options start as they are in Settings now (what the radio does today), except the de-esser, which starts from the wizard's own suggestion.
    const auto checked = [](QCheckBox* box) { return box && box->isChecked(); };
    const auto value = [](QDoubleSpinBox* spin, double fallback) { return spin ? spin->value() : fallback; };
    _finDeEsser->setChecked(_lastSuggested.suggestDeEsser);
    _finDeEsserThreshold->setValue(_lastSuggested.deEsserThresholdDb);
    _finPop->setChecked(checked(_mainWindow->_txFinishPopEnabledCheck));
    _finPopThreshold->setValue(value(_mainWindow->_txFinishPopThresholdSpin, -24.0));
    _finReverb->setChecked(checked(_mainWindow->_txFinishReverbEnabledCheck));
    _finReverbPreset->setCurrentIndex(0);
    FinishingPresetChosen(0);
    const bool haveAudio = !FinishingBaseAudio().empty();
    _finPlayWithout->setEnabled(haveAudio);
    _finPlayWith->setEnabled(haveAudio);
}

void TxMicWizardWindow::UseFinishingOptions() {
    const VoiceFinishingSettings s = FinishingChoice();
    const auto set = [](QDoubleSpinBox* spin, double v) { if (spin) spin->setValue(v); };
    const auto tick = [](QCheckBox* box, bool on) { if (box) box->setChecked(on); };
    set(_mainWindow->_txFinishDeesserThresholdSpin, s.deEsserThresholdDb);
    tick(_mainWindow->_txFinishDeesserEnabledCheck, s.deEsser);
    set(_mainWindow->_txFinishPopThresholdSpin, s.popThresholdDb);
    tick(_mainWindow->_txFinishPopEnabledCheck, s.popFilter);
    set(_mainWindow->_txFinishReverbDampingSpin, s.reverbDamping);
    set(_mainWindow->_txFinishReverbDecaySpin, s.reverbDecay);
    set(_mainWindow->_txFinishReverbMixSpin, s.reverbMix);
    set(_mainWindow->_txFinishReverbPredelaySpin, s.reverbPredelayMs);
    tick(_mainWindow->_txFinishReverbEnabledCheck, s.reverb);
    QStringList on;
    if (s.deEsser) on << "de-esser";
    if (s.popFilter) on << "pop filter";
    if (s.reverb) on << "reverb";
    const int saved = _mainWindow->SaveFinishingToWizardProfiles();
    _revertButton->setEnabled(true);
    _applyStatusLabel->setText((on.isEmpty() ? QString("Voice finishing set: everything off.") : QString("Voice finishing set: %1 on.").arg(on.join(", "))) +
                               (saved > 0 ? QString(" Saved in the wizard's profiles.") : QString()));
}

void TxMicWizardWindow::StopPlayback() {
    if (_playTimer) _playTimer->stop();
    _player.reset();
    _playBuffer.clear();
    _playPos = 0;
}

void TxMicWizardWindow::PlaySamples(const std::vector<float>& samples) {
    StopPlayback();
    if (samples.empty()) return;
    try {
        _player = std::make_unique<hl2::audio::WasapiPlayer>(MainWindow::SampleRate, QSettings().value("audio/outputDeviceId").toString().toStdString());
    } catch (const std::exception&) {
        _applyStatusLabel->setText("Could not open the audio output to play this back.");
        return;
    }
    _playBuffer = samples;
    _playPos = 0;
    _playClock.start();
    _playTimer->start();
}

// Keeps the player about 100 ms ahead of real time (the player drops its oldest audio if it is fed too fast).
void TxMicWizardWindow::FeedPlayback() {
    if (!_player) return;
    const size_t target = std::min(_playBuffer.size(), static_cast<size_t>(_playClock.elapsed()) * MainWindow::SampleRate / 1000 + MainWindow::SampleRate / 10);
    if (target > _playPos) {
        _player->Enqueue(std::span<const float>(_playBuffer.data() + _playPos, target - _playPos));
        _playPos = target;
    }
    if (_playPos >= _playBuffer.size() && static_cast<size_t>(_playClock.elapsed()) * MainWindow::SampleRate / 1000 > _playBuffer.size() + MainWindow::SampleRate / 4) StopPlayback();
}

void TxMicWizardWindow::OnStartClicked() {
    StopPlayback();
    _startButton->setEnabled(false);
    _bandwidthChecklistGroup->setEnabled(false);
    _resultsGroup->setVisible(false);
    _applyButton->setEnabled(false);
    _applyStatusLabel->clear();
    _mainWindow->StartMicWizardSequence(BatchWidthsHzTicked());
}

void TxMicWizardWindow::OnNoiseFloorStarted() {
    SetStep(1, "Step 1 of 4: background noise - stay silent");
    _revertButton->setEnabled(true);   // the wizard has taken a copy of your settings by now
    _noiseFloorGroup->setVisible(true);
    _noiseFloorStatusLabel->setText("Stay silent - measuring room noise...");
    _noiseFloorCountdownMsRemaining = kNoiseFloorSeconds * 1000;
    _noiseFloorProgress->setValue(0);
    _noiseFloorCountdownTimer->start();
}

void TxMicWizardWindow::OnLevelCheckStarted() {
    SetStep(2, "Step 2 of 4: microphone level - speak normally");
    _noiseFloorCountdownTimer->stop();
    _noiseFloorProgress->setValue(kNoiseFloorSeconds * 1000);
    _noiseFloorStatusLabel->setText("Done.");
    _levelCheckGroup->setVisible(true);
}

void TxMicWizardWindow::OnLevelCheckUpdate(hl2::audio::MicLevelAssessment assessment, double livePeakDbfs) {
    _levelCheckContinueButton->setEnabled(true);
    _levelMeter->setValue(static_cast<int>(std::clamp(livePeakDbfs, -60.0, 0.0)));
    switch (assessment) {
    case hl2::audio::MicLevelAssessment::TooQuiet:
        _levelCheckStatusLabel->setText("Too quiet - turn your input level up, or move closer to the mic.");
        _levelCheckStatusLabel->setStyleSheet("font-weight: 600; color: #e0a800;");
        break;
    case hl2::audio::MicLevelAssessment::TooHot:
        _levelCheckStatusLabel->setText("Too hot - turn your input level down, or move back from the mic.");
        _levelCheckStatusLabel->setStyleSheet("font-weight: 600; color: #d9483b;");
        break;
    case hl2::audio::MicLevelAssessment::Good:
        _levelCheckStatusLabel->setText("Good level - click Continue when you're ready.");
        _levelCheckStatusLabel->setStyleSheet("font-weight: 600; color: #2ecc71;");
        break;
    }
}

void TxMicWizardWindow::OnLevelCheckContinueClicked() {
    _levelCheckContinueButton->setEnabled(false);
    _mainWindow->ContinueMicWizardSequenceToRecording();
}

void TxMicWizardWindow::OnRecordingStarted() {
    SetStep(3, "Step 3 of 4: recording - read a few sentences");
    _levelCheckGroup->setVisible(false);
    _recordGroup->setVisible(true);
    _recordStatusLabel->setText("Speak a few normal sentences...");
    _recordCountdownMsRemaining = kMinRecordSeconds * 1000;
    _recordProgress->setValue(0);
    _recordCountdownTimer->start();
}

void TxMicWizardWindow::OnRecordingExtended(double secondsSoFar) {
    _recordCountdownTimer->stop();
    _recordProgress->setValue(static_cast<int>(secondsSoFar * 1000.0));
    _recordStatusLabel->setText(
        QString("Still listening (%1s) - keep talking a little longer for an accurate result...").arg(secondsSoFar, 0, 'f', 0));
}

void TxMicWizardWindow::OnRecordingFinished() {
    SetStep(4, "Step 4 of 4: working out the best settings...");
    _recordCountdownTimer->stop();
    _recordProgress->setValue(_recordProgress->maximum());
    _recordStatusLabel->setText("Analyzing...");
}

void TxMicWizardWindow::ShowAnalysisResult(const hl2::audio::TxMicAnalysisResult& analysis,
                                            const hl2::audio::TxMicSuggestedSettings& suggested,
                                            const hl2::audio::TxMicCurrentSettings& current, const QStringList& batchProfilesSaved,
                                            std::vector<float> rawSamples) {
    _rawSamples = std::move(rawSamples);
    RefreshBandwidthStatus();   // the run has just saved a profile for every ticked width
    _lastSuggested = suggested;
    SetStep(5, "Done - review the suggestions below, listen if you like, then Apply.");
    _playProcessedButton->setEnabled(!suggested.previewAudio.empty());
    _lastSuggested = suggested;   // (the finishing preview below starts from this result)
    ResetFinishingFromResult();
    _playOriginalButton->setEnabled(!_rawSamples.empty());
    _lastCurrent = current;
    _hasResult = true;

    _startButton->setEnabled(true);
    _bandwidthChecklistGroup->setEnabled(true);
    _startButton->setText("Run Setup Again");

    _micGainCurrentLabel->setText(FormatDb(current.micGainDb));
    _micGainSuggestedLabel->setText(FormatDb(suggested.micGainDb));

    _compressorCurrentLabel->setText(current.compressorEnabled ? QString("On, %1").arg(FormatDb(current.compressorGainDb))
                                                                 : QString("Off"));
    _compressorSuggestedLabel->setText(suggested.suggestCompressorEnabled
                                            ? QString("On, %1 (ALC max %2 dB)").arg(FormatDb(suggested.compressorGainDb)).arg(suggested.alcMaxGainDb, 0, 'f', 1)
                                            : QString("Off (no benefit found)"));
    _applyCompressorCheck->setChecked(suggested.suggestCompressorEnabled);

    _levelerCurrentLabel->setText(current.levelerEnabled
                                       ? QString("On, top %1, decay %2 ms").arg(FormatDb(current.levelerTopDb)).arg(current.levelerDecayMs)
                                       : QString("Off"));
    _levelerSuggestedLabel->setText(suggested.suggestLevelerEnabled
                                         ? QString("On, top %1, decay %2 ms").arg(FormatDb(suggested.levelerTopDb)).arg(suggested.levelerDecayMs)
                                         : QString("Off"));
    _applyLevelerCheck->setChecked(suggested.suggestLevelerEnabled);

    _cfcCurrentLabel->setText(current.cfcEnabled ? QString("On (curve untouched by this wizard)") : QString("Off"));
    _cfcSuggestedLabel->setText(suggested.suggestCfcEnabled ? QString("On (default curve, scaled to this recording)")
                                                             : QString("Off"));
    _applyCfcCheck->setChecked(suggested.suggestCfcEnabled);

    _dexpCurrentLabel->setText(current.dexpEnabled ? QString("On, threshold %1").arg(current.dexpAttackThreshold, 0, 'f', 3)
                                                    : QString("Off"));
    _dexpSuggestedLabel->setText(suggested.suggestDexpEnabled
                                      ? QString("On, threshold %1").arg(suggested.dexpAttackThreshold, 0, 'f', 3)
                                      : QString("Off (room already quiet enough)"));
    _applyDexpCheck->setChecked(suggested.suggestDexpEnabled);

    for (size_t i = 0; i < _eqPreviewSpins.size() && i < suggested.eqBandGainsDb.size(); i++) {
        _eqPreviewSpins[i]->setValue(suggested.eqBandGainsDb[i]);
    }

    {
        const bool nrOn = _mainWindow->_txNoiseReductionCheck && _mainWindow->_txNoiseReductionCheck->isChecked();
        _nrCurrentLabel->setText(nrOn ? QString("On, up to %1").arg(FormatDb(_mainWindow->_txNoiseReductionDepthSpin->value())) : QString("Off"));
        _nrSuggestedLabel->setText(suggested.suggestNoiseReduction ? QString("On, up to %1").arg(FormatDb(suggested.noiseReductionDepthDb))
                                                                   : QString("Off"));
        _applyNrCheck->setChecked(suggested.suggestNoiseReduction);
        _applyNrCheck->setEnabled(!suggested.noiseProfilePower.empty());
    }

    {
        const bool on = _mainWindow->_txFinishDeesserEnabledCheck && _mainWindow->_txFinishDeesserEnabledCheck->isChecked();
        _deEsserCurrentLabel->setText(on ? QString("On, from %1").arg(FormatDb(_mainWindow->_txFinishDeesserThresholdSpin->value())) : QString("Off"));
        _deEsserSuggestedLabel->setText(suggested.suggestDeEsser ? QString("On, from %1").arg(FormatDb(suggested.deEsserThresholdDb)) : QString("Off"));
        _applyDeEsserCheck->setChecked(suggested.suggestDeEsser);
    }
    const auto words = hl2::audio::ExplainMicWizardResult(analysis, current, suggested);
    _deEsserExplain->setText(QString::fromStdString(words.deEsser));
    _micGainExplain->setText(QString::fromStdString(words.micGain));
    _levelerExplain->setText(QString::fromStdString(words.leveler));
    _cfcExplain->setText(QString::fromStdString(words.cfc));
    _compressorExplain->setText(QString::fromStdString(words.compressor));
    _dexpExplain->setText(QString::fromStdString(words.dexp));
    _nrExplain->setText(QString::fromStdString(words.noiseReduction));
    _eqExplain->setText(QString::fromStdString(words.eq));
    _overallExplain->setText(words.overall.empty() ? QString("Review the suggestions below.") : QString::fromStdString(words.overall));
    {
        QStringList advice;
        for (const std::string& line : hl2::audio::MicSetupAdvice(
                 hl2::audio::CheckMicSetup(_rawSamples, _mainWindow->_micWizardLastNoiseFloor, static_cast<double>(MainWindow::SampleRate)))) {
            advice << QString::fromStdString(line);
        }
        _setupAdvice->setText(advice.join(QLatin1Char('\n')));
        _setupAdvice->setVisible(!advice.isEmpty());
    }

    _batchProfilesLabel->setText(batchProfilesSaved.isEmpty()
                                      ? QString()
                                      : QString("Saved %1 profile(s) in the TX Profile list: %2")
                                            .arg(batchProfilesSaved.size())
                                            .arg(ShownProfileNames(batchProfilesSaved).join(", ")));

    {
        std::vector<double> freqs(kTxEqFrequenciesHz.begin(), kTxEqFrequenciesHz.end());
        _voiceGraph->SetData(std::move(freqs), analysis.bandEnergyDb, suggested.previewBandEnergyDb);
        _voiceGraph->parentWidget()->setVisible(!suggested.previewBandEnergyDb.empty());
    }

    _resultsGroup->setVisible(true);
    _applyButton->setEnabled(true);
    if (_reworking) {
        _reworking = false;
        if (_reapplyAfterRework) {
            _reapplyAfterRework = false;
            OnApplyClicked();   // the earlier result had been applied: the reworked one goes in the same way
            _reworkLabel->setText("Reworked with your new choice and applied to your live TX settings. The wizard's profiles are updated too.");
        } else {
            _reworkLabel->setText("Reworked with your new choice. Press Apply to use it (the wizard's profiles are already updated).");
        }
    }
    FitHeightToContent();
}

void TxMicWizardWindow::OnRoomNoiseLearned(bool ok, const QString& text) {
    _startButton->setEnabled(true);
    _learnNoiseButton->setEnabled(true);
    _roomNoiseLabel->setText(text);
    _roomNoiseLabel->setStyleSheet(ok ? "color: #7fd18b;" : "color: #e0a050;");
}

void TxMicWizardWindow::OnApplyClicked() {
    if (!_hasResult) return;
    bool applyMicGain = _applyMicGainCheck->isChecked();
    bool applyCompressor = _applyCompressorCheck->isChecked();
    bool applyEq = _applyEqCheck->isChecked();
    bool applyLeveler = _applyLevelerCheck->isChecked();
    bool applyCfc = _applyCfcCheck->isChecked();
    bool applyDexp = _applyDexpCheck->isChecked();
    const bool applyNr = _applyNrCheck->isChecked();
    const bool applyDeEsser = _applyDeEsserCheck->isChecked();
    _mainWindow->ApplyMicWizardSuggestion(_lastSuggested, applyMicGain, applyCompressor, applyEq, applyLeveler, applyCfc, applyDexp);
    // RNNoise was switched off to measure the room and is not one of the suggestions: back to how the user had it.
    if (_mainWindow->_txRnnoiseCheck) _mainWindow->_txRnnoiseCheck->setChecked(_mainWindow->_micWizardBackupRnnoise);
    _applyButton->setEnabled(false);

    // REAL feedback gap fixed 2026-09-01 (user: "it just stays in the
    // window with apply selected but dimmed thats it") - the button
    // dimming was the only visible reaction, easy to read as "nothing
    // happened" even though ApplyMicWizardSuggestion above already wrote
    // the real values through. "Current" now catches up to "Suggested" in
    // this same window, plus an explicit confirmation line - both a much
    // clearer signal than a disabled button alone. The real, authoritative
    // place to see the change is still Settings > Transmit > TX itself.
    QStringList appliedParts;
    if (applyMicGain) {
        _lastCurrent.micGainDb = _lastSuggested.micGainDb;
        _micGainCurrentLabel->setText(FormatDb(_lastCurrent.micGainDb));
        appliedParts << "Mic Gain";
    }
    if (applyCompressor) {
        _lastCurrent.compressorEnabled = _lastSuggested.suggestCompressorEnabled;
        _lastCurrent.compressorGainDb = _lastSuggested.compressorGainDb;
        _lastCurrent.alcMaxGainDb = _lastSuggested.alcMaxGainDb;
        _compressorCurrentLabel->setText(_lastCurrent.compressorEnabled
                                              ? QString("On, %1").arg(FormatDb(_lastCurrent.compressorGainDb))
                                              : QString("Off"));
        appliedParts << "Compressor + ALC";
    }
    if (applyEq) {
        _lastCurrent.eqBandGainsDb = _lastSuggested.eqBandGainsDb;
        appliedParts << "TX EQ";
    }
    if (applyLeveler) {
        _lastCurrent.levelerEnabled = _lastSuggested.suggestLevelerEnabled;
        _lastCurrent.levelerTopDb = _lastSuggested.levelerTopDb;
        _lastCurrent.levelerDecayMs = _lastSuggested.levelerDecayMs;
        _levelerCurrentLabel->setText(_lastCurrent.levelerEnabled
                                           ? QString("On, top %1, decay %2 ms").arg(FormatDb(_lastCurrent.levelerTopDb)).arg(_lastCurrent.levelerDecayMs)
                                           : QString("Off"));
        appliedParts << "Leveler";
    }
    if (applyCfc) {
        _lastCurrent.cfcEnabled = _lastSuggested.suggestCfcEnabled;
        _cfcCurrentLabel->setText(_lastCurrent.cfcEnabled ? QString("On (default curve, scaled to this recording)") : QString("Off"));
        appliedParts << "CFC";
    }
    if (applyDexp) {
        _lastCurrent.dexpEnabled = _lastSuggested.suggestDexpEnabled;
        _lastCurrent.dexpAttackThreshold = _lastSuggested.dexpAttackThreshold;
        _dexpCurrentLabel->setText(_lastCurrent.dexpEnabled
                                        ? QString("On, threshold %1").arg(_lastCurrent.dexpAttackThreshold, 0, 'f', 3)
                                        : QString("Off"));
        appliedParts << "DEXP";
    }
    if (applyNr && !_lastSuggested.noiseProfilePower.empty()) {
        _mainWindow->ApplyMicWizardNoiseReduction(_lastSuggested);
        _nrCurrentLabel->setText(_lastSuggested.suggestNoiseReduction ? QString("On, up to %1").arg(FormatDb(_lastSuggested.noiseReductionDepthDb)) : QString("Off"));
        appliedParts << "Noise reduction";
    }
    if (applyDeEsser) {
        _mainWindow->ApplyMicWizardDeEsser(_lastSuggested);
        _deEsserCurrentLabel->setText(_lastSuggested.suggestDeEsser ? QString("On, from %1").arg(FormatDb(_lastSuggested.deEsserThresholdDb)) : QString("Off"));
        appliedParts << "De-esser";
    }
    _applyStatusLabel->setText(appliedParts.isEmpty() ? "Nothing selected to apply - check a group above first"
                                                       : QString("Applied: %1 - see Settings > Transmit > TX for the live values.").arg(appliedParts.join(", ")));
}

} // namespace hl2::gui
