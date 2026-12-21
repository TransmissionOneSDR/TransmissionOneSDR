// The touch console's extra pieces (2026-12-11, user: "more options"): RX2, transmit and spectrum panels, ready-made and saved
// layouts, and a choice of which band, mode and receiver buttons appear.
#include "touch_console_window.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include <QCheckBox>
#include <QPainter>
#include <QPainterPath>
#include <QDialog>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QSettings>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>

#include "hl2/tci/tci_mode_mapper.hpp"
#include "main_window.hpp"
#include "spectrum_widget.hpp"
#include "touch_console_tiles.hpp"
#include "tuning_dial_window.hpp"
#include "waterfall_widget.hpp"

using namespace hl2::wdsp;

namespace hl2::gui {

namespace {
constexpr int kTuneLimitMs = 3 * 60 * 1000;   // the same limit as a latched PTT
constexpr int kKeyerTiles = 6;
constexpr std::array<std::pair<const char*, RxMode>, 6> kRx2ModeList = {{
    {"USB", RxMode::Usb}, {"LSB", RxMode::Lsb}, {"AM", RxMode::Am}, {"FM", RxMode::Fm}, {"CW", RxMode::CwU}, {"DIG", RxMode::DigU},
}};
constexpr std::array<const char*, 5> kReceiverButtons = {"NR", "NB", "Notch", "AGC", "Squelch"};

QStringList DefaultHidden() { return {"mode:CWL", "mode:DIGL", "mode:SAM", "mode:DSB"}; }
QStringList Hidden() { return QSettings().value("touchConsole/hiddenButtons", DefaultHidden()).toStringList(); }

QString SavedGroup(bool portrait) { return QString("touchConsole/saved/%1").arg(portrait ? "portrait" : "landscape"); }

void Fill(QGridLayout* grid, const QList<QWidget*>& items, int columns) {
    for (int r = 0; r < grid->rowCount(); ++r) grid->setRowStretch(r, 0);
    for (int c = 0; c < grid->columnCount(); ++c) grid->setColumnStretch(c, 0);
    while (grid->count() > 0) delete grid->takeAt(0);
    for (int i = 0; i < items.size(); ++i) grid->addWidget(items[i], i / columns, i % columns);
    for (int r = 0; r * columns < items.size(); ++r) grid->setRowStretch(r, 1);
    for (int c = 0; c < columns; ++c) grid->setColumnStretch(c, 1);
}
// RX1's spectrum filling the whole Frequency panel, behind the digits and clock (2026-12-11). Shaded so the figures stay easy to read,
// and the finger goes through it to what is in front.
class FrequencyBackdrop : public SpectrumWidget {
public:
    explicit FrequencyBackdrop(QWidget* panel) : SpectrumWidget(panel) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        SetGridEnabledOverride(false);
        panel->installEventFilter(this);
        lower();
        hide();
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched == parent() && event->type() == QEvent::Resize) setGeometry(parentWidget()->rect().adjusted(1, 1, -1, -1));
        return SpectrumWidget::eventFilter(watched, event);
    }
    void resizeEvent(QResizeEvent* event) override {
        SpectrumWidget::resizeEvent(event);
        QPainterPath corners;   // the card's rounded corners
        corners.addRoundedRect(rect(), 11, 11);
        setMask(QRegion(corners.toFillPolygon().toPolygon()));
    }
    void paintEvent(QPaintEvent* event) override {
        SpectrumWidget::paintEvent(event);
        QPainter(this).fillRect(rect(), QColor(0, 0, 0, 90));
    }
};
} // namespace

void TouchConsoleWindow::BuildExtraPanels(QWidget* central) {
    QWidget* body = nullptr;

    _freqScope = new FrequencyBackdrop(_freqPanel);

    // RX2: frequency, steps, mode and volume.
    _rx2Panel = MakePanel("RX2", central, &body);
    {
        auto* v = new QVBoxLayout(body);
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(8);
        _rx2Frequency = MakeTile("-", body);
        _rx2Frequency->setObjectName("tcRx2Frequency");
        _rx2Frequency->setToolTip("RX2's frequency. Press it to type a new one.");
        connect(_rx2Frequency, &QPushButton::clicked, this, [this] { EditFrequency(1); });
        v->addWidget(_rx2Frequency, 2);
        _rx2Status = new QLabel(body);
        _rx2Status->setObjectName("tcCaption");
        _rx2Status->setAlignment(Qt::AlignCenter);
        v->addWidget(_rx2Status);
        auto* steps = new QHBoxLayout();
        for (int i = 0; i < 2; ++i) {
            _rx2Steps[i] = MakeTile(i == 0 ? "RX2 - step" : "RX2 + step", body);
            _rx2Steps[i]->setObjectName("tcLow");
            _rx2Steps[i]->setToolTip("Moves RX2 by its own tuning step.");
            connect(_rx2Steps[i], &QPushButton::clicked, this, [this, i] { _mainWindow->TouchStepFrequency2(i == 0 ? -1 : 1); });
            steps->addWidget(_rx2Steps[i]);
        }
        v->addLayout(steps, 1);
        auto* modes = new QGridLayout();
        for (int i = 0; i < static_cast<int>(kRx2ModeList.size()); ++i) {
            auto* tile = MakeTile(kRx2ModeList[i].first, body, true);
            tile->setObjectName("tcLow");
            tile->setToolTip("RX2's mode.");
            connect(tile, &QPushButton::clicked, this, [this, i] { _mainWindow->TouchSetRx2Mode(kRx2ModeList[i].second); });
            modes->addWidget(tile, i / 3, i % 3);
            _rx2Modes[i] = tile;
        }
        v->addLayout(modes, 2);
        _rx2Volume = new QSlider(Qt::Horizontal, body);
        _rx2Volume->setRange(0, 100);
        _rx2Volume->setFocusPolicy(Qt::NoFocus);
        _rx2Volume->setToolTip("RX2's volume.");
        connect(_rx2Volume, &QSlider::valueChanged, this, [this](int percent) { _mainWindow->TouchSetRx2Volume(percent); });
        v->addWidget(_rx2Volume, 1);
    }

    // Transmit: TUNE, drive, mic gain and the voice keyer. Everything goes through the main window's own checks.
    _txPanel = MakePanel("Transmit", central, &body);
    {
        auto* v = new QVBoxLayout(body);
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(8);
        _tuneTxButton = MakeTile("TUNE", body, true);
        _tuneTxButton->setObjectName("tcTune");
        _tuneLimitTimer = new QTimer(this);
        _tuneLimitTimer->setSingleShot(true);
        connect(_tuneLimitTimer, &QTimer::timeout, this, [this] {
            if (_weTuned) _mainWindow->TouchSetTuneEnabled(false);
            _weTuned = false;
        });
        connect(_tuneTxButton, &QPushButton::clicked, this, [this] {
            const bool on = !_mainWindow->TouchTxNow().tuning;
            if (on && _mainWindow->AnyTransmitActive()) {   // a tile that can be bumped must not start over another transmission
                _tuneTxButton->setChecked(false);
                return;
            }
            _mainWindow->TouchSetTuneEnabled(on);
            _weTuned = on && _mainWindow->TouchTxNow().tuning;
            if (_weTuned) _tuneLimitTimer->start(kTuneLimitMs);
            else _tuneLimitTimer->stop();
            _tuneTxButton->setChecked(_mainWindow->TouchTxNow().tuning);
        });
        v->addWidget(_tuneTxButton, 2);

        auto stepper = [this, body, v](const QString& name, QLabel*& value, auto change) {
            auto* row = new QHBoxLayout();
            auto* down = MakeTile(name + " -", body);
            auto* up = MakeTile(name + " +", body);
            down->setObjectName("tcLow");
            up->setObjectName("tcLow");
            value = new QLabel("-", body);
            value->setObjectName("tcValue");
            value->setAlignment(Qt::AlignCenter);
            connect(down, &QPushButton::clicked, this, [change] { change(-1); });
            connect(up, &QPushButton::clicked, this, [change] { change(1); });
            row->addWidget(down, 2);
            row->addWidget(value, 2);
            row->addWidget(up, 2);
            v->addLayout(row, 1);
            return std::array<QPushButton*, 2>{down, up};
        };
        _driveSteps = stepper("Drive", _driveLabel, [this](int way) { _mainWindow->TouchSetTxPowerPercent(_mainWindow->TouchTxNow().drivePercent + way * 5); });
        stepper("Mic", _micLabel, [this](int way) { _mainWindow->TouchSetMicGainDb(_mainWindow->TouchTxNow().micGainDb + way); });

        _keyerContainer = new QWidget(body);
        new QGridLayout(_keyerContainer);
        _keyerContainer->layout()->setContentsMargins(0, 0, 0, 0);
        v->addWidget(_keyerContainer, 2);
    }

    // Spectrum: a copy of RX1's, tapped to tune.
    _spectrumPanel = MakePanel("Spectrum", central, &body);
    {
        auto* v = new QVBoxLayout(body);
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(2);
        _spectrum = new SpectrumWidget(body);
        _waterfall = new WaterfallWidget(body);
        _spectrum->setMinimumHeight(60);
        _waterfall->setMinimumHeight(40);
        _spectrum->setToolTip("RX1's spectrum. Tap a signal to tune to it.");
        _waterfall->setToolTip("RX1's waterfall. Turn the mouse wheel to tune.");
        connect(_spectrum, &SpectrumWidget::TuneRequested, this, [this](double x) { _mainWindow->TouchTuneSpectrumFraction(x); });
        connect(_spectrum, &SpectrumWidget::FrequencyStepRequested, this, [this](int steps, double) { _mainWindow->TouchStepFrequency(steps); });
        connect(_waterfall, &WaterfallWidget::FrequencyStepRequested, this, [this](int steps, double) { _mainWindow->TouchStepFrequency(steps); });
        v->addWidget(_spectrum, 2);
        v->addWidget(_waterfall, 3);
    }
}

void TouchConsoleWindow::FeedSpectrum(const std::vector<float>& pixels, float minDb, float maxDb, const WaterfallWidget* rx1) {
    if (_freqScope && _freqScope->isVisible()) {
        if (_freqScope->MinDb() != minDb || _freqScope->MaxDb() != maxDb) _freqScope->SetDbRange(minDb, maxDb);
        _freqScope->SetPixels(pixels);
    }
    if (!_spectrum || !_spectrum->isVisible()) return;
    // The same colours as RX1's waterfall.
    if (rx1) {
        if (_waterfall->AutoLevelEnabled() != rx1->AutoLevelEnabled()) _waterfall->SetAutoLevelEnabled(rx1->AutoLevelEnabled(), 0.0f);
        if (!rx1->AutoLevelEnabled() && (_waterfall->LowDb() != rx1->LowDb() || _waterfall->HighDb() != rx1->HighDb()))
            _waterfall->SetColorLevels(rx1->LowDb(), rx1->HighDb());
    }
    if (_spectrum->MinDb() != minDb || _spectrum->MaxDb() != maxDb) _spectrum->SetDbRange(minDb, maxDb);
    _spectrum->SetPixels(pixels);
    _waterfall->PushRow(pixels);
}

void TouchConsoleWindow::FeedSpectrumRange(double minHz, double maxHz, double tunedHz) {
    if (_spectrum && _spectrum->isVisible()) _spectrum->SetFrequencyRange(minHz, maxHz, tunedHz);
}

void TouchConsoleWindow::RebuildKeyerTiles(int clips) {
    _keyerBuilt = clips;
    for (auto* tile : _keyerTiles) {
        tile->hide();
        tile->deleteLater();
    }
    _keyerTiles.clear();
    auto* grid = static_cast<QGridLayout*>(_keyerContainer->layout());
    QList<QWidget*> tiles;
    for (int i = 1; i <= std::min(clips, kKeyerTiles); ++i) {
        auto* tile = MakeTile(QString("Voice %1").arg(i), _keyerContainer, true);
        tile->setObjectName("tcLow");
        tile->setToolTip(QString("Sends voice keyer clip %1 on the air; press again to stop it.").arg(i));
        connect(tile, &QPushButton::clicked, this, [this, i] {
            const bool wasBusy = _mainWindow->TouchTxNow().keyerBusy;
            _mainWindow->TouchConsoleVoiceClip(i);
            // Ours only when this press started it: a clip already running from the main window stays the main window's.
            const bool busy = _mainWindow->TouchTxNow().keyerBusy;
            _weRanKeyer = busy && (!wasBusy || _weRanKeyer);
        });
        tile->show();
        _keyerTiles.push_back(tile);
        tiles << tile;
    }
    Fill(grid, tiles, 3);
}

void TouchConsoleWindow::UpdateExtraPanels() {
    if (_rx2Panel->isVisible() && DialAloneHost().state) {
        const DialRadioState state = DialAloneHost().state();
        const bool on = state.rx2On;
        const long long hz = state.frequencyHz[1];
        _rx2Frequency->setText(on ? QString("%1.%2.%3").arg(hz / 1'000'000).arg((hz / 1000) % 1000, 3, 10, QChar('0')).arg(hz % 1000, 3, 10, QChar('0'))
                                  : QString("-.---.---"));
        _rx2Status->setText(on ? DialSignalText(state.signalDbm[1]) : QString("RX2 is off - turn it on in the main window"));
        for (int i = 0; i < static_cast<int>(kRx2ModeList.size()); ++i) {
            _rx2Modes[i]->setEnabled(on);
            _rx2Modes[i]->setChecked(on && state.mode[1] == QString::fromStdString(hl2::tci::ToTciString(kRx2ModeList[i].second).value_or(std::string())));
        }
        for (QWidget* w : {static_cast<QWidget*>(_rx2Frequency), static_cast<QWidget*>(_rx2Steps[0]), static_cast<QWidget*>(_rx2Steps[1]),
                           static_cast<QWidget*>(_rx2Volume)})
            w->setEnabled(on);
        if (!_rx2Volume->isSliderDown()) {
            const QSignalBlocker quiet(_rx2Volume);
            _rx2Volume->setValue(state.volumePercent[1]);
        }
    }

    const auto tx = _mainWindow->TouchTxNow();
    // Something else stopped what this window started: it is no longer ours to stop.
    if (_weTuned && !tx.tuning) {
        _weTuned = false;
        _tuneLimitTimer->stop();
    }
    if (_weRanKeyer && !tx.keyerBusy) _weRanKeyer = false;
    if (!_txPanel->isVisible()) {
        EndConsoleTransmitExtras();   // the panel was taken off the screen: nothing started from it stays on the air
        return;
    }
    _tuneTxButton->setChecked(tx.tuning);
    _tuneTxButton->setEnabled(tx.tuneAvailable || tx.tuning);
    _driveLabel->setText(QString("%1%").arg(tx.drivePercent));
    for (QPushButton* step : _driveSteps) step->setEnabled(tx.driveAvailable);
    _micLabel->setText(QString("%1 dB").arg(tx.micGainDb, 0, 'f', 0));
    if (std::min(tx.clips, kKeyerTiles) != _keyerBuilt) RebuildKeyerTiles(std::min(tx.clips, kKeyerTiles));
    for (int i = 0; i < static_cast<int>(_keyerTiles.size()); ++i) _keyerTiles[i]->setChecked(tx.playingClip == i + 1);
}

void TouchConsoleWindow::EndConsoleTransmitExtras() {
    if (_tuneLimitTimer) _tuneLimitTimer->stop();
    if (_weTuned) {
        _weTuned = false;
        _mainWindow->TouchSetTuneEnabled(false);
    }
    if (_weRanKeyer) {
        _weRanKeyer = false;
        _mainWindow->TouchConsoleStopVoice();
    }
}

void TouchConsoleWindow::ApplyButtonChoice() {
    const QStringList hidden = Hidden();
    auto choose = [&hidden](QPushButton* tile, const QString& key, QList<QWidget*>& shown) {
        const bool on = !hidden.contains(key);
        tile->setVisible(on);
        if (on) shown << tile;
    };

    QList<QWidget*> modes;
    const char* const modeNames[] = {"USB", "LSB", "AM", "FM", "CW", "DIG", "CWL", "DIGL", "SAM", "DSB"};
    for (size_t i = 0; i < _modeButtons.size(); ++i) choose(_modeButtons[i], QString("mode:") + modeNames[i], modes);
    Fill(_modeGrid, modes, modes.size() > 6 ? 4 : 3);

    QList<QWidget*> toggles;
    const std::array<QPushButton*, 5> receiver = {_nrButton, _nbButton, _notchButton, _agcButton, _squelchButton};
    for (size_t i = 0; i < receiver.size(); ++i) choose(receiver[i], QString("rx:") + kReceiverButtons[i], toggles);
    Fill(_togglesGrid, toggles, _modern ? 2 : 5);

    for (auto* tile : _bandButtons) tile->setVisible(!hidden.contains("band:" + tile->text()));
    _bandColumns = 0;
    ReflowBandTiles();
}

void TouchConsoleWindow::ChooseButtons() {
    ReleaseTransmitIfHeld();   // the dialog covers the buttons that stop a transmission
    EndConsoleTransmitExtras();
    QDialog dialog(this);
    dialog.setWindowTitle("Choose buttons");
    const QStringList hidden = Hidden();
    auto* layout = new QVBoxLayout(&dialog);
    std::vector<std::pair<QString, QCheckBox*>> boxes;
    auto group = [&](const QString& title, const QString& prefix, const QStringList& names) {
        layout->addWidget(new QLabel(title, &dialog));
        auto* grid = new QGridLayout();
        for (int i = 0; i < names.size(); ++i) {
            auto* box = new QCheckBox(names[i], &dialog);
            box->setChecked(!hidden.contains(prefix + names[i]));
            box->setMinimumHeight(40);
            box->setToolTip("Ticked buttons appear on the console.");
            grid->addWidget(box, i / 5, i % 5);
            boxes.push_back({prefix + names[i], box});
        }
        layout->addLayout(grid);
    };
    QStringList bands;
    for (auto* tile : _bandButtons) bands << tile->text();
    group("Bands", "band:", bands);
    group("Modes", "mode:", {"USB", "LSB", "AM", "FM", "CW", "DIG", "CWL", "DIGL", "SAM", "DSB"});
    group("Receiver", "rx:", {"NR", "NB", "Notch", "AGC", "Squelch"});
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted) return;
    QStringList off;
    for (const auto& [key, box] : boxes)
        if (!box->isChecked()) off << key;
    QSettings().setValue("touchConsole/hiddenButtons", off);
    ApplyButtonChoice();
}

void TouchConsoleWindow::UseLayout(const TcCells& cells, unsigned hidden) {
    _currentLayout = cells;
    _hiddenPanels = hidden & ~TcBit(TcPanel::Signal);   // Signal holds the Console menu
    SaveCustomLayout();
    ApplyLayoutFromCells();
    SyncEditOverlay();
}

void TouchConsoleWindow::AddLayoutMenu(QMenu& menu) {
    QMenu* layouts = menu.addMenu("Layouts");
    for (int i = 0; i < static_cast<int>(TcPreset::Count); ++i) {
        const auto preset = static_cast<TcPreset>(i);
        layouts->addAction(TcPresetName(preset), this, [this, preset] {
            unsigned hidden = 0;
            const TcCells cells = TcPresetCells(preset, _portrait, hidden);
            UseLayout(cells, hidden);
        });
    }
    // Your own: stored as the hidden panels followed by a cell for each panel.
    QSettings settings;
    settings.beginGroup(SavedGroup(_portrait));
    const QStringList names = settings.childKeys();
    settings.endGroup();
    if (!names.isEmpty()) layouts->addSeparator();
    for (const QString& name : names) {
        layouts->addAction(name, this, [this, name] {
            const QStringList parts = QSettings().value(SavedGroup(_portrait) + "/" + name).toString().split(';');
            if (parts.size() != kTcPanelCount + 1) return;
            TcCells cells{};
            for (int i = 0; i < kTcPanelCount; ++i) {
                const QStringList n = parts[i + 1].split(',');
                if (n.size() != 4) return;
                cells[i] = {n[0].toInt(), n[1].toInt(), n[2].toInt(), n[3].toInt()};
            }
            if (!TcFits(cells, parts[0].toUInt() & ~TcBit(TcPanel::Signal), GridRows())) return;   // damaged: keep the layout on screen
            UseLayout(cells, parts[0].toUInt());
        });
    }
    layouts->addSeparator();
    layouts->addAction("Save this layout...", this, [this] {
        ReleaseTransmitIfHeld();
        EndConsoleTransmitExtras();
        bool ok = false;
        QString name = QInputDialog::getText(this, "Save layout", "Name for this layout:", QLineEdit::Normal, "My layout", &ok).trimmed();
        name.replace('/', '-').replace('\\', '-');
        if (!ok || name.isEmpty()) return;
        QStringList parts{QString::number(_hiddenPanels)};
        for (const auto& cell : _currentLayout) parts << QString("%1,%2,%3,%4").arg(cell.col).arg(cell.row).arg(cell.colSpan).arg(cell.rowSpan);
        QSettings().setValue(SavedGroup(_portrait) + "/" + name, parts.join(';'));
    });
    if (!names.isEmpty()) {
        QMenu* remove = layouts->addMenu("Delete a saved layout");
        for (const QString& name : names) remove->addAction(name, this, [this, name] { QSettings().remove(SavedGroup(_portrait) + "/" + name); });
    }
}

} // namespace hl2::gui
