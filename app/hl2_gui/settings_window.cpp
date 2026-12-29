#include "window_options_menu.hpp"
#include "param_row.hpp"
#include "button_icons.hpp"
#include "settings_window.hpp"
#include "ps_window.hpp"
#include "ps_graphs.hpp"
#include "look_presets.hpp"
#include "heard_window.hpp"
#include "rotator_dial_widget.hpp"
#include <tuple>
#include <QScreen>
#include <QApplication>
#include <QSignalBlocker>
#include <QStandardItemModel>
#include "radio_link.hpp"
#include <QMenu>
#include <QAction>
#include "video_background.hpp"
#include "settings_persist.hpp"
#include "mirror_check.hpp"
#include "hl2/midi/midi_engine.hpp"
#include "hl2/wdsp/puresignal_control.hpp"
#include "profile_store.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <set>
#include <vector>

#include <QButtonGroup>
#include <QCheckBox>
#include "spectrum_widget.hpp"
#include "waterfall_widget.hpp"
#include "waterfall_3d_widget.hpp"
#include "opengl_spectrum_renderer.hpp"
// QRhi rewrite Phase 5 (2026-09-03) - main_window.hpp only forward-declares
// these two (incomplete type), which isn't enough for
// MainWindow::SelectGpuStackPage's implicit QRhiSpectrumRenderer*/
// QRhiWaterfall3DWidget* -> QWidget* upcast below; need the full class
// definitions here.
#include "qrhi_spectrum_renderer.hpp"
#include "qrhi_waterfall_3d_widget.hpp"
#include "custom_gradient.hpp"
#include "gradient_box_widget.hpp"
#include <QCloseEvent>
#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QDesktopServices>
#include <QImage>
#include <QPixmap>
#include <QUrl>
#include <memory>
#include "hl2/textmodes/sstv_modulator.hpp"
#include "hl2/textmodes/text_modulators.hpp"
#include <QStandardPaths>
#include <QDateTime>
#include <QTime>
#include <QFontDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QHostAddress>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QClipboard>
#include <QGuiApplication>
#include <QNetworkInterface>
#include <QPushButton>
#include <QRadioButton>
#include <QPlainTextEdit>
#include <QScrollArea>
#include "whole_text.hpp"
#include <QTimer>
#include "gpu_detection.hpp"
#include "render_benchmark.hpp"
#include "hl2/audio/asio_device.hpp"
#include "midi_setup_window.hpp"
#include "hl2/tci/tci_access_policy.hpp"
#include <QSerialPortInfo>
#include <QWheelEvent>
#include <QSettings>
#include <QSlider>
#include <QStackedWidget>
#include <QSpinBox>
#include <QStatusBar>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTabBar>
#include <QTabWidget>
#include <QMouseEvent>
#include <QPointer>
#include <QEvent>
#include <QVBoxLayout>
#include <QWidget>

#include "amplifier_window.hpp"
#include "audio_file_decoder.hpp"
#include "hl2/audio/wav_mono16.hpp"
#include "hl2/protocol/metis_discovery.hpp"
#include <QDir>
#include <QRegularExpression>
#include "rotator_pointing.hpp"
#include "rotator_window.hpp"
#include "antenna_switch_window.hpp"
#include "atr1000_window.hpp"
#include "cfc_config_window.hpp"
#include "eq_band_meter.hpp"
#include "ntp_clock_check.hpp"
#include "optional_hardware.hpp"
#include "eq_curve_widget.hpp"
#include "eq_style_widget.hpp"
#include "hud_suspend.hpp"
#include "main_window.hpp"
#include "custom_meters_window.hpp"
#include "window_placement.hpp"
#include "free_eq_curve.hpp"
#include "meter_widget.hpp"
#include "oc_led_strip_widget.hpp"
#include "radio_constants.hpp"
#include "settings_persist.hpp"
#include "theme.hpp"

using namespace hl2::wdsp;

namespace hl2::gui {

// Turning a GPU spectrum / 3D option on (2026-10-13): refuse, untick the box and say why when this PC cannot do it (no real graphics driver,
// no OpenGL 3.3 / Direct3D 11, a remote session or virtual machine), instead of leaving a blank spectrum. Returns true when it is fine to go ahead.
// The box is changed with its signals blocked, so nothing is saved and no other handler runs.
static bool GpuOptionAllowed(QWidget* parent, QCheckBox* box, bool checked) {
    if (!checked) return true;
    std::string reason;
    if (hl2::gui::GpuRenderingUsable(QSettings().value("gui/rendererBackend", 0).toInt(), &reason)) return true;
    {
        QSignalBlocker blocker(box);
        box->setChecked(false);
    }
    QMessageBox::information(parent, "GPU acceleration not available",
        QString("This computer cannot use GPU acceleration: %1.\n\nThe spectrum and waterfall keep using the normal (CPU) drawing, which works on every PC. "
                "Installing the latest graphics driver from your computer or graphics card maker may fix this.").arg(QString::fromStdString(reason)));
    return false;
}

// A drop-down the mouse wheel cannot change. For the TX Profile list, where choosing applies the profile: scrolling the page over it
// must not.
class ChosenOnlyComboBox : public QComboBox {
public:
    using QComboBox::QComboBox;

protected:
    void wheelEvent(QWheelEvent* event) override { event->ignore(); }
};

// Settings tabs are narrower and left-aligned (user, 2026-09-21: "reduce the width" of the Audio / External Devices /
// TCI / and the remaining tabs, same as the GUI tab). Wraps a non-scrolling tab page in a host that keeps it at most
// `maxWidth` wide, pinned top-left.
static QWidget* NarrowLeftAlignedPage(QWidget* page, int maxWidth, QWidget* parent) {
    page->setMaximumWidth(maxWidth);
    auto* host = new QWidget(parent);
    auto* hostLayout = new QHBoxLayout(host);
    hostLayout->setContentsMargins(0, 0, 0, 0);
    hostLayout->addWidget(page, 0, Qt::AlignLeft | Qt::AlignTop);
    hostLayout->addStretch();
    return host;
}

// The bandpass filter window is a number 0-4 in the WDSP engine; only two shapes exist (fir_bandpass in WDSP's fir.c): 0 = Blackman-Harris 4-term,
// anything else = Blackman-Harris 7-term. A spin box with the shape's name beside it (user, 2026-10-11: "add which version of the blackman harris it is using").
static QString BandpassWindowName(int value) {
    if (value == 0) return QStringLiteral("Blackman-Harris 4-term");
    if (value == 1) return QStringLiteral("Blackman-Harris 7-term");
    return QStringLiteral("Blackman-Harris 7-term (same as 1)");
}
static QWidget* BandpassWindowRow(QSpinBox* spin, QWidget* parent) {
    auto* row = new QWidget(parent);
    auto* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* name = new QLabel(BandpassWindowName(spin->value()), row);
    name->setObjectName("captionLabel");
    QObject::connect(spin, &QSpinBox::valueChanged, name, [name](int v) { name->setText(BandpassWindowName(v)); });
    layout->addWidget(spin);
    layout->addWidget(name);
    layout->addStretch();
    return row;
}

// The CW peak filter's Type box (2026-11-29). Matched comes first: it was the only type before, so it stays the default.
static QComboBox* MakeCwPeakTypeCombo(QWidget* parent) {
    using hl2::wdsp::CwPeakFilterType;
    auto* combo = new QComboBox(parent);
    combo->addItem("Matched", static_cast<int>(CwPeakFilterType::Matched));
    combo->addItem("Double-pole", static_cast<int>(CwPeakFilterType::DoublePole));
    combo->addItem("Gaussian", static_cast<int>(CwPeakFilterType::Gaussian));
    combo->addItem("Bi-quad", static_cast<int>(CwPeakFilterType::BiQuad));
    combo->setEnabled(false);
    combo->setToolTip("<qt>The shape of the Morse filter.<br><b>Matched</b>: can pull the most out of weak signals, but the signal must be tuned "
                      "right onto the centre pitch.<br><b>Double-pole</b>: a sharp peak.<br><b>Gaussian</b>: designed not to ring.<br>"
                      "<b>Bi-quad</b>: the least delay.</qt>");
    return combo;
}

// ---- Settings tidy-up helpers (2026-10-05) ----------------------------------------------------------------------------
// Removes `w` from whichever layout (or nested layout) currently holds it, so it can be placed in a new one without Qt's
// "already in a layout; moved to new layout" warning.
static bool RemoveWidgetFromLayoutTree(QLayout* layout, QWidget* w) {
    if (!layout) return false;
    for (int i = 0; i < layout->count(); ++i) {
        QLayoutItem* item = layout->itemAt(i);
        if (item->widget() == w) {
            layout->removeItem(item);
            delete item;
            return true;
        }
        if (QLayout* child = item->layout(); child && RemoveWidgetFromLayoutTree(child, w)) return true;
    }
    return false;
}

static void DetachFromLayout(QWidget* w) {
    if (w && w->parentWidget()) RemoveWidgetFromLayoutTree(w->parentWidget()->layout(), w);
}

namespace {
// A group box whose title can be clicked to fold it down to just the title (and unfold it again). Folding hides the box's
// direct child widgets (remembering which were showing), so it works for any group no matter how its layout was built, and
// the folded/unfolded state is remembered between runs. The title shows a small arrow.
class CollapseController : public QObject {
public:
    CollapseController(QGroupBox* group, const QString& key, bool expandedByDefault)
        : QObject(group), _group(group), _key(key), _baseTitle(group->title()) {
        group->installEventFilter(this);
        group->setProperty("hl2Collapse", QVariant::fromValue<QObject*>(this));
        SetExpanded(QSettings().value("settingsWindow/expanded/" + key, expandedByDefault).toBool(), false);
    }

    [[nodiscard]] bool Expanded() const { return _expanded; }

    void SetExpanded(bool expanded, bool persist = true) {
        if (expanded == _expanded && _initialised) return;
        _initialised = true;
        _expanded = expanded;
        _group->setProperty("hl2Collapsed", !expanded);
        _group->setTitle(QString(QChar(expanded ? 0x25BE : 0x25B8)) + " " + _baseTitle);
        if (!expanded) {
            _hidden.clear();
            for (QObject* child : _group->children()) {
                auto* w = qobject_cast<QWidget*>(child);
                if (w && !w->isHidden()) {
                    _hidden.push_back(w);
                    w->hide();
                }
            }
        } else {
            for (const auto& w : _hidden) {
                if (w) w->show();
            }
            _hidden.clear();
        }
        // Folded: shrink the frame to just the title row; unfolded: no limit.
        _group->setMaximumHeight(expanded ? QWIDGETSIZE_MAX : _group->fontMetrics().height() + 10);
        // Unfolded: only as tall as the content needs. Without this, a page taller than its content hands the spare room to the open sections,
        // which then show blank space inside their frames (and the amount changes as other sections are folded or unfolded).
        QSizePolicy policy = _group->sizePolicy();
        policy.setVerticalPolicy(QSizePolicy::Maximum);
        _group->setSizePolicy(policy);
        _group->updateGeometry();
        if (persist) QSettings().setValue("settingsWindow/expanded/" + _key, expanded);
    }

    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched == _group && event->type() == QEvent::MouseButtonPress) {
            const auto* mouse = static_cast<QMouseEvent*>(event);
            if (mouse->position().y() < _group->fontMetrics().height() + 12) {
                SetExpanded(!_expanded);
                return true;
            }
        }
        return QObject::eventFilter(watched, event);
    }

private:
    QGroupBox* _group;
    QString _key;
    QString _baseTitle;
    bool _expanded = true;
    bool _initialised = false;
    std::vector<QPointer<QWidget>> _hidden;
};

void MakeCollapsible(QGroupBox* group, const QString& key, bool expandedByDefault) {
    if (group) new CollapseController(group, key, expandedByDefault);
}

// Unfolds `group` if it was made collapsible (used by the settings search so a match is never hidden in a folded box).
void ExpandCollapsible(QGroupBox* group) {
    if (!group) return;
    if (auto* controller = static_cast<CollapseController*>(group->property("hl2Collapse").value<QObject*>())) {
        controller->SetExpanded(true);
    }
}

// Adds a "Float" toggle to a group box that lives in `hostLayout`: ticking it moves the group into its own
// top-level window (a note takes its place in the page); unticking or closing that window puts it back.
class FloatCloseFilter : public QObject {
public:
    FloatCloseFilter(QObject* parent, std::function<void()> onClose) : QObject(parent), _onClose(std::move(onClose)) {}
    bool eventFilter(QObject*, QEvent* event) override {
        if (event->type() == QEvent::Close) _onClose();
        return false;
    }
private:
    std::function<void()> _onClose;
};

// The thin border used on the equaliser and Voice Keyer boxes (no heading gap, little padding).
constexpr const char* kThinGroupBoxStyle = "QGroupBox { margin-top: 0px; padding: 3px; }";

// A COM port box lists what is plugged in now, not only what was there when the program started. What the box holds is kept.
class PortListRefresher : public QObject {
public:
    explicit PortListRefresher(QComboBox* combo) : QObject(combo), _combo(combo) {}
    bool eventFilter(QObject*, QEvent* event) override {
        if (event->type() != QEvent::MouseButtonPress) return false;
        const QString kept = _combo->currentText();
        const QSignalBlocker quiet(_combo);
        _combo->clear();
        for (const auto& info : QSerialPortInfo::availablePorts()) _combo->addItem(info.portName());
        _combo->setCurrentText(kept);
        return false;
    }
private:
    QComboBox* _combo;
};

// A rotator dial or Where I'm Heard map already on screen moves to the new home location.
void ShowNewHome() {
    for (QWidget* widget : QApplication::allWidgets()) {
        if (auto* dial = dynamic_cast<RotatorDialWidget*>(widget)) dial->ReloadHome();
        else if (auto* heard = dynamic_cast<HeardWindow*>(widget)) heard->ReloadHome();
    }
}

// Remembers where a floating window was: saved when it is closed or hidden (also what happens to it when the program quits),
// restored when it is built, so a window opened from Windows and Startup comes back where the user left it.
class FloatGeometryFilter : public QObject {
public:
    FloatGeometryFilter(QWidget* window, QString key) : QObject(window), _window(window), _key(std::move(key)) {
        const QByteArray saved = QSettings().value(_key).toByteArray();
        if (!saved.isEmpty()) _window->restoreGeometry(saved);
        KeepOnAScreen(_window);
        window->installEventFilter(this);
    }
    bool eventFilter(QObject*, QEvent* event) override {
        if (event->type() == QEvent::Show) _shown = true;
        else if (_shown && (event->type() == QEvent::Close || event->type() == QEvent::Hide)) {
            QSettings().setValue(_key, _window->saveGeometry());
            _shown = false;   // (closing hides too: one save per time shown)
        }
        return false;
    }
private:
    bool _shown = false;
    QWidget* _window;
    QString _key;
};

// Calls `run` each time the operator brings `page` into view: its tab chosen, or Settings opened on it. Restoring a minimised window
// does not count. Run after the event, so a window it opens ends up in front of Settings.
class RunWhenPageShown : public QObject {
public:
    RunWhenPageShown(QWidget* page, std::function<void()> run) : QObject(page), _run(std::move(run)) { page->installEventFilter(this); }
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::Show && !event->spontaneous()) QTimer::singleShot(0, this, _run);
        return QObject::eventFilter(watched, event);
    }

private:
    std::function<void()> _run;
};

QPushButton* AddFloatToggle(QWidget* owner, QGroupBox* group, QBoxLayout* hostLayout, int stretch, const QString& geometryKey, int windowMargin = 2, int dockedMaxHeight = 0) { // 2 px: the same thin border as every other floating panel
    auto* groupLayout = qobject_cast<QBoxLayout*>(group->layout());
    if (!groupLayout) return nullptr;
    QWidget* hostParent = group->parentWidget();
    // dockedMaxHeight: while the panel sits in the page it stops growing at this height (the spare room goes below it); floating, it is free to resize.
    if (dockedMaxHeight > 0) group->setMaximumHeight(dockedMaxHeight);
    auto* button = new QPushButton("Float", group);
    button->setCheckable(true);
    auto* row = new QHBoxLayout();
    row->addStretch();
    row->addWidget(button);
    groupLayout->insertLayout(0, row);

    auto* note = new QLabel("Shown in its own window. Close that window to bring it back here.", hostParent);
    note->setWordWrap(true);
    note->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);   // only as tall as its text: the spare room must not go into the note
    note->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    note->hide();
    auto* window = new QWidget(owner, Qt::Window);
    window->setWindowTitle(group->title());
    window->setProperty("MainGradient", true);   // takes the Settings window's optional gradient background and accent
    auto* windowLayout = new QVBoxLayout(window);
    windowLayout->setContentsMargins(windowMargin, windowMargin, windowMargin, windowMargin);
    window->resize(1000, 460);
    new FloatGeometryFilter(window, geometryKey);
    window->installEventFilter(new FloatCloseFilter(window, [button] { button->setChecked(false); }));

    button->setProperty("floatWindow", QVariant::fromValue<QObject*>(window));
    auto savedIndex = std::make_shared<int>(-1);
    QObject::connect(button, &QPushButton::toggled, group, [=](bool on) {
        if (on) {
            *savedIndex = hostLayout->indexOf(group);
            if (dockedMaxHeight > 0) group->setMaximumHeight(QWIDGETSIZE_MAX);
            hostLayout->removeWidget(group);
            group->setParent(window);
            windowLayout->addWidget(group);
            group->show();
            hostLayout->insertWidget(*savedIndex, note);
            note->show();
            button->hide();
            window->show();
            window->raise();
        } else {
            windowLayout->removeWidget(group);
            hostLayout->removeWidget(note);
            note->hide();
            group->setParent(hostParent);
            if (dockedMaxHeight > 0) group->setMaximumHeight(dockedMaxHeight);
            hostLayout->insertWidget(*savedIndex, group, stretch);
            group->show();
            window->hide();
            button->show();
        }
    });
    return button;
}
} // namespace

SettingsWindow::SettingsWindow(MainWindow* mainWindow, QWidget* parent)
    : QDialog(parent), _mainWindow(mainWindow) {
    BuildUi();
    // Floating the TX equaliser (Float button) re-applies "Floating TX equaliser: Show only on TX" - both widgets exist by now.
    if (_txEqFloatButton) connect(_txEqFloatButton, &QPushButton::toggled, this, [this] { UpdateTxEqFloatVisibility(); });
    if (_rxEqFloatButton) connect(_rxEqFloatButton, &QPushButton::toggled, this, [this] { UpdateRxEqFloatVisibility(); });
    QTimer::singleShot(0, this, [this] { UpdateAmpFloatVisibility(); });   // apply 'Amplifier panel: Show only on TX' to the panel reopened at launch

    QSettings settings;
    if (settings.contains("settingsWindow/geometry")) restoreGeometry(settings.value("settingsWindow/geometry").toByteArray());
    if (height() > 840) resize(width(), 840);   // 2026-10-22: a shorter window; the pages scroll (drag the edge to make it taller again, it is remembered)
    hl2::gui::KeepOnAScreen(this); // 2026-11-22: stays on the screen it was on, see window_placement.hpp
}

void SettingsWindow::closeEvent(QCloseEvent* event) {
    QSettings settings;
    settings.setValue("settingsWindow/geometry", saveGeometry());
    // "shown" persisted in MainWindow's own destructor, not here - see its
    // own remarks (this closeEvent also fires on whole-app quit, not just
    // a user closing this one window).
    // Hidden, not destroyed - matches every other new window this port
    // added, same "eagerly constructed" reasoning as this class's own
    // header remarks - its widgets must keep existing for
    // MainWindow::ConnectWorker/every OnXSettingsChanged slot either way,
    // so there is no benefit to actually destroying it on close.
    event->ignore();
    hide();
}

// The rest of the Settings pages as dial rows (2026-12-11, user: "do the remaining settings"). Rows with several boxes are named here; a box
// with a row of its own keeps its name. Folded sections are opened while rows move, then folded again. Runs once every page is built.
void SettingsWindow::ShowRemainingControlsAsDials() {
    MainWindow* mw = _mainWindow;
    std::vector<CollapseController*> folded;
    for (QGroupBox* group : findChildren<QGroupBox*>()) {
        auto* controller = static_cast<CollapseController*>(group->property("hl2Collapse").value<QObject*>());
        if (controller && !controller->Expanded()) {
            controller->SetExpanded(true, false);
            folded.push_back(controller);
        }
    }
    using K = ParamKind;
    // Transmit
    ShowAsParamRows({{mw->_voxThresholdSpin, "VOX threshold", "", K::Threshold}, {mw->_voxHangMsSpin, "VOX hang", " ms", K::Time},
        {mw->_antiVoxSpin, "Anti-VOX level", "", K::Strength}});
    ShowAsParamRows({{mw->_tuneFixedDriveSpin, "TUNE fixed drive", " %", K::Gain}});
    ShowAsParamRows({{mw->_micGainSpin, "Mic gain", " dB", K::Gain}});
    ShowAsParamRows({{mw->_txMonitorLevelSpin, "TX monitor level", " %", K::Gain}});
    ShowAsParamRows({{mw->_levelerDecaySpin, "Leveler decay", " ms", K::Time}, {mw->_levelerTopSpin, "Leveler top", " dB", K::Gain}});
    ShowAsParamRows({{mw->_levelerAttackSpin, "Leveler attack", " ms", K::Time}, {mw->_levelerHangSpin, "Leveler hang", " ms", K::Time}});
    ShowAsParamRows({{mw->_alcDecaySpin, "ALC decay", " ms", K::Time}, {mw->_alcMaxGainSpin, "ALC max gain", " dB", K::Gain},
        {mw->_alcAttackSpin, "ALC attack", " ms", K::Time}, {mw->_alcHangSpin, "ALC hang", " ms", K::Time}});
    ShowAsParamRows({{mw->_compressorGainSpin, "Compressor gain", " dB", K::Gain}});
    ShowAsParamRows({{mw->_phaseRotatorCornerSpin, "Phase rotator corner", " Hz", K::Pitch},
        {mw->_phaseRotatorStagesSpin, "Phase rotator stages", "", K::Count}});
    // FM transmit
    ShowAsParamRows({{mw->_ctcssFreqSpin, "CTCSS send tone", " Hz", K::Pitch}});
    ShowAsParamRows({{mw->_fmPreEmphasisLowSpin, "Pre-emphasis low", " Hz", K::Width}, {mw->_fmPreEmphasisHighSpin, "Pre-emphasis high", " Hz", K::Width}});
    ShowAsParamRows({{mw->_fmTxAfLowSpin, "FM send audio low", " Hz", K::Width}, {mw->_fmTxAfHighSpin, "FM send audio high", " Hz", K::Width}});
    // Downward expander
    ShowAsParamRows({{mw->_dexpAttackSpin, "Expander attack", " ms", K::Time}, {mw->_dexpReleaseSpin, "Expander release", " ms", K::Time},
        {mw->_dexpHoldSpin, "Expander hold", " ms", K::Time}, {mw->_dexpTauSpin, "Expander smoothing", " ms", K::Time}});
    ShowAsParamRows({{mw->_dexpFilterLowSpin, "Detector low", " Hz", K::Width}, {mw->_dexpFilterHighSpin, "Detector high", " Hz", K::Width}});
    ShowAsParamRows({{mw->_dexpLookAheadSpin, "Look-ahead time", " ms", K::Time}});
    // Radio options
    ShowAsParamRows({{mw->_hl2TxLatencySpin, "TX latency", " ms", K::Time}, {mw->_hl2PttHangSpin, "PTT hang", " ms", K::Time}});

    ShowFormSpinsAsParamRows(this, mw->_customMetersPanel);
    for (CollapseController* controller : folded) controller->SetExpanded(false, false);
}

void SettingsWindow::BuildUi() {
    setWindowTitle("Transmission One SDR Settings");
    setProperty("MainGradient", true);
    setStyleSheet(MainWindowStyleSheet());
    // NOT modal, 2026-08-28 - real bugs found live: Qt::ApplicationModal
    // (the old setModal(true) here) blocks user input to every OTHER
    // top-level window in the app while this one is open (user report:
    // "when the settings window is open i can not operate the other
    // windows"), and on Windows Qt implements that by disabling those
    // other windows at the Win32 level - including MainWindow itself,
    // which meant MainWindow's own title-bar close button silently did
    // nothing (confirmed via a real simulated mouse click, not just UI
    // Automation) whenever Settings was left open, hanging the whole app
    // indefinitely. This window is eagerly constructed and hidden-not-
    // destroyed on close (see closeEvent's own remarks just above) - same
    // "persistent floating window" shape as every other window in this
    // app (Controls/RX Meters/TX Meters/etc.), none of which are modal,
    // so dropping modality here just brings it in line with the rest.
    // 1150 wide where the screen allows it; at a large Windows scale a screen has fewer units than that (1080p at 200 % has 960),
    // so the minimum follows the screen and the pages scroll sideways (2026-11-28, scaling audit).
    const QScreen* settingsScreen = _mainWindow && _mainWindow->screen() ? _mainWindow->screen() : QGuiApplication::primaryScreen();
    const QSize room = settingsScreen ? settingsScreen->availableGeometry().size() : QSize(1920, 1080);
    setMinimumWidth(std::min(1150, room.width() - 40));
    resize(std::min(1250, room.width() - 40), std::min(800, room.height() - 60));

    auto* root = new QVBoxLayout(this);
    auto* tabs = new QTabWidget(this);
    auto* tabsScroll = new QScrollArea(this);
    tabsScroll->setWidgetResizable(true);
    tabsScroll->setFrameShape(QFrame::NoFrame);
    tabsScroll->setWidget(tabs);
    root->addWidget(tabsScroll);
    // 7 top-level tabs (2026-10-05; was 15 flat ones) - see the grouping remarks below.
    tabs->tabBar()->setStyleSheet("QTabBar::tab { padding: 8px 14px; margin-right: 2px; }");
    _mainWindow->_settingsTabs = tabs; // so ApplyFreeDvTxStageOverrides can grey out the TX/TX Processing pages

    // Tab order, 2026-09-10 (user: "is there any other sections / tabs
    // that should be reordered... to help make everything flow together"
    // - part of this session's ongoing menu/tab tidy-up). Reasoning for
    // this order: TX processing cluster -> RX processing cluster ->
    // GUI/display -> Audio I/O (device selection + virtual cables, more
    // fundamental "get this working" settings than the integration/
    // accessory tabs that used to precede them) -> external accessories
    // -> network/control-surface/digital-mode integrations -> core
    // engine/radio hardware tuning (DSP moved next to HL2 Options - it's
    // engine tuning, not an accessory, and used to be stranded in the
    // middle of the accessory cluster). GUI previously sat BETWEEN the TX
    // and RX clusters, breaking that flow - now follows RX/RX2 instead.
    // PA Settings and OC Control are no longer separate BuildXxxTab calls
    // here, 2026-09-11 - both folded into BuildHl2OptionsTab as titled
    // QGroupBox sections (user: "place the pa settings and oc control
    // tabs in hl2 options tab"), which is why there's no ordering
    // constraint left to document for OC Control - see
    // BuildHl2OptionsTab's own remarks. Virtual Audio Cables similarly
    // folded into BuildAudioTab (user: "move virtual audio cables into
    // the audio tab") - see BuildAudioTab's own remarks.
    // Tidy-up, 2026-10-05 (user: "the Settings tab cleanup"): the old 15 flat tabs are grouped into 7. Receive, Transmit, Display
    // and Devices are pages that hold their own tab bar (the same shape Digital Services already used); Audio, Digital Services and
    // Radio Options stay single pages. The Build*Tab functions are unchanged - each is simply handed the inner tab bar of its
    // group instead of the outer one - and they still run in the original order, because some later tabs depend on widgets
    // an earlier one creates. The tabs are put into their final order afterwards.
    const QString kInnerTabStyle = "QTabBar::tab { padding: 7px 10px; margin-right: 2px; }";
    auto makeCategory = [&](const QString& title) {
        auto* page = new QWidget(tabs);
        auto* pageLayout = new QVBoxLayout(page);
        pageLayout->setContentsMargins(0, 6, 0, 0);
        auto* inner = new QTabWidget(page);
        inner->tabBar()->setStyleSheet(kInnerTabStyle);
        pageLayout->addWidget(inner);
        tabs->addTab(page, title);
        return inner;
    };
    QTabWidget* transmitTabs = makeCategory("Transmit");
    QTabWidget* receiveTabs = makeCategory("Receive");
    QTabWidget* displayTabs = makeCategory("Display");
    QTabWidget* devicesTabs = makeCategory("Connections");
    _mainWindow->_transmitSettingsPage = transmitTabs->parentWidget();

    BuildTxTab(transmitTabs);
    BuildFmTab(transmitTabs);
    BuildTxProcessingTab(transmitTabs);
    BuildPureSignalTab(transmitTabs);
    BuildRxEqPage(receiveTabs);
    BuildRxTab(receiveTabs);
    BuildGuiTab(displayTabs);
    _mainWindow->_customMetersPanel = new CustomMetersPanel(_mainWindow, displayTabs);   // Settings > Display > Custom Meters
    displayTabs->addTab(_mainWindow->_customMetersPanel, "Custom Meters");
    _mainWindow->_customMetersPanel->SetAnchorLookup([mw = _mainWindow](int rx) -> QWidget* { return mw->HudAnchorWidget(rx); });
    _mainWindow->_customMetersPanel->SetTxStateLookup([mw = _mainWindow] { return mw->HudTransmitActive(); });
    _mainWindow->_customMetersPanel->SetChoiceHooks(_mainWindow->MakeHudChoiceHooks());
    _mainWindow->_customMetersPanel->SetEqHooks(_mainWindow->MakeHudEqHooks());
    _mainWindow->_customMetersPanel->SetSpectrumHooks(_mainWindow->MakeHudSpectrumHooks());
    _mainWindow->_customMetersPanel->SetRotatorHooks(_mainWindow->MakeHudRotatorHooks());
    _mainWindow->_customMetersPanel->SetAntennaHooks(_mainWindow->MakeHudAntennaHooks());
    _mainWindow->_customMetersPanel->SetAmplifierHooks(_mainWindow->MakeHudAmplifierHooks());
    _mainWindow->_customMetersPanel->SetMapHooks(_mainWindow->MakeHudMapHooks());
    _mainWindow->_customMetersPanel->SetBeaconHooks(_mainWindow->MakeHudBeaconHooks());
    _mainWindow->_customMetersPanel->SetVoiceKeyerHooks(_mainWindow->MakeHudVoiceKeyerHooks());
    _mainWindow->_customMetersPanel->SetViewHooks(_mainWindow->MakeHudViewHooks());
    _mainWindow->_customMetersPanel->SetListHooks(_mainWindow->MakeHudListHooks());
    BuildAudioTab(tabs);
    BuildExternalDevicesTab(devicesTabs);
    BuildTciTab(devicesTabs);
    BuildDigitalServicesTab(tabs);
    BuildVoiceKeyerTab(transmitTabs);
    BuildDspTab(receiveTabs);
    BuildHl2OptionsTab(tabs);

    // Extras (2026-10-22, user: the Antenna Analyzer and Antenna Designer belong in Settings, not the View menu).
    {
        auto* extrasPage = new QWidget(tabs);
        auto* extrasLayout = new QVBoxLayout(extrasPage);
        auto addExtra = [&](const QString& title, const QString& text, const QString& button, auto open) {
            auto* group = new QGroupBox(title, extrasPage);
            auto* groupLayout = new QVBoxLayout(group);
            auto* label = new QLabel(text, group);
            label->setWordWrap(true);
            auto* openButton = new QPushButton(button, group);
            openButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
            connect(openButton, &QPushButton::clicked, _mainWindow, open);
            groupLayout->addWidget(label);
            groupLayout->addWidget(openButton, 0, Qt::AlignLeft);
            extrasLayout->addWidget(group);
        };
        addExtra("Antenna Analyzer", "Sweeps a range of frequencies and plots the SWR so you can see where an antenna is resonant.", "Open Antenna Analyzer",
                 [mw = _mainWindow] { mw->ShowAntennaAnalyzerWindow(); });
        addExtra("Antenna Designer", "Works out wire lengths and dimensions for common HF antennas, and can use a sweep to suggest trimming.", "Open Antenna Designer",
                 [mw = _mainWindow] { mw->ShowAntennaDesignerWindow(); });
        {   // Window looks (2026-12-09, user: one choice for every window)
            auto* group = new QGroupBox("Window looks", extrasPage);
            auto* groupLayout = new QVBoxLayout(group);
            auto* label = new QLabel("Sets the look of every window that has one. Classic is each window's original drawing; Modern is the recommended alternative for each. "
                                     "A window that is open now shows the new look the next time you open it. You can still change any one window afterwards from its right-click menu (Look).", group);
            label->setWordWrap(true);
            auto* row = new QHBoxLayout();
            auto* status = new QLabel(group);
            status->setWordWrap(true);
            for (const auto& [text, preset, tip] : {std::tuple{"All Classic", LookPreset::Classic, "Every window back to its original drawing."},
                                                    std::tuple{"All Modern", LookPreset::Modern, "Every window set to the recommended alternative look."}}) {
                auto* button = new QPushButton(text, group);
                button->setToolTip(QString("<qt>%1</qt>").arg(tip));
                connect(button, &QPushButton::clicked, this, [status, preset = preset, text = QString(text)] {
                    const std::size_t n = ApplyLookPreset(preset);
                    status->setText(QString("%1 applied to %2 windows. Open windows change when you reopen them.").arg(text).arg(n));
                });
                row->addWidget(button);
            }
            row->addStretch(1);
            groupLayout->addWidget(label);
            groupLayout->addLayout(row);
            groupLayout->addWidget(status);
            extrasLayout->addWidget(group);
        }
        extrasLayout->addStretch(1);
        tabs->addTab(extrasPage, "Extras");
    }

    // Final order. Receive: the two receivers first, then their equalisers, then DSP.
    auto moveTabTo = [](QTabWidget* widget, const QString& title, int index) {
        for (int i = 0; i < widget->count(); ++i) {
            if (widget->tabText(i) == title) {
                widget->tabBar()->moveTab(i, index);
                return;
            }
        }
    };
    {
        int at = 0;
        for (const char* title : {"RX", "RX2", "RX1 / RX2 Graphic EQ", "DSP"}) moveTabTo(receiveTabs, title, at++);
        at = 0;
        for (const char* title : {"Transmit", "Receive", "Display", "Audio", "Connections", "Digital Services", "Radio Options", "Extras"}) {
            moveTabTo(tabs, title, at++);
        }
    }

    // Every page scrolls (2026-10-22, user: the Settings panels are too tall - make them shorter and add scroll bars where needed). Pages that
    // already sit in a scroll area are left alone; a page that only holds another tab bar passes the job to that tab bar's pages; the rest are
    // wrapped in a scroll area, which lets the window be far shorter than the tallest page.
    std::function<void(QTabWidget*)> scrollPages = [&](QTabWidget* widget) {
        for (int i = 0; i < widget->count(); ++i) {
            QWidget* page = widget->widget(i);
            if (!page || qobject_cast<QScrollArea*>(page)) continue;
            QTabWidget* inner = nullptr;
            for (QObject* child : page->children()) {
                if ((inner = qobject_cast<QTabWidget*>(child))) break;
            }
            if (inner) { scrollPages(inner); continue; }
            const QString text = widget->tabText(i);
            const QString tip = widget->tabToolTip(i);
            const bool enabled = widget->isTabEnabled(i);
            widget->removeTab(i);
            auto* scroll = new QScrollArea(widget);
            scroll->setWidgetResizable(true);
            scroll->setWidget(page);
            widget->insertTab(i, scroll, text);
            widget->setTabToolTip(i, tip);
            widget->setTabEnabled(i, enabled);
        }
    };
    scrollPages(tabs);

    ShowRemainingControlsAsDials();
    BuildSearchBar(root, tabs);

    auto* closeButton = new QPushButton("Close", this);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::hide);
    root->addWidget(closeButton);
}

// ---- Settings search (2026-10-05) -------------------------------------------------------------------------------------
// A box above the tabs: type a word and press Enter (or the buttons) to jump to the next setting whose label, section title or
// button text contains it. The matching control is brought into view - the right tabs are selected, a folded section is
// opened, the page is scrolled to it - and briefly highlighted.
void SettingsWindow::BuildSearchBar(QVBoxLayout* root, QTabWidget* tabs) {
    _rootTabs = tabs;
    auto* bar = new QHBoxLayout();
    _searchEdit = new QLineEdit(this);
    _searchEdit->setPlaceholderText("Search settings (type a word, press Enter)...");
    _searchEdit->setClearButtonEnabled(true);
    _searchEdit->setAccessibleName("Search settings");
    auto* previousButton = new QPushButton("Previous", this);
    auto* nextButton = new QPushButton("Next", this);
    _searchStatus = new QLabel(this);
    _searchStatus->setMinimumWidth(180);
    bar->addWidget(_searchEdit, 1);
    bar->addWidget(previousButton);
    bar->addWidget(nextButton);
    bar->addWidget(_searchStatus);
    root->insertLayout(0, bar);

    connect(_searchEdit, &QLineEdit::textChanged, this, [this] {
        _searchIndex = -1;
        if (_searchEdit->text().trimmed().isEmpty()) {
            _searchStatus->clear();
        } else {
            RunSearch(+1);
        }
    });
    connect(_searchEdit, &QLineEdit::returnPressed, this, [this] { RunSearch(+1); });
    connect(nextButton, &QPushButton::clicked, this, [this] { RunSearch(+1); });
    connect(previousButton, &QPushButton::clicked, this, [this] { RunSearch(-1); });
}

namespace {
// True when `w` would be on screen if its tab and (folded) section were opened - i.e. it is not hidden for some other reason.
bool HiddenForRealReasons(QWidget* w, QWidget* stopAt) {
    for (QWidget* p = w; p && p != stopAt; p = p->parentWidget()) {
        if (!p->isHidden()) continue;
        QWidget* parent = p->parentWidget();
        if (qobject_cast<QStackedWidget*>(parent)) continue; // a page of a tab bar that is not the current one
        const bool hiddenByFolding = parent && parent->property("hl2Collapsed").toBool();
        if (!hiddenByFolding) return true;
    }
    return false;
}

QString SearchTextOf(QWidget* w) {
    QString text;
    if (auto* label = qobject_cast<QLabel*>(w)) text = label->text();
    else if (auto* box = qobject_cast<QGroupBox*>(w)) text = box->title();
    else if (auto* abstractButton = qobject_cast<QAbstractButton*>(w)) text = abstractButton->text();
    text.remove('&');
    return text.simplified();
}
} // namespace

namespace {
// A section's title without the small arrow a foldable one carries.
QString SectionTitle(const QGroupBox* box) {
    QString title = box->title();
    if (title.startsWith(QChar(0x25BE)) || title.startsWith(QChar(0x25B8))) title = title.mid(1);
    title.replace(QStringLiteral("&&"), QStringLiteral("\x01")).remove('&').replace(QChar(1), QChar('&'));
    return title.simplified();
}
} // namespace

std::vector<FindEntry> SettingsWindow::FindEntries(const std::function<void(QWidget*)>& show) {
    std::vector<FindEntry> entries;
    if (!_rootTabs) return entries;
    std::set<QString> seen;
    const auto add = [&](const QString& title, const QString& where, FindKind kind, QWidget* target) {
        if (title.isEmpty() || !seen.insert(where + '|' + title).second) return;
        entries.push_back({title, where, kind, [show, guard = QPointer<QWidget>(target)] { if (guard) show(guard); }});
    };

    // The pages, tab bar inside tab bar.
    std::function<void(QTabWidget*, const QString&)> pages = [&](QTabWidget* tabs, const QString& where) {
        for (int i = 0; i < tabs->count(); ++i) {
            const QString name = tabs->tabText(i).remove('&');
            QWidget* page = tabs->widget(i);
            add(name, where, FindKind::SettingsSection, page);
            if (QTabWidget* inner = page->findChild<QTabWidget*>()) pages(inner, where + " > " + name);
        }
    };
    pages(_rootTabs, "Settings");

    // Where a widget is: the tabs that hold it, then the section.
    const auto whereOf = [this](QWidget* widget) {
        QStringList path;
        for (QWidget* p = widget->parentWidget(); p && p != _rootTabs; p = p->parentWidget()) {
            if (auto* group = qobject_cast<QGroupBox*>(p)) path.prepend(SectionTitle(group));
            if (auto* stack = qobject_cast<QStackedWidget*>(p->parentWidget())) {
                if (auto* tabs = qobject_cast<QTabWidget*>(stack->parentWidget())) path.prepend(tabs->tabText(tabs->indexOf(p)).remove('&'));
            }
        }
        path.removeAll(QString());
        return path.isEmpty() ? QStringLiteral("Settings") : "Settings > " + path.join(" > ");
    };

    for (QWidget* w : _rootTabs->findChildren<QWidget*>()) {
        auto* group = qobject_cast<QGroupBox*>(w);
        const QString given = w->property("findName").toString();   // for a control with no caption of its own
        if (given.isEmpty() && !group && !qobject_cast<QLabel*>(w) && !qobject_cast<QCheckBox*>(w) && !qobject_cast<QPushButton*>(w)) continue;
        if (qobject_cast<QTabBar*>(w->parentWidget()) || HiddenForRealReasons(w, _rootTabs)) continue;
        QString title = !given.isEmpty() ? given : group ? SectionTitle(group) : SearchTextOf(w);
        if (title.contains('|')) continue;   // a live reading, not a name
        if (title.endsWith(':')) title.chop(1);
        // Names, not paragraphs of explanation, and not buttons that only say "Browse" or "...".
        if (title.size() < 3 || title.size() > 60 || title.startsWith('<') || title == "Float" || title == "Enable" || title.startsWith("Browse")) continue;
        add(title, whereOf(w), group ? FindKind::SettingsSection : FindKind::Setting, w);
    }
    return entries;
}

void SettingsWindow::RunSearch(int direction) {
    if (!_searchEdit || !_rootTabs) return;
    const QString needle = _searchEdit->text().trimmed();
    if (needle.isEmpty()) return;

    // Every widget whose own text mentions the word, in the order they appear in the window.
    std::vector<QWidget*> matches;
    for (QWidget* w : _rootTabs->findChildren<QWidget*>()) {
        if (!qobject_cast<QLabel*>(w) && !qobject_cast<QGroupBox*>(w) && !qobject_cast<QAbstractButton*>(w)) continue;
        if (qobject_cast<QTabBar*>(w->parentWidget())) continue;
        if (SearchTextOf(w).contains(needle, Qt::CaseInsensitive) && !HiddenForRealReasons(w, _rootTabs)) matches.push_back(w);
    }
    // Short texts (section titles, checkboxes, buttons, labels) before long descriptive paragraphs that merely mention the word.
    std::stable_partition(matches.begin(), matches.end(), [](QWidget* w) { return SearchTextOf(w).size() <= 70; });
    if (matches.empty()) {
        _searchStatus->setText("No match");
        return;
    }
    const int count = static_cast<int>(matches.size());
    _searchIndex = direction >= 0 ? (_searchIndex + 1) % count : (_searchIndex <= 0 ? count - 1 : _searchIndex - 1);
    RevealWidget(matches[static_cast<size_t>(_searchIndex)]);
    _searchStatus->setText(QString("%1 of %2").arg(_searchIndex + 1).arg(count));
}

void SettingsWindow::ShowLink(const SettingsLink& link) {
    QWidget* target = _rootTabs ? SelectSettingsPage(_rootTabs, link) : nullptr;
    if (target && !link.section.isEmpty()) RevealWidget(target);   // scrolls to the section and flashes it
}

void SettingsWindow::RevealWidget(QWidget* target) {
    // Open the tabs and folded sections that contain it, then scroll to it.
    QStringList path;
    for (QWidget* p = target; p && p != this; p = p->parentWidget()) {
        if (auto* group = qobject_cast<QGroupBox*>(p)) ExpandCollapsible(group);
        QWidget* stack = p->parentWidget();
        if (auto* stacked = qobject_cast<QStackedWidget*>(stack)) {
            if (auto* tabWidget = qobject_cast<QTabWidget*>(stacked->parentWidget())) {
                tabWidget->setCurrentWidget(p);
                path.prepend(tabWidget->tabText(tabWidget->indexOf(p)));
            }
        }
    }
    for (QWidget* p = target->parentWidget(); p; p = p->parentWidget()) {
        if (auto* scroll = qobject_cast<QScrollArea*>(p)) {
            QTimer::singleShot(0, scroll, [scroll, target] { scroll->ensureVisible(0, 0); scroll->ensureWidgetVisible(target, 20, 60); });
            break;
        }
    }
    // A short-lived highlight laid over the match (nothing about the control itself is touched).
    QTimer::singleShot(60, this, [this, target] {
        if (!target || !target->isVisible() || !target->parentWidget()) return;
        auto* flash = new QWidget(target->parentWidget());
        flash->setAttribute(Qt::WA_TransparentForMouseEvents);
        flash->setStyleSheet(QString("background: rgba(%1, %2, %3, 90); border-radius: 4px;")
                                 .arg(AccentColor().red()).arg(AccentColor().green()).arg(AccentColor().blue()));
        flash->setGeometry(target->geometry().adjusted(-3, -2, 3, 2));
        flash->show();
        flash->raise();
        QTimer::singleShot(1400, flash, &QObject::deleteLater);
    });
    if (!path.isEmpty()) _searchStatus->setToolTip(path.join(" > "));
}

void SettingsWindow::BuildTxTab(QTabWidget* tabs) {
    auto* txTab = new QWidget(tabs);
    auto* txOuterLayout = new QVBoxLayout(txTab);

    // Five sections below, populated in the same order the controls have
    // always existed in this function (only which container each control's
    // addRow()/parent targets has changed - no wiring touched) - grouped by
    // what an operator is actually looking for, then added to the outer
    // layout in THIS order regardless of where each control is constructed
    // further down.
    auto* generalGroup = new QGroupBox("General", txTab);
    auto* generalForm = new QFormLayout(generalGroup);
    auto* pttVoxGroup = new QGroupBox("PTT && VOX", txTab);
    auto* pttVoxForm = new QFormLayout(pttVoxGroup);
    auto* levelsGroup = new QGroupBox("Levels && Dynamics", txTab);
    auto* levelsForm = new QFormLayout(levelsGroup);
    auto* phaseRotatorGroup = new QGroupBox("Phase Rotator", txTab);
    auto* phaseRotatorForm = new QFormLayout(phaseRotatorGroup);

    // --- General ---
    // (The "TX Mic Wizard..." button that used to be here was removed
    // 2026-09-26 at the operator's request. It has an entry point again
    // as of 2026-09-27 - View menu, not this button - see MainWindow's
    // own View-menu setup remarks.)

    // TX Profile, the first thing in General (2026-11-28, user: Width and Voice style were confusing, so one list of profiles instead, the
    // operator's own and the TX Mic Wizard's). Choosing one applies it; nothing else loads a profile. TX Power is not part of one.
    auto* txProfileRow = new QWidget(generalGroup);
    auto* txProfileLayout = new QHBoxLayout(txProfileRow);
    txProfileLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_txProfileCombo = new ChosenOnlyComboBox(generalGroup);
    _mainWindow->_txProfileCombo->setMinimumWidth(220);
    _mainWindow->_txProfileCombo->setPlaceholderText("Choose a profile...");
    connect(_mainWindow->_txProfileCombo, &QComboBox::activated, _mainWindow, [mw = _mainWindow](int index) {
        if (!mw->ApplyTxProfile(mw->_txProfileCombo->itemData(index).toString())) mw->RefreshTxProfileCombo(); // refused: show the one before
    });
    txProfileLayout->addWidget(_mainWindow->_txProfileCombo, 1);
    _mainWindow->_txProfileSaveButton = new QPushButton("Save As...", generalGroup);
    connect(_mainWindow->_txProfileSaveButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow]() {
        bool ok = false;
        // Offers the chosen profile's name, so saving changes back into it is just OK. The wizard's profiles get a new name.
        const QString chosen = mw->_txProfileCombo->currentData().toString();
        const QString offered = chosen == mw->_txProfileCombo->currentText() ? chosen : QString();
        const QString name = QInputDialog::getText(mw, "Save TX Profile", "Profile name:", QLineEdit::Normal, offered, &ok).trimmed();
        if (!ok || name.isEmpty()) return;
        hl2::gui::SaveTxProfile(name, mw->TxProfileEntries());
        mw->SaveTxEqBandsToProfile(name);
        mw->SaveTxWidthToProfile(name);
        mw->SaveTxCfcToProfile(name);
        QSettings().setValue("tx/lastProfileName", name);
        mw->RefreshTxProfileCombo();
    });
    txProfileLayout->addWidget(_mainWindow->_txProfileSaveButton);
    _mainWindow->_txProfileDeleteButton = new QPushButton("Delete", generalGroup);
    connect(_mainWindow->_txProfileDeleteButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow]() {
        const QString name = mw->_txProfileCombo->currentData().toString();
        if (name.isEmpty()) return;
        if (QMessageBox::question(mw, "Delete TX Profile", "Delete profile \"" + mw->_txProfileCombo->currentText() + "\"?") != QMessageBox::Yes) return;
        hl2::gui::DeleteTxProfile(name);
        mw->RefreshTxProfileCombo();
    });
    txProfileLayout->addWidget(_mainWindow->_txProfileDeleteButton);
    _mainWindow->RefreshTxProfileCombo();
    generalForm->addRow("TX Profile:", txProfileRow);
    // What is in use now, kept up to date while it can be seen.
    auto* txProfileSummary = new QLabel(generalGroup);
    txProfileSummary->setWordWrap(true);
    generalForm->addRow("", txProfileSummary);
    auto* txProfileSummaryTimer = new QTimer(txProfileSummary);
    connect(txProfileSummaryTimer, &QTimer::timeout, _mainWindow, [mw = _mainWindow, txProfileSummary] {
        if (txProfileSummary->isVisible()) txProfileSummary->setText(mw->TxProfileSummaryText());
    });
    txProfileSummaryTimer->start(500);

    // Every TxMode ComputeTxFilterEdges knows how to filter correctly:
    // USB/LSB/AM/FM/CW-L/CW-U/DIGU/DIGL - see radio_constants.hpp's own
    // remarks. CPP23 keeps this as its OWN independent combo (NOT derived
    // from RX mode) -
    // see this session's own plan for why that's a deliberate non-mirror.
    _mainWindow->_txModeCombo = new QComboBox(generalGroup);
    for (auto [name, mode] : {std::pair{"LSB", TxMode::Lsb}, std::pair{"USB", TxMode::Usb},
                              std::pair{"AM", TxMode::Am}, std::pair{"FM", TxMode::Fm},
                              std::pair{"CW-L", TxMode::CwL}, std::pair{"CW-U", TxMode::CwU},
                              std::pair{"DIGU", TxMode::DigU}, std::pair{"DIGL", TxMode::DigL},
                              std::pair{"DSB", TxMode::Dsb}}) {
        _mainWindow->_txModeCombo->addItem(name, static_cast<int>(mode));
    }
    _mainWindow->_txModeCombo->setCurrentIndex(1); // USB
    _mainWindow->_txModeCombo->setEnabled(false);
    connect(_mainWindow->_txModeCombo, &QComboBox::currentIndexChanged, _mainWindow, &MainWindow::OnTxModeChanged);
    PersistComboData(_mainWindow->_txModeCombo, "tx/mode");
    // Not shown (2026-11-28, user: "we do not need mode or width tab now"): the transmit mode follows the receive mode, and the box only
    // holds the value for the rest of the program.
    _mainWindow->_txModeCombo->hide();

    _mainWindow->_txWidthCombo = new QComboBox(generalGroup);
    _mainWindow->_txWidthCombo->addItem("Narrow (1.8 kHz)", kTxSsbWidthNarrowHz);
    // 2026-08-30 (user: wants named TX profiles that also carry
    // their own bandwidth, listing the 4 real widths they actually operate
    // with) - added as named entries on this SAME combo rather than a new
    // free-Hz control, matching this app's own established "named preset
    // combo" convention rather than a raw Low/High
    // spinbox style. Also now part of TxProfileEntries() below, so a saved
    // TX Profile remembers its own width, same as a real reference Transmit
    // Profile does.
    //
    // "Wide (3.98 kHz)" removed 2026-09-27 (user: "remove the wide 3.98
    // kHz and add 2.4kHZ and 2.7 kHz") - 2.4/2.7 kHz are the far more
    // conventional standard SSB voice widths it's replaced with below;
    // kTxSsbWidthWideHz itself is now unused (see radio_constants.hpp's
    // own remarks).
    _mainWindow->_txWidthCombo->addItem("2.4 kHz", 2400.0);
    _mainWindow->_txWidthCombo->addItem("2.7 kHz", 2700.0);
    _mainWindow->_txWidthCombo->addItem("3.0 kHz", 3000.0);
    _mainWindow->_txWidthCombo->addItem("3.5 kHz", 3500.0);
    _mainWindow->_txWidthCombo->addItem("4.0 kHz", 4000.0);
    _mainWindow->_txWidthCombo->addItem("4.5 kHz", 4500.0);
    _mainWindow->_txWidthCombo->addItem("5.0 kHz", 5000.0);
    // Wider options, 2026-09-27 (user: "include bandwith choices for 4k,
    // 5k 8k, 10k for ssb and am") - wideband/hi-fi SSB and AM audio, now
    // that AM's own width is finally selectable too (see
    // ComputeTxFilterEdges's own remarks, radio_constants.cpp - AM used
    // to silently ignore this combo entirely).
    _mainWindow->_txWidthCombo->addItem("8.0 kHz", 8000.0);
    _mainWindow->_txWidthCombo->addItem("10.0 kHz", 10000.0);
    // 12, 15 and 20 kHz added 2026-10-20 (user: receive and transmit bandwidth must open to 20 kHz)
    _mainWindow->_txWidthCombo->addItem("12.0 kHz", 12000.0);
    _mainWindow->_txWidthCombo->addItem("15.0 kHz", 15000.0);
    _mainWindow->_txWidthCombo->addItem("20.0 kHz", 20000.0);
    _mainWindow->_txWidthCombo->setCurrentIndex(2); // 2.7 kHz - standard general-purpose SSB voice width, replacing the removed "Wide" default
    _mainWindow->_txWidthCombo->setEnabled(false);
    connect(_mainWindow->_txWidthCombo, &QComboBox::currentIndexChanged, _mainWindow, &MainWindow::OnTxWidthChanged);
    PersistComboData(_mainWindow->_txWidthCombo, "tx/width");
    // Not shown either: the width comes from the TX profile, or from the width markers and edge drag on the TX spectrum, which set this box.
    _mainWindow->_txWidthCombo->hide();

    // Show TX Filter - real live reference `Show_TX_Filter` field, a pure
    // spectrum-shading display preference, see main_window.cpp's own
    // OnMeterTimerTick remarks for where this is read.
    _mainWindow->_showTxFilterCheck = new QCheckBox("Show TX Filter", generalGroup);
    _mainWindow->_showTxFilterCheck->setEnabled(false);
    PersistCheck(_mainWindow->_showTxFilterCheck, "tx/showFilter");
    generalForm->addRow("", _mainWindow->_showTxFilterCheck);

    // Hardware PTT input (real external switch/footswitch wired into the
    // HL2 board's own PTT sense line) - see MainWindow::
    // _hwPttInputEnabledCheck's own header remarks (main_window.hpp) for
    // the full real safety story: OFF by default, ALWAYS - only enable
    // this after physically confirming a real switch is wired in and its
    // "not pressed" resting state reads clean (no floating/noisy line).
    // Deliberately NOT gated by the usual "setEnabled(false) until
    // connected" pattern every other TX control here uses - the checkbox
    // itself is safe to toggle at any time (it just controls whether
    // OnMeterTimerTick's debounce logic ever runs at all), only the
    // underlying radio callback needs an active connection.
    _mainWindow->_hwPttInputEnabledCheck = new QCheckBox("Hardware PTT Input (verify wiring first)", pttVoxGroup);
    _mainWindow->_hwPttInputEnabledCheck->setChecked(false); // OFF by default - real safety default, not a placeholder
    PersistCheck(_mainWindow->_hwPttInputEnabledCheck, "tx/hwPttInputEnabled");
    pttVoxForm->addRow("", _mainWindow->_hwPttInputEnabledCheck);

    // VOX (voice-operated TX), 2026-08-24 - item 2/5 of that other project
    // TODO (confirmed absent, no existing auto-PTT-from-mic-level
    // mechanism anywhere in this app). Drives the SAME real _pttButton
    // every manual PTT press uses (OnMeterTimerTick's own new VOX block
    // just calls _pttButton->setChecked(...), same pattern hardware PTT's
    // own debounced edge-detect already uses just below it) - every
    // existing TX-safety fix this session (RF Delay/PTT Out Delay
    // ordering, tail-audio drain, WDSP fade-in/out) applies automatically,
    // nothing TX-side was reimplemented. OFF by default - real safety
    // default, matches Hardware PTT Input's own convention above.
    auto* voxRow = new QWidget(pttVoxGroup);
    auto* voxLayout = new QHBoxLayout(voxRow);
    voxLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_voxEnabledCheck = new QCheckBox("Enable", pttVoxGroup);
    _mainWindow->_voxEnabledCheck->setChecked(false);
    PersistCheck(_mainWindow->_voxEnabledCheck, "tx/voxEnabled");
    voxLayout->addWidget(_mainWindow->_voxEnabledCheck);
    _mainWindow->_voxThresholdSpin = new QDoubleSpinBox(pttVoxGroup);
    _mainWindow->_voxThresholdSpin->setRange(0.0, 1.0);
    _mainWindow->_voxThresholdSpin->setSingleStep(0.01);
    _mainWindow->_voxThresholdSpin->setDecimals(2);
    _mainWindow->_voxThresholdSpin->setSuffix(" threshold");
    _mainWindow->_voxThresholdSpin->setValue(0.05); // real mic RMS is typically 0.01-0.3 on normal speech at this app's own default mic gain - conservative starting point, not a reference-sourced value (no known-good reference implementation has a VOX default to match, both leave this operator-set)
    PersistDoubleSpin(_mainWindow->_voxThresholdSpin, "tx/voxThreshold");
    voxLayout->addWidget(_mainWindow->_voxThresholdSpin);
    _mainWindow->_voxHangMsSpin = new QSpinBox(pttVoxGroup);
    _mainWindow->_voxHangMsSpin->setRange(100, 3000);
    _mainWindow->_voxHangMsSpin->setSingleStep(50);
    _mainWindow->_voxHangMsSpin->setSuffix(" ms hang");
    _mainWindow->_voxHangMsSpin->setValue(500); // typical ham VOX hang default (holds TX through short mid-sentence pauses)
    PersistSpin(_mainWindow->_voxHangMsSpin, "tx/voxHangMs");
    voxLayout->addWidget(_mainWindow->_voxHangMsSpin);
    _mainWindow->_antiVoxSpin = new QDoubleSpinBox(pttVoxGroup);
    _mainWindow->_antiVoxSpin->setRange(0.0, 5.0);
    _mainWindow->_antiVoxSpin->setSingleStep(0.1);
    _mainWindow->_antiVoxSpin->setDecimals(1);
    _mainWindow->_antiVoxSpin->setPrefix("Anti-VOX ");
    _mainWindow->_antiVoxSpin->setSpecialValueText("Anti-VOX off");
    _mainWindow->_antiVoxSpin->setValue(0.0);
    _mainWindow->_antiVoxSpin->setAccessibleName("Anti-VOX");
    _mainWindow->_antiVoxSpin->setProperty("findName", "Anti-VOX");
    _mainWindow->_antiVoxSpin->setToolTip("<qt>Stops your speaker keying the radio: while the receiver is sounding, the microphone must be this much louder "
                                          "before VOX transmits (the figure times the speaker's level is added to the threshold). Raise it until received "
                                          "audio no longer trips VOX. Too high and you must speak up over a loud receiver. Off at 0.</qt>");
    PersistDoubleSpin(_mainWindow->_antiVoxSpin, "tx/antiVox");
    voxLayout->addWidget(_mainWindow->_antiVoxSpin);
    pttVoxForm->addRow("VOX:", voxRow);

    // TUNE drive source, 2026-08-24 - item 4/5 of that other project TODO.
    // See _tuneDriveSourceCombo's own header remarks (main_window.hpp).
    // Index 0 (Tune Slider) is the default - matches this app's existing
    // behavior exactly, so nothing changes for an operator who never
    // touches this.
    auto* tuneDriveRow = new QWidget(pttVoxGroup);
    auto* tuneDriveLayout = new QHBoxLayout(tuneDriveRow);
    tuneDriveLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_tuneDriveSourceCombo = new QComboBox(pttVoxGroup);
    _mainWindow->_tuneDriveSourceCombo->addItem("Tune Slider", 0);
    _mainWindow->_tuneDriveSourceCombo->addItem("Main Drive Slider", 1);
    _mainWindow->_tuneDriveSourceCombo->addItem("Fixed Drive %", 2);
    PersistComboData(_mainWindow->_tuneDriveSourceCombo, "tx/tuneDriveSource");
    tuneDriveLayout->addWidget(_mainWindow->_tuneDriveSourceCombo);
    _mainWindow->_tuneFixedDriveSpin = new QSpinBox(pttVoxGroup);
    _mainWindow->_tuneFixedDriveSpin->setRange(0, 100);
    _mainWindow->_tuneFixedDriveSpin->setSuffix(" % fixed");
    _mainWindow->_tuneFixedDriveSpin->setValue(10); // same starting point as _tunePowerSpin's own real live reference Tune_Power default
    _mainWindow->_tuneFixedDriveSpin->setEnabled(_mainWindow->_tuneDriveSourceCombo->currentIndex() == 2);
    PersistSpin(_mainWindow->_tuneFixedDriveSpin, "tx/tuneFixedDrivePercent");
    connect(_mainWindow->_tuneDriveSourceCombo, &QComboBox::currentIndexChanged, _mainWindow, [mw = _mainWindow](int index) {
        if (mw->_tuneFixedDriveSpin) mw->_tuneFixedDriveSpin->setEnabled(index == 2);
    });
    tuneDriveLayout->addWidget(_mainWindow->_tuneFixedDriveSpin);
    pttVoxForm->addRow("TUNE Drive:", tuneDriveRow);

    // --- Levels & Dynamics ---
    // Mic gain (WDSP's own TXA "panel gain 1" stage) - see
    // MainWindow::_micGainSpin's own remarks.
    auto* micGainRow = new QWidget(levelsGroup);
    auto* micGainLayout = new QHBoxLayout(micGainRow);
    micGainLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_micEnabledCheck = new QCheckBox(levelsGroup);
    _mainWindow->_micEnabledCheck->setChecked(true); // matches the real live profile (a known-good reference implementation's own chkMicMute.Checked=true means "in use")
    _mainWindow->_micEnabledCheck->setEnabled(false);
    connect(_mainWindow->_micEnabledCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnMicGainSettingsChanged);
    PersistCheck(_mainWindow->_micEnabledCheck, "tx/micEnabled");
    _mainWindow->_micEnabledCheck->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred); // else it takes half the row and pushes the value box right
    micGainLayout->addWidget(_mainWindow->_micEnabledCheck);
    _mainWindow->_micGainSpin = new QDoubleSpinBox(levelsGroup);
    _mainWindow->_micGainSpin->setRange(-20.0, 40.0);
    _mainWindow->_micGainSpin->setSuffix(" dB");
    // Real user report, 2026-09-02: default QDoubleSpinBox step (1.0, Qt's
    // own bare default - never set explicitly before) felt "very coarse"
    // for fine mic-level tuning via scroll wheel/arrows across this 60dB
    // span. 0.5dB steps, 1 decimal shown - still coarser than typing an
    // exact value, but a real improvement over 1dB jumps.
    _mainWindow->_micGainSpin->setSingleStep(0.5);
    _mainWindow->_micGainSpin->setDecimals(1);
    _mainWindow->_micGainSpin->setValue(0.0);   // 0 dB by default (2026-10-10, user request); the TX Mic Wizard suggests a level
    _mainWindow->_micGainSpin->setEnabled(true); // Always enabled, persists on disconnect/reconnect
    connect(_mainWindow->_micGainSpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnMicGainSettingsChanged);
    PersistDoubleSpin(_mainWindow->_micGainSpin, "tx/micGainDb");
    micGainLayout->addWidget(_mainWindow->_micGainSpin);
    levelsForm->addRow("Mic:", micGainRow);

    // TX Monitor - real reference feature (chkMON/udTXAF), see
    // MainWindow::_txMonitorEnabled's own remarks (main_window.hpp).
    auto* txMonitorRow = new QWidget(levelsGroup);
    auto* txMonitorLayout = new QHBoxLayout(txMonitorRow);
    txMonitorLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_txMonitorEnabledCheck = new QCheckBox(levelsGroup);
    _mainWindow->_txMonitorEnabledCheck->setChecked(false); // matches the reference implementation's real live chkMON=False
    _mainWindow->_txMonitorEnabledCheck->setEnabled(false);
    connect(_mainWindow->_txMonitorEnabledCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnTxMonitorSettingsChanged);
    PersistCheck(_mainWindow->_txMonitorEnabledCheck, "tx/monitorEnabled");
    _mainWindow->_txMonitorEnabledCheck->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
    txMonitorLayout->addWidget(_mainWindow->_txMonitorEnabledCheck);
    _mainWindow->_txMonitorLevelSpin = new QSpinBox(levelsGroup);
    _mainWindow->_txMonitorLevelSpin->setRange(0, 100);
    _mainWindow->_txMonitorLevelSpin->setSuffix("% level");
    _mainWindow->_txMonitorLevelSpin->setValue(50); // real live TX_AF_Level, active "SSB 3.3k CFC" profile
    _mainWindow->_txMonitorLevelSpin->setEnabled(false);
    connect(_mainWindow->_txMonitorLevelSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnTxMonitorSettingsChanged);
    PersistSpin(_mainWindow->_txMonitorLevelSpin, "tx/monitorLevel");
    txMonitorLayout->addWidget(_mainWindow->_txMonitorLevelSpin);
    levelsForm->addRow("TX Monitor:", txMonitorRow);

    // Leveler / Compressor(CESSB)/CTCSS/Phase Rotator - see
    // MainWindow::_levelerCheck's own remarks.
    auto* levelerRow = new QWidget(levelsGroup);
    auto* levelerLayout = new QHBoxLayout(levelerRow);
    levelerLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_levelerCheck = new QCheckBox(levelsGroup);
    // Default flipped OFF, checkbox unlocked, 2026-08-27 - user directly
    // instructed dropping the reference implementation's "SSB 3.3k CFC" profile as this app's
    // TX audio reference after tracing the ~7.7dB IMD3 floor (see
    // a project note) to a real architectural
    // choice, not a bug: another SDR project's own TxChannel deliberately ships
    // with NO setter calls at all for Leveler/CFC/Compressor/CESSB
    // ("ship-no-setters" posture, hl2_stream.h's own comment) - leaving
    // every one of them at WDSP's own construction-time default (off),
    // touching only mic gain and ALC max gain. Compression/leveling is a
    // genuine loudness-vs-cleanliness tradeoff, not a tunable parameter -
    // no amount of retuning CFC/ALC/Compressor values (which is all last
    // night's Auto-Tune TX optimizer ever varied) can undo the IMD cost of
    // having them enabled at all. Previously locked true/disabled to
    // exactly mirror the user's own live reference DB value - now unlocked
    // so the user has real, direct control instead of a fixed mirror of a
    // reference this app no longer treats as authoritative for TX audio.
    _mainWindow->_levelerCheck->setChecked(false);
    connect(_mainWindow->_levelerCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnLevelerSettingsChanged);
    PersistCheck(_mainWindow->_levelerCheck, "tx/levelerEnabled");
    _mainWindow->_levelerCheck->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
    levelerLayout->addWidget(_mainWindow->_levelerCheck);
    _mainWindow->_levelerDecaySpin = new QSpinBox(levelsGroup);
    _mainWindow->_levelerDecaySpin->setRange(1, 2000);
    _mainWindow->_levelerDecaySpin->setSuffix(" ms decay");
    _mainWindow->_levelerDecaySpin->setValue(100); // another SDR project's own real, on-air-confirmed-working default
    _mainWindow->_levelerDecaySpin->setEnabled(false);
    connect(_mainWindow->_levelerDecaySpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnLevelerSettingsChanged);
    PersistSpin(_mainWindow->_levelerDecaySpin, "tx/levelerDecayMs");
    levelerLayout->addWidget(_mainWindow->_levelerDecaySpin);
    _mainWindow->_levelerTopSpin = new QDoubleSpinBox(levelsGroup);
    _mainWindow->_levelerTopSpin->setRange(0.0, 20.0);
    _mainWindow->_levelerTopSpin->setSuffix(" top");
    _mainWindow->_levelerTopSpin->setValue(15.0); // that other project's own kDefaultLevelerMaxGainLinear
    _mainWindow->_levelerTopSpin->setEnabled(true); // Always enabled, persists on disconnect/reconnect
    connect(_mainWindow->_levelerTopSpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnLevelerSettingsChanged);
    PersistDoubleSpin(_mainWindow->_levelerTopSpin, "tx/levelerTop");
    levelerLayout->addWidget(_mainWindow->_levelerTopSpin);
    levelsForm->addRow("Leveler:", levelerRow);

    // Leveler Attack/Hang, 2026-08-16 - real WDSP construction defaults
    // confirmed directly in TXA.c's own create_wcpagc call for the
    // leveler stage (tau_attack=0.001s/1ms, hangtime=0.500s/500ms) - the
    // sibling ALC stage below already got its own Attack/Hang controls
    // (2026-08-15's own "Tier 5 secondary knobs" pass), Leveler was
    // missed at the time despite sharing the same underlying wcpAGC
    // engine (create_wcpagc, TXA.c) as ALC.
    auto* levelerRow2 = new QWidget(levelsGroup);
    auto* levelerLayout2 = new QHBoxLayout(levelerRow2);
    levelerLayout2->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_levelerAttackSpin = new QSpinBox(levelsGroup);
    _mainWindow->_levelerAttackSpin->setRange(0, 100);
    _mainWindow->_levelerAttackSpin->setSuffix(" ms attack");
    _mainWindow->_levelerAttackSpin->setValue(1); // real WDSP construction default
    _mainWindow->_levelerAttackSpin->setEnabled(false);
    connect(_mainWindow->_levelerAttackSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnLevelerSettingsChanged);
    PersistSpin(_mainWindow->_levelerAttackSpin, "tx/levelerAttackMs");
    levelerLayout2->addWidget(_mainWindow->_levelerAttackSpin);
    _mainWindow->_levelerHangSpin = new QSpinBox(levelsGroup);
    _mainWindow->_levelerHangSpin->setRange(0, 2000);
    _mainWindow->_levelerHangSpin->setSuffix(" ms hang");
    _mainWindow->_levelerHangSpin->setValue(500); // real WDSP construction default
    _mainWindow->_levelerHangSpin->setEnabled(false);
    connect(_mainWindow->_levelerHangSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnLevelerSettingsChanged);
    PersistSpin(_mainWindow->_levelerHangSpin, "tx/levelerHangMs");
    levelerLayout2->addWidget(_mainWindow->_levelerHangSpin);
    levelsForm->addRow("", levelerRow2);

    // ALC, 2026-08-15 - genuinely different WDSP stage from Leveler
    // above (see TxChannel::SetAlcDecay's own header remarks: "Always-on
    // stage, no enable toggle - WDSP creates it with run=1 permanently").
    // Was already hardcoded at Connect time (SetAlcDecay(10)/
    // SetAlcMaxGain(3.0), main_window.cpp) with zero UI exposure - this
    // tab now exposes the full real set (Decay/Max Gain already
    // hardcoded, Attack/Hang were the two genuinely missing knobs).
    auto* alcRow = new QWidget(levelsGroup);
    auto* alcLayout = new QHBoxLayout(alcRow);
    alcLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_alcDecaySpin = new QSpinBox(levelsGroup);
    _mainWindow->_alcDecaySpin->setRange(1, 2000);
    _mainWindow->_alcDecaySpin->setSuffix(" ms decay");
    _mainWindow->_alcDecaySpin->setValue(10); // real value already hardcoded at Connect time
    _mainWindow->_alcDecaySpin->setEnabled(false);
    connect(_mainWindow->_alcDecaySpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnTxAdvancedSettingsChanged);
    PersistSpin(_mainWindow->_alcDecaySpin, "tx/alcDecayMs");
    alcLayout->addWidget(_mainWindow->_alcDecaySpin);
    // NOT decibels, despite the "Db" in the QSettings key below (kept
    // as-is to avoid resetting anyone's already-correct persisted value) -
    // SetTXAALCMaxGain takes a LINEAR ceiling multiplier, confirmed both by
    // that other project's own code (kDefaultAlcMaxGainLinear, plus a documented that other project bug
    // where treating this as dB caused a real 5-6dB TX power deficit until
    // fixed) and by this app's own SetAlcMaxGain(3.0) call above matching
    // that other project's raw linear default exactly, unconverted. Suffix corrected to
    // say so; default value (3.0) was already correct, untouched.
    _mainWindow->_alcMaxGainSpin = new QDoubleSpinBox(levelsGroup);
    _mainWindow->_alcMaxGainSpin->setRange(0.0, 20.0);
    _mainWindow->_alcMaxGainSpin->setSuffix(" dB max");
    _mainWindow->_alcMaxGainSpin->setValue(3.0); // real value already hardcoded at Connect time
    _mainWindow->_alcMaxGainSpin->setEnabled(false);
    connect(_mainWindow->_alcMaxGainSpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnTxAdvancedSettingsChanged);
    PersistDoubleSpin(_mainWindow->_alcMaxGainSpin, "tx/alcMaxGainDb");
    alcLayout->addWidget(_mainWindow->_alcMaxGainSpin);
    _mainWindow->_alcAttackSpin = new QSpinBox(levelsGroup);
    _mainWindow->_alcAttackSpin->setRange(0, 100);
    _mainWindow->_alcAttackSpin->setSuffix(" ms attack");
    _mainWindow->_alcAttackSpin->setValue(1); // real WDSP construction default
    _mainWindow->_alcAttackSpin->setEnabled(false);
    connect(_mainWindow->_alcAttackSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnTxAdvancedSettingsChanged);
    PersistSpin(_mainWindow->_alcAttackSpin, "tx/alcAttackMs");
    alcLayout->addWidget(_mainWindow->_alcAttackSpin);
    _mainWindow->_alcHangSpin = new QSpinBox(levelsGroup);
    _mainWindow->_alcHangSpin->setRange(0, 2000);
    _mainWindow->_alcHangSpin->setSuffix(" ms hang");
    _mainWindow->_alcHangSpin->setValue(0); // real WDSP construction default
    _mainWindow->_alcHangSpin->setEnabled(false);
    connect(_mainWindow->_alcHangSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnTxAdvancedSettingsChanged);
    PersistSpin(_mainWindow->_alcHangSpin, "tx/alcHangMs");
    alcLayout->addWidget(_mainWindow->_alcHangSpin);
    levelsForm->addRow("ALC:", alcRow);

    // --- General (misc, cont'd) ---
    _mainWindow->_txBandpassWindowSpin = new QSpinBox(generalGroup);
    _mainWindow->_txBandpassWindowSpin->setRange(0, 4);
    _mainWindow->_txBandpassWindowSpin->setValue(1); // real WDSP construction default
    _mainWindow->_txBandpassWindowSpin->setEnabled(false);
    connect(_mainWindow->_txBandpassWindowSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnTxAdvancedSettingsChanged);
    PersistSpin(_mainWindow->_txBandpassWindowSpin, "tx/bandpassWindowType");
    generalForm->addRow("Bandpass Window:", BandpassWindowRow(_mainWindow->_txBandpassWindowSpin, generalGroup));

    // --- Levels & Dynamics (cont'd) ---
    auto* compressorRow = new QWidget(levelsGroup);
    auto* compressorLayout = new QHBoxLayout(compressorRow);
    compressorLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_compressorCheck = new QCheckBox(levelsGroup);
    // Default flipped OFF, checkbox unlocked, 2026-08-27 - see
    // _levelerCheck's own remarks just above for the full reasoning
    // (dropping the reference implementation's "SSB 3.3k CFC" profile as this app's TX audio
    // reference, matching another SDR project's own "ship-no-setters"/WDSP-
    // defaults posture, after tracing the persistent IMD3 floor to
    // compression itself, not a mistuned parameter).
    _mainWindow->_compressorCheck->setChecked(false);
    connect(_mainWindow->_compressorCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnCompressorSettingsChanged);
    PersistCheck(_mainWindow->_compressorCheck, "tx/compressorEnabled");
    compressorLayout->addWidget(_mainWindow->_compressorCheck);
    _mainWindow->_compressorGainSpin = new QDoubleSpinBox(levelsGroup);
    _mainWindow->_compressorGainSpin->setRange(0.0, 20.0);
    _mainWindow->_compressorGainSpin->setSuffix(" dB gain");
    _mainWindow->_compressorGainSpin->setValue(5.0); // the reference implementation's real live CompanderLevel
    _mainWindow->_compressorGainSpin->setEnabled(true); // Always enabled, persists on disconnect/reconnect
    connect(_mainWindow->_compressorGainSpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnCompressorSettingsChanged);
    PersistDoubleSpin(_mainWindow->_compressorGainSpin, "tx/compressorGainDb");
    compressorLayout->addWidget(_mainWindow->_compressorGainSpin);
    levelsForm->addRow("Compressor:", compressorRow);

    // --- Phase Rotator ---
    _mainWindow->_phaseRotatorCheck = new QCheckBox(phaseRotatorGroup);
    _mainWindow->_phaseRotatorCheck->setChecked(false); // real live "SSB 3.3k CFC" reference profile (CFCPhaseRotatorEnabled=false)
    _mainWindow->_phaseRotatorCheck->setEnabled(false);
    connect(_mainWindow->_phaseRotatorCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnPhaseRotatorToggled);
    PersistCheck(_mainWindow->_phaseRotatorCheck, "tx/phaseRotatorEnabled");
    phaseRotatorForm->addRow("Enable:", _mainWindow->_phaseRotatorCheck);

    // Phase Rotator full control set + Automatic Optimizer, 2026-08-14 -
    // see TxChannel::SetPhaseRotatorAutoMode/ResetPhaseRotatorAuto/
    // GetPhaseRotatorAsymmetry's own header remarks (wdsp_tx_channel.hpp).
    // Widgets constructed FIRST, PersistX batched at the end - same
    // reasoning as BuildPureSignalTab (OnPhaseRotatorSettingsChanged
    // reads Corner/Stages/Reverse/AutoMode together).
    auto* phrotTuneRow = new QWidget(phaseRotatorGroup);
    auto* phrotTuneLayout = new QHBoxLayout(phrotTuneRow);
    phrotTuneLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_phaseRotatorCornerSpin = new QDoubleSpinBox(phaseRotatorGroup);
    _mainWindow->_phaseRotatorCornerSpin->setRange(50.0, 5000.0);
    _mainWindow->_phaseRotatorCornerSpin->setSuffix(" Hz corner");
    _mainWindow->_phaseRotatorCornerSpin->setValue(338.0); // real WDSP construction default (TXA.c create_phrot)
    _mainWindow->_phaseRotatorCornerSpin->setEnabled(false);
    connect(_mainWindow->_phaseRotatorCornerSpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnPhaseRotatorSettingsChanged);
    phrotTuneLayout->addWidget(_mainWindow->_phaseRotatorCornerSpin);
    _mainWindow->_phaseRotatorStagesSpin = new QSpinBox(phaseRotatorGroup);
    _mainWindow->_phaseRotatorStagesSpin->setRange(1, 16);
    _mainWindow->_phaseRotatorStagesSpin->setSuffix(" stages");
    _mainWindow->_phaseRotatorStagesSpin->setValue(8); // real WDSP construction default
    _mainWindow->_phaseRotatorStagesSpin->setEnabled(false);
    connect(_mainWindow->_phaseRotatorStagesSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnPhaseRotatorSettingsChanged);
    phrotTuneLayout->addWidget(_mainWindow->_phaseRotatorStagesSpin);
    _mainWindow->_phaseRotatorReverseCheck = new QCheckBox("Reverse", phaseRotatorGroup);
    _mainWindow->_phaseRotatorReverseCheck->setEnabled(false);
    connect(_mainWindow->_phaseRotatorReverseCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnPhaseRotatorSettingsChanged);
    phrotTuneLayout->addWidget(_mainWindow->_phaseRotatorReverseCheck);
    phaseRotatorForm->addRow("", phrotTuneRow);

    auto* phrotAutoRow = new QWidget(phaseRotatorGroup);
    auto* phrotAutoLayout = new QHBoxLayout(phrotAutoRow);
    phrotAutoLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_phaseRotatorAutoModeCheck = new QCheckBox("Auto-optimize", phaseRotatorGroup);
    _mainWindow->_phaseRotatorAutoModeCheck->setEnabled(false);
    connect(_mainWindow->_phaseRotatorAutoModeCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnPhaseRotatorSettingsChanged);
    phrotAutoLayout->addWidget(_mainWindow->_phaseRotatorAutoModeCheck);
    _mainWindow->_phaseRotatorAutoResetButton = new QPushButton("Reset", phaseRotatorGroup);
    _mainWindow->_phaseRotatorAutoResetButton->setEnabled(false);
    connect(_mainWindow->_phaseRotatorAutoResetButton, &QPushButton::clicked, _mainWindow, &MainWindow::OnPhaseRotatorAutoResetClicked);
    phrotAutoLayout->addWidget(_mainWindow->_phaseRotatorAutoResetButton);
    _mainWindow->_phaseRotatorFcLabel = new QLabel("Fc: - Hz  |  in -  out -", phaseRotatorGroup);
    phrotAutoLayout->addWidget(_mainWindow->_phaseRotatorFcLabel);
    phrotAutoLayout->addStretch();
    phaseRotatorForm->addRow("", phrotAutoRow);

    // Every widget above now exists - safe to batch every PersistX call.
    PersistDoubleSpin(_mainWindow->_phaseRotatorCornerSpin, "tx/phaseRotatorCornerHz");
    PersistSpin(_mainWindow->_phaseRotatorStagesSpin, "tx/phaseRotatorStages");
    PersistCheck(_mainWindow->_phaseRotatorReverseCheck, "tx/phaseRotatorReverse");
    PersistCheck(_mainWindow->_phaseRotatorAutoModeCheck, "tx/phaseRotatorAutoMode");

    // AM Carrier Level - real WDSP SetTXAAMCarrierLevel, see
    // MainWindow::_amCarrierSpin's own remarks.
    _mainWindow->_amCarrierSpin = new QSpinBox(generalGroup);
    _mainWindow->_amCarrierSpin->setRange(0, 100);
    _mainWindow->_amCarrierSpin->setSuffix(" % carrier");
    _mainWindow->_amCarrierSpin->setToolTip("Strength of the carrier when you transmit AM.");
    _mainWindow->_amCarrierSpin->setValue(100);
    _mainWindow->_amCarrierSpin->setEnabled(false);
    connect(_mainWindow->_amCarrierSpin, &QSpinBox::valueChanged, _mainWindow, [mw = _mainWindow](int percent) {
        if (mw->_tx) mw->_tx->SetAmCarrierLevelPercent(percent);
    });
    PersistSpin(_mainWindow->_amCarrierSpin, "tx/amCarrierPercent");
    generalForm->addRow("AM Carrier:", _mainWindow->_amCarrierSpin);

    // Roger beep (2026-10-05, user: "a user selectable roger bleep for audio modes" with an enable/disable): a short beep at the end of a
    // voice transmission (SSB/AM/FM) so the other station knows it is their turn. Off by default.
    auto* rogerGroup = new QGroupBox("Roger Beep", txTab);
    auto* rogerForm = new QFormLayout(rogerGroup);
    _mainWindow->_rogerBeepEnabledCheck = new QCheckBox("Send a beep when I release PTT", rogerGroup);
    PersistCheck(_mainWindow->_rogerBeepEnabledCheck, "tx/rogerBeepEnabled");
    rogerForm->addRow(_mainWindow->_rogerBeepEnabledCheck);

    // Style: the built-in beeps (ids 0-6), then every imported clip (id 100 or more; the file name is kept in the item's second data role).
    _mainWindow->_rogerBeepStyleCombo = new QComboBox(rogerGroup);
    for (const auto& entry : {std::pair<const char*, int>{"Classic beep", 0}, {"Quindar tone (2525 Hz)", 1}, {"Rising two-tone", 2},
                              {"Falling two-tone", 3}, {"Chirp up", 4}, {"Morse K (go ahead)", 5}, {"Short blip", 6}}) {
        _mainWindow->_rogerBeepStyleCombo->addItem(entry.first, entry.second);
    }
    auto addCustomBeepItem = [mw = _mainWindow](const QString& fileName) {
        mw->_rogerBeepStyleCombo->addItem("Custom: " + QFileInfo(fileName).completeBaseName(), 100);
        mw->_rogerBeepStyleCombo->setItemData(mw->_rogerBeepStyleCombo->count() - 1, fileName, Qt::UserRole + 1);
        return mw->_rogerBeepStyleCombo->count() - 1;
    };
    for (const QString& fileName : QDir(_mainWindow->RogerBeepFolder()).entryList({"*.wav"}, QDir::Files, QDir::Name)) addCustomBeepItem(fileName);
    // Remembered by key ("b3" = built-in 3, "f<name>.wav" = imported clip), since the list of imported clips changes.
    {
        const QString saved = QSettings().value("tx/rogerBeepStyleKey", "b0").toString();
        int index = 0;
        for (int i = 0; i < _mainWindow->_rogerBeepStyleCombo->count(); ++i) {
            const int id = _mainWindow->_rogerBeepStyleCombo->itemData(i).toInt();
            const QString key = id >= 100 ? "f" + _mainWindow->_rogerBeepStyleCombo->itemData(i, Qt::UserRole + 1).toString() : QString("b%1").arg(id);
            if (key == saved) index = i;
        }
        _mainWindow->_rogerBeepStyleCombo->setCurrentIndex(index);
    }
    rogerForm->addRow("Style:", _mainWindow->_rogerBeepStyleCombo);

    _mainWindow->_rogerBeepPitchSpin = new QSpinBox(rogerGroup);
    _mainWindow->_rogerBeepPitchSpin->setRange(300, 3000);
    _mainWindow->_rogerBeepPitchSpin->setSingleStep(50);
    _mainWindow->_rogerBeepPitchSpin->setValue(1000);
    _mainWindow->_rogerBeepPitchSpin->setSuffix(" Hz");
    PersistSpin(_mainWindow->_rogerBeepPitchSpin, "tx/rogerBeepPitchHz");
    rogerForm->addRow("Pitch:", _mainWindow->_rogerBeepPitchSpin);
    _mainWindow->_rogerBeepLevelSpin = new QSpinBox(rogerGroup);
    _mainWindow->_rogerBeepLevelSpin->setRange(5, 80);
    _mainWindow->_rogerBeepLevelSpin->setSingleStep(5);
    _mainWindow->_rogerBeepLevelSpin->setValue(30);
    _mainWindow->_rogerBeepLevelSpin->setSuffix(" %");
    PersistSpin(_mainWindow->_rogerBeepLevelSpin, "tx/rogerBeepLevelPercent");
    rogerForm->addRow("Level:", _mainWindow->_rogerBeepLevelSpin);

    // Preview / Import / Remove.
    auto* rogerButtons = new QWidget(rogerGroup);
    auto* rogerButtonsLayout = new QHBoxLayout(rogerButtons);
    rogerButtonsLayout->setContentsMargins(0, 0, 0, 0);
    auto* previewButton = new QPushButton("Preview", rogerButtons);
    auto* importButton = new QPushButton("Import sound...", rogerButtons);
    auto* removeButton = new QPushButton("Remove imported", rogerButtons);
    rogerButtonsLayout->addWidget(previewButton);
    rogerButtonsLayout->addWidget(importButton);
    rogerButtonsLayout->addWidget(removeButton);
    rogerButtonsLayout->addStretch();
    rogerForm->addRow(rogerButtons);
    auto* rogerStatus = new QLabel(rogerGroup);
    rogerStatus->setWordWrap(true);
    rogerForm->addRow(rogerStatus);

    connect(previewButton, &QPushButton::clicked, this, [mw = _mainWindow] { mw->PreviewRogerBeep(); });
    connect(importButton, &QPushButton::clicked, this, [this, mw = _mainWindow, rogerStatus, addCustomBeepItem] {
        const QString path = QFileDialog::getOpenFileName(this, "Choose a sound for the roger beep", QString(),
                                                          "Audio files (*.mp3 *.wav *.m4a *.aac *.wma *.flac);;All files (*.*)");
        if (path.isEmpty()) return;
        std::vector<float> clip;
        QString error;
        bool truncated = false;
        if (!DecodeAudioFileToMono48k(path, clip, error, 3.0, &truncated)) {
            rogerStatus->setText("Not imported: " + error);
            return;
        }
        QDir().mkpath(mw->RogerBeepFolder());
        QString name = QFileInfo(path).completeBaseName();
        name.replace(QRegularExpression("[^A-Za-z0-9 _.-]"), "_");
        if (name.trimmed().isEmpty()) name = "Imported beep";   // an all-symbol or empty name would give a hidden ".wav" file
        QString fileName = name + ".wav";
        for (int n = 2; QFile::exists(mw->RogerBeepFolder() + "/" + fileName); ++n) fileName = QString("%1 (%2).wav").arg(name).arg(n);
        // Stored normalised, so the Level setting alone decides how loud it is.
        float peak = 0.0f;
        for (float v : clip) peak = std::max(peak, std::abs(v));
        if (peak > 1e-6f) for (float& v : clip) v /= peak;
        const auto wav = hl2::audio::EncodeWavMono16(clip, 48000);
        QFile out(mw->RogerBeepFolder() + "/" + fileName);
        if (!out.open(QIODevice::WriteOnly) || out.write(reinterpret_cast<const char*>(wav.data()), static_cast<qint64>(wav.size())) < 0) {
            rogerStatus->setText("Not imported: the sound could not be saved.");
            return;
        }
        out.close();
        mw->_rogerBeepStyleCombo->setCurrentIndex(addCustomBeepItem(fileName));
        rogerStatus->setText(QString("Imported \"%1\" (%2 s)%3.").arg(QFileInfo(fileName).completeBaseName())
                                 .arg(clip.size() / 48000.0, 0, 'f', 1)
                                 .arg(truncated ? " - the file was longer than 3 seconds, so only the first 3 seconds are used" : ""));
    });
    connect(removeButton, &QPushButton::clicked, this, [this, mw = _mainWindow, rogerStatus] {
        const int index = mw->_rogerBeepStyleCombo->currentIndex();
        if (index < 0 || mw->_rogerBeepStyleCombo->itemData(index).toInt() < 100) {
            rogerStatus->setText("Only imported sounds can be removed; the built-in beeps stay.");
            return;
        }
        const QString fileName = mw->_rogerBeepStyleCombo->itemData(index, Qt::UserRole + 1).toString();
        if (QMessageBox::question(this, "Remove roger beep", QString("Delete the imported sound \"%1\"?").arg(QFileInfo(fileName).completeBaseName())) !=
            QMessageBox::Yes) {
            return;
        }
        QFile::remove(mw->RogerBeepFolder() + "/" + fileName);
        mw->_rogerBeepStyleCombo->setCurrentIndex(0);
        mw->_rogerBeepStyleCombo->removeItem(index);
        rogerStatus->setText("Removed.");
    });
    // Remember the choice, and only offer the options that apply to it.
    auto onStyleChanged = [mw = _mainWindow] {
        const int index = mw->_rogerBeepStyleCombo->currentIndex();
        if (index < 0) return;
        const int id = mw->_rogerBeepStyleCombo->itemData(index).toInt();
        const QString key = id >= 100 ? "f" + mw->_rogerBeepStyleCombo->itemData(index, Qt::UserRole + 1).toString() : QString("b%1").arg(id);
        QSettings().setValue("tx/rogerBeepStyleKey", key);
        mw->_rogerBeepPitchSpin->setEnabled(mw->_rogerBeepEnabledCheck->isChecked() && id != 1 && id < 100);
    };
    connect(_mainWindow->_rogerBeepStyleCombo, &QComboBox::currentIndexChanged, this, onStyleChanged);
    // The options only make sense while the beep is on (Preview and Import always work, so a sound can be tried before turning it on).
    auto setRogerOptionsEnabled = [mw = _mainWindow, onStyleChanged](bool on) {
        mw->_rogerBeepStyleCombo->setEnabled(on);
        mw->_rogerBeepLevelSpin->setEnabled(on);
        onStyleChanged();
    };
    connect(_mainWindow->_rogerBeepEnabledCheck, &QCheckBox::toggled, this, setRogerOptionsEnabled);
    setRogerOptionsEnabled(_mainWindow->_rogerBeepEnabledCheck->isChecked());

    txOuterLayout->addWidget(generalGroup);
    // TX Setup Wizard (2026-10-22, user: put the wizard between General and Levels & Dynamics): the wizard itself is its own window
    // (it runs the microphone tests and shows the results graph); this section opens it.
    {
        auto* wizardGroup = new QGroupBox("TX Setup Wizard", txTab);
        wizardGroup->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
        auto* wizardLayout = new QVBoxLayout(wizardGroup);
        wizardLayout->setContentsMargins(0, 0, 0, 0);
        auto* wizardNote = new QLabel("Sets up the microphone for you: measures the room noise, helps you set the mic level, records a sample of your voice and "
                                      "suggests the levels, compressor, EQ and noise settings below, with a before-and-after check. Nothing is changed until you apply it.", wizardGroup);
        wizardNote->setWordWrap(true);
        auto* wizardButton = new QPushButton("Start TX setup wizard...", wizardGroup);
        wizardButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        connect(wizardButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow] { mw->ShowTxMicWizardWindow(); });
        wizardLayout->addWidget(wizardNote);
        wizardLayout->addWidget(wizardButton, 0, Qt::AlignLeft);
        txOuterLayout->addWidget(wizardGroup);
    }
    txOuterLayout->addWidget(levelsGroup);
    txOuterLayout->addWidget(pttVoxGroup);
    txOuterLayout->addWidget(phaseRotatorGroup);
    // Transmit noise reduction (2026-10-09, user: "use the captured noise profile to reduce background noise on transmit, not just gate it").
    auto* nrGroup = new QGroupBox("Noise reduction", txTab);
    auto* nrForm = new QFormLayout(nrGroup);
    _mainWindow->_txNoiseReductionCheck = new QCheckBox("Take room noise out of my voice", nrGroup);
    nrForm->addRow(_mainWindow->_txNoiseReductionCheck);
    _mainWindow->_txNoiseReductionDepthSpin = new QDoubleSpinBox(nrGroup);
    _mainWindow->_txNoiseReductionDepthSpin->setRange(3.0, 30.0);
    _mainWindow->_txNoiseReductionDepthSpin->setSingleStep(1.0);
    _mainWindow->_txNoiseReductionDepthSpin->setValue(12.0);
    _mainWindow->_txNoiseReductionDepthSpin->setSuffix(" dB");
    AddParamRow(nrForm, "Reduce noise by up to", _mainWindow->_txNoiseReductionDepthSpin, ParamKind::Strength);
    _mainWindow->_txNoiseReductionStatus = new QLabel(nrGroup);
    _mainWindow->_txNoiseReductionStatus->setWordWrap(true);
    nrForm->addRow(_mainWindow->_txNoiseReductionStatus);
    auto* nrClear = new QPushButton("Forget the room-noise profile", nrGroup);
    connect(nrClear, &QPushButton::clicked, _mainWindow, [mw = _mainWindow] { mw->SetTxNoiseProfile({}); });
    nrForm->addRow(nrClear);
    _mainWindow->LoadTxNoiseProfileFromSettings();
    connect(_mainWindow->_txNoiseReductionCheck, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow](bool) { mw->OnTxNoiseReductionChanged(); });
    connect(_mainWindow->_txNoiseReductionDepthSpin, &QDoubleSpinBox::valueChanged, _mainWindow, [mw = _mainWindow](double) { mw->OnTxNoiseReductionChanged(); });
    PersistCheck(_mainWindow->_txNoiseReductionCheck, "tx/noiseReduction/enabled");
    _mainWindow->_txRnnoiseCheck = new QCheckBox("Remove background noise with RNNoise", nrGroup);
    nrForm->insertRow(1, _mainWindow->_txRnnoiseCheck);
    connect(_mainWindow->_txRnnoiseCheck, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow](bool) { mw->OnTxRnnoiseChanged(); });
    PersistCheck(_mainWindow->_txRnnoiseCheck, "tx/noiseReduction/rnnoise");
    _mainWindow->OnTxRnnoiseChanged();
    auto* nrMeters = new QPushButton("Effect meters...", nrGroup);
    connect(nrMeters, &QPushButton::clicked, _mainWindow, [mw = _mainWindow] { mw->ShowEffectMeters(); });
    nrForm->addRow(nrMeters);
    PersistDoubleSpin(_mainWindow->_txNoiseReductionDepthSpin, "tx/noiseReduction/depthDb");
    _mainWindow->OnTxNoiseReductionChanged();
    txOuterLayout->addWidget(nrGroup);
    txOuterLayout->addWidget(rogerGroup);

    // Scrollable, 2026-09-03 - same real QScrollArea fix as BuildRxTab/
    // BuildGuiTab's own remarks: this is the single longest tab in the
    // whole dialog (TUNE Drive through AM Carrier, every TX control this
    // app has outside its own dedicated sub-tabs) and doesn't fit a normal
    // screen in one column.
    auto* txScroll = new QScrollArea(tabs);
    txTab->setMaximumWidth(760); // narrower, left-aligned (user, 2026-09-21)
    txScroll->setWidget(txTab);
    txScroll->setWidgetResizable(true);
    tabs->addTab(txScroll, "TX");
    _mainWindow->_txSettingsTabPage = txScroll;
}

void SettingsWindow::BuildFmTab(QTabWidget* tabs) {
    auto* fmTab = new QWidget(tabs);
    auto* fmForm = new QFormLayout(fmTab);

    // FM Mic Gain - real, distinct live reference field (FMMicGain), see
    // MainWindow::_fmMicGainSpin's own remarks.
    _mainWindow->_fmMicGainSpin = new QDoubleSpinBox(fmTab);
    _mainWindow->_fmMicGainSpin->setRange(-20.0, 40.0);
    _mainWindow->_fmMicGainSpin->setSuffix(" dB");
    _mainWindow->_fmMicGainSpin->setValue(6.0);
    _mainWindow->_fmMicGainSpin->setEnabled(false);
    connect(_mainWindow->_fmMicGainSpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnMicGainSettingsChanged);
    PersistDoubleSpin(_mainWindow->_fmMicGainSpin, "tx/fmMicGainDb");
    fmForm->addRow("Mic Gain:", _mainWindow->_fmMicGainSpin);

    // CTCSS (Continuous Tone-Coded Squelch System) - see MainWindow::
    // OnCtcssSettingsChanged's own remarks.
    auto* ctcssRow = new QWidget(fmTab);
    auto* ctcssLayout = new QHBoxLayout(ctcssRow);
    ctcssLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_ctcssCheck = new QCheckBox(fmTab);
    _mainWindow->_ctcssCheck->setEnabled(false);
    connect(_mainWindow->_ctcssCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnCtcssSettingsChanged);
    PersistCheck(_mainWindow->_ctcssCheck, "tx/ctcssEnabled");
    ctcssLayout->addWidget(_mainWindow->_ctcssCheck);
    _mainWindow->_ctcssFreqSpin = new QDoubleSpinBox(fmTab);
    _mainWindow->_ctcssFreqSpin->setRange(60.0, 260.0); // covers the standard EIA CTCSS tone set
    _mainWindow->_ctcssFreqSpin->setSuffix(" Hz");
    _mainWindow->_ctcssFreqSpin->setValue(100.0); // WDSP's own compiled default (create_fmmod)
    _mainWindow->_ctcssFreqSpin->setEnabled(false);
    connect(_mainWindow->_ctcssFreqSpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnCtcssSettingsChanged);
    PersistDoubleSpin(_mainWindow->_ctcssFreqSpin, "tx/ctcssFreqHz");
    ctcssLayout->addWidget(_mainWindow->_ctcssFreqSpin);
    fmForm->addRow("CTCSS:", ctcssRow);

    // FM Pre-Emphasis - boosts high frequencies before TX, standard practice
    // for analog FM voice. See MainWindow::OnFmPreEmphasisSettingsChanged.
    auto* fmPreEmphRow = new QWidget(fmTab);
    auto* fmPreEmphLayout = new QHBoxLayout(fmPreEmphRow);
    fmPreEmphLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_fmPreEmphasisCheck = new QCheckBox(fmTab);
    _mainWindow->_fmPreEmphasisCheck->setEnabled(false);
    connect(_mainWindow->_fmPreEmphasisCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnFmPreEmphasisSettingsChanged);
    PersistCheck(_mainWindow->_fmPreEmphasisCheck, "tx/fmPreEmphasisEnabled");
    fmPreEmphLayout->addWidget(_mainWindow->_fmPreEmphasisCheck);
    _mainWindow->_fmPreEmphasisLowSpin = new QDoubleSpinBox(fmTab);
    _mainWindow->_fmPreEmphasisLowSpin->setRange(100.0, 1000.0);
    _mainWindow->_fmPreEmphasisLowSpin->setSuffix(" Hz");
    _mainWindow->_fmPreEmphasisLowSpin->setValue(300.0); // real live reference default
    _mainWindow->_fmPreEmphasisLowSpin->setEnabled(false);
    connect(_mainWindow->_fmPreEmphasisLowSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), _mainWindow, &MainWindow::OnFmPreEmphasisSettingsChanged);
    PersistDoubleSpin(_mainWindow->_fmPreEmphasisLowSpin, "tx/fmPreEmphasisLowHz");
    fmPreEmphLayout->addWidget(_mainWindow->_fmPreEmphasisLowSpin);
    _mainWindow->_fmPreEmphasisHighSpin = new QDoubleSpinBox(fmTab);
    _mainWindow->_fmPreEmphasisHighSpin->setRange(1000.0, 8000.0);
    _mainWindow->_fmPreEmphasisHighSpin->setSuffix(" Hz");
    _mainWindow->_fmPreEmphasisHighSpin->setValue(3000.0); // real live reference default
    _mainWindow->_fmPreEmphasisHighSpin->setEnabled(false);
    connect(_mainWindow->_fmPreEmphasisHighSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), _mainWindow, &MainWindow::OnFmPreEmphasisSettingsChanged);
    PersistDoubleSpin(_mainWindow->_fmPreEmphasisHighSpin, "tx/fmPreEmphasisHighHz");
    fmPreEmphLayout->addWidget(_mainWindow->_fmPreEmphasisHighSpin);
    fmForm->addRow("Pre-Emph:", fmPreEmphRow);

    // FM TX Audio Filter - defines passband before modulation. (RX-side
    // equivalent already existed as "FM Audio Filter" in Settings > Receive > RX,
    // see BuildRxTab's own _fmAudioFilterLowSpin/_fmAudioFilterHighSpin -
    // a duplicate RX control was added here in error earlier today and
    // has been removed; only the genuinely-missing TX side lives here.)
    auto* fmTxAfRow = new QWidget(fmTab);
    auto* fmTxAfLayout = new QHBoxLayout(fmTxAfRow);
    fmTxAfLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_fmTxAfLowSpin = new QDoubleSpinBox(fmTab);
    _mainWindow->_fmTxAfLowSpin->setRange(100.0, 1000.0);
    _mainWindow->_fmTxAfLowSpin->setSuffix(" Hz");
    _mainWindow->_fmTxAfLowSpin->setValue(300.0); // real live reference default
    _mainWindow->_fmTxAfLowSpin->setEnabled(false);
    connect(_mainWindow->_fmTxAfLowSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), _mainWindow, &MainWindow::OnFmAfFilterSettingsChanged);
    PersistDoubleSpin(_mainWindow->_fmTxAfLowSpin, "tx/fmAfFilterLowHz");
    fmTxAfLayout->addWidget(_mainWindow->_fmTxAfLowSpin);
    _mainWindow->_fmTxAfHighSpin = new QDoubleSpinBox(fmTab);
    _mainWindow->_fmTxAfHighSpin->setRange(1000.0, 3000.0);   // FM transmit audio is never wider than this
    _mainWindow->_fmTxAfHighSpin->setSuffix(" Hz");
    _mainWindow->_fmTxAfHighSpin->setValue(3000.0); // real live reference default
    _mainWindow->_fmTxAfHighSpin->setEnabled(false);
    connect(_mainWindow->_fmTxAfHighSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), _mainWindow, &MainWindow::OnFmAfFilterSettingsChanged);
    PersistDoubleSpin(_mainWindow->_fmTxAfHighSpin, "tx/fmAfFilterHighHz");
    fmTxAfLayout->addWidget(_mainWindow->_fmTxAfHighSpin);
    fmForm->addRow("TX AF Filter:", fmTxAfRow);

    tabs->addTab(NarrowLeftAlignedPage(fmTab, 620, tabs), "FM");
}

void SettingsWindow::BuildTxProcessingTab(QTabWidget* tabs) {
    auto* processingTab = new QWidget(tabs);
    auto* processingLayout = new QVBoxLayout(processingTab);

    // --- Graphic EQ ---
    auto* eqGroup = new QGroupBox("Graphic EQ", processingTab);
    auto* eqLayout = new QVBoxLayout(eqGroup);

    auto* eqTopRow = new QWidget(eqGroup);
    auto* eqTopLayout = new QHBoxLayout(eqTopRow);
    eqTopLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_txEqCheck = new QCheckBox("Enable", eqGroup);
    _mainWindow->_txEqCheck->setToolTip("Turns the transmit equaliser on.");   // its own: kept when the panel floats
    _mainWindow->_txEqCheck->setChecked(false);   // flat and off by default; see kTxEqDefaultGainsDb
    _mainWindow->_txEqCheck->setEnabled(false);
    connect(_mainWindow->_txEqCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnTxEqSettingsChanged);
    PersistCheck(_mainWindow->_txEqCheck, "txeq/enabled");
    eqTopLayout->addWidget(_mainWindow->_txEqCheck);
    eqTopLayout->addWidget(new QLabel("Preamp:", eqGroup));
    _mainWindow->_txEqPreampSpin = new QDoubleSpinBox(eqGroup);
    _mainWindow->_txEqPreampSpin->setRange(-20.0, 20.0);
    _mainWindow->_txEqPreampSpin->setSuffix(" dB");
    _mainWindow->_txEqPreampSpin->setValue(kTxEqDefaultPreampDb);
    _mainWindow->_txEqPreampSpin->setEnabled(false);
    connect(_mainWindow->_txEqPreampSpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnTxEqSettingsChanged);
    PersistDoubleSpin(_mainWindow->_txEqPreampSpin, "txeq/preampDb");
    eqTopLayout->addWidget(_mainWindow->_txEqPreampSpin);
    // Display style, same choices as the RX Graphic EQs (see EqStyleWidget).
    eqTopLayout->addSpacing(16);
    eqTopLayout->addWidget(new QLabel("Display style:", eqGroup));
    auto* txEqStyleCombo = new QComboBox(eqGroup);
    txEqStyleCombo->addItem("Classic (graph and sliders)", 0);
    for (int s = 0; s < EqStyleWidget::kStyleCount; ++s) txEqStyleCombo->addItem(QString("%1. %2").arg(QChar('A' + s)).arg(EqStyleWidget::StyleName(static_cast<EqStyleWidget::Style>(s))), s + 1);
    PersistComboData(txEqStyleCombo, "txeq/displayStyle");
    eqTopLayout->addWidget(txEqStyleCombo);
    auto* txEqGradientCheck = new QCheckBox("Gradient fills", eqGroup);
    PersistCheck(txEqGradientCheck, "txeq/gradientFills");
    eqTopLayout->addWidget(txEqGradientCheck);
    auto* txEqAnimateCheck = new QCheckBox("Animate", eqGroup);
    txEqAnimateCheck->setChecked(true);
    PersistCheck(txEqAnimateCheck, "txeq/animate");
    eqTopLayout->addWidget(txEqAnimateCheck);
    eqTopLayout->addStretch();
    eqLayout->addWidget(eqTopRow);

    // TX EQ curve graph
    auto* txEqGraph = new EqCurveWidget(eqGroup);
    std::vector<double> txEqFreqs(kTxEqFrequenciesHz.begin(), kTxEqFrequenciesHz.end());
    txEqGraph->SetFrequencies(txEqFreqs);
    eqLayout->addWidget(txEqGraph);

    auto* eqBandsRow = new QWidget(eqGroup);
    auto* eqBandsLayout = new QHBoxLayout(eqBandsRow);
    eqBandsLayout->setContentsMargins(0, 0, 0, 0);
    std::vector<QDoubleSpinBox*> txEqSpins;
    for (size_t i = 0; i < kTxEqFrequenciesHz.size(); i++) {
        auto* bandColumn = new QWidget(eqBandsRow);
        auto* bandLayout = new QVBoxLayout(bandColumn);
        bandLayout->setContentsMargins(2, 0, 2, 0);
        double freqHz = kTxEqFrequenciesHz[i];
        auto* freqLabel = new QLabel(freqHz >= 1000 ? QString("%1k").arg(freqHz / 1000.0) : QString::number(freqHz), bandColumn);
        freqLabel->setAlignment(Qt::AlignCenter);
        bandLayout->setSpacing(2);
        bandLayout->addWidget(freqLabel, 0);
        auto* gainSpin = new QDoubleSpinBox(bandColumn);
        gainSpin->setAccessibleName("EQ band level");   // picks its tooltip
        gainSpin->setRange(-20.0, 20.0);
        gainSpin->setDecimals(1);
        gainSpin->setValue(kTxEqDefaultGainsDb[i]); // the reference implementation's real live per-band curve
        gainSpin->setEnabled(false);
        connect(gainSpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnTxEqSettingsChanged);
        PersistDoubleSpin(gainSpin, QString("txeq/gain%1").arg(i));
        // Band meter, 2026-09-01 (user: "is there a better looking
        // equaliser table") - purely a visual mirror of gainSpin (see
        // EqBandMeter's own header remarks); gainSpin itself is still the
        // real, editable, persisted control.
        auto* bandMeter = new EqBandMeter(bandColumn);
        bandMeter->SetSpin(gainSpin);
        bandMeter->SetBandIndex(static_cast<int>(i)); // 2026-09-18 - ties this meter's dot color to its matching curve dot, see EqBandMeter::SetBandIndex's own remarks
        bandMeter->SetFrequencyHz(kTxEqFrequenciesHz[i]); // feeds the hover tooltip, see EqBandMeter::SetFrequencyHz's own remarks
        bandLayout->addWidget(bandMeter, 1);
        bandLayout->addWidget(gainSpin, 0);
        _mainWindow->_txEqGainSpins[i] = gainSpin;
        txEqSpins.push_back(gainSpin);
        eqBandsLayout->addWidget(bandColumn);
    }
    txEqGraph->SetPreampSpin(_mainWindow->_txEqPreampSpin);
    txEqGraph->SetGainSpins(txEqSpins);
    txEqGraph->SetShowAppliedResponse(true);
    txEqGraph->setToolTip("<qt>Drag a numbered point up or down to set that band. The line is the shape the equaliser really applies: it runs straight from band to band in Hz, so it bows on this scale, and falls away steeply beyond the end bands.</qt>");
    eqLayout->addWidget(eqBandsRow);
    auto* txEqStyleView = new EqStyleWidget(eqGroup);
    txEqStyleView->SetFrequencies(txEqFreqs);
    txEqStyleView->SetSpins(std::vector<QDoubleSpinBox*>(_mainWindow->_txEqGainSpins.begin(), _mainWindow->_txEqGainSpins.end()));
    eqLayout->addWidget(txEqStyleView);
    auto applyTxEqStyle = [txEqStyleCombo, txEqStyleView, txEqGraph, eqBandsRow]() {
        const int choice = txEqStyleCombo->currentData().toInt();
        const bool classic = choice == 0;
        txEqGraph->setVisible(classic);
        eqBandsRow->setVisible(classic);
        txEqStyleView->setVisible(!classic);
        if (!classic) txEqStyleView->SetStyle(static_cast<EqStyleWidget::Style>(choice - 1));
    };
    connect(txEqGradientCheck, &QCheckBox::toggled, txEqStyleView, &EqStyleWidget::SetGradientFills);
    txEqStyleView->SetGradientFills(txEqGradientCheck->isChecked());
    connect(txEqAnimateCheck, &QCheckBox::toggled, txEqStyleView, &EqStyleWidget::SetAnimate);
    txEqStyleView->SetLevelSource([mw = _mainWindow] { return mw->_txBandLevels.LevelsDb(); }, [mw = _mainWindow](bool on) { mw->_txBandLevelsWanted.store(on); });
    txEqStyleView->SetAnimate(txEqAnimateCheck->isChecked());
    connect(txEqStyleCombo, &QComboBox::currentIndexChanged, eqGroup, [applyTxEqStyle](int) { applyTxEqStyle(); });
    applyTxEqStyle();
    // Right-click on the TX Graphic EQ (docked or floating): the graphics to choose from, listed in the menu. Looks only - nothing about the transmit audio.
    OfferHudInOptionsMenu(eqGroup, "txeq");
    EnableWindowOptionsMenu(eqGroup, {false, {},
        {{"Gradient fills", [p = QPointer<QWidget>(txEqGradientCheck)]() -> QWidget* { return p; }},
         {"Animate", [p = QPointer<QWidget>(txEqAnimateCheck)]() -> QWidget* { return p; }}},
        false,
        {{"TX EQ graphic", [p = QPointer<QWidget>(txEqStyleCombo)]() -> QWidget* { return p; }}}});
    processingLayout->addWidget(eqGroup);
    eqGroup->setTitle("TX Graphic EQ"); // read by AddFloatToggle as the floating window's caption, cleared right after
    _txEqFloatButton = AddFloatToggle(this, eqGroup, processingLayout, 0, "txEqFloatWindow/geometry");
    eqGroup->setTitle(QString()); // no heading text on the box itself (user, 2026-10-16)
    eqGroup->setStyleSheet(kThinGroupBoxStyle); // thin border, like the Voice Keyer's and the RX EQ's
    eqLayout->setContentsMargins(4, 4, 4, 4);

    // --- CFC ---
    auto* cfcGroup = new QGroupBox("CFC", processingTab);
    auto* cfcLayout = new QVBoxLayout(cfcGroup);

    auto* cfcTopRow = new QWidget(cfcGroup);
    auto* cfcTopLayout = new QHBoxLayout(cfcTopRow);
    cfcTopLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_cfcCheck = new QCheckBox("Enable", cfcGroup);
    // Default flipped OFF, checkbox unlocked, 2026-08-27 - see
    // _levelerCheck's own remarks (BuildDspTab's TX tab) for the full
    // reasoning (dropping the reference implementation's "SSB 3.3k CFC" profile as this app's
    // TX audio reference, matching another SDR project's own "ship-no-setters"/
    // WDSP-defaults posture, after tracing the persistent IMD3 floor to
    // compression itself, not a mistuned parameter).
    _mainWindow->_cfcCheck->setChecked(false);
    connect(_mainWindow->_cfcCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnCfcSettingsChanged);
    PersistCheck(_mainWindow->_cfcCheck, "cfc/enabled");
    cfcTopLayout->addWidget(_mainWindow->_cfcCheck);
    _mainWindow->_cfcPostEqCheck = new QCheckBox("Post-EQ", cfcGroup);
    _mainWindow->_cfcPostEqCheck->setChecked(false); // off on a fresh install (user, 2026-10-12)
    _mainWindow->_cfcPostEqCheck->setEnabled(false);
    connect(_mainWindow->_cfcPostEqCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnCfcSettingsChanged);
    PersistCheck(_mainWindow->_cfcPostEqCheck, "cfc/postEqEnabled");
    cfcTopLayout->addWidget(_mainWindow->_cfcPostEqCheck);
    cfcTopLayout->addWidget(new QLabel("Precomp:", cfcGroup));
    _mainWindow->_cfcPrecompSpin = new QDoubleSpinBox(cfcGroup);
    _mainWindow->_cfcPrecompSpin->setRange(-20.0, 20.0);
    _mainWindow->_cfcPrecompSpin->setSuffix(" dB");
    _mainWindow->_cfcPrecompSpin->setValue(0.0); // zero on a fresh install (user, 2026-10-12)
    _mainWindow->_cfcPrecompSpin->setEnabled(false);
    connect(_mainWindow->_cfcPrecompSpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnCfcSettingsChanged);
    PersistDoubleSpin(_mainWindow->_cfcPrecompSpin, "cfc/precompDb");
    cfcTopLayout->addWidget(_mainWindow->_cfcPrecompSpin);
    cfcTopLayout->addWidget(new QLabel("PrePeq:", cfcGroup));
    _mainWindow->_cfcPrePeqSpin = new QDoubleSpinBox(cfcGroup);
    _mainWindow->_cfcPrePeqSpin->setRange(-20.0, 20.0);
    _mainWindow->_cfcPrePeqSpin->setSuffix(" dB");
    _mainWindow->_cfcPrePeqSpin->setValue(0.0); // zero on a fresh install (user, 2026-10-12)
    _mainWindow->_cfcPrePeqSpin->setEnabled(false);
    connect(_mainWindow->_cfcPrePeqSpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnCfcSettingsChanged);
    PersistDoubleSpin(_mainWindow->_cfcPrePeqSpin, "cfc/prePeqDb");
    cfcTopLayout->addWidget(_mainWindow->_cfcPrePeqSpin);
    cfcTopLayout->addStretch();
    cfcLayout->addWidget(cfcTopRow);

    // The node table itself is built here (so every widget MainWindow's
    // own OnCfcSettingsChanged reads exists as soon as SettingsWindow does
    // - see this class's own header remarks) but NOT added to this tab's
    // own layout - it's only ever shown inside the separate CfcConfigWindow
    // popup. Parented to `this`
    // for now (an ordinary hidden child widget - Qt is fine with a
    // constructed-but-unlaid-out widget) - CfcConfigWindow reparents it
    // into its own layout the first time it's opened.
    _mainWindow->_cfcTable = new QWidget(this);
    // Parented directly to this QDialog (not to any laid-out tab) since
    // it's only ever really shown inside CfcConfigWindow - see this
    // method's own remarks above. A widget with a parent but no layout
    // still renders itself at its own sizeHint position (0,0 by default),
    // floating on top of whatever tab is currently visible - hide() here
    // keeps it invisible until CfcConfigWindow explicitly reparents AND
    // re-shows it (see CfcConfigWindow::BuildUi's own remarks).
    _mainWindow->_cfcTable->hide();
    for (int row = 0; row < MainWindow::CfcNodeCount; row++) {
        auto* freqSpin = new QDoubleSpinBox(_mainWindow->_cfcTable);
        freqSpin->setRange(20.0, 20000.0);
        freqSpin->setValue(kCfcDefaultFrequenciesHz[row]);
        freqSpin->setEnabled(false);
        connect(freqSpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnCfcSettingsChanged);
        PersistDoubleSpin(freqSpin, QString("cfc/freq%1").arg(row));
        _mainWindow->_cfcFreqSpins[row] = freqSpin;

        auto* compSpin = new QDoubleSpinBox(_mainWindow->_cfcTable);
        compSpin->setRange(0.0, 40.0); // WDSP itself clamps compressor gain to >= 0
        compSpin->setValue(kCfcDefaultCompDb[row]);
        compSpin->setEnabled(false);
        connect(compSpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnCfcSettingsChanged);
        PersistDoubleSpin(compSpin, QString("cfc/comp%1").arg(row));
        _mainWindow->_cfcCompSpins[row] = compSpin;

        auto* postEqSpin = new QDoubleSpinBox(_mainWindow->_cfcTable);
        postEqSpin->setRange(-20.0, 20.0); // post-EQ gain is unclamped natively - kept to a sane operator range here
        postEqSpin->setValue(kCfcDefaultPostEqDb[row]);
        postEqSpin->setEnabled(false);
        connect(postEqSpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnCfcSettingsChanged);
        PersistDoubleSpin(postEqSpin, QString("cfc/postEq%1").arg(row));
        _mainWindow->_cfcPostEqSpins[row] = postEqSpin;

        auto* weightSpin = new QDoubleSpinBox(_mainWindow->_cfcTable);
        weightSpin->setRange(0.1, 20.0);
        weightSpin->setValue(kCfcDefaultWeight);
        weightSpin->setEnabled(false);
        connect(weightSpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnCfcSettingsChanged);
        PersistDoubleSpin(weightSpin, QString("cfc/weight%1").arg(row));
        _mainWindow->_cfcWeightSpins[row] = weightSpin;
    }

    auto* configureButton = new QPushButton("Configure Curve...", cfcGroup);
    connect(configureButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow] { mw->ShowCfcConfigWindow(); });
    cfcLayout->addWidget(configureButton);

    processingLayout->addWidget(cfcGroup);

    // --- DEXP ---
    auto* dexpGroup = new QGroupBox("DEXP", processingTab);
    auto* dexpForm = new QFormLayout(dexpGroup);

    _mainWindow->_dexpCheck = new QCheckBox(dexpGroup);
    _mainWindow->_dexpCheck->setChecked(kDexpDefaultEnabled);
    _mainWindow->_dexpCheck->setEnabled(false);
    connect(_mainWindow->_dexpCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnDexpSettingsChanged);
    PersistCheck(_mainWindow->_dexpCheck, "dexp/enabled");
    dexpForm->addRow("Enable:", _mainWindow->_dexpCheck);

    _mainWindow->_dexpThresholdSpin = new QDoubleSpinBox(dexpGroup);
    _mainWindow->_dexpThresholdSpin->setRange(0.0, 1.0);
    _mainWindow->_dexpThresholdSpin->setDecimals(3);
    _mainWindow->_dexpThresholdSpin->setSingleStep(0.005);
    _mainWindow->_dexpThresholdSpin->setValue(kDexpDefaultAttackThreshold);
    _mainWindow->_dexpThresholdSpin->setEnabled(false);
    connect(_mainWindow->_dexpThresholdSpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnDexpSettingsChanged);
    PersistDoubleSpin(_mainWindow->_dexpThresholdSpin, "dexp/attackThreshold");
    dexpForm->addRow("Attack threshold (linear):", _mainWindow->_dexpThresholdSpin);

    _mainWindow->_dexpRatioSpin = new QDoubleSpinBox(dexpGroup);
    _mainWindow->_dexpRatioSpin->setRange(1.0, 30.0);
    _mainWindow->_dexpRatioSpin->setSuffix(":1");
    _mainWindow->_dexpRatioSpin->setValue(kDexpDefaultExpansionRatio);
    _mainWindow->_dexpRatioSpin->setEnabled(false);
    connect(_mainWindow->_dexpRatioSpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnDexpSettingsChanged);
    PersistDoubleSpin(_mainWindow->_dexpRatioSpin, "dexp/expansionRatio");
    dexpForm->addRow("Expansion ratio:", _mainWindow->_dexpRatioSpin);

    _mainWindow->_dexpHysteresisSpin = new QDoubleSpinBox(dexpGroup);
    _mainWindow->_dexpHysteresisSpin->setRange(0.0, 1.0);
    _mainWindow->_dexpHysteresisSpin->setDecimals(3);
    _mainWindow->_dexpHysteresisSpin->setSingleStep(0.01);
    _mainWindow->_dexpHysteresisSpin->setValue(kDexpDefaultHysteresisRatio);
    _mainWindow->_dexpHysteresisSpin->setEnabled(false);
    connect(_mainWindow->_dexpHysteresisSpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnDexpSettingsChanged);
    PersistDoubleSpin(_mainWindow->_dexpHysteresisSpin, "dexp/hysteresisRatio");
    dexpForm->addRow("Hysteresis ratio:", _mainWindow->_dexpHysteresisSpin);

    auto* dexpTimesRow = new QWidget(dexpGroup);
    auto* dexpTimesLayout = new QHBoxLayout(dexpTimesRow);
    dexpTimesLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_dexpAttackSpin = new QSpinBox(dexpGroup);
    _mainWindow->_dexpAttackSpin->setRange(2, 100);
    _mainWindow->_dexpAttackSpin->setSuffix(" ms atk");
    _mainWindow->_dexpAttackSpin->setValue(static_cast<int>(kDexpDefaultAttackMs));
    _mainWindow->_dexpAttackSpin->setEnabled(false);
    connect(_mainWindow->_dexpAttackSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnDexpSettingsChanged);
    PersistSpin(_mainWindow->_dexpAttackSpin, "dexp/attackMs");
    dexpTimesLayout->addWidget(_mainWindow->_dexpAttackSpin);
    _mainWindow->_dexpReleaseSpin = new QSpinBox(dexpGroup);
    _mainWindow->_dexpReleaseSpin->setRange(2, 999);
    _mainWindow->_dexpReleaseSpin->setSuffix(" ms rel");
    _mainWindow->_dexpReleaseSpin->setValue(static_cast<int>(kDexpDefaultReleaseMs));
    _mainWindow->_dexpReleaseSpin->setEnabled(false);
    connect(_mainWindow->_dexpReleaseSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnDexpSettingsChanged);
    PersistSpin(_mainWindow->_dexpReleaseSpin, "dexp/releaseMs");
    dexpTimesLayout->addWidget(_mainWindow->_dexpReleaseSpin);
    _mainWindow->_dexpHoldSpin = new QSpinBox(dexpGroup);
    _mainWindow->_dexpHoldSpin->setRange(0, 2000);
    _mainWindow->_dexpHoldSpin->setSuffix(" ms hold");
    _mainWindow->_dexpHoldSpin->setValue(static_cast<int>(kDexpDefaultHoldMs));
    _mainWindow->_dexpHoldSpin->setEnabled(false);
    connect(_mainWindow->_dexpHoldSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnDexpSettingsChanged);
    PersistSpin(_mainWindow->_dexpHoldSpin, "dexp/holdMs");
    dexpTimesLayout->addWidget(_mainWindow->_dexpHoldSpin);
    _mainWindow->_dexpTauSpin = new QSpinBox(dexpGroup);
    _mainWindow->_dexpTauSpin->setRange(1, 100);
    _mainWindow->_dexpTauSpin->setSuffix(" ms tau");
    _mainWindow->_dexpTauSpin->setValue(static_cast<int>(kDexpDefaultDetectorTauMs));
    _mainWindow->_dexpTauSpin->setEnabled(false);
    connect(_mainWindow->_dexpTauSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnDexpSettingsChanged);
    PersistSpin(_mainWindow->_dexpTauSpin, "dexp/tauMs");
    dexpTimesLayout->addWidget(_mainWindow->_dexpTauSpin);
    dexpForm->addRow("Timing:", dexpTimesRow);

    auto* dexpFilterRow = new QWidget(dexpGroup);
    auto* dexpFilterLayout = new QHBoxLayout(dexpFilterRow);
    dexpFilterLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_dexpFilterCheck = new QCheckBox("Detector filter", dexpGroup);
    _mainWindow->_dexpFilterCheck->setChecked(kDexpDefaultFilterEnabled);
    _mainWindow->_dexpFilterCheck->setEnabled(false);
    connect(_mainWindow->_dexpFilterCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnDexpSettingsChanged);
    PersistCheck(_mainWindow->_dexpFilterCheck, "dexp/filterEnabled");
    dexpFilterLayout->addWidget(_mainWindow->_dexpFilterCheck);
    _mainWindow->_dexpFilterLowSpin = new QSpinBox(dexpGroup);
    _mainWindow->_dexpFilterLowSpin->setRange(50, 20000);
    _mainWindow->_dexpFilterLowSpin->setSuffix(" Hz lo");
    _mainWindow->_dexpFilterLowSpin->setValue(static_cast<int>(kDexpDefaultFilterLowHz));
    _mainWindow->_dexpFilterLowSpin->setEnabled(false);
    connect(_mainWindow->_dexpFilterLowSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnDexpSettingsChanged);
    PersistSpin(_mainWindow->_dexpFilterLowSpin, "dexp/filterLowHz");
    dexpFilterLayout->addWidget(_mainWindow->_dexpFilterLowSpin);
    _mainWindow->_dexpFilterHighSpin = new QSpinBox(dexpGroup);
    _mainWindow->_dexpFilterHighSpin->setRange(50, 20000);
    _mainWindow->_dexpFilterHighSpin->setSuffix(" Hz hi");
    _mainWindow->_dexpFilterHighSpin->setValue(static_cast<int>(kDexpDefaultFilterHighHz));
    _mainWindow->_dexpFilterHighSpin->setEnabled(false);
    connect(_mainWindow->_dexpFilterHighSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnDexpSettingsChanged);
    PersistSpin(_mainWindow->_dexpFilterHighSpin, "dexp/filterHighHz");
    dexpFilterLayout->addWidget(_mainWindow->_dexpFilterHighSpin);
    // Keep lo <= hi: moving one past the other drags the other along (the second pass sees a valid pair and stops).
    connect(_mainWindow->_dexpFilterLowSpin, &QSpinBox::valueChanged, _mainWindow, [mw = _mainWindow](int lo) {
        if (lo > mw->_dexpFilterHighSpin->value()) mw->_dexpFilterHighSpin->setValue(lo);
    });
    connect(_mainWindow->_dexpFilterHighSpin, &QSpinBox::valueChanged, _mainWindow, [mw = _mainWindow](int hi) {
        if (hi < mw->_dexpFilterLowSpin->value()) mw->_dexpFilterLowSpin->setValue(hi);
    });
    dexpForm->addRow("Detector:", dexpFilterRow);

    auto* dexpLookAheadRow = new QWidget(dexpGroup);
    auto* dexpLookAheadLayout = new QHBoxLayout(dexpLookAheadRow);
    dexpLookAheadLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_dexpLookAheadCheck = new QCheckBox(dexpGroup);
    _mainWindow->_dexpLookAheadCheck->setChecked(kDexpDefaultLookAheadEnabled);
    _mainWindow->_dexpLookAheadCheck->setEnabled(false);
    connect(_mainWindow->_dexpLookAheadCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnDexpSettingsChanged);
    PersistCheck(_mainWindow->_dexpLookAheadCheck, "dexp/lookAheadEnabled");
    dexpLookAheadLayout->addWidget(_mainWindow->_dexpLookAheadCheck);
    _mainWindow->_dexpLookAheadSpin = new QSpinBox(dexpGroup);
    _mainWindow->_dexpLookAheadSpin->setRange(0, 999);
    _mainWindow->_dexpLookAheadSpin->setSuffix(" ms");
    _mainWindow->_dexpLookAheadSpin->setValue(static_cast<int>(kDexpDefaultLookAheadMs));
    _mainWindow->_dexpLookAheadSpin->setEnabled(false);
    connect(_mainWindow->_dexpLookAheadSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnDexpSettingsChanged);
    PersistSpin(_mainWindow->_dexpLookAheadSpin, "dexp/lookAheadMs");
    dexpLookAheadLayout->addWidget(_mainWindow->_dexpLookAheadSpin);
    dexpForm->addRow("Look-ahead:", dexpLookAheadRow);

    _mainWindow->_dexpPeakBar = new MeterWidget(dexpGroup);
    _mainWindow->_dexpPeakBar->SetLabel("Gate");
    _mainWindow->_dexpPeakBar->SetRange(0.0, 0.5); // linear amplitude, not dB - see OnMeterTick's own remarks
    _mainWindow->_dexpPeakBar->SetValueFormat("%.3f");
    dexpForm->addRow("Detector level:", _mainWindow->_dexpPeakBar);
    processingLayout->addWidget(dexpGroup);

    // voice finishing - folded in from its own former standalone tab,
    // 2026-09-11 (user: "move tx studio tab into the tx processing
    // tab") - see BuildTxFinishTab's own remarks for why this is a
    // placement change only, not a merge of the two actual processing
    // chains (voice finishing stays independently toggled via its own Enable
    // checkbox, untouched).
    processingLayout->addStretch();

    // Scrollable, 2026-09-11 (user: "add scroll bars to any of that
    // tabs that require it") - voice finishing's own nested 6-sub-tab widget
    // pushed this well past a single screen's height.
    auto* processingScroll = new QScrollArea(tabs);
    processingTab->setMaximumWidth(760);
    processingScroll->setWidget(processingTab);
    processingScroll->setWidgetResizable(true);
    tabs->addTab(processingScroll, "TX Processing");
    _mainWindow->_txProcessingSettingsTabPage = processingScroll;

    // Voice finishing has a page of its own, next to TX Processing: that page had grown very long.
    auto* finishPage = new QWidget(tabs);
    auto* finishPageLayout = new QVBoxLayout(finishPage);
    finishPageLayout->addWidget(BuildTxFinishTab(finishPage));
    finishPageLayout->addStretch();
    auto* finishScroll = new QScrollArea(tabs);
    finishPage->setMaximumWidth(760);
    finishScroll->setWidget(finishPage);
    finishScroll->setWidgetResizable(true);
    tabs->addTab(finishScroll, "Voice finishing");
    _mainWindow->_txFinishSettingsTabPage = finishScroll;
}

QGroupBox* SettingsWindow::BuildTxFinishTab(QWidget* parent) {
    // Folded into the TX Processing tab as one titled QGroupBox,
    // 2026-09-11 (user: "move tx studio tab into the tx processing
    // tab") - was its own top-level tab before, alongside TX
    // Processing's own Graphic EQ/CFC/DEXP sections (the OLDER,
    // profile-based TX audio chain - voice finishing is a separate, newer,
    // independently-toggled chain with its own Enable checkbox, kept
    // deliberately distinct in phase 5 - see BuildTxProcessingTab's own
    // remarks for that reasoning, which still holds: this is a
    // placement/findability change only, not a merge of the two actual
    // processing chains, which remain functionally separate). `finishGroup`
    // itself IS the group now (was a bare QWidget) - the nested
    // `finishTabs` QTabWidget (Gate/Parametric EQ/De-esser/
    // Auto-Leveler/Multiband Comp/Reverb) and every control inside it are
    // untouched verbatim.
    auto* finishGroup = new QGroupBox("Voice finishing", parent);
    auto* finishLayout = new QVBoxLayout(finishGroup);

    // Settings of the removed Studio stages (gate, parametric EQ, auto-leveler, multiband compressor) are cleared away (2026-10-09).
    {
        QSettings old;
        for (const char* key : {"txstudio/enabled", "txstudio/gate", "txstudio/eq", "txstudio/leveler", "txstudio/comp"}) old.remove(key);
    }

    auto* finishTabs = new QTabWidget(finishGroup);
    finishLayout->addWidget(finishTabs);

    // --- De-esser ---
    auto* deesserTab = new QWidget(finishTabs);
    auto* deesserForm = new QFormLayout(deesserTab);
    _mainWindow->_txFinishDeesserEnabledCheck = new QCheckBox("Enable", deesserTab);
    connect(_mainWindow->_txFinishDeesserEnabledCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnTxFinishSettingsChanged);
    PersistCheck(_mainWindow->_txFinishDeesserEnabledCheck, "txstudio/deesser/enabled");
    deesserForm->addRow(_mainWindow->_txFinishDeesserEnabledCheck);
    _mainWindow->_txFinishDeesserFreqSpin = new QDoubleSpinBox(deesserTab);
    _mainWindow->_txFinishDeesserFreqSpin->setRange(2000.0, 12000.0);
    _mainWindow->_txFinishDeesserFreqSpin->setSuffix(" Hz");
    _mainWindow->_txFinishDeesserFreqSpin->setValue(6500.0);
    connect(_mainWindow->_txFinishDeesserFreqSpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnTxFinishSettingsChanged);
    PersistDoubleSpin(_mainWindow->_txFinishDeesserFreqSpin, "txstudio/deesser/freqHz");
    deesserForm->addRow("Sibilance Freq:", _mainWindow->_txFinishDeesserFreqSpin);
    _mainWindow->_txFinishDeesserThresholdSpin = new QDoubleSpinBox(deesserTab);
    _mainWindow->_txFinishDeesserThresholdSpin->setRange(-60.0, 0.0);
    _mainWindow->_txFinishDeesserThresholdSpin->setSuffix(" dB");
    _mainWindow->_txFinishDeesserThresholdSpin->setValue(-24.0);
    connect(_mainWindow->_txFinishDeesserThresholdSpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnTxFinishSettingsChanged);
    PersistDoubleSpin(_mainWindow->_txFinishDeesserThresholdSpin, "txstudio/deesser/thresholdDb");
    deesserForm->addRow("Threshold:", _mainWindow->_txFinishDeesserThresholdSpin);
    _mainWindow->_txFinishDeesserRatioSpin = new QDoubleSpinBox(deesserTab);
    _mainWindow->_txFinishDeesserRatioSpin->setRange(1.0, 20.0);
    _mainWindow->_txFinishDeesserRatioSpin->setDecimals(1);
    _mainWindow->_txFinishDeesserRatioSpin->setValue(4.0);
    connect(_mainWindow->_txFinishDeesserRatioSpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnTxFinishSettingsChanged);
    PersistDoubleSpin(_mainWindow->_txFinishDeesserRatioSpin, "txstudio/deesser/ratio");
    deesserForm->addRow("Ratio:", _mainWindow->_txFinishDeesserRatioSpin);
    _mainWindow->_txFinishDeesserMeter = new MeterWidget(deesserTab);
    _mainWindow->_txFinishDeesserMeter->SetLabel("De-ess GR");
    _mainWindow->_txFinishDeesserMeter->SetRange(0.0, 20.0);
    _mainWindow->_txFinishDeesserMeter->SetValueFormat("%.1f dB");
    deesserForm->addRow("Gain Reduction:", _mainWindow->_txFinishDeesserMeter);
    auto* deesserMeters = new QPushButton("Effect meters...", deesserTab);
    connect(deesserMeters, &QPushButton::clicked, _mainWindow, [mw = _mainWindow] { mw->ShowEffectMeters(); });
    deesserForm->addRow(deesserMeters);
    finishTabs->addTab(deesserTab, "De-esser");

    // --- Exciter ---
    {
        auto* tab = new QWidget(finishTabs);
        auto* form = new QFormLayout(tab);
        auto* about = new QLabel("Adds brightness and bite to your voice by making new harmonics. Start with a little. A narrow transmit filter "
                                 "cuts off harmonics above its top edge.", tab);
        about->setWordWrap(true);
        form->addRow(about);
        auto* enable = new QCheckBox("Enable", tab);
        enable->setToolTip("Turns the exciter on.");
        _mainWindow->_txFinishExciterEnabledCheck = enable;
        connect(enable, &QCheckBox::toggled, _mainWindow, &MainWindow::OnTxFinishSettingsChanged);
        PersistCheck(enable, "txstudio/exciter/enabled");
        form->addRow(enable);
        const auto row = [&](const QString& label, const char* key, double low, double high, double value, const QString& suffix, const QString& tip) {
            auto* spin = new QDoubleSpinBox(tab);
            spin->setRange(low, high);
            spin->setDecimals(0);
            spin->setSuffix(suffix);
            spin->setValue(value);
            spin->setToolTip(tip);
            connect(spin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnTxFinishSettingsChanged);
            PersistDoubleSpin(spin, key);
            form->addRow(label, spin);
            return spin;
        };
        _mainWindow->_txFinishExciterFreqSpin = row("From:", "txstudio/exciter/freqHz", 500, 4000, 1500, " Hz",
                                                    "The part of your voice above this makes the new harmonics.");
        _mainWindow->_txFinishExciterFreqSpin->setSingleStep(100);
        _mainWindow->_txFinishExciterDriveSpin = row("Drive:", "txstudio/exciter/drive", 1, 20, 6, "", "Higher makes more harmonics and a harder edge.");
        _mainWindow->_txFinishExciterMixSpin = row("Amount:", "txstudio/exciter/mixPercent", 0, 100, 25, " %", "How much of the effect is added to your voice.");
        finishTabs->addTab(tab, "Exciter");
    }

    // --- Plate Reverb ---
    auto* reverbTab = new QWidget(finishTabs);
    auto* reverbForm = new QFormLayout(reverbTab);
    _mainWindow->_txFinishReverbEnabledCheck = new QCheckBox("Enable", reverbTab);
    connect(_mainWindow->_txFinishReverbEnabledCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnTxFinishSettingsChanged);
    PersistCheck(_mainWindow->_txFinishReverbEnabledCheck, "txstudio/reverb/enabled");
    reverbForm->addRow(_mainWindow->_txFinishReverbEnabledCheck);
    _mainWindow->_txFinishReverbDampingSpin = new QDoubleSpinBox(reverbTab);
    _mainWindow->_txFinishReverbDampingSpin->setRange(0.0, 1.0);
    _mainWindow->_txFinishReverbDampingSpin->setDecimals(2);
    _mainWindow->_txFinishReverbDampingSpin->setSingleStep(0.05);
    _mainWindow->_txFinishReverbDampingSpin->setValue(0.5);
    connect(_mainWindow->_txFinishReverbDampingSpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnTxFinishSettingsChanged);
    PersistDoubleSpin(_mainWindow->_txFinishReverbDampingSpin, "txstudio/reverb/damping");
    reverbForm->addRow("Damping:", _mainWindow->_txFinishReverbDampingSpin);
    _mainWindow->_txFinishReverbDecaySpin = new QDoubleSpinBox(reverbTab);
    _mainWindow->_txFinishReverbDecaySpin->setRange(0.0, 1.0);
    _mainWindow->_txFinishReverbDecaySpin->setDecimals(2);
    _mainWindow->_txFinishReverbDecaySpin->setSingleStep(0.05);
    _mainWindow->_txFinishReverbDecaySpin->setValue(0.5);
    connect(_mainWindow->_txFinishReverbDecaySpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnTxFinishSettingsChanged);
    PersistDoubleSpin(_mainWindow->_txFinishReverbDecaySpin, "txstudio/reverb/decay");
    reverbForm->addRow("Decay:", _mainWindow->_txFinishReverbDecaySpin);
    _mainWindow->_txFinishReverbMixSpin = new QDoubleSpinBox(reverbTab);
    _mainWindow->_txFinishReverbMixSpin->setRange(0.0, 1.0);
    _mainWindow->_txFinishReverbMixSpin->setDecimals(2);
    _mainWindow->_txFinishReverbMixSpin->setSingleStep(0.05);
    _mainWindow->_txFinishReverbMixSpin->setValue(0.15);
    connect(_mainWindow->_txFinishReverbMixSpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnTxFinishSettingsChanged);
    PersistDoubleSpin(_mainWindow->_txFinishReverbMixSpin, "txstudio/reverb/mix");
    reverbForm->addRow("Mix:", _mainWindow->_txFinishReverbMixSpin);
    _mainWindow->_txFinishReverbPredelaySpin = new QDoubleSpinBox(reverbTab);
    _mainWindow->_txFinishReverbPredelaySpin->setRange(0.0, 100.0);
    _mainWindow->_txFinishReverbPredelaySpin->setSuffix(" ms");
    _mainWindow->_txFinishReverbPredelaySpin->setValue(10.0);
    connect(_mainWindow->_txFinishReverbPredelaySpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnTxFinishSettingsChanged);
    PersistDoubleSpin(_mainWindow->_txFinishReverbPredelaySpin, "txstudio/reverb/predelayMs");
    reverbForm->addRow("Predelay:", _mainWindow->_txFinishReverbPredelaySpin);
    auto* reverbMeters = new QPushButton("Effect meters...", reverbTab);
    connect(reverbMeters, &QPushButton::clicked, _mainWindow, [mw = _mainWindow] { mw->ShowEffectMeters(); });
    reverbForm->addRow(reverbMeters);
    finishTabs->addTab(reverbTab, "Reverb");

    // --- the pop filter (2026-11-22). Also set by the TX Mic Wizard's voice finishing group. (A bass cut, a presence lift and a soft clipper were left out on purpose: the Bass / Middle / Treble tone, the TX Graphic EQ and the Compressor with CESSB already do those jobs.) ---
    const auto addFinishTab = [&](const QString& title, const QString& blurb, const char* enabledKey, QCheckBox*& enabled, auto&& addRows) {
        auto* tab = new QWidget(finishTabs);
        auto* form = new QFormLayout(tab);
        auto* about = new QLabel(blurb, tab);
        about->setWordWrap(true);
        form->addRow(about);
        enabled = new QCheckBox("Enable", tab);
        connect(enabled, &QCheckBox::toggled, _mainWindow, &MainWindow::OnTxFinishSettingsChanged);
        PersistCheck(enabled, enabledKey);
        form->addRow(enabled);
        addRows(tab, form);
        finishTabs->addTab(tab, title);
    };
    const auto addSpin = [&](QWidget* tab, QFormLayout* form, const QString& label, QDoubleSpinBox*& spin, double lo, double hi, double value, double step, int decimals, const QString& suffix, const char* key, const QString& /*tip: the tooltip catalogue supplies it*/) {
        spin = new QDoubleSpinBox(tab);
        spin->setRange(lo, hi);
        spin->setDecimals(decimals);
        spin->setSingleStep(step);
        spin->setSuffix(suffix);
        spin->setValue(value);
        connect(spin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnTxFinishSettingsChanged);
        PersistDoubleSpin(spin, key);
        form->addRow(label, spin);
    };
    addFinishTab("Pop filter", "Takes the thump out of plosives (\"p\", \"b\") and breath. It only acts while the low end is much too loud, so the rest of your voice is untouched.", "txstudio/pop/enabled", _mainWindow->_txFinishPopEnabledCheck,
                 [&](QWidget* tab, QFormLayout* form) {
                     addSpin(tab, form, "Threshold:", _mainWindow->_txFinishPopThresholdSpin, -60.0, 0.0, -24.0, 1.0, 0, " dB", "txstudio/pop/thresholdDb", "The low end must be louder than this before the filter acts. A lower number catches smaller pops.");
                     addSpin(tab, form, "Depth:", _mainWindow->_txFinishPopDepthSpin, 0.0, 1.0, 0.8, 0.05, 2, "", "txstudio/pop/depth", "How hard it acts: 1 takes away the whole thump.");
                 });

    return finishGroup;
}

void SettingsWindow::BuildPureSignalTab(QTabWidget* tabs) {
    // PureSignal 3.0, 2026-08-14 - REOPENED, see
    // TxChannel::SetPureSignalControl's own header remarks
    // (wdsp_tx_channel.hpp) for the real WDSP module details and this
    // feature's current status: a real, correct control layer with no
    // feedback-RX data path behind it yet (blocked on hardware - see
    // project memory), so these controls are genuine but currently inert.
    //
    // Widgets are all constructed+connected FIRST, with every PersistX
    // call batched at the very end (NOT interleaved per-widget like most
    // other Build*Tab methods here) - deliberate, matching the real bug
    // already found and fixed in OnAutoAttenuateSettingsChanged
    // (main_window.cpp): PersistX can fire its target's changed signal
    // synchronously mid-construction if a persisted value differs from
    // the widget's fresh default, and OnPureSignalSettingsChanged reads
    // ALL seven widgets below together - the same crash class would
    // reproduce here if any PersistX ran before every sibling existed.
    auto* psTab = new QWidget(tabs);
    auto* psForm = new QFormLayout(psTab);

    auto* psHint = new QLabel(
        "PureSignal 3.0 (TX predistortion, WDSP 2.11) for the Hermes-Lite 2. Use the 'PureSignal ON' switch below, "
        "into a dummy load, to start it. Loop Delay, Mox Delay and HW Peak are the calibration settings. "
        "PureSignal is still being tested on the air.",
        psTab);
    psHint->setWordWrap(true);
    psForm->addRow(psHint);

    // Operating rules (2026-11-07): the dummy-load acknowledgement and why PureSignal cannot be armed yet. Pure logic in
    // hl2/wdsp/puresignal_control.hpp; the "feedback path" input is false until this app really receives the feedback signal.
    auto* psDummyLoad = new QCheckBox("Dummy load or antenna ready\n(needed before PureSignal can be switched on)", psTab);
    psForm->addRow(psDummyLoad);
    auto* psOn = new QCheckBox("PureSignal ON (correct my transmit signal)", psTab);
    _mainWindow->_psOnCheck = psOn;
    connect(psOn, &QCheckBox::toggled, _mainWindow, &MainWindow::SetPureSignalArmed);
    psForm->addRow(psOn);
    _mainWindow->_psLiveLabel = new QLabel("PureSignal is OFF.", psTab);
    _mainWindow->_psLiveLabel->setWordWrap(true);
    psForm->addRow(_mainWindow->_psLiveLabel);
    // Calibration (WDSP guide 6.3.20): adaptive is what PureSignal ON starts with; once calibrates and then holds that correction.
    const auto buttonRow = [psTab, psForm](const QString& label, std::initializer_list<QPushButton*> buttons) {
        auto* row = new QWidget(psTab);
        auto* layout = new QHBoxLayout(row);
        layout->setContentsMargins(0, 0, 0, 0);
        for (QPushButton* button : buttons) layout->addWidget(button);
        layout->addStretch(1);
        psForm->addRow(label, row);
    };
    auto* psOnce = new QPushButton("Calibrate once", psTab);
    connect(psOnce, &QPushButton::clicked, _mainWindow, &MainWindow::PsCalibrateOnce);
    auto* psAdaptive = new QPushButton("Keep adapting", psTab);
    connect(psAdaptive, &QPushButton::clicked, _mainWindow, &MainWindow::PsKeepAdapting);
    buttonRow("Calibration:", {psOnce, psAdaptive});
    auto* psSave = new QPushButton("Save correction...", psTab);
    connect(psSave, &QPushButton::clicked, _mainWindow, &MainWindow::PsSaveCorrectionToFile);
    auto* psLoadFile = new QPushButton("Load correction...", psTab);
    connect(psLoadFile, &QPushButton::clicked, _mainWindow, &MainWindow::PsLoadCorrectionFromFile);
    buttonRow("Correction file:", {psSave, psLoadFile});
    auto* psRemember = new QCheckBox("Remember the correction for each band", psTab);
    psRemember->setToolTip("<qt>Keeps the last correction made on each band. Switching PureSignal on then uses it at once, also after a restart, "
                           "and holds it. Press Keep adapting if your amplifier or drive level has changed: the wrong correction makes your "
                           "signal wider.</qt>");
    psRemember->setChecked(true);
    PersistCheck(psRemember, "puresignal/rememberCorrection");
    psForm->addRow(psRemember);
    _mainWindow->_psAmpView = new hl2::gui::PsAmpView(tabs);
    _mainWindow->_psSpectrumView = new hl2::gui::PsSpectrumView(tabs);
    _mainWindow->_psSpectrumView->SetSource(&_mainWindow->_psSpectrum);
    _mainWindow->_psSpectrumView->SetCorrectionAppliedProbe([mw = _mainWindow] { return mw->_tx && mw->_tx->GetPureSignalInfo()[14] != 0; });
    _mainWindow->_psSpectrumView->setMinimumHeight(260);
    connect(_mainWindow->_psSpectrumView, &hl2::gui::PsSpectrumView::correctionPauseRequested, _mainWindow, &MainWindow::SetPsCorrectionPaused);
    auto* psStatus = new QLabel(psTab);
    psStatus->setWordWrap(true);
    psForm->addRow(psStatus);
    const auto refreshPsStatus = [psDummyLoad, psStatus] {
        hl2::wdsp::ArmRequest request;   // the feedback path exists now (receivers 3 and 4, confirmed on a real HL2): what is left is the operator's part
        request.feedbackPathAvailable = true;
        request.radioConnected = true;
        request.mode = "USB";
        request.dummyLoadConfirmed = psDummyLoad->isChecked();
        psStatus->setText(QString("Status: %1\nIt stays off in DIGU, DIGL, DRM, CWL, CWU and FM. Feedback zones: below %2 low, %2 to %3 good, above %3 too high.")
                              .arg(hl2::wdsp::ArmBlockText(hl2::wdsp::CheckArm(request)))
                              .arg(hl2::wdsp::kFeedbackLowBelow)
                              .arg(hl2::wdsp::kFeedbackHotAbove));
    };
    auto* psCheckButton = new QPushButton("Run listen-only feedback check...", psTab);
    connect(psCheckButton, &QPushButton::clicked, _mainWindow, &MainWindow::StartPsFeedbackCheck);
    psForm->addRow(psCheckButton);
    connect(psDummyLoad, &QCheckBox::toggled, psTab, refreshPsStatus);
    PersistCheck(psDummyLoad, "puresignal/dummyLoadConfirmed");
    refreshPsStatus();

    _mainWindow->_puresignalLoopDelaySpin = new QDoubleSpinBox(psTab);
    _mainWindow->_puresignalLoopDelaySpin->setRange(0.0, 1000.0);
    _mainWindow->_puresignalLoopDelaySpin->setSuffix(" µs");
    _mainWindow->_puresignalLoopDelaySpin->setValue(0.0); // real WDSP construction default (calcc.c create_calcc's own loop delay param)
    connect(_mainWindow->_puresignalLoopDelaySpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnPureSignalSettingsChanged);
    psForm->addRow("Loop Delay:", _mainWindow->_puresignalLoopDelaySpin);

    _mainWindow->_puresignalMoxDelaySpin = new QDoubleSpinBox(psTab);
    _mainWindow->_puresignalMoxDelaySpin->setRange(0.0, 500.0);
    _mainWindow->_puresignalMoxDelaySpin->setSuffix(" ms");
    _mainWindow->_puresignalMoxDelaySpin->setValue(200.0);
    connect(_mainWindow->_puresignalMoxDelaySpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnPureSignalSettingsChanged);
    psForm->addRow("Mox Delay:", _mainWindow->_puresignalMoxDelaySpin);

    _mainWindow->_puresignalHwPeakSpin = new QDoubleSpinBox(psTab);
    _mainWindow->_puresignalHwPeakSpin->setRange(0.0, 1.0);
    _mainWindow->_puresignalHwPeakSpin->setDecimals(3);
    _mainWindow->_puresignalHwPeakSpin->setSingleStep(0.01);
    _mainWindow->_puresignalHwPeakSpin->setValue(0.233); // real live reference HermesLite-specific PSDefaultPeak, confirmed in project memory (a project note) - NOT WDSP's own generic/ANAN-tuned default
    connect(_mainWindow->_puresignalHwPeakSpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnPureSignalSettingsChanged);
    psForm->addRow("HW Peak:", _mainWindow->_puresignalHwPeakSpin);

    _mainWindow->_puresignalFeedbackRateSpin = new QSpinBox(psTab);
    _mainWindow->_puresignalFeedbackRateSpin->setRange(8000, 192000);
    _mainWindow->_puresignalFeedbackRateSpin->setSuffix(" Hz");
    _mainWindow->_puresignalFeedbackRateSpin->setValue(48000); // placeholder pending the real feedback-RX path's own actual rate
    connect(_mainWindow->_puresignalFeedbackRateSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnPureSignalSettingsChanged);
    psForm->addRow("Feedback Rate:", _mainWindow->_puresignalFeedbackRateSpin);

    // Every widget above now exists - safe to batch every PersistX call.
    PersistDoubleSpin(_mainWindow->_puresignalLoopDelaySpin, "puresignal/loopDelayUs");
    // The default went from 100 to 200 ms (2026-12-18): a saved copy of the old default moves with it, once. Any other value is the user's.
    if (QSettings saved; !saved.value("puresignal/moxDelayMoved", false).toBool()) {
        if (saved.value("puresignal/moxDelayMs").toDouble() == 100.0) saved.remove("puresignal/moxDelayMs");
        saved.setValue("puresignal/moxDelayMoved", true);
    }
    PersistDoubleSpin(_mainWindow->_puresignalMoxDelaySpin, "puresignal/moxDelayMs");
    PersistDoubleSpin(_mainWindow->_puresignalHwPeakSpin, "puresignal/hwPeak");
    PersistSpin(_mainWindow->_puresignalFeedbackRateSpin, "puresignal/feedbackRateHz");

    // Every control here starts disabled (matches this app's own
    // established "disabled until Connect" convention) - enabled/disabled
    // alongside every other TX control in OnConnected/Disconnect.
    _mainWindow->_puresignalLoopDelaySpin->setEnabled(false);
    _mainWindow->_puresignalMoxDelaySpin->setEnabled(false);
    _mainWindow->_puresignalHwPeakSpin->setEnabled(false);
    _mainWindow->_puresignalFeedbackRateSpin->setEnabled(false);

    // Everything PureSignal is in one panel of its own (user, 2026-11-28); the Settings tab only opens it.
    _mainWindow->_psMeter = new hl2::gui::PsFeedbackMeter(tabs);
    auto* psBars = new hl2::gui::PsDistortionBars(tabs);
    connect(_mainWindow->_psSpectrumView, &hl2::gui::PsSpectrumView::reportsChanged, psBars, &hl2::gui::PsDistortionBars::SetReports);
    connect(_mainWindow->_psSpectrumView, &hl2::gui::PsSpectrumView::reportsChanged, _mainWindow->_psMeter, &hl2::gui::PsFeedbackMeter::SetReports);
    _mainWindow->_psWindow = new hl2::gui::PureSignalWindow(psTab, _mainWindow->_psMeter, _mainWindow->_psSpectrumView, psBars, _mainWindow->_psAmpView, _mainWindow);
    auto* psPage = new QWidget(tabs);
    auto* psPageLayout = new QVBoxLayout(psPage);
    auto* psPageHint = new QLabel("The PureSignal panel opens when you choose this tab. It holds all the controls and graphs, and is also in the View menu.", psPage);
    psPageHint->setWordWrap(true);
    psPageLayout->addWidget(psPageHint);
    auto* psOpen = new QPushButton("Open PureSignal panel", psPage);
    connect(psOpen, &QPushButton::clicked, _mainWindow, &MainWindow::ShowPureSignalWindow);
    psPageLayout->addWidget(psOpen, 0, Qt::AlignLeft);
    psPageLayout->addStretch(1);
    tabs->addTab(NarrowLeftAlignedPage(psPage, 620, tabs), "PureSignal");
    // The panel opens by itself when this tab is chosen (user, 2026-11-28); the button brings it back after it has been closed.
    // Opening it switches nothing on.
    new RunWhenPageShown(psPage, [mw = _mainWindow, psPage] {
        if (psPage->isVisible()) mw->ShowPureSignalWindow();
    });
}

void SettingsWindow::BuildGuiTab(QTabWidget* tabs) {
    // GUI Settings tab, 2026-08-15 (user: "can you add a tab in settings
    // for GUI" + "also add the option to show tool tips on/off") - tooltip
    // on/off + window auto-open checkboxes.
    auto* guiTab = new QWidget(tabs);
    auto* guiLayout = new QVBoxLayout(guiTab);
    QWidget* logoPageWidget = nullptr; // set where each is built (inside inner blocks); used to split this tab into pages at the end
    QWidget* homePageWidget = nullptr;


    // Top area (user, 2026-09-20), built as a grid: "Enable tooltips" on top-left, "Rendering && Performance"
    // below it, the accent/meter-style rows to the right of Rendering, and "Windows auto-open on launch" at the
    // far right level with the tooltips row. Rendering && Performance is added to this grid further down, where
    // that group is populated. Each column is a fixed-height container so its rows never stretch.
    int accentInsertAt = guiLayout->count();
    auto* topRow = new QWidget(guiTab);
    auto* topGrid = new QGridLayout(topRow);
    topGrid->setContentsMargins(0, 0, 0, 0);
    topGrid->setHorizontalSpacing(40);
    topGrid->setVerticalSpacing(8);
    auto* accentBox = new QWidget(topRow);
    auto* accentColumn = new QVBoxLayout(accentBox);
    accentColumn->setContentsMargins(0, 0, 0, 0);
    accentColumn->setSpacing(6);
    accentBox->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    auto* windowsBox = new QWidget(topRow);
    auto* windowsColumn = new QVBoxLayout(windowsBox);
    windowsColumn->setContentsMargins(0, 0, 0, 0);
    windowsBox->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    topRow->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum); // never taller than its content
    topGrid->addWidget(accentBox, 1, 1, Qt::AlignTop);
    topGrid->addWidget(windowsBox, 0, 2, 2, 1, Qt::AlignTop);
    topGrid->setColumnStretch(3, 1);
    guiLayout->insertWidget(accentInsertAt++, topRow);
    guiLayout->insertSpacing(accentInsertAt++, 12);

    // Menu/control tabs tidy-up, 2026-09-10 (user: "we will be doing mainly
    // menu and control tabs tidy up so everything flows and make things
    // easier and quicker to find and use") - this tab's ~35 individual
    // rows/boxes used to be added straight to guiLayout in construction
    // order, scattered across ~1100 lines with no visual grouping tying
    // related controls together (5 separate gradient pickers, 3 separate
    // GPU-renderer toggle pairs, and the 3D terrain tuning knobs were each
    // spread out with unrelated settings interleaved between them - see
    // project memory a project note for
    // the full before/after). These 3 group boxes are constructed once,
    // empty, here - each is added to guiLayout immediately (fixing its
    // POSITION in the tab), then populated progressively via its own
    // ...GroupLayout->addWidget() as the function continues below, calling
    // each control's construction/wiring exactly where it already lived
    // (untouched) - only the LAYOUT TARGET of each addWidget call changes,
    // matching Qt's own "layout child order = insertion order into that
    // specific layout" semantics, not C++ statement order.
    auto* colorsGroup = new QGroupBox("Colors && Gradients", guiTab);
    auto* colorsGroupLayout = new QVBoxLayout(colorsGroup);
    colorsGroupLayout->setSpacing(24);
    // 2026-09-24 (user: "position rx1 controls on the left and rx2 on right opposite each other") - each RX1/RX2 gradient
    // pair shares one row: RX1 box in the left column, RX2 box in the right column, equal widths, top-aligned.
    auto addRxPairRow = [colorsGroupLayout](QWidget* rx1Box, QWidget* rx2Box) {
        auto* row = new QHBoxLayout();
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(80);
        row->addWidget(rx1Box, 1, Qt::AlignLeft | Qt::AlignTop);
        row->addWidget(rx2Box, 1, Qt::AlignLeft | Qt::AlignTop);
        colorsGroupLayout->addLayout(row);
    };
    guiLayout->addWidget(colorsGroup);

    // Rendering && 3D Terrain groups constructed here too (so every control
    // below can target their layouts regardless of which point in this
    // function actually builds it) but NOT yet added to guiLayout - each is
    // inserted into guiLayout later, right after Floating Windows, so they
    // land in the right visual position (Qt layout child order follows
    // addWidget() call order into THAT layout, not construction order or
    // which point in this function populates a group's own child layout).
    auto* renderingGroup = new QGroupBox("Rendering && Performance", guiTab);
    auto* renderingGroupLayout = new QVBoxLayout(renderingGroup);
    auto* terrain3DGroup = new QGroupBox("RX1 3D Terrain", guiTab);
    auto* terrain3DGroupLayout = new QVBoxLayout(terrain3DGroup);
    // RX2's own 3D Terrain panel, 2026-09-24 (user: "we need the 3D terrain for RX2 also, both separate" / "give
    // rx2 the same options as rx1") - same controls as RX1's, own settings keys, sits to the right of it.
    auto* terrain3DGroup2 = new QGroupBox("RX2 3D Terrain", guiTab);
    auto* terrain3DGroupLayout2 = new QVBoxLayout(terrain3DGroup2);

    // Meters/Spectrum gradient boxes, 2026-08-15, redesigned 2026-09-03 into
    // inline named-profile boxes (user showed the reference implementation's Appearance ->
    // Gradients tab as the direct reference for "how i want the gradient
    // setup boxes in our app": title, live strip, tick labels, button row
    // right in the settings page, replacing the old combo + popup-dialog
    // pattern - see GradientBoxWidget's own header remarks). Both boxes
    // share the same CustomGradientLibrary (custom_gradient.hpp), so a
    // gradient added/edited in one is immediately selectable in the other -
    // the LibraryStructureChanged cross-wiring below (also covers the 3D
    // Terrain box, built further down this same tab) is what keeps all
    // three in sync.
    // Read the saved selection BEFORE constructing each box (rather than
    // restoring it via setCurrentIndex() afterward) so GradientBoxWidget's
    // constructor lands on the real final gradient in one step - see its
    // own header remarks for why this distinction fixed a real rendering
    // bug.
    QSettings gradientSelSettings;
    QString savedMeterGradientId = gradientSelSettings.value("gui/meterGradientSelectedId").toString();
    QString savedMeterPresetName = gradientSelSettings.value("gui/metersGradientPresetName", "Classic VU").toString();
    QString savedSpectrumGradientId = gradientSelSettings.value("gui/spectrumGradientSelectedId").toString();
    QString savedSpectrumPresetName = gradientSelSettings.value("gui/spectrumGradientPresetName", "Classic Green").toString();

    // Mode::Editable restored, 2026-09-04 (was Mode::PresetPreviewOnly since
    // 2026-09-04 earlier the same night) - GradientStripWidget was rewritten
    // (see its own header remarks) to stop using QPainter::fillRect for its
    // fill entirely, after ~6 independent fix attempts to that mechanism
    // across two sessions all painted flat instead of a real gradient. The
    // rewrite reuses the ALREADY-PROVEN-WORKING technique this app's own
    // PresetPreviewOnly boxes used (a QLabel styled with a `background:
    // qlineargradient(...)` stylesheet) instead of a second, different
    // fill mechanism.
    auto* metersGradBox = new GradientBoxWidget("Meters Gradient",
        {"Classic VU", "Dark Theme", "Light Theme", "Monochrome", "Neon", "Tron"}, GradientBoxWidget::Mode::Editable,
        savedMeterGradientId, savedMeterPresetName, guiTab);
    metersGradBox->setToolTip("<qt>The shared meter colours. The transmit, receive and amplifier meters have their own colours by default: "
                              "right-click a meter window or HUD and pick Meter colours to use this gradient instead.</qt>");
    auto* spectrumGradBox = new GradientBoxWidget("RX1 Spectrum Gradient",
        {"Classic Green", "Blue", "Fire", "Purple"}, GradientBoxWidget::Mode::Editable,
        savedSpectrumGradientId, savedSpectrumPresetName, guiTab);
    _mainWindow->_metersGradientCombo = metersGradBox->PresetCombo();
    _mainWindow->_spectrumGradientCombo = spectrumGradBox->PresetCombo();

    connect(_mainWindow->_metersGradientCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), _mainWindow, &MainWindow::OnMetersGradientChanged);
    connect(_mainWindow->_spectrumGradientCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), _mainWindow, &MainWindow::OnSpectrumGradientChanged);
    connect(metersGradBox, &GradientBoxWidget::GradientEdited, _mainWindow, &MainWindow::OnMetersGradientChanged);
    connect(spectrumGradBox, &GradientBoxWidget::GradientEdited, _mainWindow, &MainWindow::OnSpectrumGradientChanged);
    // Fire once now so qApp properties match whatever index restore just landed on.
    _mainWindow->OnMetersGradientChanged();
    _mainWindow->OnSpectrumGradientChanged();

    metersGradBox->UseCompactLayout(380); // same compact look as the other gradient boxes (user, 2026-09-20)
    // width capped by UseCompactLayout (the box's own natural width)
    colorsGroupLayout->addWidget(metersGradBox);
    spectrumGradBox->UseCompactLayout(380); // same compact look as the 3D Terrain gradient (user, 2026-09-20)
    // width capped by UseCompactLayout (the box's own natural width)

    // RX2 own Spectrum Gradient, 2026-09-22 (user: "any of the colour option tabs that rx1 has rx2 should also
    // have") - same box/persistence/live-apply shape as RX1's just above, own settings key
    // ("gui/spectrumGradientSelectedIdRx2"), reads via SpectrumWidget/OpenGLSpectrumRenderer/QRhiSpectrumRenderer's
    // own Rx2AwareProperty (falls back to RX1's value until RX2's own is set - see that method's own remarks).
    QSettings spectrumGradSettings2;
    QString savedSpectrumGradientId2 = spectrumGradSettings2.value("gui/spectrumGradientSelectedIdRx2").toString();
    QString savedSpectrumPresetName2 = spectrumGradSettings2.value("gui/spectrumGradientPresetNameRx2", "Classic Green").toString();
    auto* spectrumGradBox2 = new GradientBoxWidget("RX2 Spectrum Gradient",
        {"Classic Green", "Blue", "Fire", "Purple"}, GradientBoxWidget::Mode::Editable,
        savedSpectrumGradientId2, savedSpectrumPresetName2, guiTab);
    _mainWindow->_spectrumGradientCombo2 = spectrumGradBox2->PresetCombo();
    connect(_mainWindow->_spectrumGradientCombo2, QOverload<int>::of(&QComboBox::currentIndexChanged), _mainWindow, &MainWindow::OnSpectrumGradientChanged2);
    connect(spectrumGradBox2, &GradientBoxWidget::GradientEdited, _mainWindow, &MainWindow::OnSpectrumGradientChanged2);
    connect(spectrumGradBox2, &GradientBoxWidget::LibraryStructureChanged, spectrumGradBox, &GradientBoxWidget::RefreshFromLibrary);
    connect(spectrumGradBox, &GradientBoxWidget::LibraryStructureChanged, spectrumGradBox2, &GradientBoxWidget::RefreshFromLibrary);
    connect(spectrumGradBox2, &GradientBoxWidget::LibraryStructureChanged, metersGradBox, &GradientBoxWidget::RefreshFromLibrary);
    connect(metersGradBox, &GradientBoxWidget::LibraryStructureChanged, spectrumGradBox2, &GradientBoxWidget::RefreshFromLibrary);
    _mainWindow->OnSpectrumGradientChanged2();
    spectrumGradBox2->UseCompactLayout(380);
    // width capped by UseCompactLayout (the box's own natural width)
    addRxPairRow(spectrumGradBox, spectrumGradBox2);

    // TX spectrum own Spectrum Gradient, 2026-10-22 (user: "where is the setting to change the colour of the spectrum that shows when talking") -
    // the TX spectrum (TX Meters window / its own window) follows the RX1 colours until this is set; same box/persistence shape as RX2's.
    QSettings spectrumGradSettingsTx;
    QString savedSpectrumGradientIdTx = spectrumGradSettingsTx.value("gui/spectrumGradientSelectedIdTx").toString();
    QString savedSpectrumPresetNameTx = spectrumGradSettingsTx.value("gui/spectrumGradientPresetNameTx", "Classic Green").toString();
    auto* spectrumGradBoxTx = new GradientBoxWidget("TX Spectrum Gradient",
        {"Classic Green", "Blue", "Fire", "Purple"}, GradientBoxWidget::Mode::Editable,
        savedSpectrumGradientIdTx, savedSpectrumPresetNameTx, guiTab);
    _mainWindow->_spectrumGradientComboTx = spectrumGradBoxTx->PresetCombo();
    connect(_mainWindow->_spectrumGradientComboTx, QOverload<int>::of(&QComboBox::currentIndexChanged), _mainWindow, &MainWindow::OnSpectrumGradientChangedTx);
    connect(spectrumGradBoxTx, &GradientBoxWidget::GradientEdited, _mainWindow, &MainWindow::OnSpectrumGradientChangedTx);
    for (GradientBoxWidget* other : {spectrumGradBox, spectrumGradBox2, metersGradBox}) {
        connect(spectrumGradBoxTx, &GradientBoxWidget::LibraryStructureChanged, other, &GradientBoxWidget::RefreshFromLibrary);
        connect(other, &GradientBoxWidget::LibraryStructureChanged, spectrumGradBoxTx, &GradientBoxWidget::RefreshFromLibrary);
    }
    // Only once the user has chosen TX colours: until then the TX spectrum keeps following RX1's (the properties stay unset).
    if (spectrumGradSettingsTx.contains("gui/spectrumGradientSelectedIdTx") || spectrumGradSettingsTx.contains("gui/spectrumGradientPresetNameTx")) _mainWindow->OnSpectrumGradientChangedTx();
    spectrumGradBoxTx->UseCompactLayout(380);
    colorsGroupLayout->addWidget(spectrumGradBoxTx);


    // Accent color theme preset, 2026-09-13 (user: "can we add some themes
    // to the app" -> "a few alternate accent colors" -> "try 1") - one
    // combo, applies app-wide (every window's own shared QSS, plus every
    // custom-painted widget that reads AccentColor()/AccentLightColor()
    // directly - see theme.hpp's own AccentPreset table/remarks). Same
    // restore/live-apply convention as the gradient/meter-style combos
    // below, but the live-apply side calls MainWindow::
    // ApplyAccentColorToAllWindows (not a fixed short list) since this
    // affects literally every top-level window, not just meter-hosting ones.
    auto* accentColorRow = new QWidget(guiTab);
    auto* accentColorLayout = new QHBoxLayout(accentColorRow);
    accentColorLayout->setContentsMargins(0, 0, 0, 0);
    accentColorLayout->addWidget(new QLabel("Accent Color:", guiTab));
    _mainWindow->_accentColorCombo = new QComboBox(guiTab);
    for (int i = 0; i < kAccentPresetCount; i++) _mainWindow->_accentColorCombo->addItem(kAccentPresets[i].name);
    accentColorLayout->addWidget(_mainWindow->_accentColorCombo);
    accentColorLayout->addStretch();
    accentColumn->addWidget(accentColorRow);

    auto* styleRow = new QWidget(guiTab);
    auto* styleLayout = new QHBoxLayout(styleRow);
    styleLayout->setContentsMargins(0, 0, 0, 0);
    styleLayout->addWidget(new QLabel("Interface Style:", guiTab));
    auto* styleCombo = new QComboBox(guiTab);
    styleCombo->setAccessibleName("Interface style");
    for (const auto& style : kInterfaceStyles) styleCombo->addItem(style.name, style.id);
    styleCombo->setCurrentIndex(std::max(0, styleCombo->findData(CurrentInterfaceStyle())));
    styleCombo->setToolTip("<qt>The shape and shading of buttons, boxes and sliders everywhere. Flat: plain. Soft depth: raised, gently "
                           "shaded. Hardware rack: like a radio's front panel. Outline light: see-through rounded buttons. Taskbar: flat and compact, "
                           "like the Windows 11 taskbar, in the greys of its dark theme, with a line under what is on. Flat is the one used unless "
                           "you choose another. HUDs stay Flat under Taskbar. Each uses your accent colour.</qt>");
    connect(styleCombo, &QComboBox::currentIndexChanged, _mainWindow, [this, styleCombo](int) {
        QSettings().setValue("gui/interfaceStyle", styleCombo->currentData().toString());
        _mainWindow->OnAccentColorChanged();   // rebuilds every window's style sheet
    });
    styleLayout->addWidget(styleCombo);
    styleLayout->addStretch();
    accentColumn->addWidget(styleRow);

    QSettings accentColorSettings;
    QString savedAccentColor = accentColorSettings.value("gui/accentColorPreset", "Orange").toString();
    int accentColorIdx = _mainWindow->_accentColorCombo->findText(savedAccentColor);
    if (accentColorIdx >= 0) _mainWindow->_accentColorCombo->setCurrentIndex(accentColorIdx);
    connect(_mainWindow->_accentColorCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), _mainWindow, &MainWindow::OnAccentColorChanged);
    // No OnAccentColorChanged() fire-once call here, unlike the meter-style
    // combo just below - MainWindow::BuildUi already restores/applies the
    // persisted preset before this SettingsWindow (and thus this combo)
    // even exists (see that method's own remarks), specifically so
    // MainWindow's own very first paint never briefly flashes the wrong
    // preset. Firing again here would be a harmless no-op in practice, but
    // skipping it keeps that ordering the visibly single source of truth.

    // RX1/RX2's own INDEPENDENT accent color, 2026-09-17 (user: "add a tab
    // so each rx has the choice of accent colours") - two more combos,
    // same list/pattern as the app-wide one just above, but each only
    // affects its own RX window (chrome + VFO digits + S-meter - see
    // MainWindow::ApplyRx1AccentColor/ApplyRx2AccentColor's own remarks)
    // via its own separate settings key, not the shared
    // "gui/accentColorPreset" this same tab already reads. Default (when
    // never set) is the CURRENT global preset, so an existing install
    // sees both RX windows start out matching the app-wide color exactly
    // as before this feature, until the user actually picks something
    // different for either one.
    QString currentGlobalPreset = _mainWindow->_accentColorCombo->currentText();
    auto* rx1AccentRow = new QWidget(guiTab);
    auto* rx1AccentLayout = new QHBoxLayout(rx1AccentRow);
    rx1AccentLayout->setContentsMargins(0, 0, 0, 0);
    rx1AccentLayout->addWidget(new QLabel("RX1 Accent:", guiTab));
    _mainWindow->_rx1AccentColorCombo = new QComboBox(guiTab);
    for (int i = 0; i < kAccentPresetCount; i++) _mainWindow->_rx1AccentColorCombo->addItem(kAccentPresets[i].name);
    rx1AccentLayout->addWidget(_mainWindow->_rx1AccentColorCombo);
    rx1AccentLayout->addStretch();
    accentColumn->addWidget(rx1AccentRow);

    QString savedRx1Accent = QSettings().value("gui/accentColorPresetRx1", currentGlobalPreset).toString();
    int rx1AccentIdx = _mainWindow->_rx1AccentColorCombo->findText(savedRx1Accent);
    if (rx1AccentIdx >= 0) _mainWindow->_rx1AccentColorCombo->setCurrentIndex(rx1AccentIdx);
    connect(_mainWindow->_rx1AccentColorCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), _mainWindow, &MainWindow::OnRx1AccentColorChanged);

    auto* rx2AccentRow = new QWidget(guiTab);
    auto* rx2AccentLayout = new QHBoxLayout(rx2AccentRow);
    rx2AccentLayout->setContentsMargins(0, 0, 0, 0);
    rx2AccentLayout->addWidget(new QLabel("RX2 Accent:", guiTab));
    _mainWindow->_rx2AccentColorCombo = new QComboBox(guiTab);
    for (int i = 0; i < kAccentPresetCount; i++) _mainWindow->_rx2AccentColorCombo->addItem(kAccentPresets[i].name);
    rx2AccentLayout->addWidget(_mainWindow->_rx2AccentColorCombo);
    rx2AccentLayout->addStretch();
    accentColumn->addWidget(rx2AccentRow);

    QString savedRx2Accent = QSettings().value("gui/accentColorPresetRx2", currentGlobalPreset).toString();
    int rx2AccentIdx = _mainWindow->_rx2AccentColorCombo->findText(savedRx2Accent);
    if (rx2AccentIdx >= 0) _mainWindow->_rx2AccentColorCombo->setCurrentIndex(rx2AccentIdx);
    connect(_mainWindow->_rx2AccentColorCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), _mainWindow, &MainWindow::OnRx2AccentColorChanged);
    // No fire-once calls here either, same reasoning as the global combo's
    // own remarks just above - MainWindow::BuildUi's own ApplyRx1AccentColor/
    // ApplyRx2AccentColor calls (right after _rx1Window/_rx2Window are
    // constructed) already restored/applied both before this SettingsWindow
    // even exists.

    // Meter style picker, 2026-08-29 (user: "same style for all meters but
    // a choice of styles to select") - one combo, applies to every
    // MeterWidget instance in the app since they all share that one class.
    // Same restore/live-apply convention as the gradient combos above.
    auto* meterStyleRow = new QWidget(guiTab);
    auto* meterStyleLayout = new QHBoxLayout(meterStyleRow);
    meterStyleLayout->setContentsMargins(0, 0, 0, 0);
    meterStyleLayout->addWidget(new QLabel("Meter Style:", guiTab));
    _mainWindow->_meterStyleCombo = new QComboBox(guiTab);
    _mainWindow->_meterStyleCombo->setObjectName("meterStyleCombo");   // a right-click settings link scrolls to it
    _mainWindow->_meterStyleCombo->addItems(MeterWidget::AvailableStyles());
    meterStyleLayout->addWidget(_mainWindow->_meterStyleCombo);
    meterStyleLayout->addStretch();
    accentColumn->addWidget(meterStyleRow); // under the accent rows (user, 2026-09-20)

    QSettings meterStyleSettings;
    QString savedMeterStyle = meterStyleSettings.value("gui/meterStyle", "Bar").toString();
    int meterStyleIdx = _mainWindow->_meterStyleCombo->findText(savedMeterStyle);
    if (meterStyleIdx >= 0) _mainWindow->_meterStyleCombo->setCurrentIndex(meterStyleIdx);
    connect(_mainWindow->_meterStyleCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), _mainWindow, &MainWindow::OnMeterStyleChanged);
    _mainWindow->OnMeterStyleChanged(); // fire once so qApp property matches the restored index

    // Phase 3g: Waterfall gradient presets - same options as spectrum
    // gradient. PresetPreviewOnly, not Editable, 2026-09-03: the 2D
    // waterfall's colors are baked in the GPU compute shader itself
    // (opengl_spectrum_renderer.cpp, GetSpectrumColor()'s gradientPreset
    // uniform, 0=Green/1=Blue/2=Fire/3=Purple) with no CustomGradient stops
    // behind any of the 4 names - genuinely nothing here for the strip to
    // edit, unlike the Meters/Spectrum/3D Terrain boxes above/below, which
    // already resolve a real library gradient by Id. Box shows a static
    // preview strip (real shader colors, not guessed) instead.
    //
    // FIX (2026-08-16, still applies): two real bugs found auditing GUI-tab
    // persistence. (1) The old handler read
    // `mw->findChild<QComboBox*>()->itemText(index)` with no name filter -
    // that returns the FIRST QComboBox anywhere in MainWindow's widget tree
    // (mode combo, band combo, audio device combos, etc.), essentially
    // never this combo itself, so picking a waterfall preset applied some
    // other combo's item text instead - a live-apply bug, not just a
    // persistence one. Now captures waterfallGradCombo directly. (2)
    // PersistComboData persists a combo's itemData as an int, but these
    // rows were never given itemData (plain addItem(text)), so it always
    // read/wrote 0 - silently clobbering the correct string this handler's
    // own settings.setValue() had just saved, and never actually restoring
    // anything (findData(0) always failed). Replaced with an explicit
    // findText-based restore, and an explicit fire-once so the renderer
    // picks up the restored preset immediately instead of waiting for the
    // user to reselect it.
    QSettings waterfallGradSettings;
    QString savedWaterfallPreset = waterfallGradSettings.value("gui/waterfallGradientPreset", "Default").toString();
    QString savedWaterfallGradientId = waterfallGradSettings.value("gui/waterfallGradientSelectedId").toString();

    // Editable like the Meters/Spectrum boxes (user, 2026-09-20: "give it a colour picker like the rest of the
    // gradient panels"): the Blue/Fire/Purple/Classic Green presets were removed (user, 2026-09-20: they did nothing on the CPU waterfall); Default = the standard heat map; a library gradient selected here
    // is sent to the shader as up to 16 colour stops (OpenGLSpectrumRenderer::SetWaterfallCustomStops).
    auto* waterfallGradBox = new GradientBoxWidget("RX1 Waterfall Gradient",
        {"Default"}, GradientBoxWidget::Mode::Editable,
        savedWaterfallGradientId, savedWaterfallPreset, guiTab);
    auto* waterfallGradCombo = waterfallGradBox->PresetCombo();

    // RX1-only push, 2026-09-22 (was RX1+RX2 shared before RX2 got its own box below) - the CPU WaterfallWidget
    // property is now read via WaterfallWidget's own Rx2AwareProperty (falls back to this RX1 value until RX2's
    // own is set), so only RX1's widgets need a direct push here; RX2's own applyWaterfallGradient2 lambda below
    // handles _waterfallWidget2/_openglSpectrumWidget2 with its own selection.
    auto applyWaterfallGradient = [mw = _mainWindow, waterfallGradCombo]() {
        const QString libraryId = waterfallGradCombo->currentData().toString();
        const QString preset = waterfallGradCombo->currentText();
        QSettings settings;
        settings.setValue("gui/waterfallGradientSelectedId", libraryId);
        if (libraryId.isEmpty()) settings.setValue("gui/waterfallGradientPreset", preset);
        // The CPU waterfall (the one used on the Direct3D11 GPU backend and by default) reads this property.
        qApp->setProperty("WaterfallGradientSelectedId", libraryId);
        if (mw->_waterfallWidget) mw->_waterfallWidget->RefreshPalette();
        const CustomGradient* custom = libraryId.isEmpty() ? nullptr : CustomGradientLibrary::Instance().FindById(libraryId);
        if (OpenGLSpectrumRenderer* renderer = mw->_openglSpectrumWidget) {
            if (custom) {
                renderer->SetWaterfallCustomStops(custom->stops);
            } else {
                renderer->SetWaterfallCustomStops({});
                renderer->SetWaterfallGradientPreset(preset);
            }
        }
    };
    connect(waterfallGradCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), _mainWindow, [applyWaterfallGradient](int) { applyWaterfallGradient(); });
    connect(waterfallGradBox, &GradientBoxWidget::GradientEdited, _mainWindow, [applyWaterfallGradient]() { applyWaterfallGradient(); });
    waterfallGradBox->UseCompactLayout(380);
    // width capped by UseCompactLayout (the box's own natural width)
    colorsGroupLayout->setAlignment(waterfallGradBox, Qt::AlignLeft);
    applyWaterfallGradient(); // fire once so the renderer matches the restored selection

    // RX2 own Waterfall Gradient, 2026-09-22 (user: "any of the colour option tabs that rx1 has rx2 should also
    // have") - same box/persistence shape as RX1's just above, own settings key, pushes only to
    // _waterfallWidget2/_openglSpectrumWidget2.
    QSettings waterfallGradSettings2;
    QString savedWaterfallPreset2 = waterfallGradSettings2.value("gui/waterfallGradientPresetRx2", "Default").toString();
    QString savedWaterfallGradientId2 = waterfallGradSettings2.value("gui/waterfallGradientSelectedIdRx2").toString();
    auto* waterfallGradBox2 = new GradientBoxWidget("RX2 Waterfall Gradient",
        {"Default"}, GradientBoxWidget::Mode::Editable,
        savedWaterfallGradientId2, savedWaterfallPreset2, guiTab);
    auto* waterfallGradCombo2 = waterfallGradBox2->PresetCombo();

    auto applyWaterfallGradient2 = [mw = _mainWindow, waterfallGradCombo2]() {
        const QString libraryId = waterfallGradCombo2->currentData().toString();
        const QString preset = waterfallGradCombo2->currentText();
        QSettings settings;
        settings.setValue("gui/waterfallGradientSelectedIdRx2", libraryId);
        if (libraryId.isEmpty()) settings.setValue("gui/waterfallGradientPresetRx2", preset);
        qApp->setProperty("WaterfallGradientSelectedIdRx2", libraryId);
        if (mw->_waterfallWidget2) mw->_waterfallWidget2->RefreshPalette();
        const CustomGradient* custom = libraryId.isEmpty() ? nullptr : CustomGradientLibrary::Instance().FindById(libraryId);
        if (OpenGLSpectrumRenderer* renderer = mw->_openglSpectrumWidget2) {
            if (custom) {
                renderer->SetWaterfallCustomStops(custom->stops);
            } else {
                renderer->SetWaterfallCustomStops({});
                renderer->SetWaterfallGradientPreset(preset);
            }
        }
    };
    connect(waterfallGradCombo2, QOverload<int>::of(&QComboBox::currentIndexChanged), _mainWindow, [applyWaterfallGradient2](int) { applyWaterfallGradient2(); });
    connect(waterfallGradBox2, &GradientBoxWidget::GradientEdited, _mainWindow, [applyWaterfallGradient2]() { applyWaterfallGradient2(); });
    connect(waterfallGradBox2, &GradientBoxWidget::LibraryStructureChanged, waterfallGradBox, &GradientBoxWidget::RefreshFromLibrary);
    connect(waterfallGradBox, &GradientBoxWidget::LibraryStructureChanged, waterfallGradBox2, &GradientBoxWidget::RefreshFromLibrary);
    waterfallGradBox2->UseCompactLayout(380);
    // width capped by UseCompactLayout (the box's own natural width)
    addRxPairRow(waterfallGradBox, waterfallGradBox2);
    colorsGroupLayout->setAlignment(waterfallGradBox2, Qt::AlignLeft);
    applyWaterfallGradient2(); // fire once so the renderer matches the restored selection

    // Spectrum FPS, 2026-08-24 (user: 100Hz/HDR-capable monitor, "can we
    // take advantage of this... in the gui settings menu") - see
    // _spectrumFpsSpin's own header remarks (main_window.hpp) for why
    // this needs a reconnect rather than applying live. Range 15-100
    // covers the old default up through what a 100Hz display can show;
    // going meaningfully past 100 buys nothing since WDSP's own analyzer
    // output is the real ceiling, not the display.
    auto* spectrumFpsRow = new QWidget(guiTab);
    auto* spectrumFpsLayout = new QHBoxLayout(spectrumFpsRow);
    spectrumFpsLayout->setContentsMargins(0, 0, 0, 0);
    spectrumFpsLayout->addWidget(new QLabel("Spectrum FPS:", guiTab));
    _mainWindow->_spectrumFpsSpin = new QSpinBox(guiTab);
    _mainWindow->_spectrumFpsSpin->setRange(15, 144);
    _mainWindow->_spectrumFpsSpin->setValue(60);
    _mainWindow->_spectrumFpsSpin->setSuffix(" fps");
    PersistSpin(_mainWindow->_spectrumFpsSpin, "gui/spectrumFps");
    connect(_mainWindow->_spectrumFpsSpin, QOverload<int>::of(&QSpinBox::valueChanged), _mainWindow,
            [mw = _mainWindow](int value) { mw->_spectrumFpsAtomic.store(value); });
    _mainWindow->_spectrumFpsAtomic.store(_mainWindow->_spectrumFpsSpin->value());
    spectrumFpsLayout->addWidget(_mainWindow->_spectrumFpsSpin);
    spectrumFpsLayout->addWidget(new QLabel("(applies on next Connect)", guiTab));
    spectrumFpsLayout->addStretch();
    renderingGroupLayout->addWidget(spectrumFpsRow);

    // Right of the accent rows (user, 2026-09-20): goes into the top row's right column, not the page layout.
    // The group's own title carries the caption, so its top edge lines up with the Accent Color row.
    auto* windowsGroup = new QGroupBox("Windows auto-open on launch", guiTab);
    auto* windowsLayout = new QGridLayout(windowsGroup);
    windowsLayout->setVerticalSpacing(10); // closer rows (user, 2026-12-24; they were 36)

    // Real floating windows in this app (from MainWindow::BuildUi) - all
    // default to false since 2026-10-12 (they're constructed before SettingsWindow, so they
    // exist by the time their checkboxes restore). When user toggles a
    // checkbox, OnWindowAutoOpenToggled immediately shows/hides the window
    // (live change) and PersistCheck saves the checkbox state (persistence).
    int windowIndex = 0;
    for (const auto& windowInfo : MainWindow::AutoOpenWindows()) {
        const QString windowName = windowInfo.name;
        auto* check = new QCheckBox(windowName, guiTab);
        // Amplifier, Antenna Switch, Rotator and ATR-1000 share their "shown" key with the "Show ... panel" tick boxes in Settings > Connections > Hardware, which
        // already reopen them at start-up: this box starts as that key says and the two are kept in step (see OnWindowAutoOpenToggled).
        const bool sharedWithDevices = windowInfo.shownKey == QLatin1String("amplifierWindow/shown") || windowInfo.shownKey == QLatin1String("antennaSwitchWindow/shown") ||
                                       windowInfo.shownKey == QLatin1String("rotatorWindow/shown") || windowInfo.shownKey == QLatin1String("atr1000Window/shown");
        check->setChecked(sharedWithDevices && QSettings().value(windowInfo.shownKey, false).toBool());   // none of the others auto-open on a fresh install (user, 2026-10-12)
        _mainWindow->_windowAutoOpenChecks[windowName] = check;
        windowsLayout->addWidget(check, windowIndex / 2, windowIndex % 2);
        ++windowIndex;
        // Live show/hide on toggle, using lambda to capture windowName by value
        connect(check, &QCheckBox::toggled, _mainWindow, [_mainWindow = _mainWindow, windowName](bool checked) {
            _mainWindow->OnWindowAutoOpenToggled(windowName, checked);
        });
        if (!sharedWithDevices) PersistCheck(check, QString("gui/autoOpen_%1").arg(windowName));
    }
    windowsGroup->setLayout(windowsLayout);
    windowsColumn->addWidget(windowsGroup);

    guiLayout->addSpacing(12);
    // Rendering/3D Terrain groups take their fixed position here (see their
    // own construction remarks, top of this function, for why this is
    // where addWidget() into guiLayout itself happens even though most of
    // their content is populated by code further down). The old plain
    // "Spectrum Display:" QLabel that used to introduce this content is
    // gone - each QGroupBox's own titled border replaces it.
    topGrid->addWidget(renderingGroup, 1, 0, Qt::AlignTop); // top area, below "Enable tooltips" (user, 2026-09-20)
    {
        auto* terrainRow = new QHBoxLayout();
        terrainRow->addWidget(terrain3DGroup, 1, Qt::AlignTop);
        terrainRow->addWidget(terrain3DGroup2, 1, Qt::AlignTop);
        guiLayout->addLayout(terrainRow);
    }

    // Ultra-quality rendering toggle, 2026-08-15 (user: "HiDPI2K display mode
    // with the ultra quality rendering option" + RTX 3060 + 2K/4K monitors).
    auto* ultraQualityCheck = new QCheckBox("Ultra Quality Rendering (HiDPI)", guiTab);
    ultraQualityCheck->setChecked(true); // Default on for RTX 3060+
    connect(ultraQualityCheck, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow](bool checked) {
        if (mw->_spectrumWidget) mw->_spectrumWidget->SetUltraQuality(checked);
        if (mw->_spectrumWidget2) mw->_spectrumWidget2->SetUltraQuality(checked);
        QSettings settings;
        settings.setValue("gui/ultraQualityRendering", checked);
    });
    PersistCheck(ultraQualityCheck, "gui/ultraQualityRendering");
    renderingGroupLayout->addWidget(ultraQualityCheck);

    // Frequency readout on the spectrum (user, 2026-10-15): the big RX1/RX2 frequency display sits over the top-middle of the spectrum,
    // text only, instead of in the header row.
    auto* freqOnSpectrumCheck = new QCheckBox("Frequency readout and signal meter on the spectrum", guiTab);
    freqOnSpectrumCheck->setChecked(true);
    connect(freqOnSpectrumCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnFreqReadoutPlacementToggled);
    freqOnSpectrumCheck->setObjectName("freqOnSpectrumCheck");   // also on the RX1 / RX2 right-click menus
    PersistCheck(freqOnSpectrumCheck, "gui/freqReadoutOnSpectrum");
    renderingGroupLayout->addWidget(freqOnSpectrumCheck);

    // Top-bar button style (2026-11-22, copied from Transmission Two SDR's taskbar buttons): Connect / Disconnect, PTT, TUNE and 2-Tone as text, icon tiles or an icon with a short label.
    auto* buttonStyleRow = new QWidget(guiTab);
    auto* buttonStyleLayout = new QHBoxLayout(buttonStyleRow);
    buttonStyleLayout->setContentsMargins(0, 0, 0, 0);
    buttonStyleLayout->addWidget(new QLabel("Top-bar buttons:", buttonStyleRow));
    auto* buttonStyleCombo = new QComboBox(buttonStyleRow);
    buttonStyleCombo->addItems({"Text only", "Icon tiles", "Icon and label"});
    buttonStyleCombo->setCurrentIndex(ButtonStyle());
    buttonStyleLayout->addWidget(buttonStyleCombo);
    buttonStyleLayout->addStretch(1);
    connect(buttonStyleCombo, &QComboBox::currentIndexChanged, _mainWindow, [mw = _mainWindow](int index) {
        SetButtonStyle(index);
        mw->ApplyButtonStyle();
    });
    renderingGroupLayout->addWidget(buttonStyleRow);

    // Which artwork the icons use, and whether they are coloured (2026-11-22, user: more icon packs, imported ones are fine, and coloured icons).
    auto* iconPackRow = new QWidget(guiTab);
    auto* iconPackLayout = new QHBoxLayout(iconPackRow);
    iconPackLayout->setContentsMargins(0, 0, 0, 0);
    iconPackLayout->addWidget(new QLabel("Button icon pack:", iconPackRow));
    auto* iconPackCombo = new QComboBox(iconPackRow);
    iconPackCombo->addItems({"Drawn (built in)", "Lucide (imported)"});
    iconPackCombo->setCurrentIndex(static_cast<int>(ButtonIconPack()));
    iconPackLayout->addWidget(iconPackCombo);
    auto* iconColourCheck = new QCheckBox("Coloured icons", iconPackRow);
    iconColourCheck->setChecked(ButtonIconsColoured());
    iconPackLayout->addWidget(iconColourCheck);
    iconPackLayout->addStretch(1);
    connect(iconPackCombo, &QComboBox::currentIndexChanged, _mainWindow, [mw = _mainWindow](int index) {
        SetButtonIconPack(index == 1 ? IconPack::Lucide : IconPack::Drawn);
        mw->ApplyButtonStyle();
    });
    connect(iconColourCheck, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow](bool on) {
        SetButtonIconsColoured(on);
        mw->ApplyButtonStyle();
    });
    renderingGroupLayout->addWidget(iconPackRow);

    // Text size (2026-11-22, user: as in Transmission Two SDR): the text of the panels and windows bigger or smaller.
    auto* textSizeRow = new QWidget(guiTab);
    auto* textSizeLayout = new QHBoxLayout(textSizeRow);
    textSizeLayout->setContentsMargins(0, 0, 0, 0);
    textSizeLayout->addWidget(new QLabel("Text size:", textSizeRow));
    auto* textSizeCombo = new QComboBox(textSizeRow);
    for (const int percent : {80, 90, 100, 110, 125, 150}) textSizeCombo->addItem(QString("%1%").arg(percent), percent);
    {
        const int saved = UiTextScalePercent();
        int index = textSizeCombo->findData(saved);
        if (index < 0) {
            textSizeCombo->addItem(QString("%1%").arg(saved), saved);
            index = textSizeCombo->count() - 1;
        }
        textSizeCombo->setCurrentIndex(index);
    }
    textSizeLayout->addWidget(textSizeCombo);
    textSizeLayout->addStretch(1);
    connect(textSizeCombo, &QComboBox::currentIndexChanged, _mainWindow, [mw = _mainWindow, textSizeCombo](int index) {
        QSettings().setValue("gui/textScalePercent", textSizeCombo->itemData(index).toInt());
        mw->ApplyTextSize();
    });
    renderingGroupLayout->addWidget(textSizeRow);

    // Live dock / float of the RX1 and RX2 windows (user choice 2026-11-11). Off puts them back to floating-only after the next start.
    auto* rxLiveDockCheck = new QCheckBox("Let RX1 and RX2 dock and float while running", guiTab);
    rxLiveDockCheck->setChecked(true);
    PersistCheck(rxLiveDockCheck, "gui/rxLiveDock");
    renderingGroupLayout->addWidget(rxLiveDockCheck);

    // QRhi rewrite Phase 5 (2026-09-03) - app-wide GPU renderer backend
    // (OpenGL default / Direct3D11 experimental). See gpu_renderer_backend.hpp's
    // own remarks for why this can't be a live-applied per-widget toggle
    // like the checkboxes just below: a QRhiWidget can't use Direct3D11 in
    // the same top-level window as any QOpenGLWidget, so switching backends
    // means MainWindow either constructs or skips the raw-OpenGL renderers
    // entirely, decided once at construction time (BuildUi(), before any
    // widget exists) - not something that can be torn down and rebuilt
    // live. Takes effect after restart, same as a GPU backend switch in
    // most other applications.
    auto* rendererBackendRow = new QWidget(guiTab);
    auto* rendererBackendLayout = new QHBoxLayout(rendererBackendRow);
    rendererBackendLayout->setContentsMargins(0, 0, 0, 0);
    rendererBackendLayout->addWidget(new QLabel("Renderer Backend:", guiTab));
    auto* rendererBackendCombo = new QComboBox(guiTab);
    rendererBackendCombo->addItem("OpenGL", 0);
    rendererBackendCombo->addItem("Direct3D11 (experimental)", 1);
    // Same "gui/rendererBackend" key MainWindow's own constructor already
    // read from (before this SettingsWindow was even constructed), so this
    // combo's restored selection always matches what actually decided this
    // session's widget construction - see PersistComboData's own remarks.
    PersistComboData(rendererBackendCombo, "gui/rendererBackend");
    rendererBackendLayout->addWidget(rendererBackendCombo);
    auto* rendererBackendNote = new QLabel("(restart required)", guiTab);
    rendererBackendNote->setStyleSheet("color: gray;");
    rendererBackendLayout->addWidget(rendererBackendNote);
    rendererBackendLayout->addStretch();
    renderingGroupLayout->addWidget(rendererBackendRow);

    // Phase 3: GPU Accelerated Spectrum toggle (OpenGL vs QPainter)
    // FIX (08-15): Re-enabled. Real root cause found and fixed in
    // opengl_spectrum_renderer.cpp - initializeGL/paintGL/RenderSpectrum/
    // RenderWaterfall/RenderGrid/RenderTuningLine/UpdateSpectrumTexture were
    // all calling doneCurrent() mid-paint, releasing the GL context Qt itself
    // still needed for the rest of paintGL and its own post-paint compositing
    // (see UpdateSpectrumTexture's own remarks for the full explanation). Uses
    // QStackedWidget::setCurrentIndex() (not show/hide) to swap renderers -
    // safe now that the context is never prematurely released.
    // Both checkboxes are constructed first, below, before either one's
    // toggled lambda is connected - so each lambda can capture the OTHER
    // checkbox by plain VALUE as an already-valid, non-null pointer (both
    // are parented to guiTab and live at least as long as SettingsWindow
    // itself, which is never destroyed - see _settingsWindow's own eager-
    // construction remarks, main_window.cpp). Capturing a not-yet-
    // constructed sibling by REFERENCE to a local variable here would be a
    // dangling-reference bug the moment this function returns - avoided by
    // this ordering, not by the capture mode.
    auto* useOpenGLCheck = new QCheckBox("GPU-Accelerated Spectrum (OpenGL)", guiTab);
    useOpenGLCheck->setChecked(false); // Default to QPainter for now, user can enable
    // QRhi rewrite Phase 2 (2026-09-03) - QRhi twin of the OpenGL toggle,
    // same _spectrumStack. Renders via OpenGL or Direct3D11 depending on
    // the app-wide "Renderer Backend" setting just above (Phase 5,
    // 2026-09-03) - this checkbox just means "GPU-accelerated," not a
    // specific graphics API.
    auto* useQRhiCheck = new QCheckBox("GPU-Accelerated Spectrum (QRhi)", guiTab);
    useQRhiCheck->setChecked(false);

    connect(useOpenGLCheck, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow, useQRhiCheck, useOpenGLCheck](bool checked) {
        if (!GpuOptionAllowed(mw, useOpenGLCheck, checked)) return;
        if (!mw->_spectrumStack) {
            qWarning() << "GPU toggle: spectrum stack not initialized";
            return;
        }

        mw->_useOpenGLRenderer = checked;
        // Mutually exclusive with QRhi - same "checking one un-checks the
        // other" precedent as this app's own Split/RIT toggles
        // (main_window.cpp's own OnSplitToggled/OnRitToggled remarks).
        if (checked && useQRhiCheck->isChecked()) {
            useQRhiCheck->setChecked(false); // fires the QRhi checkbox's own toggled handler, switching the stack back
        }
        // 2026-09-04 - construct on first enable, not before. See
        // EnsureOpenGLSpectrumWidget's own remarks (main_window.hpp).
        if (checked) mw->EnsureOpenGLSpectrumWidget();
        // QRhi rewrite Phase 5 (2026-09-03) - SelectGpuStackPage, not a
        // hardcoded index: under Direct3D11 backend mode _openglSpectrumWidget
        // doesn't exist at all (see gpu_renderer_backend.hpp's own remarks),
        // so a "use OpenGL" click here falls back to the QRhi widget (now
        // Direct3D11-backed) instead of landing nowhere.
        MainWindow::SelectGpuStackPage(mw->_spectrumStack, mw->_spectrumWidget, mw->_openglSpectrumWidget,
                                        mw->_qrhiSpectrumWidget, checked, mw->_useQRhiRenderer);

        QSettings settings;
        settings.setValue("gui/useOpenGLRenderer", checked);
    });
    PersistCheck(useOpenGLCheck, "gui/useOpenGLRenderer");
    renderingGroupLayout->addWidget(useOpenGLCheck);

    connect(useQRhiCheck, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow, useOpenGLCheck, useQRhiCheck](bool checked) {
        if (!GpuOptionAllowed(mw, useQRhiCheck, checked)) return;
        if (!mw->_spectrumStack) {
            qWarning() << "QRhi toggle: spectrum stack not initialized";
            return;
        }

        mw->_useQRhiRenderer = checked;
        if (checked && useOpenGLCheck->isChecked()) {
            useOpenGLCheck->setChecked(false); // fires the OpenGL checkbox's own toggled handler, switching the stack back
        }
        // 2026-09-04 - construct on first enable, not before. See
        // EnsureQRhiSpectrumWidget's own remarks (main_window.hpp).
        if (checked) mw->EnsureQRhiSpectrumWidget();
        MainWindow::SelectGpuStackPage(mw->_spectrumStack, mw->_spectrumWidget, mw->_openglSpectrumWidget,
                                        mw->_qrhiSpectrumWidget, mw->_useOpenGLRenderer, checked);

        QSettings settings;
        settings.setValue("gui/useQRhiRenderer", checked);
    });
    PersistCheck(useQRhiCheck, "gui/useQRhiRenderer");
    renderingGroupLayout->addWidget(useQRhiCheck);

    // Phase 4: RX2 GPU-Accelerated Spectrum toggle (independent from RX1)
    // FIX (08-15): Re-enabled, same root-cause fix as RX1 toggle above.
    // Only one checkbox exists for RX2 (no separate "QRhi" option ever
    // shipped a UI here, pre-existing gap, out of Phase 5's scope) - under
    // Direct3D11 backend mode this single checkbox still works correctly,
    // since SelectGpuStackPage below falls back to the QRhi widget (now
    // Direct3D11-backed) when the raw-OpenGL one doesn't exist.
    auto* useOpenGLCheck2 = new QCheckBox("GPU-Accelerated Spectrum (RX2 - OpenGL)", guiTab);
    useOpenGLCheck2->setChecked(false); // Default to QPainter
    connect(useOpenGLCheck2, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow, useOpenGLCheck2](bool checked) {
        if (!GpuOptionAllowed(mw, useOpenGLCheck2, checked)) return;
        if (!mw->_spectrumStack2) {
            qWarning() << "GPU toggle (RX2): spectrum stack not initialized";
            return;
        }

        mw->_useOpenGLRenderer2 = checked;
        // 2026-09-04 - construct on first enable, not before. See
        // EnsureOpenGLSpectrumWidget2's own remarks (main_window.hpp).
        if (checked) mw->EnsureOpenGLSpectrumWidget2();
        MainWindow::SelectGpuStackPage(mw->_spectrumStack2, mw->_spectrumWidget2, mw->_openglSpectrumWidget2,
                                        mw->_qrhiSpectrumWidget2, checked, mw->_useQRhiRenderer2);

        QSettings settings;
        settings.setValue("gui/useOpenGLRenderer2", checked);
    });
    PersistCheck(useOpenGLCheck2, "gui/useOpenGLRenderer2");
    renderingGroupLayout->addWidget(useOpenGLCheck2);

    // Spectrum background gradient, 2026-09-04 REWRITTEN (user: "ideally i
    // would want a custom gradient the same as the others for the
    // background") - was a plain 4-item QComboBox (Black/Dark Blue/Dark
    // Green/a non-editable "Custom Gradient" preset that wasn't actually
    // customizable at all, just a 4th hardcoded look). Now a real
    // GradientBoxWidget in Editable mode, same mechanism as the Meters/
    // Spectrum/3D-Terrain boxes above/below - full drag/add/recolor/delete
    // stop editing against a real CustomGradientLibrary entry.
    QSettings bgGradSettings;
    QString savedBgGradientId = bgGradSettings.value("gui/spectrumBgGradientSelectedId").toString();
    QString savedBgPresetName = bgGradSettings.value("gui/spectrumBgPresetName", "Black").toString();
    auto* spectrumBgGradBox = new GradientBoxWidget("RX1 Spectrum Background",
        {"Black", "Dark Blue", "Dark Green"}, GradientBoxWidget::Mode::Editable,
        savedBgGradientId, savedBgPresetName, guiTab);
    _mainWindow->_spectrumBgCombo = spectrumBgGradBox->PresetCombo();
    connect(_mainWindow->_spectrumBgCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), _mainWindow, &MainWindow::OnSpectrumBgGradientChanged);
    connect(spectrumBgGradBox, &GradientBoxWidget::GradientEdited, _mainWindow, &MainWindow::OnSpectrumBgGradientChanged);
    // waterfall3DGradBox doesn't exist yet at this point in BuildGuiTab -
    // its own cross-refresh connections to/from spectrumBgGradBox are added
    // right after IT is constructed, further down this same method.
    connect(spectrumBgGradBox, &GradientBoxWidget::LibraryStructureChanged, metersGradBox, &GradientBoxWidget::RefreshFromLibrary);
    connect(spectrumBgGradBox, &GradientBoxWidget::LibraryStructureChanged, spectrumGradBox, &GradientBoxWidget::RefreshFromLibrary);
    connect(metersGradBox, &GradientBoxWidget::LibraryStructureChanged, spectrumBgGradBox, &GradientBoxWidget::RefreshFromLibrary);
    connect(spectrumGradBox, &GradientBoxWidget::LibraryStructureChanged, spectrumBgGradBox, &GradientBoxWidget::RefreshFromLibrary);
    _mainWindow->OnSpectrumBgGradientChanged(); // fire once now so qApp properties match whatever restore just landed on
    spectrumBgGradBox->UseCompactLayout(380);
    // width capped by UseCompactLayout (the box's own natural width)

    // RX2 own Spectrum Background, 2026-09-22 (user: "any of the colour option tabs that rx1 has rx2 should also
    // have") - same box/persistence shape as RX1's just above, own settings key.
    QSettings bgGradSettings2;
    QString savedBgGradientId2 = bgGradSettings2.value("gui/spectrumBgGradientSelectedIdRx2").toString();
    QString savedBgPresetName2 = bgGradSettings2.value("gui/spectrumBgPresetNameRx2", "Black").toString();
    auto* spectrumBgGradBox2 = new GradientBoxWidget("RX2 Spectrum Background",
        {"Black", "Dark Blue", "Dark Green"}, GradientBoxWidget::Mode::Editable,
        savedBgGradientId2, savedBgPresetName2, guiTab);
    _mainWindow->_spectrumBgCombo2 = spectrumBgGradBox2->PresetCombo();
    connect(_mainWindow->_spectrumBgCombo2, QOverload<int>::of(&QComboBox::currentIndexChanged), _mainWindow, &MainWindow::OnSpectrumBgGradientChanged2);
    connect(spectrumBgGradBox2, &GradientBoxWidget::GradientEdited, _mainWindow, &MainWindow::OnSpectrumBgGradientChanged2);
    connect(spectrumBgGradBox2, &GradientBoxWidget::LibraryStructureChanged, spectrumBgGradBox, &GradientBoxWidget::RefreshFromLibrary);
    connect(spectrumBgGradBox, &GradientBoxWidget::LibraryStructureChanged, spectrumBgGradBox2, &GradientBoxWidget::RefreshFromLibrary);
    connect(spectrumBgGradBox2, &GradientBoxWidget::LibraryStructureChanged, metersGradBox, &GradientBoxWidget::RefreshFromLibrary);
    connect(metersGradBox, &GradientBoxWidget::LibraryStructureChanged, spectrumBgGradBox2, &GradientBoxWidget::RefreshFromLibrary);
    _mainWindow->OnSpectrumBgGradientChanged2();
    spectrumBgGradBox2->UseCompactLayout(380);
    // width capped by UseCompactLayout (the box's own natural width)
    addRxPairRow(spectrumBgGradBox, spectrumBgGradBox2);

    // TX Spectrum Background (2026-10-16, user: "add option to the tx background ... the same as the spectrum background"): the TX
    // Meters window's spectrum gets its own background gradient here, next to RX1's and RX2's. Starts out with whatever RX1 uses
    // (that is what the TX spectrum showed before it had its own), then keeps its own choice.
    QSettings bgGradSettingsTx;
    QString savedBgGradientIdTx = bgGradSettingsTx.value("gui/spectrumBgGradientSelectedIdTx", savedBgGradientId).toString();
    QString savedBgPresetNameTx = bgGradSettingsTx.value("gui/spectrumBgPresetNameTx", savedBgPresetName).toString();
    auto* spectrumBgGradBoxTx = new GradientBoxWidget("TX Spectrum Background",
        {"Black", "Dark Blue", "Dark Green"}, GradientBoxWidget::Mode::Editable,
        savedBgGradientIdTx, savedBgPresetNameTx, guiTab);
    _mainWindow->_spectrumBgComboTx = spectrumBgGradBoxTx->PresetCombo();
    connect(_mainWindow->_spectrumBgComboTx, QOverload<int>::of(&QComboBox::currentIndexChanged), _mainWindow, &MainWindow::OnSpectrumBgGradientChangedTx);
    connect(spectrumBgGradBoxTx, &GradientBoxWidget::GradientEdited, _mainWindow, &MainWindow::OnSpectrumBgGradientChangedTx);
    for (auto* other : {spectrumBgGradBox, spectrumBgGradBox2}) {   // a gradient made or deleted in any of the boxes shows up in all of them
        connect(spectrumBgGradBoxTx, &GradientBoxWidget::LibraryStructureChanged, other, &GradientBoxWidget::RefreshFromLibrary);
        connect(other, &GradientBoxWidget::LibraryStructureChanged, spectrumBgGradBoxTx, &GradientBoxWidget::RefreshFromLibrary);
    }
    connect(spectrumBgGradBoxTx, &GradientBoxWidget::LibraryStructureChanged, metersGradBox, &GradientBoxWidget::RefreshFromLibrary);
    connect(metersGradBox, &GradientBoxWidget::LibraryStructureChanged, spectrumBgGradBoxTx, &GradientBoxWidget::RefreshFromLibrary);
    _mainWindow->OnSpectrumBgGradientChangedTx();
    spectrumBgGradBoxTx->UseCompactLayout(380);
    addRxPairRow(spectrumBgGradBoxTx, new QWidget(guiTab)); // alone in its row, left-aligned like the RX1 box above

    const int narrowRowsStart = colorsGroupLayout->count(); // rows from here down are the narrower, left-aligned ones (see the loop below)
    // Floating Panel Background (2026-10-11, user: "the option to use the gradient fills that rx1 spectrum uses as backgrounds in the floating
    // windows with an opacity"): off by default. See PanelGradientCss (theme.hpp) for how the gradient is built and applied.
    auto* panelBgGroup = new QGroupBox("Floating Panel Background", guiTab);
    auto* panelBgLayout = new QHBoxLayout(panelBgGroup);
    {
        QSettings panelSettings;
        auto* enable = new QCheckBox("Use RX1's spectrum gradient", panelBgGroup);
        auto* source = new QComboBox(panelBgGroup);
        source->addItem("Spectrum fill gradient", 0);
        source->addItem("Spectrum background gradient", 1);
        auto* opacityLabel = new QLabel("Opacity:", panelBgGroup);
        auto* opacity = new QSlider(Qt::Horizontal, panelBgGroup);
        opacity->setRange(5, 100);
        opacity->setMinimumWidth(110);
        auto* opacityValue = new QLabel(panelBgGroup);
        opacityValue->setMinimumWidth(40);
        panelBgLayout->addWidget(enable);
        panelBgLayout->addWidget(source);
        panelBgLayout->addWidget(opacityLabel);
        panelBgLayout->addWidget(opacity);
        panelBgLayout->addWidget(opacityValue);
        panelBgLayout->addStretch();

        const bool savedEnabled = panelSettings.value("gui/panelGradientEnabled", false).toBool();
        const int savedSource = std::clamp(panelSettings.value("gui/panelGradientSource", 0).toInt(), 0, 1);
        const int savedOpacity = std::clamp(panelSettings.value("gui/panelGradientOpacity", 35).toInt(), 5, 100);
        enable->setChecked(savedEnabled);
        source->setCurrentIndex(savedSource);
        opacity->setValue(savedOpacity);
        opacityValue->setText(QString("%1%").arg(savedOpacity));
        qApp->setProperty("PanelGradientEnabled", savedEnabled);
        qApp->setProperty("PanelGradientSource", savedSource);
        qApp->setProperty("PanelGradientOpacity", savedOpacity);
        auto applyPanelGradient = [mw = _mainWindow, enable, source, opacity, opacityValue] {
            qApp->setProperty("PanelGradientEnabled", enable->isChecked());
            qApp->setProperty("PanelGradientSource", source->currentData().toInt());
            qApp->setProperty("PanelGradientOpacity", opacity->value());
            opacityValue->setText(QString("%1%").arg(opacity->value()));
            QSettings s;
            s.setValue("gui/panelGradientEnabled", enable->isChecked());
            s.setValue("gui/panelGradientSource", source->currentData().toInt());
            s.setValue("gui/panelGradientOpacity", opacity->value());
            mw->ApplyPanelAccent();   // restyles every open panel
        };
        connect(enable, &QCheckBox::toggled, panelBgGroup, applyPanelGradient);
        connect(source, &QComboBox::currentIndexChanged, panelBgGroup, applyPanelGradient);
        connect(opacity, &QSlider::valueChanged, panelBgGroup, applyPanelGradient);
        // The main window and this window were styled before these saved values were read: restyle them once construction is finished.
        if (savedEnabled) QTimer::singleShot(0, _mainWindow, [mw = _mainWindow] { mw->ApplyPanelAccent(); });
    }

    // Spectrum Background Image (2026-10-10, user: "make it work properly... separate pictures for RX1 and RX2"): one picture and one
    // opacity per receiver, remembered between runs and drawn by both the CPU and the OpenGL spectrum (see spectrum_bg_image.hpp).
    // Its own box at the top of the Appearance page; the old single "Background Image" row in Colors & Gradients is gone.
    auto* bgImageGroup = new QGroupBox("Spectrum Background Image", guiTab);
    auto* bgImageGroupLayout = new QVBoxLayout(bgImageGroup);
    // Floating Windows Stacking (2026-10-16, user's name for it): when the floating TX spectrum, TX equaliser and RX equaliser appear and
    // come to the front. Its own group on the "Windows and Startup" page (addGuiPage below); the rows are built inside the block that follows.
    auto* stackGroup = new QGroupBox("Floating Windows Stacking", guiTab);
    auto* stackGroupLayout = new QVBoxLayout(stackGroup);
    {
        auto* stackHint = new QLabel("These windows can appear in front when they are needed and hide when they are not, without taking the keyboard focus "
                                     "(so a PTT key you are holding keeps working). Off by default.", stackGroup);
        WholeText::Keep(stackHint);
        stackGroupLayout->addWidget(stackHint);
    }
    {
        QSettings imageSettings;
        // A picture chosen with the old single button (gui/spectrumBgImagePath) simply carries on as RX1's picture.
        // suffix: "" = RX1, "Rx2", or "Tx" (the TX Meters window's spectrum, 2026-10-16).
        auto makeImageRow = [&](const QString& title, const QString& suffix) {
            const QString pathKey = "gui/spectrumBgImagePath" + suffix;
            const QString opacityKey = "gui/spectrumBgImageOpacity" + suffix;
            const char* pathProp = suffix == "Tx" ? "SpectrumBgImagePathTx" : suffix == "Rx2" ? "SpectrumBgImagePathRx2" : "SpectrumBgImagePath";
            const char* opacityProp = suffix == "Tx" ? "SpectrumBgImageOpacityTx" : suffix == "Rx2" ? "SpectrumBgImageOpacityRx2" : "SpectrumBgImageOpacity";

            auto* row = new QWidget(bgImageGroup);
            auto* rowLayout = new QHBoxLayout(row);
            rowLayout->setContentsMargins(0, 0, 0, 0);
            auto* label = new QLabel(title, row);
            label->setMinimumWidth(40);
            auto* pathEdit = new QLineEdit(row);
            pathEdit->setReadOnly(true);
            pathEdit->setPlaceholderText("No picture");
            pathEdit->setMinimumWidth(140);
            auto* browse = new QPushButton("Browse...", row);
            auto* clear = new QPushButton("Clear", row);
            auto* opacityLabel = new QLabel("Opacity:", row);
            auto* opacity = new QSlider(Qt::Horizontal, row);
            opacity->setRange(5, 100);
            opacity->setMinimumWidth(90);
            auto* opacityValue = new QLabel(row);
            opacityValue->setMinimumWidth(40);
            rowLayout->addWidget(label);
            rowLayout->addWidget(pathEdit, 1);
            rowLayout->addWidget(browse);
            rowLayout->addWidget(clear);
            rowLayout->addWidget(opacityLabel);
            rowLayout->addWidget(opacity);
            rowLayout->addWidget(opacityValue);

            auto repaintSpectrums = [mw = _mainWindow] {
                if (mw->_spectrumWidget) mw->_spectrumWidget->update();
                if (mw->_spectrumWidget2) mw->_spectrumWidget2->update();   // the OpenGL spectrum repaints itself on every frame
                mw->RepaintTxSpectrum();
            };
            const QString savedPath = imageSettings.value(pathKey).toString();
            const int savedOpacity = std::clamp(imageSettings.value(opacityKey, 30).toInt(), 5, 100);
            qApp->setProperty(pathProp, savedPath);
            qApp->setProperty(opacityProp, savedOpacity);
            pathEdit->setText(savedPath);
            pathEdit->setToolTip(savedPath);
            opacity->setValue(savedOpacity);
            opacityValue->setText(QString("%1%").arg(savedOpacity));
            connect(browse, &QPushButton::clicked, row, [=, this] {
                // With nothing chosen yet the chooser starts in the installer's backgrounds folder in Pictures, when it is there.
                const QString backgrounds = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) + "/Transmission One SDR Backgrounds";
                const QString startAt = !pathEdit->text().isEmpty() ? pathEdit->text() : QDir(backgrounds).exists() ? backgrounds : QString();
                const QString file = QFileDialog::getOpenFileName(this, "Select spectrum background picture or video", startAt,
                                                                  "Pictures and videos (*.png *.jpg *.jpeg *.bmp *.gif *.mp4 *.m4v *.mov *.wmv *.avi);;Pictures (*.png *.jpg *.jpeg *.bmp *.gif);;Videos (*.mp4 *.m4v *.mov *.wmv *.avi);;All files (*)");
                if (file.isEmpty()) return;
                if (VideoBackground::IsVideoFile(file) ? !VideoBackground::CanOpen(file) : QImage(file).isNull()) {   // say so, rather than leaving the spectrum silently without a picture
                    QMessageBox::warning(this, "Spectrum background picture", "That file could not be opened. Try a PNG, JPG, BMP or GIF picture, or an MP4 video.");
                    return;
                }
                qApp->setProperty(pathProp, file);
                QSettings().setValue(pathKey, file);
                pathEdit->setText(file);
                pathEdit->setToolTip(file);
                repaintSpectrums();
            });
            connect(clear, &QPushButton::clicked, row, [=] {
                qApp->setProperty(pathProp, QString());
                QSettings().setValue(pathKey, QString());
                pathEdit->clear();
                pathEdit->setToolTip(QString());
                repaintSpectrums();
            });
            connect(opacity, &QSlider::valueChanged, row, [=](int value) {
                qApp->setProperty(opacityProp, value);
                QSettings().setValue(opacityKey, value);
                opacityValue->setText(QString("%1%").arg(value));
                repaintSpectrums();
            });
            bgImageGroupLayout->addWidget(row);
        };
        makeImageRow("RX1:", "");
        makeImageRow("RX2:", "Rx2");
        makeImageRow("TX:", "Tx");

        // How the TX Meters window shows its TX spectrum (moved here from that window, 2026-10-16).
        auto* txRow = new QWidget(stackGroup);
        auto* txRowLayout = new QHBoxLayout(txRow);
        txRowLayout->setContentsMargins(0, 0, 0, 0);
        txRowLayout->addWidget(new QLabel("TX spectrum:", txRow));
        auto* floatCheck = new QCheckBox("In its own window", txRow); // (also the TX Meters window's own floating panel)
        auto* onTxCheck = new QCheckBox("Show only on TX", txRow);
        txRowLayout->addWidget(floatCheck);
        txRowLayout->addWidget(onTxCheck);
        txRowLayout->addWidget(new QLabel("Smoothing:", txRow));
        auto* smoothingCombo = new QComboBox(txRow);
        smoothingCombo->addItems({"Off", "Light", "Medium", "Strong"});
        smoothingCombo->setCurrentIndex(std::clamp(QSettings().value("gui/txSpectrumSmoothing", 2).toInt(), 0, 3));
        smoothingCombo->setToolTip("<qt>How smooth the TX spectrum trace is. Stronger settings average the trace over time and between neighbouring "
                                   "points, so it moves more calmly and sharp peaks read a little lower. Off draws every frame as it is.</qt>");
        connect(smoothingCombo, qOverload<int>(&QComboBox::currentIndexChanged), _mainWindow, [mw = _mainWindow](int level) {
            QSettings().setValue("gui/txSpectrumSmoothing", level);
            mw->ApplyTxSpectrumSmoothing();
        });
        txRowLayout->addWidget(smoothingCombo);
        txRowLayout->addStretch(1);
        stackGroupLayout->addWidget(txRow);

        // One row per floating equaliser: a label, a "Show only on ..." tick-box that is remembered under `key` and re-applies the window's
        // visibility when changed. TX: shown only while transmitting. RX (RX1 / RX2): shown only while receiving, i.e. not while transmitting.
        auto addStackRow = [&](const QString& label, const QString& text, const QString& /*tip: the tooltip catalogue supplies it*/, const char* key, QCheckBox*& box,
                               void (SettingsWindow::*update)()) {
            auto* row = new QWidget(stackGroup);
            auto* rowLayout = new QHBoxLayout(row);
            rowLayout->setContentsMargins(0, 0, 0, 0);
            rowLayout->addWidget(new QLabel(label, row));
            box = new QCheckBox(text, row);
            rowLayout->addWidget(box);
            rowLayout->addStretch(1);
            stackGroupLayout->addWidget(row);
            box->setChecked(imageSettings.value(key, false).toBool());
            connect(box, &QCheckBox::toggled, this, [this, key, update](bool on) {
                QSettings().setValue(key, on);
                (this->*update)();
            });
        };
        addStackRow("Floating TX equaliser:", "Show only on TX",
                    "When the TX Graphic EQ is floating in its own window (Float, or View > Audio and Voice > TX Graphic EQ), it appears in front when you transmit and hides again afterwards.",
                    "txeq/floatShowOnlyOnTx", _txEqShowOnTxCheck, &SettingsWindow::UpdateTxEqFloatVisibility);
        addStackRow("Floating RX equaliser:", "Show only on RX",
                    "When the RX1 / RX2 Graphic EQ is floating in its own window, it appears in front while you receive and hides while you transmit.",
                    "rxeq/floatShowOnlyOnRx", _rxEqShowOnRxCheck, &SettingsWindow::UpdateRxEqFloatVisibility);
        addStackRow("Amplifier panel:", "Show only on TX",
                    "When the Amplifier panel is open (Settings > Connections > Hardware > Show Amplifier panel), it appears in front when you transmit and hides again afterwards.",
                    "amplifierWindow/showOnlyOnTx", _ampShowOnTxCheck, &SettingsWindow::UpdateAmpFloatVisibility);
        floatCheck->setChecked(imageSettings.value("txMetersWindow/spectrumFloating", false).toBool());
        onTxCheck->setChecked(imageSettings.value("txMetersWindow/spectrumAutoShow", false).toBool());
        _mainWindow->_txSpectrumFloatCheck = floatCheck;
        _mainWindow->_txSpectrumAutoShowCheck = onTxCheck;
        connect(floatCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnTxSpectrumOptionsChanged);
        connect(onTxCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnTxSpectrumOptionsChanged);
        _mainWindow->OnTxSpectrumOptionsChanged(); // applies the restored values if the TX Meters window already exists
    }


    // Trace Color: an editable gradient box like the others (user, 2026-09-20). The built-in colour presets stay;
    // a library gradient colours the trace line by height (offset 0 = peak .. 1 = floor). The old combo saved an
    // index under gui/spectrumTracePreset, so a first run after this change maps that index to a preset name.
    QSettings traceGradSettings;
    const QString savedTraceGradientId = traceGradSettings.value("gui/spectrumTraceGradientSelectedId").toString();
    QString savedTracePresetName = traceGradSettings.value("gui/spectrumTracePresetName").toString();
    if (savedTracePresetName.isEmpty()) {
        static const char* const kOldTracePresetNames[] = {"Bright Green", "Cyan", "Yellow", "White", "Custom"};
        const int oldIndex = traceGradSettings.value("gui/spectrumTracePreset", 0).toInt();
        savedTracePresetName = kOldTracePresetNames[(oldIndex >= 0 && oldIndex < 5) ? oldIndex : 0];
    }
    auto* traceGradBox = new GradientBoxWidget("RX1 Trace Color",
        {"Bright Green", "Cyan", "Yellow", "White", "Custom"}, GradientBoxWidget::Mode::Editable,
        savedTraceGradientId, savedTracePresetName, guiTab);
    _mainWindow->_spectrumTraceCombo = traceGradBox->PresetCombo();
    connect(_mainWindow->_spectrumTraceCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), _mainWindow, &MainWindow::OnSpectrumTraceColorChanged);
    connect(traceGradBox, &GradientBoxWidget::GradientEdited, _mainWindow, &MainWindow::OnSpectrumTraceColorChanged);
    _mainWindow->OnSpectrumTraceColorChanged(); // fire once so the renderers match the restored selection
    traceGradBox->UseCompactLayout(380);
    // width capped by UseCompactLayout (the box's own natural width)

    // RX2 own Trace Color, 2026-09-22 (user: "any of the colour option tabs that rx1 has rx2 should also have") -
    // same box/persistence shape as RX1's just above, own settings key.
    QSettings traceGradSettings2;
    const QString savedTraceGradientId2 = traceGradSettings2.value("gui/spectrumTraceGradientSelectedIdRx2").toString();
    QString savedTracePresetName2 = traceGradSettings2.value("gui/spectrumTracePresetNameRx2", "Bright Green").toString();
    auto* traceGradBox2 = new GradientBoxWidget("RX2 Trace Color",
        {"Bright Green", "Cyan", "Yellow", "White", "Custom"}, GradientBoxWidget::Mode::Editable,
        savedTraceGradientId2, savedTracePresetName2, guiTab);
    _mainWindow->_spectrumTraceCombo2 = traceGradBox2->PresetCombo();
    connect(_mainWindow->_spectrumTraceCombo2, QOverload<int>::of(&QComboBox::currentIndexChanged), _mainWindow, &MainWindow::OnSpectrumTraceColorChanged2);
    connect(traceGradBox2, &GradientBoxWidget::GradientEdited, _mainWindow, &MainWindow::OnSpectrumTraceColorChanged2);
    connect(traceGradBox2, &GradientBoxWidget::LibraryStructureChanged, traceGradBox, &GradientBoxWidget::RefreshFromLibrary);
    connect(traceGradBox, &GradientBoxWidget::LibraryStructureChanged, traceGradBox2, &GradientBoxWidget::RefreshFromLibrary);
    _mainWindow->OnSpectrumTraceColorChanged2();
    traceGradBox2->UseCompactLayout(380);
    // width capped by UseCompactLayout (the box's own natural width)
    addRxPairRow(traceGradBox, traceGradBox2);

    // TX spectrum own Trace Color, 2026-10-22 - see the TX Spectrum Gradient box above.
    QSettings traceGradSettingsTx;
    const QString savedTraceGradientIdTx = traceGradSettingsTx.value("gui/spectrumTraceGradientSelectedIdTx").toString();
    QString savedTracePresetNameTx = traceGradSettingsTx.value("gui/spectrumTracePresetNameTx", "Bright Green").toString();
    auto* traceGradBoxTx = new GradientBoxWidget("TX Trace Color",
        {"Bright Green", "Cyan", "Yellow", "White", "Custom"}, GradientBoxWidget::Mode::Editable,
        savedTraceGradientIdTx, savedTracePresetNameTx, guiTab);
    _mainWindow->_spectrumTraceComboTx = traceGradBoxTx->PresetCombo();
    connect(_mainWindow->_spectrumTraceComboTx, QOverload<int>::of(&QComboBox::currentIndexChanged), _mainWindow, &MainWindow::OnSpectrumTraceColorChangedTx);
    connect(traceGradBoxTx, &GradientBoxWidget::GradientEdited, _mainWindow, &MainWindow::OnSpectrumTraceColorChangedTx);
    for (GradientBoxWidget* other : {traceGradBox, traceGradBox2}) {
        connect(traceGradBoxTx, &GradientBoxWidget::LibraryStructureChanged, other, &GradientBoxWidget::RefreshFromLibrary);
        connect(other, &GradientBoxWidget::LibraryStructureChanged, traceGradBoxTx, &GradientBoxWidget::RefreshFromLibrary);
    }
    if (traceGradSettingsTx.contains("gui/spectrumTraceGradientSelectedIdTx") || traceGradSettingsTx.contains("gui/spectrumTracePresetNameTx")) _mainWindow->OnSpectrumTraceColorChangedTx();
    traceGradBoxTx->UseCompactLayout(380);
    colorsGroupLayout->addWidget(traceGradBoxTx);

    // Custom trace color picker, 2026-08-15 (user: "custom gradient fill
    // option that can be user defined for the trace") - only meaningful
    // when "Custom" is selected above. See SpectrumWidget::GetTraceColor /
    // OpenGLSpectrumRenderer::GetTraceColorFromSettings.
    QSettings traceColorSettings;
    QString initialTraceColor = traceColorSettings.value("gui/spectrumTraceCustomColor", "#ffc800").toString();
    qApp->setProperty("SpectrumTraceCustomColor", initialTraceColor);
    auto* specTraceRow = new QWidget(guiTab);
    auto* specTraceLayout = new QHBoxLayout(specTraceRow);
    specTraceLayout->setContentsMargins(0, 0, 0, 0);
    specTraceLayout->addWidget(new QLabel("RX1 custom trace color:", guiTab));
    auto* traceColorButton = new QPushButton("Trace Color...", guiTab);
    connect(traceColorButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow]() {
        QColor initial(qApp->property("SpectrumTraceCustomColor").toString());
        QColor chosen = QColorDialog::getColor(initial, mw, "Spectrum Trace Color");
        if (!chosen.isValid()) return;
        qApp->setProperty("SpectrumTraceCustomColor", chosen.name());
        QSettings().setValue("gui/spectrumTraceCustomColor", chosen.name());
        if (mw->_spectrumWidget) mw->_spectrumWidget->update();
        if (mw->_spectrumWidget2) mw->_spectrumWidget2->update(); // RX2 falls back to this until it sets its own - see Rx2AwareProperty's own remarks
        if (mw->_openglSpectrumWidget) mw->_openglSpectrumWidget->update();
        if (mw->_openglSpectrumWidget2) mw->_openglSpectrumWidget2->update();
    });
    specTraceLayout->addWidget(traceColorButton);
    specTraceLayout->addStretch();
    colorsGroupLayout->addWidget(specTraceRow);

    // RX2 own custom trace color, 2026-09-22 (user: "any of the colour option tabs that rx1 has rx2 should also
    // have") - only meaningful when RX2's own Trace Color box above has "Custom" selected.
    QSettings traceColorSettings2;
    QString initialTraceColor2 = traceColorSettings2.value("gui/spectrumTraceCustomColorRx2", "#ffc800").toString();
    qApp->setProperty("SpectrumTraceCustomColorRx2", initialTraceColor2);
    auto* specTraceRow2 = new QWidget(guiTab);
    auto* specTraceLayout2 = new QHBoxLayout(specTraceRow2);
    specTraceLayout2->setContentsMargins(0, 0, 0, 0);
    specTraceLayout2->addWidget(new QLabel("RX2 custom trace color:", guiTab));
    auto* traceColorButton2 = new QPushButton("Trace Color...", guiTab);
    connect(traceColorButton2, &QPushButton::clicked, _mainWindow, [mw = _mainWindow]() {
        QColor initial(qApp->property("SpectrumTraceCustomColorRx2").toString());
        QColor chosen = QColorDialog::getColor(initial, mw, "RX2 Spectrum Trace Color");
        if (!chosen.isValid()) return;
        qApp->setProperty("SpectrumTraceCustomColorRx2", chosen.name());
        QSettings().setValue("gui/spectrumTraceCustomColorRx2", chosen.name());
        if (mw->_spectrumWidget2) mw->_spectrumWidget2->update();
        if (mw->_openglSpectrumWidget2) mw->_openglSpectrumWidget2->update();
    });
    specTraceLayout2->addWidget(traceColorButton2);
    specTraceLayout2->addStretch();
    colorsGroupLayout->addWidget(specTraceRow2);

    // TX spectrum own custom trace color, 2026-10-22 - only meaningful when the TX Trace Color box has "Custom" selected.
    QSettings traceColorSettingsTx;
    if (traceColorSettingsTx.contains("gui/spectrumTraceCustomColorTx")) qApp->setProperty("SpectrumTraceCustomColorTx", traceColorSettingsTx.value("gui/spectrumTraceCustomColorTx").toString());
    auto* specTraceRowTx = new QWidget(guiTab);
    auto* specTraceLayoutTx = new QHBoxLayout(specTraceRowTx);
    specTraceLayoutTx->setContentsMargins(0, 0, 0, 0);
    specTraceLayoutTx->addWidget(new QLabel("TX custom trace color:", guiTab));
    auto* traceColorButtonTx = new QPushButton("Trace Color...", guiTab);
    connect(traceColorButtonTx, &QPushButton::clicked, _mainWindow, [mw = _mainWindow]() {
        QColor initial(qApp->property("SpectrumTraceCustomColorTx").toString().isEmpty() ? qApp->property("SpectrumTraceCustomColor").toString() : qApp->property("SpectrumTraceCustomColorTx").toString());
        QColor chosen = QColorDialog::getColor(initial, mw, "TX Spectrum Trace Color");
        if (!chosen.isValid()) return;
        qApp->setProperty("SpectrumTraceCustomColorTx", chosen.name());
        QSettings().setValue("gui/spectrumTraceCustomColorTx", chosen.name());
        mw->OnSpectrumTraceColorChangedTx();   // repaints the TX spectrum
    });
    specTraceLayoutTx->addWidget(traceColorButtonTx);
    specTraceLayoutTx->addStretch();
    colorsGroupLayout->addWidget(specTraceRowTx);

    // Trace outline opacity slider
    auto* traceOpacityRow = new QWidget(guiTab);
    auto* traceOpacityLayout = new QHBoxLayout(traceOpacityRow);
    traceOpacityLayout->setContentsMargins(0, 0, 0, 0);
    traceOpacityLayout->addWidget(new QLabel("Trace Opacity:", guiTab));
    _mainWindow->_traceOpacitySlider = new QSlider(Qt::Horizontal, guiTab);
    _mainWindow->_traceOpacitySlider->setRange(1, 100);
    // connect() BEFORE setValue() - 2026-09-04 real bug fix (user: "the
    // trace colour opacity dose not work anymore"): restoring a persisted
    // value via setValue() fires valueChanged() synchronously, and that
    // needs a connection already in place to reach OnTraceOpacityChanged
    // (which pushes qApp->setProperty("SpectrumTraceOpacity", ...)) -
    // otherwise the persisted value is visually shown on the slider but
    // never actually applied, silently resetting trace opacity to 100%
    // (fully opaque) every launch regardless of what was saved. Same
    // construction-order class of bug as this codebase's own PersistCheck/
    // PersistDoubleSpin convention exists to prevent - this slider just
    // wasn't using that helper.
    connect(_mainWindow->_traceOpacitySlider, &QSlider::valueChanged, _mainWindow, &MainWindow::OnTraceOpacityChanged);
    QSettings opacitySettings;
    _mainWindow->_traceOpacitySlider->setValue(opacitySettings.value("gui/traceOpacity", 100).toInt());
    connect(_mainWindow->_traceOpacitySlider, &QSlider::valueChanged, _mainWindow, [](int value) {
        QSettings settings;
        settings.setValue("gui/traceOpacity", value);
    });
    traceOpacityLayout->addWidget(_mainWindow->_traceOpacitySlider);
    auto* opacityLabel = new QLabel(QString("%1%").arg(_mainWindow->_traceOpacitySlider->value()), guiTab); // saved value, not a fixed 100%
    opacityLabel->setMinimumWidth(35);
    connect(_mainWindow->_traceOpacitySlider, &QSlider::valueChanged, opacityLabel, [opacityLabel](int value) {
        opacityLabel->setText(QString("%1%").arg(value));
    });
    traceOpacityLayout->addWidget(opacityLabel);
    // User (2026-09-21): Trace Opacity sits level with, and to the right of, the custom trace color button.
    specTraceLayout->addSpacing(24);
    specTraceLayout->addWidget(traceOpacityRow, 1);
    specTraceRow->setProperty("wideRow", true);

    // Noise floor line color, 2026-08-21 (user: "add a custom colour user
    // defined for the noise floor level line"). Same live-apply pattern as
    // Trace Color above - a plain qApp property both SpectrumWidget's own
    // PaintNoiseFloorLine (CPU) and OpenGLSpectrumRenderer's own identical
    // overlay (GPU) read directly, covering RX1+RX2 with one picker. No
    // preset combo (unlike Trace Color) - just a single custom color,
    // matching the user's own request.
    auto* noiseFloorColorRow = new QWidget(guiTab);
    auto* noiseFloorColorLayout = new QHBoxLayout(noiseFloorColorRow);
    noiseFloorColorLayout->setContentsMargins(0, 0, 0, 0);
    noiseFloorColorLayout->addWidget(new QLabel("Noise Floor Color:", guiTab));
    QSettings noiseFloorColorSettings;
    QString initialNoiseFloorColor = noiseFloorColorSettings.value("gui/noiseFloorLineColor", "#e0a020").toString();
    qApp->setProperty("NoiseFloorLineColor", initialNoiseFloorColor);
    auto* noiseFloorColorButton = new QPushButton("Noise Floor Color...", guiTab);
    connect(noiseFloorColorButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow]() {
        QColor initial(qApp->property("NoiseFloorLineColor").toString());
        QColor chosen = QColorDialog::getColor(initial, mw, "Noise Floor Line Color");
        if (!chosen.isValid()) return;
        qApp->setProperty("NoiseFloorLineColor", chosen.name());
        QSettings().setValue("gui/noiseFloorLineColor", chosen.name());
        if (mw->_spectrumWidget) mw->_spectrumWidget->update();
        if (mw->_spectrumWidget2) mw->_spectrumWidget2->update();
        if (mw->_openglSpectrumWidget) mw->_openglSpectrumWidget->update();
        if (mw->_openglSpectrumWidget2) mw->_openglSpectrumWidget2->update();
    });
    noiseFloorColorLayout->addWidget(noiseFloorColorButton);
    noiseFloorColorLayout->addStretch();
    colorsGroupLayout->addWidget(noiseFloorColorRow);

    // Noise Floor Sensitivity, restored 2026-09-19 - the "NF Sens:" spin was removed from the RX1/RX2
    // headers on 2026-09-17, leaving gui/noiseFloorSensitivityPercent[2] stuck at its 15% default with no
    // control (both consumers - Auto AGC's threshold tracking and the Show Noise Floor line - null-check
    // these members and read the saved value otherwise, so only the widgets need to exist again).
    // Percentile of panadapter pixels treated as the noise floor; lower finds only the quietest areas.
    auto* noiseFloorSensRow = new QWidget(guiTab);
    auto* noiseFloorSensLayout = new QHBoxLayout(noiseFloorSensRow);
    noiseFloorSensLayout->setContentsMargins(0, 0, 0, 0);
    auto makeNfSensSpin = [&](const char* key) {
        auto* spin = new QDoubleSpinBox(guiTab);
        spin->setRange(1.0, 40.0);
        spin->setDecimals(1);
        spin->setSuffix("%");
        spin->setValue(15.0);
        PersistDoubleSpin(spin, key);
        return spin;
    };
    noiseFloorSensLayout->addWidget(new QLabel("Noise Floor Sensitivity:  RX1", guiTab));
    _mainWindow->_noiseFloorSensitivitySpin = makeNfSensSpin("gui/noiseFloorSensitivityPercent");
    noiseFloorSensLayout->addWidget(_mainWindow->_noiseFloorSensitivitySpin);
    noiseFloorSensLayout->addWidget(new QLabel("RX2", guiTab));
    _mainWindow->_noiseFloorSensitivitySpin2 = makeNfSensSpin("gui/noiseFloorSensitivityPercent2");
    noiseFloorSensLayout->addWidget(_mainWindow->_noiseFloorSensitivitySpin2);
    noiseFloorSensLayout->addStretch();
    // User (2026-09-21): Noise Floor Sensitivity sits level with, and to the right of, the Noise Floor Color button.
    noiseFloorColorLayout->addSpacing(24);
    noiseFloorColorLayout->addWidget(noiseFloorSensRow, 1);
    noiseFloorColorRow->setProperty("wideRow", true);

    // Waterfall floor color, 2026-08-21 (real reference Waterfall field "Low
    // Color", Display > RX1/RX2/TX). Live qApp property WaterfallWidget::
    // DbToColor reads directly for its palette's bottom stop - covers
    // RX1+RX2 with one picker, same pattern as every other color control
    // here. Unlike the others, an existing choice affects ALREADY-baked
    // rows too (WaterfallWidget::RefreshPalette), not just future ones -
    // see that method's own remarks for why a plain widget->update() alone
    // wouldn't be enough here.
    auto* waterfallFloorColorRow = new QWidget(guiTab);
    auto* waterfallFloorColorLayout = new QHBoxLayout(waterfallFloorColorRow);
    waterfallFloorColorLayout->setContentsMargins(0, 0, 0, 0);
    waterfallFloorColorLayout->addWidget(new QLabel("Waterfall Floor Color:", guiTab));
    QSettings waterfallFloorColorSettings;
    QString initialWaterfallFloorColor = waterfallFloorColorSettings.value("gui/waterfallFloorColor", "#000000").toString();
    qApp->setProperty("WaterfallFloorColor", initialWaterfallFloorColor);
    auto* waterfallFloorColorButton = new QPushButton("Waterfall Floor Color...", guiTab);
    connect(waterfallFloorColorButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow]() {
        QColor initial(qApp->property("WaterfallFloorColor").toString());
        QColor chosen = QColorDialog::getColor(initial, mw, "Waterfall Floor Color");
        if (!chosen.isValid()) return;
        qApp->setProperty("WaterfallFloorColor", chosen.name());
        QSettings().setValue("gui/waterfallFloorColor", chosen.name());
        if (mw->_waterfallWidget) mw->_waterfallWidget->RefreshPalette();
        if (mw->_waterfallWidget2) mw->_waterfallWidget2->RefreshPalette();
    });
    waterfallFloorColorLayout->addWidget(waterfallFloorColorButton);
    waterfallFloorColorLayout->addStretch();
    colorsGroupLayout->addWidget(waterfallFloorColorRow);

    // Waterfall opacity, 2026-08-21 (real reference Waterfall field
    // "Opacity", Display > RX1/RX2/TX) - live qApp property WaterfallWidget::
    // paintEvent reads directly (QPainter::setOpacity on the image draw
    // only, see that method's own remarks), same slider+% label pattern
    // as Trace/TX Filter Opacity above. 100% (fully opaque) default -
    // matches this class's own previous unconditional behavior exactly.
    auto* waterfallOpacityRow = new QWidget(guiTab);
    auto* waterfallOpacityLayout = new QHBoxLayout(waterfallOpacityRow);
    waterfallOpacityLayout->setContentsMargins(0, 0, 0, 0);
    waterfallOpacityLayout->addWidget(new QLabel("Waterfall Opacity:", guiTab));
    auto* waterfallOpacitySlider = new QSlider(Qt::Horizontal, guiTab);
    waterfallOpacitySlider->setRange(0, 100);
    QSettings waterfallOpacitySettings;
    int initialWaterfallOpacity = std::clamp(waterfallOpacitySettings.value("gui/waterfallOpacity", 100).toInt(), 0, 100);
    waterfallOpacitySlider->setValue(initialWaterfallOpacity);
    qApp->setProperty("WaterfallOpacity", initialWaterfallOpacity);
    connect(waterfallOpacitySlider, &QSlider::valueChanged, _mainWindow, [mw = _mainWindow](int value) {
        qApp->setProperty("WaterfallOpacity", value);
        QSettings settings;
        settings.setValue("gui/waterfallOpacity", value);
        if (mw->_waterfallWidget) mw->_waterfallWidget->update();
        if (mw->_waterfallWidget2) mw->_waterfallWidget2->update();
    });
    waterfallOpacityLayout->addWidget(waterfallOpacitySlider);
    auto* waterfallOpacityLabel = new QLabel(QString("%1%").arg(initialWaterfallOpacity), guiTab);
    waterfallOpacityLabel->setMinimumWidth(35);
    connect(waterfallOpacitySlider, &QSlider::valueChanged, waterfallOpacityLabel, [waterfallOpacityLabel](int value) {
        waterfallOpacityLabel->setText(QString("%1%").arg(value));
    });
    waterfallOpacityLayout->addWidget(waterfallOpacityLabel);
    // User (2026-09-21): Waterfall Opacity sits level with, and to the right of, the Waterfall Floor Color button.
    waterfallFloorColorLayout->addSpacing(24);
    waterfallFloorColorLayout->addWidget(waterfallOpacityRow, 1);
    waterfallFloorColorRow->setProperty("wideRow", true);

    // TX filter passband (the orange/yellow bandwidth shading band) opacity
    // slider, 2026-08-15 (user: "settings/gui option for the bandwidth
    // yellow bar opacity"). Same live-apply pattern as Trace Opacity above -
    // stored as a plain qApp property both SpectrumWidget's own passband
    // fillRect (spectrum_widget.cpp) and OpenGLSpectrumRenderer's own
    // passband quad (RenderTuningLine, opengl_spectrum_renderer.cpp) read
    // directly, so one slider covers RX1/RX2 and both CPU/GPU renderers.
    auto* txFilterOpacityRow = new QWidget(guiTab);
    auto* txFilterOpacityLayout = new QHBoxLayout(txFilterOpacityRow);
    txFilterOpacityLayout->setContentsMargins(0, 0, 0, 0);
    txFilterOpacityLayout->addWidget(new QLabel("TX Bandwidth Bar Opacity:", guiTab));
    auto* txFilterOpacitySlider = new QSlider(Qt::Horizontal, guiTab);
    txFilterOpacitySlider->setRange(0, 100);
    QSettings txFilterOpacitySettings;
    int initialTxFilterOpacity = std::clamp(txFilterOpacitySettings.value("gui/txFilterOpacity", 24).toInt(), 0, 100);
    txFilterOpacitySlider->setValue(initialTxFilterOpacity);
    qApp->setProperty("TxFilterOpacity", initialTxFilterOpacity);
    connect(txFilterOpacitySlider, &QSlider::valueChanged, _mainWindow, [mw = _mainWindow](int value) {
        qApp->setProperty("TxFilterOpacity", value);
        QSettings settings;
        settings.setValue("gui/txFilterOpacity", value);
        if (mw->_spectrumWidget) mw->_spectrumWidget->update();
        if (mw->_spectrumWidget2) mw->_spectrumWidget2->update();
        if (mw->_openglSpectrumWidget) mw->_openglSpectrumWidget->update();
        if (mw->_openglSpectrumWidget2) mw->_openglSpectrumWidget2->update();
        if (mw->_qrhiSpectrumWidget) mw->_qrhiSpectrumWidget->update();
        if (mw->_qrhiSpectrumWidget2) mw->_qrhiSpectrumWidget2->update();
    });
    txFilterOpacityLayout->addWidget(txFilterOpacitySlider);
    auto* txFilterOpacityLabel = new QLabel(QString("%1%").arg(initialTxFilterOpacity), guiTab);
    txFilterOpacityLabel->setMinimumWidth(35);
    connect(txFilterOpacitySlider, &QSlider::valueChanged, txFilterOpacityLabel, [txFilterOpacityLabel](int value) {
        txFilterOpacityLabel->setText(QString("%1%").arg(value));
    });
    txFilterOpacityLayout->addWidget(txFilterOpacityLabel);
    colorsGroupLayout->addWidget(txFilterOpacityRow);

    // RX1's own bandwidth-bar opacity (user, 2026-09-26: "the same option as the RX2 bandwidth bar opacity setting"). Until it is
    // chosen it follows the TX slider above, so nothing changes by default; "Same as TX" goes back to following. RX2's own row (below)
    // then follows RX1's. Read through RxBandwidthBarOpacityPercent (spectrum_grid_style.hpp).
    {
        auto* rx1OpacityRow = new QWidget(guiTab);
        auto* rx1OpacityLayout = new QHBoxLayout(rx1OpacityRow);
        rx1OpacityLayout->setContentsMargins(0, 0, 0, 0);
        rx1OpacityLayout->addWidget(new QLabel("RX1 Bandwidth Bar Opacity:", guiTab));
        auto* rx1OpacitySlider = new QSlider(Qt::Horizontal, guiTab);
        rx1OpacitySlider->setRange(0, 100);
        auto* rx1OpacityLabel = new QLabel(guiTab);
        rx1OpacityLabel->setMinimumWidth(35);
        auto* rx1SameButton = new QPushButton("Same as TX", guiTab);
        auto showFollowingTx = [rx1OpacitySlider, rx1OpacityLabel]() {
            const QVariant tx = qApp->property("TxFilterOpacity");
            const int pct = tx.isValid() ? tx.toInt() : 24;
            QSignalBlocker blocker(rx1OpacitySlider);
            rx1OpacitySlider->setValue(pct);
            rx1OpacityLabel->setText(QString("%1%").arg(pct));
        };
        auto refreshRx1 = [mw = _mainWindow]() {
            if (mw->_spectrumWidget) mw->_spectrumWidget->update();
            if (mw->_openglSpectrumWidget) mw->_openglSpectrumWidget->update();
            if (mw->_qrhiSpectrumWidget) mw->_qrhiSpectrumWidget->update();
            // RX2 follows RX1 until it has its own value.
            if (mw->_spectrumWidget2) mw->_spectrumWidget2->update();
            if (mw->_openglSpectrumWidget2) mw->_openglSpectrumWidget2->update();
            if (mw->_qrhiSpectrumWidget2) mw->_qrhiSpectrumWidget2->update();
        };
        const QVariant savedRx1 = QSettings().value("gui/rx1FilterOpacity");
        if (savedRx1.isValid()) {
            qApp->setProperty("Rx1FilterOpacity", savedRx1.toInt());
            rx1OpacitySlider->setValue(savedRx1.toInt());
            rx1OpacityLabel->setText(QString("%1%").arg(savedRx1.toInt()));
        } else {
            showFollowingTx();
        }
        connect(rx1OpacitySlider, &QSlider::valueChanged, _mainWindow, [rx1OpacityLabel, refreshRx1](int value) {
            rx1OpacityLabel->setText(QString("%1%").arg(value));
            qApp->setProperty("Rx1FilterOpacity", value);
            QSettings().setValue("gui/rx1FilterOpacity", value);
            refreshRx1();
        });
        connect(rx1SameButton, &QPushButton::clicked, _mainWindow, [showFollowingTx, refreshRx1]() {
            qApp->setProperty("Rx1FilterOpacity", QVariant());
            QSettings().remove("gui/rx1FilterOpacity");
            showFollowingTx();
            refreshRx1();
        });
        // While RX1 has no value of its own, its slider shows the TX one as it moves.
        connect(txFilterOpacitySlider, &QSlider::valueChanged, _mainWindow, [showFollowingTx](int) {
            if (!qApp->property("Rx1FilterOpacity").isValid()) showFollowingTx();
        });
        rx1OpacityLayout->addWidget(rx1OpacitySlider);
        rx1OpacityLayout->addWidget(rx1OpacityLabel);
        rx1OpacityLayout->addWidget(rx1SameButton);
        colorsGroupLayout->addWidget(rx1OpacityRow);
    }

    // Bandwidth bar color pickers, 2026-09-05 (user: "the band width bar
    // can we add a colour picker for that", clarified to separate RX/TX
    // pickers rather than one shared color) - same QColorDialog pattern as
    // Waterfall Floor Color above; RX/TX passband shading previously had a
    // hardcoded color each (teal/orange) with only opacity configurable.
    // Read by SpectrumWidget/OpenGLSpectrumRenderer/QRhiSpectrumRenderer's
    // own identical GetRxFilterBarColor/GetTxFilterBarColor methods, so one
    // picker covers RX1+RX2 and all 3 renderers.
    auto* rxFilterColorRow = new QWidget(guiTab);
    auto* rxFilterColorLayout = new QHBoxLayout(rxFilterColorRow);
    rxFilterColorLayout->setContentsMargins(0, 0, 0, 0);
    rxFilterColorLayout->addWidget(new QLabel("RX1 Bandwidth Bar Color:", guiTab));
    auto* rxFilterColorButton = new QPushButton("Choose...", guiTab);
    connect(rxFilterColorButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow]() {
        QColor initial(qApp->property("RxFilterBarColor").toString());
        if (!initial.isValid()) initial = QColor(0x3a, 0xd7, 0xd0);
        QColor chosen = QColorDialog::getColor(initial, mw, "RX Bandwidth Bar Color");
        if (!chosen.isValid()) return;
        qApp->setProperty("RxFilterBarColor", chosen.name());
        QSettings().setValue("gui/rxFilterBarColor", chosen.name());
        if (mw->_spectrumWidget) mw->_spectrumWidget->update();
        if (mw->_spectrumWidget2) mw->_spectrumWidget2->update();
        if (mw->_openglSpectrumWidget) mw->_openglSpectrumWidget->update();
        if (mw->_openglSpectrumWidget2) mw->_openglSpectrumWidget2->update();
        if (mw->_qrhiSpectrumWidget) mw->_qrhiSpectrumWidget->update();
        if (mw->_qrhiSpectrumWidget2) mw->_qrhiSpectrumWidget2->update();
    });
    rxFilterColorLayout->addWidget(rxFilterColorButton);
    rxFilterColorLayout->addStretch();
    accentColumn->addWidget(rxFilterColorRow); // under Meter Style (user, 2026-09-20)

    auto* txFilterColorRow = new QWidget(guiTab);
    auto* txFilterColorLayout = new QHBoxLayout(txFilterColorRow);
    txFilterColorLayout->setContentsMargins(0, 0, 0, 0);
    txFilterColorLayout->addWidget(new QLabel("TX Bandwidth Bar Color:", guiTab));
    auto* txFilterColorButton = new QPushButton("Choose...", guiTab);
    connect(txFilterColorButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow]() {
        QColor initial(qApp->property("TxFilterBarColor").toString());
        if (!initial.isValid()) initial = QColor(255, 165, 0);
        QColor chosen = QColorDialog::getColor(initial, mw, "TX Bandwidth Bar Color");
        if (!chosen.isValid()) return;
        qApp->setProperty("TxFilterBarColor", chosen.name());
        QSettings().setValue("gui/txFilterBarColor", chosen.name());
        if (mw->_spectrumWidget) mw->_spectrumWidget->update();
        if (mw->_spectrumWidget2) mw->_spectrumWidget2->update();
        if (mw->_openglSpectrumWidget) mw->_openglSpectrumWidget->update();
        if (mw->_openglSpectrumWidget2) mw->_openglSpectrumWidget2->update();
        if (mw->_qrhiSpectrumWidget) mw->_qrhiSpectrumWidget->update();
        if (mw->_qrhiSpectrumWidget2) mw->_qrhiSpectrumWidget2->update();
    });
    txFilterColorLayout->addWidget(txFilterColorButton);
    txFilterColorLayout->addStretch();
    accentColumn->addWidget(txFilterColorRow);

    // Notch (MNF) band color, 2026-09-21 (user: manual notch bands should use a fill like the bandwidth bar, with
    // the color a setting placed under TX Bandwidth Bar Color). Same qApp-property pattern; the fill opacity is the
    // same "Bandwidth Bar Opacity" slider the RX/TX bars use. Read by NotchOverlay on every paint.
    auto* notchColorRow = new QWidget(guiTab);
    auto* notchColorLayout = new QHBoxLayout(notchColorRow);
    notchColorLayout->setContentsMargins(0, 0, 0, 0);
    notchColorLayout->addWidget(new QLabel("RX1 Notch (MNF) Edge Color:", guiTab));
    auto* notchColorButton = new QPushButton("Choose...", guiTab);
    connect(notchColorButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow]() {
        QColor initial(qApp->property("NotchBarColor").toString());
        if (!initial.isValid()) initial = QColor(255, 60, 60);
        QColor chosen = QColorDialog::getColor(initial, mw, "Notch (MNF) Edge Color");
        if (!chosen.isValid()) return;
        qApp->setProperty("NotchBarColor", chosen.name());
        QSettings().setValue("gui/notchBarColor", chosen.name());
        if (mw->_notchOverlay) mw->_notchOverlay->update();
        if (mw->_notchOverlay2) mw->_notchOverlay2->update();
    });
    notchColorLayout->addWidget(notchColorButton);
    notchColorLayout->addStretch();
    accentColumn->addWidget(notchColorRow); // right under TX Bandwidth Bar Color

    // Notch fill: its own color (default = follow the edge/handle color) and its own opacity, independent of the
    // bandwidth-bar opacity slider (user, 2026-09-21).
    auto* notchFillColorRow = new QWidget(guiTab);
    auto* notchFillColorLayout = new QHBoxLayout(notchFillColorRow);
    notchFillColorLayout->setContentsMargins(0, 0, 0, 0);
    notchFillColorLayout->addWidget(new QLabel("RX1 Notch (MNF) Fill Color:", guiTab));
    auto* notchFillColorButton = new QPushButton("Choose...", guiTab);
    auto* notchFillResetButton = new QPushButton("Same as edge", guiTab);
    connect(notchFillColorButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow]() {
        QColor initial(qApp->property("NotchFillColor").toString());
        if (!initial.isValid()) initial = QColor(qApp->property("NotchBarColor").toString());
        if (!initial.isValid()) initial = QColor(255, 60, 60);
        QColor chosen = QColorDialog::getColor(initial, mw, "Notch (MNF) Fill Color");
        if (!chosen.isValid()) return;
        qApp->setProperty("NotchFillColor", chosen.name());
        QSettings().setValue("gui/notchFillColor", chosen.name());
        if (mw->_notchOverlay) mw->_notchOverlay->update();
        if (mw->_notchOverlay2) mw->_notchOverlay2->update();
    });
    connect(notchFillResetButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow]() {
        qApp->setProperty("NotchFillColor", QVariant());
        QSettings().remove("gui/notchFillColor");
        if (mw->_notchOverlay) mw->_notchOverlay->update();
        if (mw->_notchOverlay2) mw->_notchOverlay2->update();
    });
    notchFillColorLayout->addWidget(notchFillColorButton);
    notchFillColorLayout->addWidget(notchFillResetButton);
    notchFillColorLayout->addStretch();
    accentColumn->addWidget(notchFillColorRow);

    auto* notchFillOpacityRow = new QWidget(guiTab);
    auto* notchFillOpacityLayout = new QHBoxLayout(notchFillOpacityRow);
    notchFillOpacityLayout->setContentsMargins(0, 0, 0, 0);
    notchFillOpacityLayout->addWidget(new QLabel("RX1 Notch (MNF) Fill Opacity:", guiTab));
    auto* notchFillOpacitySlider = new QSlider(Qt::Horizontal, guiTab);
    notchFillOpacitySlider->setRange(0, 100);
    const int initialNotchFillOpacity = std::clamp(QSettings().value("gui/notchFillOpacity", 40).toInt(), 0, 100);
    notchFillOpacitySlider->setValue(initialNotchFillOpacity);
    qApp->setProperty("NotchFillOpacity", initialNotchFillOpacity);
    auto* notchFillOpacityLabel = new QLabel(QString("%1%").arg(initialNotchFillOpacity), guiTab);
    notchFillOpacityLabel->setMinimumWidth(35);
    connect(notchFillOpacitySlider, &QSlider::valueChanged, _mainWindow,
            [mw = _mainWindow, notchFillOpacityLabel](int value) {
                notchFillOpacityLabel->setText(QString("%1%").arg(value));
                qApp->setProperty("NotchFillOpacity", value);
                QSettings().setValue("gui/notchFillOpacity", value);
                if (mw->_notchOverlay) mw->_notchOverlay->update();
                if (mw->_notchOverlay2) mw->_notchOverlay2->update();
            });
    notchFillOpacityLayout->addWidget(notchFillOpacitySlider);
    notchFillOpacityLayout->addWidget(notchFillOpacityLabel);
    accentColumn->addWidget(notchFillOpacityRow);
    accentColumn->addSpacing(40); // gap between the RX1 block and the RX2 block below (user, 2026-09-21)

    // RX2's own bandwidth-bar and notch colors/opacity (user, 2026-09-21: RX2 should have the same custom-color options as
    // RX1). Each one FOLLOWS RX1's setting until it is chosen; "Same as RX1" goes back to following. The renderers and the
    // notch overlay read the Rx2* properties first (spectrum_grid_style.hpp, notch_overlay.cpp).
    {
        auto refreshAll = [mw = _mainWindow]() {
            if (mw->_spectrumWidget2) mw->_spectrumWidget2->update();
            if (mw->_openglSpectrumWidget2) mw->_openglSpectrumWidget2->update();
            if (mw->_qrhiSpectrumWidget2) mw->_qrhiSpectrumWidget2->update();
            if (mw->_notchOverlay2) mw->_notchOverlay2->update();
        };
        // The RX2 settings are listed one per row in a block of their own, right below the RX1 ones (user, 2026-09-21: side by side was too
        // confusing to read). `pairWith` is the RX1 counterpart, kept only for reference.
        auto attach = [this, accentColumn](QWidget* /*rx1Row*/, QWidget* rx2Row) { accentColumn->addWidget(rx2Row); };
        auto addColorRow = [&, refreshAll](QWidget* pairWith, const QString& label, const char* property, const QString& settingsKey,
                                           const QColor& fallback, const QString& dialogTitle) {
            auto* row = new QWidget(guiTab);
            auto* rowLayout = new QHBoxLayout(row);
            rowLayout->setContentsMargins(0, 0, 0, 0);
            rowLayout->addWidget(new QLabel(label, guiTab));
            auto* chooseButton = new QPushButton("Choose...", guiTab);
            auto* sameButton = new QPushButton("Same as RX1", guiTab);
            connect(chooseButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow, property, settingsKey, fallback, dialogTitle, refreshAll]() {
                QColor initial(qApp->property(property).toString());
                if (!initial.isValid()) initial = fallback;
                const QColor chosen = QColorDialog::getColor(initial, mw, dialogTitle);
                if (!chosen.isValid()) return;
                qApp->setProperty(property, chosen.name());
                QSettings().setValue(settingsKey, chosen.name());
                refreshAll();
            });
            connect(sameButton, &QPushButton::clicked, _mainWindow, [property, settingsKey, refreshAll]() {
                qApp->setProperty(property, QVariant());
                QSettings().remove(settingsKey);
                refreshAll();
            });
            rowLayout->addWidget(chooseButton);
            rowLayout->addWidget(sameButton);
            rowLayout->addStretch();
            attach(pairWith, row);
            const QString saved = QSettings().value(settingsKey).toString();
            if (!saved.isEmpty()) qApp->setProperty(property, saved);
        };
        auto addOpacityRow = [&, refreshAll](QWidget* pairWith, const QString& label, const char* property, const QString& settingsKey,
                                             int followDefault, const char* rx1Property) {
            auto* row = new QWidget(guiTab);
            auto* rowLayout = new QHBoxLayout(row);
            rowLayout->setContentsMargins(0, 0, 0, 0);
            rowLayout->addWidget(new QLabel(label, guiTab));
            auto* slider = new QSlider(Qt::Horizontal, guiTab);
            slider->setRange(0, 100);
            slider->setFixedWidth(90);
            auto* valueLabel = new QLabel(guiTab);
            valueLabel->setMinimumWidth(35);
            auto* sameButton = new QPushButton("Same as RX1", guiTab);
            const QVariant saved = QSettings().value(settingsKey);
            auto showFollowing = [slider, valueLabel, rx1Property, followDefault]() {
                QVariant v = qApp->property(rx1Property);
                if (!v.isValid()) v = qApp->property("TxFilterOpacity");   // RX1 has no value of its own: RX2 follows the TX bar's
                const int pct = v.isValid() ? v.toInt() : followDefault;
                QSignalBlocker blocker(slider);
                slider->setValue(pct);
                valueLabel->setText(QString("%1%").arg(pct));
            };
            if (saved.isValid()) {
                qApp->setProperty(property, saved.toInt());
                slider->setValue(saved.toInt());
                valueLabel->setText(QString("%1%").arg(saved.toInt()));
            } else {
                showFollowing();
            }
            connect(slider, &QSlider::valueChanged, _mainWindow, [property, settingsKey, valueLabel, refreshAll](int v) {
                valueLabel->setText(QString("%1%").arg(v));
                qApp->setProperty(property, v);
                QSettings().setValue(settingsKey, v);
                refreshAll();
            });
            connect(sameButton, &QPushButton::clicked, _mainWindow, [property, settingsKey, showFollowing, refreshAll]() {
                qApp->setProperty(property, QVariant());
                QSettings().remove(settingsKey);
                showFollowing();
                refreshAll();
            });
            rowLayout->addWidget(slider);
            rowLayout->addWidget(valueLabel);
            rowLayout->addWidget(sameButton);
            attach(pairWith, row);
        };
        addColorRow(rxFilterColorRow, "RX2 Bandwidth Bar Color:", "Rx2FilterBarColor", "gui/rx2FilterBarColor", QColor(0x3a, 0xd7, 0xd0), "RX2 Bandwidth Bar Color");
        addOpacityRow(txFilterOpacityRow, "RX2 Bandwidth Bar Opacity:", "Rx2FilterOpacity", "gui/rx2FilterOpacity", 24, "Rx1FilterOpacity");
        addColorRow(notchColorRow, "RX2 Notch (MNF) Edge Color:", "Rx2NotchBarColor", "gui/rx2NotchBarColor", QColor(255, 60, 60), "RX2 Notch (MNF) Edge Color");
        addColorRow(notchFillColorRow, "RX2 Notch (MNF) Fill Color:", "Rx2NotchFillColor", "gui/rx2NotchFillColor", QColor(255, 60, 60), "RX2 Notch (MNF) Fill Color");
        addOpacityRow(notchFillOpacityRow, "RX2 Notch (MNF) Fill Opacity:", "Rx2NotchFillOpacity", "gui/rx2NotchFillOpacity", 40, "NotchFillOpacity");
    }


    // Restore persisted bandwidth bar colors on startup, mirroring
    // Waterfall Floor Color's own qApp-property-seeding pattern (this
    // block has no live control to read an initial value FROM, unlike a
    // slider/checkbox, so it's seeded directly from QSettings here).
    QSettings rxFilterColorSettings;
    QString savedRxFilterColor = rxFilterColorSettings.value("gui/rxFilterBarColor").toString();
    if (!savedRxFilterColor.isEmpty()) qApp->setProperty("RxFilterBarColor", savedRxFilterColor);
    QString savedTxFilterColor = rxFilterColorSettings.value("gui/txFilterBarColor").toString();
    if (!savedTxFilterColor.isEmpty()) qApp->setProperty("TxFilterBarColor", savedTxFilterColor);
    QString savedNotchColor = rxFilterColorSettings.value("gui/notchBarColor").toString();
    if (!savedNotchColor.isEmpty()) qApp->setProperty("NotchBarColor", savedNotchColor);
    QString savedNotchFillColor = rxFilterColorSettings.value("gui/notchFillColor").toString();
    if (!savedNotchFillColor.isEmpty()) qApp->setProperty("NotchFillColor", savedNotchFillColor);

    // Spectrum DX spot label (flag+callsign, on the spectrum/waterfall
    // display itself) color/font pickers, 2026-09-05 - the user's actual
    // target for "add user selectable colour and fonts for the spots
    // titles" (clarified after the Map picker above turned out to be the
    // wrong widget: "i need these pots titles to show up with selected
    // colour on the maps in the waterfall" -> "sorry the spectrum display
    // not waterfall"). Read by SpectrumWidget/OpenGLSpectrumRenderer/
    // QRhiSpectrumRenderer's own identical GetSpotFont/GetSpotTextColor
    // methods, so one picker pair covers RX1+RX2 and all 3 renderers, same
    // as the bandwidth bar color pickers above. NOTE: picking a font
    // other than the GPU renderers' own "Courier" default is just a plain
    // font swap here - no flag-glyph-shaping concern like the Map picker
    // has, since these labels are plain callsign/frequency text only.
    auto* spotColorRow = new QWidget(guiTab);
    auto* spotColorLayout = new QHBoxLayout(spotColorRow);
    spotColorLayout->setContentsMargins(0, 0, 0, 0);
    spotColorLayout->addWidget(new QLabel("DX Spot Text Color:", guiTab));
    auto* spotColorButton = new QPushButton("Choose...", guiTab);
    connect(spotColorButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow]() {
        QColor initial(qApp->property("SpotTextColor").toString());
        if (!initial.isValid()) initial = QColor(0, 220, 255);
        QColor chosen = QColorDialog::getColor(initial, mw, "DX Spot Text Color");
        if (!chosen.isValid()) return;
        qApp->setProperty("SpotTextColor", chosen.name());
        QSettings().setValue("gui/spotTextColor", chosen.name());
        if (mw->_spectrumWidget) mw->_spectrumWidget->update();
        if (mw->_spectrumWidget2) mw->_spectrumWidget2->update();
        if (mw->_openglSpectrumWidget) mw->_openglSpectrumWidget->update();
        if (mw->_openglSpectrumWidget2) mw->_openglSpectrumWidget2->update();
        if (mw->_qrhiSpectrumWidget) mw->_qrhiSpectrumWidget->update();
        if (mw->_qrhiSpectrumWidget2) mw->_qrhiSpectrumWidget2->update();
    });
    spotColorLayout->addWidget(spotColorButton);
    spotColorLayout->addStretch();
    colorsGroupLayout->addWidget(spotColorRow);

    // How far down the spectrum the DX spot (and decode) names are drawn - user, 2026-12-13.
    auto* spotHeightRow = new QWidget(guiTab);
    auto* spotHeightLayout = new QHBoxLayout(spotHeightRow);
    spotHeightLayout->setContentsMargins(0, 0, 0, 0);
    spotHeightLayout->addWidget(new QLabel("DX Spot Height:", guiTab));
    auto* spotHeightSpin = new QSpinBox(guiTab);
    spotHeightSpin->setRange(0, 60);
    spotHeightSpin->setSingleStep(5);
    spotHeightSpin->setSuffix(" % down");
    spotHeightSpin->setToolTip("How far below the top of the spectrum the DX spot names sit, as a part of the height.");
    spotHeightSpin->setValue(std::clamp(QSettings().value("gui/spotDropPercent", kDefaultSpotDropPercent).toInt(), 0, 60));
    qApp->setProperty("SpotDropPercent", spotHeightSpin->value());
    auto* spotFollowCheck = new QCheckBox("Follow the signal", guiTab);
    spotFollowCheck->setToolTip("Each name sits just above its own signal, and above the peak-hold line when that is on.");
    spotFollowCheck->setChecked(QSettings().value("gui/spotFollowSignal", true).toBool());
    qApp->setProperty("SpotFollowSignal", spotFollowCheck->isChecked());
    spotHeightSpin->setEnabled(!spotFollowCheck->isChecked());
    connect(spotFollowCheck, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow, spotHeightSpin](bool follow) {
        qApp->setProperty("SpotFollowSignal", follow);
        QSettings().setValue("gui/spotFollowSignal", follow);
        spotHeightSpin->setEnabled(!follow);
        for (QWidget* spectrum : std::initializer_list<QWidget*>{mw->_spectrumWidget, mw->_spectrumWidget2, mw->_openglSpectrumWidget,
                                                                 mw->_openglSpectrumWidget2, mw->_qrhiSpectrumWidget, mw->_qrhiSpectrumWidget2})
            if (spectrum) spectrum->update();
    });
    spotHeightLayout->addWidget(spotFollowCheck);
    connect(spotHeightSpin, QOverload<int>::of(&QSpinBox::valueChanged), _mainWindow, [mw = _mainWindow](int percent) {
        qApp->setProperty("SpotDropPercent", percent);
        QSettings().setValue("gui/spotDropPercent", percent);
        for (QWidget* spectrum : std::initializer_list<QWidget*>{mw->_spectrumWidget, mw->_spectrumWidget2, mw->_openglSpectrumWidget,
                                                                 mw->_openglSpectrumWidget2, mw->_qrhiSpectrumWidget, mw->_qrhiSpectrumWidget2})
            if (spectrum) spectrum->update();
    });
    spotHeightLayout->addWidget(spotHeightSpin);
    spotHeightLayout->addStretch();
    colorsGroupLayout->addWidget(spotHeightRow);

    auto* spotFontRow = new QWidget(guiTab);
    auto* spotFontLayout = new QHBoxLayout(spotFontRow);
    spotFontLayout->setContentsMargins(0, 0, 0, 0);
    spotFontLayout->addWidget(new QLabel("DX Spot Text Font:", guiTab));
    auto* spotFontButton = new QPushButton("Choose...", guiTab);
    connect(spotFontButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow]() {
        QFont initial;
        QString savedFamily = qApp->property("SpotFontFamily").toString();
        initial.setFamily(savedFamily.isEmpty() ? "Courier" : savedFamily);
        QVariant savedSize = qApp->property("SpotFontSize");
        initial.setPointSizeF(savedSize.isValid() ? savedSize.toDouble() : 8.0);
        bool ok = false;
        QFont chosen = QFontDialog::getFont(&ok, initial, mw, "DX Spot Text Font");
        if (!ok) return;
        qApp->setProperty("SpotFontFamily", chosen.family());
        qApp->setProperty("SpotFontSize", chosen.pointSizeF());
        QSettings settings;
        settings.setValue("gui/spotFontFamily", chosen.family());
        settings.setValue("gui/spotFontSize", chosen.pointSizeF());
        if (mw->_spectrumWidget) mw->_spectrumWidget->update();
        if (mw->_spectrumWidget2) mw->_spectrumWidget2->update();
        if (mw->_openglSpectrumWidget) mw->_openglSpectrumWidget->update();
        if (mw->_openglSpectrumWidget2) mw->_openglSpectrumWidget2->update();
        if (mw->_qrhiSpectrumWidget) mw->_qrhiSpectrumWidget->update();
        if (mw->_qrhiSpectrumWidget2) mw->_qrhiSpectrumWidget2->update();
    });
    spotFontLayout->addWidget(spotFontButton);
    spotFontLayout->addStretch();
    // User (2026-09-21): DX Spot Text Font sits level with, and to the right of, the DX Spot Text Color button.
    spotColorLayout->addSpacing(24);
    spotColorLayout->addWidget(spotFontRow, 1);
    spotColorRow->setProperty("wideRow", true);

    QString savedSpotColor = rxFilterColorSettings.value("gui/spotTextColor").toString();
    if (!savedSpotColor.isEmpty()) qApp->setProperty("SpotTextColor", savedSpotColor);
    QString savedSpotFontFamily = rxFilterColorSettings.value("gui/spotFontFamily").toString();
    if (!savedSpotFontFamily.isEmpty()) qApp->setProperty("SpotFontFamily", savedSpotFontFamily);
    QVariant savedSpotFontSize = rxFilterColorSettings.value("gui/spotFontSize");
    if (savedSpotFontSize.isValid()) qApp->setProperty("SpotFontSize", savedSpotFontSize.toDouble());

    // Spectrum grid on/off, 2026-08-15 (user: "the grid showing in the
    // spectrum have option to turn that on or off") - live qApp property,
    // read by both SpectrumWidget::paintEvent (CPU) and
    // OpenGLSpectrumRenderer::RenderGrid (GPU), covers RX1+RX2.
    auto* gridEnabledCheck = new QCheckBox("Show Spectrum Grid", guiTab);
    gridEnabledCheck->setObjectName("spectrumGridCheck");   // also on the RX1 / RX2 spectrum right-click menus
    QSettings gridSettings;
    bool initialGridEnabled = gridSettings.value("gui/spectrumGridEnabled", true).toBool();
    gridEnabledCheck->setChecked(initialGridEnabled);
    qApp->setProperty("SpectrumGridEnabled", initialGridEnabled);
    connect(gridEnabledCheck, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow](bool checked) {
        qApp->setProperty("SpectrumGridEnabled", checked);
        QSettings().setValue("gui/spectrumGridEnabled", checked);
        if (mw->_spectrumWidget) mw->_spectrumWidget->update();
        if (mw->_spectrumWidget2) mw->_spectrumWidget2->update();
        if (mw->_openglSpectrumWidget) mw->_openglSpectrumWidget->update();
        if (mw->_openglSpectrumWidget2) mw->_openglSpectrumWidget2->update();
    });
    // Grid color + opacity, 2026-09-21 (user: "the show spectrum grid have a colour picker for that and an opacity
    // slider and place the new tab to the left of the show spectrum grid tab"): one row, color picker + opacity
    // slider on the left, the Show checkbox on the right. Shared by all three spectrum renderers through
    // spectrum_grid_style.hpp.
    auto* gridRow = new QWidget(guiTab);
    auto* gridRowLayout = new QHBoxLayout(gridRow);
    gridRowLayout->setContentsMargins(0, 0, 0, 0);
    auto refreshSpectra = [mw = _mainWindow]() {
        if (mw->_spectrumWidget) mw->_spectrumWidget->update();
        if (mw->_spectrumWidget2) mw->_spectrumWidget2->update();
        if (mw->_openglSpectrumWidget) mw->_openglSpectrumWidget->update();
        if (mw->_openglSpectrumWidget2) mw->_openglSpectrumWidget2->update();
        if (mw->_qrhiSpectrumWidget) mw->_qrhiSpectrumWidget->update();
        if (mw->_qrhiSpectrumWidget2) mw->_qrhiSpectrumWidget2->update();
    };
    auto* gridColorButton = new QPushButton("Grid Color...", guiTab);
    connect(gridColorButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow, refreshSpectra]() {
        QColor initial(qApp->property("SpectrumGridColor").toString());
        if (!initial.isValid()) initial = QColor(0x66, 0x66, 0x66);
        QColor chosen = QColorDialog::getColor(initial, mw, "Spectrum Grid Color");
        if (!chosen.isValid()) return;
        qApp->setProperty("SpectrumGridColor", chosen.name());
        QSettings().setValue("gui/spectrumGridColor", chosen.name());
        refreshSpectra();
    });
    const QString savedGridColor = gridSettings.value("gui/spectrumGridColor").toString();
    if (!savedGridColor.isEmpty()) qApp->setProperty("SpectrumGridColor", savedGridColor);
    auto* gridOpacitySlider = new QSlider(Qt::Horizontal, guiTab);
    gridOpacitySlider->setRange(0, 100);
    gridOpacitySlider->setFixedWidth(90);
    const int initialGridOpacity = std::clamp(gridSettings.value("gui/spectrumGridOpacity", 30).toInt(), 0, 100);
    gridOpacitySlider->setValue(initialGridOpacity);
    qApp->setProperty("SpectrumGridOpacity", initialGridOpacity);
    auto* gridOpacityLabel = new QLabel(QString("%1%").arg(initialGridOpacity), guiTab);
    gridOpacityLabel->setMinimumWidth(35);
    connect(gridOpacitySlider, &QSlider::valueChanged, _mainWindow, [gridOpacityLabel, refreshSpectra](int value) {
        gridOpacityLabel->setText(QString("%1%").arg(value));
        qApp->setProperty("SpectrumGridOpacity", value);
        QSettings().setValue("gui/spectrumGridOpacity", value);
        refreshSpectra();
    });
    gridRowLayout->addWidget(gridColorButton);
    gridRowLayout->addWidget(new QLabel("Opacity:", guiTab));
    gridRowLayout->addWidget(gridOpacitySlider);
    gridRowLayout->addWidget(gridOpacityLabel);
    gridRowLayout->addSpacing(12);
    gridRowLayout->addWidget(gridEnabledCheck);
    gridRowLayout->addStretch();
    gridRow->setProperty("wideRow", true); // holds the color, opacity and the Show checkbox side by side
    colorsGroupLayout->addWidget(gridRow);

    // Spectrum Insight (2026-10-17): peak markers over the RX1/RX2 spectrum. Live qApp
    // properties read by SpectrumInsightOverlay (shared by both receivers), saved under gui/insight*. All off by default.
    {
        QSettings insightSettings;
        qApp->setProperty("InsightMarkers", insightSettings.value("gui/insightMarkers", false).toBool());
        qApp->setProperty("InsightMarkerCount", std::clamp(insightSettings.value("gui/insightMarkerCount", 4).toInt(), 1, 12));
        qApp->setProperty("InsightMarkerHold", std::clamp(insightSettings.value("gui/insightMarkerHold", 3).toInt(), 0, 30));

        auto* insightRow = new QWidget(guiTab);
        auto* insightLayout = new QHBoxLayout(insightRow);
        insightLayout->setContentsMargins(0, 0, 0, 0);
        auto* markersCheck = new QCheckBox("Peak markers", guiTab);
        markersCheck->setChecked(qApp->property("InsightMarkers").toBool());
        markersCheck->setToolTip("Labels the strongest signals on the RX1 and RX2 spectrum.");   // its own: not the meters' tip of the same name
        auto* markerCountSpin = new QSpinBox(guiTab);
        markerCountSpin->setAccessibleName("Peak marker count");   // picks its tooltip
        markerCountSpin->setRange(1, 12);
        markerCountSpin->setValue(qApp->property("InsightMarkerCount").toInt());
        auto* markerHoldSpin = new QSpinBox(guiTab);
        markerHoldSpin->setRange(0, 30);
        markerHoldSpin->setSuffix(" s hold");
        markerHoldSpin->setSpecialValueText("No hold");
        markerHoldSpin->setValue(qApp->property("InsightMarkerHold").toInt());
        const auto refreshInsight = [mw = _mainWindow] {
            if (mw->_insightOverlay) mw->_insightOverlay->update();
            if (mw->_insightOverlay2) mw->_insightOverlay2->update();
        };
        connect(markersCheck, &QCheckBox::toggled, _mainWindow, [refreshInsight](bool on) {
            qApp->setProperty("InsightMarkers", on);
            QSettings().setValue("gui/insightMarkers", on);
            refreshInsight();
        });
        connect(markerCountSpin, QOverload<int>::of(&QSpinBox::valueChanged), _mainWindow, [](int v) {
            qApp->setProperty("InsightMarkerCount", v);
            QSettings().setValue("gui/insightMarkerCount", v);
        });
        connect(markerHoldSpin, QOverload<int>::of(&QSpinBox::valueChanged), _mainWindow, [](int v) {
            qApp->setProperty("InsightMarkerHold", v);
            QSettings().setValue("gui/insightMarkerHold", v);
        });
        insightLayout->addWidget(new QLabel("Spectrum Insight:", guiTab));
        insightLayout->addSpacing(12);
        insightLayout->addWidget(markersCheck);
        auto* agcLinesCheck = new QCheckBox("AGC lines", guiTab);
        agcLinesCheck->setChecked(QSettings().value("gui/agcLines", false).toBool());
        agcLinesCheck->setToolTip("<qt>Draws each receiver's AGC knee on its spectrum: signals above the line are held at a steady loudness, weaker ones "
                                  "get full gain. Drag the tag at the right to change the AGC Threshold (not while Auto AGC sets it). In Slow and Long, "
                                  "a second line shows where the hang time applies.</qt>");
        connect(agcLinesCheck, &QCheckBox::toggled, _mainWindow, [](bool on) {
            qApp->setProperty("AgcLines", on);
            QSettings().setValue("gui/agcLines", on);
        });
        insightLayout->addWidget(agcLinesCheck);
        insightLayout->addWidget(markerCountSpin);
        insightLayout->addWidget(markerHoldSpin);
        insightLayout->addStretch();
        insightRow->setProperty("wideRow", true);
        colorsGroupLayout->addWidget(insightRow);
    }

    // From "Background Image" downwards the rows are narrower and left-aligned (user, 2026-09-20); the gradient
    // boxes above keep their full width.
    for (int i = narrowRowsStart; i >= 0 && i < colorsGroupLayout->count(); i++) {
        if (QWidget* rowWidget = colorsGroupLayout->itemAt(i)->widget()) {
            if (qobject_cast<GradientBoxWidget*>(rowWidget)) continue; // gradient boxes keep their own compact width
            // Rows that now hold two controls side by side (color button + opacity/sensitivity) get more room.
            rowWidget->setMaximumWidth(rowWidget->property("wideRow").toBool() ? 760 : 440);
            colorsGroupLayout->setAlignment(rowWidget, Qt::AlignLeft);
        }
    }

    // 3D Waterfall (experimental, fun), 2026-08-24 - user asked to "have a
    // go" at a 3D terrain waterfall after browsing SDR-Radio's own 3D
    // waterfall + the open-source Spectrum3D project. Swaps
    // _waterfallStack/_waterfallStack2 between the real 2D WaterfallWidget
    // (default) and the new Waterfall3DWidget - see that class's own
    // header remarks for the full design. OFF by default, matching this
    // codebase's own established convention for opt-in/experimental
    // visual features.
    _mainWindow->_waterfall3DEnabledCheck = new QCheckBox("RX1 3D Waterfall (experimental)", guiTab);
    _mainWindow->_waterfall3DEnabledCheck->setChecked(false);
    // QRhi rewrite Phase 3 (2026-09-03) - QRhi/OpenGL twin, same
    // _waterfallStack (index 2) as the OpenGL 3D toggle just above. Both
    // checkboxes constructed before either is connected, same reasoning as
    // QRhiSpectrumRenderer's own settings-checkbox wiring (Phase 2) - each
    // lambda can then capture the OTHER by plain value as an already-valid
    // pointer, not a dangling reference to a not-yet-constructed local.
    auto* useQRhiWaterfall3DCheck = new QCheckBox("RX1 3D Waterfall (QRhi, experimental)", guiTab);
    _mainWindow->_qrhiWaterfall3DEnabledCheck = useQRhiWaterfall3DCheck;
    useQRhiWaterfall3DCheck->setChecked(false);
    // Connect BEFORE PersistCheck's own restore below - PersistCheck calls
    // setChecked() itself to restore a persisted value, which only
    // reaches THIS lambda (and so only actually swaps the stack on
    // restore) if the connection already exists by the time that fires.
    connect(_mainWindow->_waterfall3DEnabledCheck, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow, useQRhiWaterfall3DCheck, box = _mainWindow->_waterfall3DEnabledCheck](bool checked) {
        if (!GpuOptionAllowed(mw, box, checked)) return;
        // Mutually exclusive with the QRhi 3D toggle - same "checking one
        // un-checks the other" precedent as the spectrum renderer's own
        // OpenGL/QRhi checkboxes (Phase 2).
        if (checked && useQRhiWaterfall3DCheck->isChecked()) {
            useQRhiWaterfall3DCheck->setChecked(false);
        }
        mw->_useQRhiWaterfall3D = false;
        // 2026-09-04 - construct on first enable, not before. See
        // EnsureWaterfall3DWidget[2]'s own remarks (main_window.hpp).
        if (checked) mw->EnsureWaterfall3DWidget(); // RX1 only - RX2 has its own checkbox (2026-09-24)
        // QRhi rewrite Phase 5 (2026-09-03) - SelectGpuStackPage, not a
        // hardcoded index: under Direct3D11 backend mode _waterfall3DWidget
        // doesn't exist at all, so this checkbox falls back to the QRhi
        // widget (now Direct3D11-backed) instead of landing nowhere.
        MainWindow::SelectGpuStackPage(mw->_waterfallStack, mw->_waterfallWidget, mw->_waterfall3DWidget,
                                        mw->_qrhiWaterfall3DWidget, checked, false);
    });
    PersistCheck(_mainWindow->_waterfall3DEnabledCheck, "gui/waterfall3DEnabled");
    renderingGroupLayout->addWidget(_mainWindow->_waterfall3DEnabledCheck);

    connect(useQRhiWaterfall3DCheck, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow, useQRhiWaterfall3DCheck](bool checked) {
        if (!GpuOptionAllowed(mw, useQRhiWaterfall3DCheck, checked)) return;
        if (checked && mw->_waterfall3DEnabledCheck && mw->_waterfall3DEnabledCheck->isChecked()) {
            mw->_waterfall3DEnabledCheck->setChecked(false);
        }
        mw->_useQRhiWaterfall3D = checked;
        // 2026-09-04 - construct on first enable, not before. See
        // EnsureQRhiWaterfall3DWidget[2]'s own remarks (main_window.hpp).
        if (checked) mw->EnsureQRhiWaterfall3DWidget(); // RX1 only - RX2 has its own checkbox (2026-09-24)
        MainWindow::SelectGpuStackPage(mw->_waterfallStack, mw->_waterfallWidget, mw->_waterfall3DWidget,
                                        mw->_qrhiWaterfall3DWidget, false, checked);
    });
    PersistCheck(useQRhiWaterfall3DCheck, "gui/waterfall3DQRhiEnabled");
    renderingGroupLayout->addWidget(useQRhiWaterfall3DCheck);

    // ---- RX2's own 3D Waterfall on/off checkboxes, 2026-09-24 (user: "give rx2 the same options as rx1") ----
    // Exact mirror of RX1's two just above, own settings keys ("...Rx2"), driving _waterfallStack2 only. On the
    // first run after this change the RX2 keys don't exist yet, so each is seeded from RX1's saved value - RX2 then
    // looks exactly as it did before the split (it used to follow RX1's single shared switch) until the user
    // changes it.
    {
        QSettings seed;
        for (const char* base : {"gui/waterfall3DEnabled", "gui/waterfall3DQRhiEnabled", "gui/waterfall3DOpacity",
                                 "gui/waterfall3DGradientSelectedId", "gui/waterfall3DGradientPresetName",
                                 "gui/waterfall3DQuality", "gui/waterfall3DMeshStyle", "gui/waterfall3DCamera", "gui/waterfall3DHistoryDepthRows",
                                 "gui/waterfall3DGain", "gui/waterfall3DSmoothing"}) {
            const QString rx2Key = QString(base) + "Rx2";
            if (!seed.contains(rx2Key) && seed.contains(base)) seed.setValue(rx2Key, seed.value(base));
        }
    }
    _mainWindow->_waterfall3DEnabledCheck2 = new QCheckBox("RX2 3D Waterfall (experimental)", guiTab);
    _mainWindow->_waterfall3DEnabledCheck2->setChecked(false);
    auto* useQRhiWaterfall3DCheck2 = new QCheckBox("RX2 3D Waterfall (QRhi, experimental)", guiTab);
    _mainWindow->_qrhiWaterfall3DEnabledCheck2 = useQRhiWaterfall3DCheck2;
    useQRhiWaterfall3DCheck2->setChecked(false);
    connect(_mainWindow->_waterfall3DEnabledCheck2, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow, useQRhiWaterfall3DCheck2, box = _mainWindow->_waterfall3DEnabledCheck2](bool checked) {
        if (!GpuOptionAllowed(mw, box, checked)) return;
        if (checked && useQRhiWaterfall3DCheck2->isChecked()) useQRhiWaterfall3DCheck2->setChecked(false); // mutually exclusive, same as RX1's
        mw->_useQRhiWaterfall3D2 = false;
        if (checked) mw->EnsureWaterfall3DWidget2();
        MainWindow::SelectGpuStackPage(mw->_waterfallStack2, mw->_waterfallWidget2, mw->_waterfall3DWidget2,
                                        mw->_qrhiWaterfall3DWidget2, checked, false);
    });
    PersistCheck(_mainWindow->_waterfall3DEnabledCheck2, "gui/waterfall3DEnabledRx2");
    renderingGroupLayout->addWidget(_mainWindow->_waterfall3DEnabledCheck2);
    connect(useQRhiWaterfall3DCheck2, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow, useQRhiWaterfall3DCheck2](bool checked) {
        if (!GpuOptionAllowed(mw, useQRhiWaterfall3DCheck2, checked)) return;
        if (checked && mw->_waterfall3DEnabledCheck2 && mw->_waterfall3DEnabledCheck2->isChecked()) {
            mw->_waterfall3DEnabledCheck2->setChecked(false);
        }
        mw->_useQRhiWaterfall3D2 = checked;
        if (checked) mw->EnsureQRhiWaterfall3DWidget2();
        MainWindow::SelectGpuStackPage(mw->_waterfallStack2, mw->_waterfallWidget2, mw->_waterfall3DWidget2,
                                        mw->_qrhiWaterfall3DWidget2, false, checked);
    });
    PersistCheck(useQRhiWaterfall3DCheck2, "gui/waterfall3DQRhiEnabledRx2");
    renderingGroupLayout->addWidget(useQRhiWaterfall3DCheck2);

    // Opacity slider, 2026-08-24 - how strongly the 3D view is drawn; default 100. Connect before PersistSlider's own restore;
    // the real widgets don't exist yet either, see main_window.cpp's own explicit post-construction sync.
    auto* opacityRow = new QWidget(guiTab);
    auto* opacityLayout = new QHBoxLayout(opacityRow);
    opacityLayout->setContentsMargins(0, 0, 0, 0);
    // Labeled distinctly from the classic 2D waterfall's own identical
    // "Waterfall Opacity:" label just above (real UX bug found 2026-08-27,
    // tab functionality audit - both controls worked correctly, but two
    // sliders with the exact same label and no other distinguishing text
    // made it unclear which one did what).
    opacityLayout->addWidget(new QLabel("3D Terrain Opacity:", guiTab));
    _mainWindow->_waterfall3DOpacitySlider = new QSlider(Qt::Horizontal, guiTab);
    _mainWindow->_waterfall3DOpacitySlider->setRange(0, 100);
    _mainWindow->_waterfall3DOpacitySlider->setValue(100);
    auto* waterfall3DOpacityLabel = new QLabel("100%", guiTab);
    waterfall3DOpacityLabel->setMinimumWidth(40);
    connect(_mainWindow->_waterfall3DOpacitySlider, &QSlider::valueChanged, _mainWindow, [mw = _mainWindow, waterfall3DOpacityLabel](int value) {
        waterfall3DOpacityLabel->setText(QString("%1%").arg(value));
        float opacity = value / 100.0f;
        if (mw->_waterfall3DWidget) mw->_waterfall3DWidget->SetOpacity(opacity);
        if (mw->_qrhiWaterfall3DWidget) mw->_qrhiWaterfall3DWidget->SetOpacity(opacity); // RX1 only since 2026-09-24 (RX2 has its own slider); QRhi twin was missing here
    });
    PersistSlider(_mainWindow->_waterfall3DOpacitySlider, "gui/waterfall3DOpacity");
    opacityLayout->addWidget(_mainWindow->_waterfall3DOpacitySlider);
    opacityLayout->addWidget(waterfall3DOpacityLabel);
    _mainWindow->_waterfall3DOpacitySlider->setFixedWidth(160); // narrower slider (user, 2026-09-20)
    opacityLayout->addStretch();
    terrain3DGroupLayout->addWidget(opacityRow);

    // 3D waterfall rework, 2026-08-31 - the user's own multi-select answer
    // to "what would better 3D waterfall options mean" (a genuinely
    // different render style + dedicated gradient options + history depth/
    // mesh quality controls + lighting/wireframe/grid controls - see
    // Waterfall3DWidget's own header remarks for the full design). Every
    // control below is a GLOBAL preference (applies to both RX1's
    // _waterfall3DWidget and RX2's _waterfall3DWidget2 identically) - same
    // convention the Starfield/Opacity controls just above already use,
    // NOT a per-receiver setting; MainWindow::ApplyWaterfall3DSettings is
    // what actually pushes these onto both widget instances.
    // Mode::Editable restored, 2026-09-04 - same rewrite as Meters/Spectrum
    // above (see their own remarks); GradientStripWidget no longer uses
    // QPainter::fillRect for its fill.
    QSettings waterfall3DGradSettings;
    QString savedWaterfall3DGradientId = waterfall3DGradSettings.value("gui/waterfall3DGradientSelectedId").toString();
    QString savedWaterfall3DPresetName = waterfall3DGradSettings.value("gui/waterfall3DGradientPresetName", "Thermal").toString();

    auto* waterfall3DGradBox = new GradientBoxWidget("RX1 3D Terrain Gradient",
        Waterfall3DBuiltinGradientNames(), GradientBoxWidget::Mode::Editable,
        savedWaterfall3DGradientId, savedWaterfall3DPresetName, guiTab);
    _mainWindow->_waterfall3DGradientCombo = waterfall3DGradBox->PresetCombo();
    _mainWindow->_waterfall3DGradientCombo->setToolTip("<qt>The colours of the 3D waterfall, including your saved gradients. The three Holo schemes are made "
        "for this view.</qt>");

    connect(_mainWindow->_waterfall3DGradientCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), _mainWindow, &MainWindow::OnWaterfall3DGradientChanged);
    connect(waterfall3DGradBox, &GradientBoxWidget::GradientEdited, _mainWindow, &MainWindow::OnWaterfall3DGradientChanged);
    _mainWindow->OnWaterfall3DGradientChanged(); // fire once now so qApp properties match whatever index restore just landed on
    waterfall3DGradBox->UseCompactLayout(380); // narrower strip, buttons to its right (user, 2026-09-20)
    // width capped by UseCompactLayout (the box's own natural width)
    terrain3DGroupLayout->insertWidget(0, waterfall3DGradBox); // top of the 3D Terrain panel (user, 2026-09-20)

    // Cross-refresh wiring, 2026-09-04 restored (all three boxes are
    // Mode::Editable again - see their own remarks) - an add/delete/rename
    // in any ONE of the three boxes changes the SAME shared
    // CustomGradientLibrary, so the other two need RefreshFromLibrary() to
    // show it too.
    connect(metersGradBox, &GradientBoxWidget::LibraryStructureChanged, spectrumGradBox, &GradientBoxWidget::RefreshFromLibrary);
    connect(metersGradBox, &GradientBoxWidget::LibraryStructureChanged, waterfall3DGradBox, &GradientBoxWidget::RefreshFromLibrary);
    connect(spectrumGradBox, &GradientBoxWidget::LibraryStructureChanged, metersGradBox, &GradientBoxWidget::RefreshFromLibrary);
    connect(spectrumGradBox, &GradientBoxWidget::LibraryStructureChanged, waterfall3DGradBox, &GradientBoxWidget::RefreshFromLibrary);
    connect(waterfall3DGradBox, &GradientBoxWidget::LibraryStructureChanged, metersGradBox, &GradientBoxWidget::RefreshFromLibrary);
    connect(waterfall3DGradBox, &GradientBoxWidget::LibraryStructureChanged, spectrumGradBox, &GradientBoxWidget::RefreshFromLibrary);
    // spectrumBgGradBox <-> waterfall3DGradBox (the other 3 boxes' own
    // cross-connections to spectrumBgGradBox were already added right after
    // it was constructed, above - this pair couldn't be added there since
    // waterfall3DGradBox didn't exist yet at that point in the function).
    connect(spectrumBgGradBox, &GradientBoxWidget::LibraryStructureChanged, waterfall3DGradBox, &GradientBoxWidget::RefreshFromLibrary);
    connect(waterfall3DGradBox, &GradientBoxWidget::LibraryStructureChanged, spectrumBgGradBox, &GradientBoxWidget::RefreshFromLibrary);
    // The waterfall box is now an editable library box too, so it joins the same sync in both directions.
    for (GradientBoxWidget* other : {metersGradBox, spectrumGradBox, spectrumBgGradBox, waterfall3DGradBox, traceGradBox}) {
        connect(other, &GradientBoxWidget::LibraryStructureChanged, waterfallGradBox, &GradientBoxWidget::RefreshFromLibrary);
        connect(waterfallGradBox, &GradientBoxWidget::LibraryStructureChanged, other, &GradientBoxWidget::RefreshFromLibrary);
    }
    // The Trace Color box joins the same library sync with the four boxes not covered by the waterfall loop above.
    for (GradientBoxWidget* other : {metersGradBox, spectrumGradBox, spectrumBgGradBox, waterfall3DGradBox}) {
        connect(other, &GradientBoxWidget::LibraryStructureChanged, traceGradBox, &GradientBoxWidget::RefreshFromLibrary);
        connect(traceGradBox, &GradientBoxWidget::LibraryStructureChanged, other, &GradientBoxWidget::RefreshFromLibrary);
    }

    // Quality preset (mesh density / performance-vs-quality), 2026-08-31
    // (user: "adjustable mesh density... performance-vs-quality tradeoff
    // controls") - see ResolveMeshDimensions (waterfall_3d_render_utils.hpp)
    // for the real vertex counts each tier resolves to.
    auto* waterfall3DQualityRow = new QWidget(guiTab);
    auto* waterfall3DQualityLayout = new QHBoxLayout(waterfall3DQualityRow);
    waterfall3DQualityLayout->setContentsMargins(0, 0, 0, 0);
    waterfall3DQualityLayout->addWidget(new QLabel("3D Terrain Quality:", guiTab));
    _mainWindow->_waterfall3DQualityCombo = new QComboBox(guiTab);
    _mainWindow->_waterfall3DQualityCombo->addItem("Low", 0);
    _mainWindow->_waterfall3DQualityCombo->addItem("Medium", 1);
    _mainWindow->_waterfall3DQualityCombo->addItem("High", 2);
    _mainWindow->_waterfall3DQualityCombo->addItem("Ultra", 3);
    _mainWindow->_waterfall3DQualityCombo->setCurrentIndex(1); // Medium - matches this feature's original fixed grid
    connect(_mainWindow->_waterfall3DQualityCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), _mainWindow, &MainWindow::ApplyWaterfall3DSettings);
    PersistComboData(_mainWindow->_waterfall3DQualityCombo, "gui/waterfall3DQuality");
    waterfall3DQualityLayout->addWidget(_mainWindow->_waterfall3DQualityCombo);
    waterfall3DQualityLayout->addStretch();
    terrain3DGroupLayout->addWidget(waterfall3DQualityRow);

    // Style: Holographic (the first, so also what a saved style that no longer exists falls back to) or Dots.
    auto* waterfall3DMeshStyleRow = new QWidget(guiTab);
    auto* waterfall3DMeshStyleLayout = new QHBoxLayout(waterfall3DMeshStyleRow);
    waterfall3DMeshStyleLayout->setContentsMargins(0, 0, 0, 0);
    waterfall3DMeshStyleLayout->addWidget(new QLabel("3D Terrain Style:", guiTab));
    _mainWindow->_waterfall3DMeshStyleCombo = new QComboBox(guiTab);
    _mainWindow->_waterfall3DMeshStyleCombo->addItem("Holographic", 4);
    _mainWindow->_waterfall3DMeshStyleCombo->addItem("Dots", 5);
    _mainWindow->_waterfall3DMeshStyleCombo->addItem("Stacked lines", 6);
    connect(_mainWindow->_waterfall3DMeshStyleCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), _mainWindow, &MainWindow::ApplyWaterfall3DSettings);
    PersistComboData(_mainWindow->_waterfall3DMeshStyleCombo, "gui/waterfall3DMeshStyle");
    waterfall3DMeshStyleLayout->addWidget(_mainWindow->_waterfall3DMeshStyleCombo);
    waterfall3DMeshStyleLayout->addWidget(new QLabel("Camera:", guiTab));
    _mainWindow->_waterfall3DCameraCombo = new QComboBox(guiTab);
    _mainWindow->_waterfall3DCameraCombo->addItem("Angled", 0);
    _mainWindow->_waterfall3DCameraCombo->addItem("Raised", 1);
    _mainWindow->_waterfall3DCameraCombo->addItem("Overhead", 2);
    connect(_mainWindow->_waterfall3DCameraCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), _mainWindow, &MainWindow::ApplyWaterfall3DSettings);
    PersistComboData(_mainWindow->_waterfall3DCameraCombo, "gui/waterfall3DCamera");
    waterfall3DMeshStyleLayout->addWidget(_mainWindow->_waterfall3DCameraCombo);
    waterfall3DMeshStyleLayout->addStretch();
    // User (2026-09-21): 3D Terrain follows the Colors && Gradients layout - related controls paired level, side by side.
    waterfall3DQualityLayout->addSpacing(110);
    waterfall3DQualityLayout->addWidget(waterfall3DMeshStyleRow, 1);
    waterfall3DQualityRow->setProperty("wideRow", true);

    // History depth, 2026-08-31 (user: "longer scroll-back history") - see
    // Waterfall3DWidget::SetHistoryDepthRows's own remarks; range matches
    // that function's own [kMinHistoryRows, kTextureRows] clamp (32-512).
    // Default 150 - noticeably deeper than the original fixed 96-row grid
    // without defaulting all the way to the (expensive-to-render-densely)
    // maximum.
    auto* waterfall3DHistoryRow = new QWidget(guiTab);
    auto* waterfall3DHistoryLayout = new QHBoxLayout(waterfall3DHistoryRow);
    waterfall3DHistoryLayout->setContentsMargins(0, 0, 0, 0);
    waterfall3DHistoryLayout->addWidget(new QLabel("3D History Depth (rows):", guiTab));
    _mainWindow->_waterfall3DHistoryDepthSpin = new QSpinBox(guiTab);
    _mainWindow->_waterfall3DHistoryDepthSpin->setRange(32, 512);
    _mainWindow->_waterfall3DHistoryDepthSpin->setValue(150);
    connect(_mainWindow->_waterfall3DHistoryDepthSpin, QOverload<int>::of(&QSpinBox::valueChanged), _mainWindow, &MainWindow::ApplyWaterfall3DSettings);
    PersistSpin(_mainWindow->_waterfall3DHistoryDepthSpin, "gui/waterfall3DHistoryDepthRows");
    waterfall3DHistoryLayout->addWidget(_mainWindow->_waterfall3DHistoryDepthSpin);
    waterfall3DHistoryLayout->addStretch();
    terrain3DGroupLayout->addWidget(waterfall3DHistoryRow);

    // Terrain gain control MOVED, 2026-09-28 (user: "the terrain agc
    // control tab can we have that added to the buttom of each rx and
    // place it beside the label for waterfall agc lable") - was a slider
    // here; now lives on RX1's own bottom control row next to "Waterfall
    // AGC" (main_window.cpp's BuildUi, `_waterfall3DGainSlider`
    // construction), same single-location precedent Waterfall AGC itself
    // already uses (that control has never lived in Settings either).
    // ApplyWaterfall3DSettings still reads `_waterfall3DGainSlider`
    // exactly as before - only WHERE it's constructed/connected/persisted
    // changed, not the member itself.

    // Row smoothing, 2026-08-31 (user: "adjustable mesh density/
    // smoothing") - see SmoothRowValues's own remarks
    // (waterfall_3d_render_utils.hpp). OFF by default - a real, if subtle,
    // softening of column-to-column detail, so it stays opt-in rather than
    // silently changing the terrain's own texture for everyone.
    _mainWindow->_waterfall3DSmoothingCheck = new QCheckBox("Smooth 3D Terrain", guiTab);
    connect(_mainWindow->_waterfall3DSmoothingCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::ApplyWaterfall3DSettings);
    PersistCheck(_mainWindow->_waterfall3DSmoothingCheck, "gui/waterfall3DSmoothing");
    waterfall3DHistoryLayout->addSpacing(110);
    waterfall3DHistoryLayout->addWidget(_mainWindow->_waterfall3DSmoothingCheck);
    waterfall3DHistoryRow->setProperty("wideRow", true);
    // Holographic style's own two controls (2026-11-29): Floor Lift and Haze.
    auto* holoRow = new QWidget(guiTab);
    auto* holoLayout = new QHBoxLayout(holoRow);
    holoLayout->setContentsMargins(0, 0, 0, 0);
    const auto addHoloSlider = [this, guiTab, holoLayout](const char* title, int usual, const char* settingKey) {
        holoLayout->addWidget(new QLabel(title, guiTab));
        auto* slider = new QSlider(Qt::Horizontal, guiTab);
        slider->setAccessibleName(QString(title).chopped(1));
        slider->setRange(0, 100);
        slider->setValue(usual);
        slider->setFixedWidth(160);
        auto* shown = new QLabel(QString("%1%").arg(usual), guiTab);
        shown->setMinimumWidth(40);
        connect(slider, &QSlider::valueChanged, _mainWindow, [mw = _mainWindow, shown](int value) {
            shown->setText(QString("%1%").arg(value));
            mw->ApplyWaterfall3DSettings();
        });
        PersistSlider(slider, settingKey);
        holoLayout->addWidget(slider);
        holoLayout->addWidget(shown);
        return slider;
    };
    _mainWindow->_waterfall3DFloorLiftSlider = addHoloSlider("Floor Lift:", 0, "gui/waterfall3DFloorLift");
    holoLayout->addSpacing(40);
    _mainWindow->_waterfall3DHazeSlider = addHoloSlider("Haze:", 55, "gui/waterfall3DHaze");
    holoLayout->addSpacing(40);
    _mainWindow->_waterfall3DWallsCheck = new QCheckBox("Side walls and dB scale", guiTab);
    _mainWindow->_waterfall3DWallsCheck->setChecked(true);
    connect(_mainWindow->_waterfall3DWallsCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::ApplyWaterfall3DSettings);
    PersistCheck(_mainWindow->_waterfall3DWallsCheck, "gui/waterfall3DWalls");
    holoLayout->addWidget(_mainWindow->_waterfall3DWallsCheck);
    holoLayout->addStretch();
    holoRow->setProperty("wideRow", true);
    terrain3DGroupLayout->addWidget(holoRow);

    // Everything from 3D Terrain Opacity downwards is narrower and left-aligned (user, 2026-09-20). Index 0 is
    // the gradient box, which keeps its own width.
    for (int i = 1; i < terrain3DGroupLayout->count(); i++) {
        if (QWidget* rowWidget = terrain3DGroupLayout->itemAt(i)->widget()) {
            rowWidget->setMaximumWidth(rowWidget->property("wideRow").toBool() ? 1200 : 440);
            terrain3DGroupLayout->setAlignment(rowWidget, Qt::AlignLeft);
        }
    }

    // ---- RX2 3D Terrain panel, 2026-09-24 (user: "we need the 3D terrain for RX2 also, both separate" / "give
    // rx2 the same options as rx1") ----
    // The same controls as RX1's panel above, in the same arrangement, each driving RX2's own 3D widgets and saved
    // under its own "...Rx2" settings key (seeded from RX1's saved value the first time - see the seed block by the
    // RX2 on/off checkboxes). Nothing here touches RX1's widgets.
    auto* opacityRow2 = new QWidget(guiTab);
    auto* opacityLayout2 = new QHBoxLayout(opacityRow2);
    opacityLayout2->setContentsMargins(0, 0, 0, 0);
    opacityLayout2->addWidget(new QLabel("3D Terrain Opacity:", guiTab));
    _mainWindow->_waterfall3DOpacitySlider2 = new QSlider(Qt::Horizontal, guiTab);
    _mainWindow->_waterfall3DOpacitySlider2->setRange(0, 100);
    _mainWindow->_waterfall3DOpacitySlider2->setValue(100);
    auto* waterfall3DOpacityLabel2 = new QLabel("100%", guiTab);
    waterfall3DOpacityLabel2->setMinimumWidth(40);
    connect(_mainWindow->_waterfall3DOpacitySlider2, &QSlider::valueChanged, _mainWindow, [mw = _mainWindow, waterfall3DOpacityLabel2](int value) {
        waterfall3DOpacityLabel2->setText(QString("%1%").arg(value));
        float opacity = value / 100.0f;
        if (mw->_waterfall3DWidget2) mw->_waterfall3DWidget2->SetOpacity(opacity);
        if (mw->_qrhiWaterfall3DWidget2) mw->_qrhiWaterfall3DWidget2->SetOpacity(opacity);
    });
    PersistSlider(_mainWindow->_waterfall3DOpacitySlider2, "gui/waterfall3DOpacityRx2");
    opacityLayout2->addWidget(_mainWindow->_waterfall3DOpacitySlider2);
    opacityLayout2->addWidget(waterfall3DOpacityLabel2);
    _mainWindow->_waterfall3DOpacitySlider2->setFixedWidth(160);
    opacityLayout2->addStretch();
    terrain3DGroupLayout2->addWidget(opacityRow2);

    QSettings waterfall3DGradSettings2;
    QString savedWaterfall3DGradientId2 = waterfall3DGradSettings2.value("gui/waterfall3DGradientSelectedIdRx2").toString();
    QString savedWaterfall3DPresetName2 = waterfall3DGradSettings2.value("gui/waterfall3DGradientPresetNameRx2", "Thermal").toString();
    auto* waterfall3DGradBox2 = new GradientBoxWidget("RX2 3D Terrain Gradient",
        Waterfall3DBuiltinGradientNames(), GradientBoxWidget::Mode::Editable,
        savedWaterfall3DGradientId2, savedWaterfall3DPresetName2, guiTab);
    _mainWindow->_waterfall3DGradientCombo2 = waterfall3DGradBox2->PresetCombo();
    _mainWindow->_waterfall3DGradientCombo2->setToolTip("<qt>The colours of the 3D waterfall, including your saved gradients. The three Holo schemes are made "
        "for this view.</qt>");
    connect(_mainWindow->_waterfall3DGradientCombo2, QOverload<int>::of(&QComboBox::currentIndexChanged), _mainWindow, &MainWindow::OnWaterfall3DGradientChanged2);
    connect(waterfall3DGradBox2, &GradientBoxWidget::GradientEdited, _mainWindow, &MainWindow::OnWaterfall3DGradientChanged2);
    _mainWindow->OnWaterfall3DGradientChanged2(); // fire once now so RX2's qApp properties match the restored selection
    waterfall3DGradBox2->UseCompactLayout(380);
    // width capped by UseCompactLayout (the box's own natural width)
    terrain3DGroupLayout2->insertWidget(0, waterfall3DGradBox2);
    // Same shared CustomGradientLibrary as every other gradient box - an add/delete/rename in any one refreshes the rest.
    for (GradientBoxWidget* other : {metersGradBox, spectrumGradBox, spectrumGradBox2, spectrumBgGradBox, spectrumBgGradBox2,
                                     waterfallGradBox, waterfallGradBox2, traceGradBox, traceGradBox2, waterfall3DGradBox}) {
        connect(other, &GradientBoxWidget::LibraryStructureChanged, waterfall3DGradBox2, &GradientBoxWidget::RefreshFromLibrary);
        connect(waterfall3DGradBox2, &GradientBoxWidget::LibraryStructureChanged, other, &GradientBoxWidget::RefreshFromLibrary);
    }

    auto* waterfall3DQualityRow2 = new QWidget(guiTab);
    auto* waterfall3DQualityLayout2 = new QHBoxLayout(waterfall3DQualityRow2);
    waterfall3DQualityLayout2->setContentsMargins(0, 0, 0, 0);
    waterfall3DQualityLayout2->addWidget(new QLabel("3D Terrain Quality:", guiTab));
    _mainWindow->_waterfall3DQualityCombo2 = new QComboBox(guiTab);
    _mainWindow->_waterfall3DQualityCombo2->addItem("Low", 0);
    _mainWindow->_waterfall3DQualityCombo2->addItem("Medium", 1);
    _mainWindow->_waterfall3DQualityCombo2->addItem("High", 2);
    _mainWindow->_waterfall3DQualityCombo2->addItem("Ultra", 3);
    _mainWindow->_waterfall3DQualityCombo2->setCurrentIndex(1);
    connect(_mainWindow->_waterfall3DQualityCombo2, QOverload<int>::of(&QComboBox::currentIndexChanged), _mainWindow, &MainWindow::ApplyWaterfall3DSettings2);
    PersistComboData(_mainWindow->_waterfall3DQualityCombo2, "gui/waterfall3DQualityRx2");
    waterfall3DQualityLayout2->addWidget(_mainWindow->_waterfall3DQualityCombo2);
    waterfall3DQualityLayout2->addStretch();
    terrain3DGroupLayout2->addWidget(waterfall3DQualityRow2);

    auto* waterfall3DMeshStyleRow2 = new QWidget(guiTab);
    auto* waterfall3DMeshStyleLayout2 = new QHBoxLayout(waterfall3DMeshStyleRow2);
    waterfall3DMeshStyleLayout2->setContentsMargins(0, 0, 0, 0);
    waterfall3DMeshStyleLayout2->addWidget(new QLabel("3D Terrain Style:", guiTab));
    _mainWindow->_waterfall3DMeshStyleCombo2 = new QComboBox(guiTab);
    _mainWindow->_waterfall3DMeshStyleCombo2->addItem("Holographic", 4);
    _mainWindow->_waterfall3DMeshStyleCombo2->addItem("Dots", 5);
    _mainWindow->_waterfall3DMeshStyleCombo2->addItem("Stacked lines", 6);
    connect(_mainWindow->_waterfall3DMeshStyleCombo2, QOverload<int>::of(&QComboBox::currentIndexChanged), _mainWindow, &MainWindow::ApplyWaterfall3DSettings2);
    PersistComboData(_mainWindow->_waterfall3DMeshStyleCombo2, "gui/waterfall3DMeshStyleRx2");
    waterfall3DMeshStyleLayout2->addWidget(_mainWindow->_waterfall3DMeshStyleCombo2);
    waterfall3DMeshStyleLayout2->addWidget(new QLabel("Camera:", guiTab));
    _mainWindow->_waterfall3DCameraCombo2 = new QComboBox(guiTab);
    _mainWindow->_waterfall3DCameraCombo2->addItem("Angled", 0);
    _mainWindow->_waterfall3DCameraCombo2->addItem("Raised", 1);
    _mainWindow->_waterfall3DCameraCombo2->addItem("Overhead", 2);
    connect(_mainWindow->_waterfall3DCameraCombo2, QOverload<int>::of(&QComboBox::currentIndexChanged), _mainWindow, &MainWindow::ApplyWaterfall3DSettings2);
    PersistComboData(_mainWindow->_waterfall3DCameraCombo2, "gui/waterfall3DCameraRx2");
    waterfall3DMeshStyleLayout2->addWidget(_mainWindow->_waterfall3DCameraCombo2);
    waterfall3DMeshStyleLayout2->addStretch();
    waterfall3DQualityLayout2->addSpacing(110);
    waterfall3DQualityLayout2->addWidget(waterfall3DMeshStyleRow2, 1);
    waterfall3DQualityRow2->setProperty("wideRow", true);

    auto* waterfall3DHistoryRow2 = new QWidget(guiTab);
    auto* waterfall3DHistoryLayout2 = new QHBoxLayout(waterfall3DHistoryRow2);
    waterfall3DHistoryLayout2->setContentsMargins(0, 0, 0, 0);
    waterfall3DHistoryLayout2->addWidget(new QLabel("3D History Depth (rows):", guiTab));
    _mainWindow->_waterfall3DHistoryDepthSpin2 = new QSpinBox(guiTab);
    _mainWindow->_waterfall3DHistoryDepthSpin2->setRange(32, 512);
    _mainWindow->_waterfall3DHistoryDepthSpin2->setValue(150);
    connect(_mainWindow->_waterfall3DHistoryDepthSpin2, QOverload<int>::of(&QSpinBox::valueChanged), _mainWindow, &MainWindow::ApplyWaterfall3DSettings2);
    PersistSpin(_mainWindow->_waterfall3DHistoryDepthSpin2, "gui/waterfall3DHistoryDepthRowsRx2");
    waterfall3DHistoryLayout2->addWidget(_mainWindow->_waterfall3DHistoryDepthSpin2);
    waterfall3DHistoryLayout2->addStretch();
    terrain3DGroupLayout2->addWidget(waterfall3DHistoryRow2);

    // Holographic style's own two controls (2026-11-29): Floor Lift and Haze.
    auto* holoRow2 = new QWidget(guiTab);
    auto* holoLayout2 = new QHBoxLayout(holoRow2);
    holoLayout2->setContentsMargins(0, 0, 0, 0);
    const auto addHoloSlider2 = [this, guiTab, holoLayout2](const char* title, int usual, const char* settingKey) {
        holoLayout2->addWidget(new QLabel(title, guiTab));
        auto* slider = new QSlider(Qt::Horizontal, guiTab);
        slider->setAccessibleName(QString(title).chopped(1));
        slider->setRange(0, 100);
        slider->setValue(usual);
        slider->setFixedWidth(160);
        auto* shown = new QLabel(QString("%1%").arg(usual), guiTab);
        shown->setMinimumWidth(40);
        connect(slider, &QSlider::valueChanged, _mainWindow, [mw = _mainWindow, shown](int value) {
            shown->setText(QString("%1%").arg(value));
            mw->ApplyWaterfall3DSettings2();
        });
        PersistSlider(slider, settingKey);
        holoLayout2->addWidget(slider);
        holoLayout2->addWidget(shown);
        return slider;
    };
    _mainWindow->_waterfall3DFloorLiftSlider2 = addHoloSlider2("Floor Lift:", 0, "gui/waterfall3DFloorLiftRx2");
    holoLayout2->addSpacing(40);
    _mainWindow->_waterfall3DHazeSlider2 = addHoloSlider2("Haze:", 55, "gui/waterfall3DHazeRx2");
    holoLayout2->addSpacing(40);
    _mainWindow->_waterfall3DWallsCheck2 = new QCheckBox("Side walls and dB scale", guiTab);
    _mainWindow->_waterfall3DWallsCheck2->setChecked(true);
    connect(_mainWindow->_waterfall3DWallsCheck2, &QCheckBox::toggled, _mainWindow, &MainWindow::ApplyWaterfall3DSettings2);
    PersistCheck(_mainWindow->_waterfall3DWallsCheck2, "gui/waterfall3DWallsRx2");
    holoLayout2->addWidget(_mainWindow->_waterfall3DWallsCheck2);
    holoLayout2->addStretch();
    holoRow2->setProperty("wideRow", true);
    terrain3DGroupLayout2->addWidget(holoRow2);


    // Terrain gain control MOVED, RX2 - see RX1's own identical 2026-09-28
    // remarks above. Now lives on RX2's own bottom control row next to
    // "Waterfall AGC" (main_window.cpp's BuildUi,
    // `_waterfall3DGainSlider2` construction).

    _mainWindow->_waterfall3DSmoothingCheck2 = new QCheckBox("Smooth 3D Terrain", guiTab);
    connect(_mainWindow->_waterfall3DSmoothingCheck2, &QCheckBox::toggled, _mainWindow, &MainWindow::ApplyWaterfall3DSettings2);
    PersistCheck(_mainWindow->_waterfall3DSmoothingCheck2, "gui/waterfall3DSmoothingRx2");
    waterfall3DHistoryLayout2->addSpacing(110);
    waterfall3DHistoryLayout2->addWidget(_mainWindow->_waterfall3DSmoothingCheck2);
    waterfall3DHistoryRow2->setProperty("wideRow", true);
    for (int i = 1; i < terrain3DGroupLayout2->count(); i++) {
        if (QWidget* rowWidget = terrain3DGroupLayout2->itemAt(i)->widget()) {
            rowWidget->setMaximumWidth(rowWidget->property("wideRow").toBool() ? 1200 : 440);
            terrain3DGroupLayout2->setAlignment(rowWidget, Qt::AlignLeft);
        }
    }

    // "Optimize for This PC" (2026-09-10, user: "can we have an optomize
    // feature in our software" - grew out of a real report of hardware
    // stronger CPU/RAM but weaker GPU, the user's own Minisforum UM690
    // (Ryzen 9 6900HX/Radeon 680M, 8GB shared) - see gpu_detection.hpp's
    // own remarks). Detects the real GPU via DXGI (not a guess - see
    // DetectPrimaryGpu's own remarks on why dedicated-vs-integrated
    // classification uses DXGI's DedicatedVideoMemory, not WMI) and
    // recommends a matching preset: lighter rendering on integrated
    // graphics (avoids the OpenGL/Direct3D driver-quality risk this app's
    // own open threads already flagged for integrated parts - see project
    // memory a project note),
    // fuller quality on a real dedicated GPU. Captures the local GPU-
    // accel/3D-waterfall checkboxes just constructed above by pointer
    // (same "already-valid, non-null, constructed earlier in this same
    // function" pattern their own toggled lambdas already use) - never
    // applies silently, always shows exactly what was detected and what
    // would change, and only acts on explicit confirmation (same "never
    // silently change a confirmed value" discipline this app's own
    // TX-safety rules already follow, just applied here to render
    // settings instead of radio settings).
    auto* optimizeRow = new QWidget(guiTab);
    auto* optimizeLayout = new QHBoxLayout(optimizeRow);
    optimizeLayout->setContentsMargins(0, 0, 0, 0);
    auto* optimizeButton = new QPushButton("Optimize for This PC", guiTab);
    optimizeLayout->addWidget(optimizeButton);
    // Undo (2026-11-06): the values the button replaced are kept under gui/optimizePrev until it is used or the button is used again.
    auto* optimizeUndoButton = new QPushButton("Undo", guiTab);
    optimizeUndoButton->setEnabled(QSettings().value("gui/optimizePrev/valid", false).toBool());
    optimizeLayout->addWidget(optimizeUndoButton);
    auto* optimizeHint = new QLabel("Measures this PC and sets the render settings to match", guiTab);
    optimizeHint->setStyleSheet("color: gray;");
    optimizeLayout->addWidget(optimizeHint);
    optimizeLayout->addStretch();
    renderingGroupLayout->addWidget(optimizeRow);

    // Everything the button changes, remembered so Undo can put it back (gui/optimizePrev/*), and the matching restore.
    auto saveOptimizeState = [mw = _mainWindow, useOpenGLCheck, useQRhiCheck, useOpenGLCheck2, useQRhiWaterfall3DCheck, useQRhiWaterfall3DCheck2]() {
        QSettings s;
        s.beginGroup("gui/optimizePrev");
        s.setValue("valid", true);
        s.setValue("gpuRx1", useOpenGLCheck->isChecked());
        s.setValue("qrhi", useQRhiCheck->isChecked());
        s.setValue("gpuRx2", useOpenGLCheck2->isChecked());
        s.setValue("qrhi3d", useQRhiWaterfall3DCheck->isChecked());
        s.setValue("qrhi3d2", useQRhiWaterfall3DCheck2->isChecked());
        s.setValue("w3d", mw->_waterfall3DEnabledCheck->isChecked());
        s.setValue("w3d2", mw->_waterfall3DEnabledCheck2->isChecked());
        s.setValue("quality", mw->_waterfall3DQualityCombo->currentIndex());
        s.setValue("quality2", mw->_waterfall3DQualityCombo2->currentIndex());
        s.setValue("history", mw->_waterfall3DHistoryDepthSpin->value());
        s.setValue("history2", mw->_waterfall3DHistoryDepthSpin2->value());
        s.setValue("fps", mw->_spectrumFpsSpin->value());
    };
    connect(optimizeUndoButton, &QPushButton::clicked, _mainWindow,
            [mw = _mainWindow, optimizeUndoButton, useOpenGLCheck, useQRhiCheck, useOpenGLCheck2, useQRhiWaterfall3DCheck, useQRhiWaterfall3DCheck2]() {
        QSettings s;
        if (!s.value("gui/optimizePrev/valid", false).toBool()) return;
        s.beginGroup("gui/optimizePrev");
        useOpenGLCheck->setChecked(s.value("gpuRx1", false).toBool());
        useQRhiCheck->setChecked(s.value("qrhi", false).toBool());
        useOpenGLCheck2->setChecked(s.value("gpuRx2", false).toBool());
        useQRhiWaterfall3DCheck->setChecked(s.value("qrhi3d", false).toBool());
        useQRhiWaterfall3DCheck2->setChecked(s.value("qrhi3d2", false).toBool());
        mw->_waterfall3DEnabledCheck->setChecked(s.value("w3d", false).toBool());
        mw->_waterfall3DEnabledCheck2->setChecked(s.value("w3d2", false).toBool());
        mw->_waterfall3DQualityCombo->setCurrentIndex(s.value("quality", 1).toInt());
        mw->_waterfall3DQualityCombo2->setCurrentIndex(s.value("quality2", 1).toInt());
        mw->_waterfall3DHistoryDepthSpin->setValue(s.value("history", 128).toInt());
        mw->_waterfall3DHistoryDepthSpin2->setValue(s.value("history2", 128).toInt());
        mw->_spectrumFpsSpin->setValue(s.value("fps", 60).toInt());
        s.remove("");   // forget the saved values: a second Undo would only repeat this
        s.endGroup();
        optimizeUndoButton->setEnabled(false);
        QMessageBox::information(mw, "Optimize for This PC", "Your earlier render settings are back. The Spectrum FPS applies at the next Connect.");
    });

    connect(optimizeButton, &QPushButton::clicked, _mainWindow,
            [mw = _mainWindow, optimizeUndoButton, saveOptimizeState, useOpenGLCheck, useQRhiCheck, useOpenGLCheck2, useQRhiWaterfall3DCheck, useQRhiWaterfall3DCheck2]() {
        auto gpu = hl2::gui::DetectPrimaryGpu();

        if (!gpu.detected) {
            QMessageBox::warning(mw, "Optimize for This PC",
                "Couldn't detect your GPU (DXGI adapter enumeration failed) - no changes made.");
            return;
        }

        // Measure this PC instead of guessing from the graphics type alone (2026-11-06): cores, memory, display scale and refresh rate, and the
        // real time a spectrum and a waterfall take to paint at the size they have right now, with the user's own colour settings.
        hl2::gui::HardwareProfile hw = hl2::gui::DetectHardwareProfile();
        hw.integratedGpu = gpu.isIntegrated;
        std::string gpuReason;
        hw.gpuUsable = hl2::gui::GpuRenderingUsable(0, &gpuReason);
        const QSize spectrumSize = mw->_spectrumWidget && mw->_spectrumWidget->isVisible() ? mw->_spectrumWidget->size() : QSize(1600, 420);
        const QSize waterfallSize = mw->_waterfallWidget && mw->_waterfallWidget->isVisible() ? mw->_waterfallWidget->size() : QSize(1600, 360);
        QGuiApplication::setOverrideCursor(Qt::WaitCursor);
        const hl2::gui::RenderMeasurement measured =
            hl2::gui::MeasureRenderCost(spectrumSize.width(), spectrumSize.height(), waterfallSize.width(), waterfallSize.height());
        QGuiApplication::restoreOverrideCursor();
        const hl2::gui::RenderRecommendation rec = hl2::gui::RecommendRender(hw, measured, 2);

        const double dedicatedMb = static_cast<double>(gpu.dedicatedVideoMemoryBytes) / (1024.0 * 1024.0);
        QString question = QString("Detected: %1 (%2 MB dedicated video memory)\n%3 logical cores, %4 GB memory, display scale %5%, screen %6 Hz.")
            .arg(QString::fromStdString(gpu.name))
            .arg(QString::number(dedicatedMb, 'f', 0))
            .arg(hw.logicalCores)
            .arg(QString::number(hw.ramGb, 'f', 0))
            .arg(QString::number(hw.displayScale * 100.0, 'f', 0))
            .arg(QString::number(hw.screenRefreshHz, 'f', 0));
        if (measured.valid) {
            question += QString("\n\nMeasured here (spectrum %1 x %2): spectrum %3 ms and waterfall %4 ms per picture on the processor. "
                                "With both receivers open that is about %5 ms of the interface thread per frame, sized for the CPU spectrum.")
                .arg(measured.spectrumWidthPx).arg(measured.spectrumHeightPx)
                .arg(QString::number(measured.spectrumMs, 'f', 1)).arg(QString::number(measured.waterfallMs, 'f', 1))
                .arg(QString::number(2.0 * (measured.spectrumMs + measured.waterfallMs) + 1.5, 'f', 0));
        } else {
            question += "\n\nThe drawing speed could not be measured, so the usual preset for this kind of graphics is used.";
        }
        question += QString("\n\nRecommended changes:\n"
                            "- GPU-Accelerated Spectrum (RX1 and RX2): %1\n"
                            "- Spectrum FPS: %2 (about %3% of one core for the interface thread with both receivers open)\n"
                            "- 3D Terrain Quality: %4, History Depth: %5 rows%6\n")
            .arg(rec.gpuSpectrum ? "on" : "off (CPU renderer)")
            .arg(rec.spectrumFps)
            .arg(QString::number(rec.estimatedLoadPercent, 'f', 0))
            .arg(rec.quality3d == 2 ? "High" : rec.quality3d == 1 ? "Medium" : "Low")
            .arg(rec.historyRows3d)
            .arg(gpu.isIntegrated ? "\n- 3D Waterfall: off" : "");
        for (const std::string& reason : rec.reasons) question += QString("\n%1").arg(QString::fromStdString(reason));
        question += "\n\nSpectrum FPS applies at the next Connect. \"Undo\" puts the old settings back.\n\nApply these now?";

        if (QMessageBox::question(mw, "Optimize for This PC", question, QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes)
            != QMessageBox::Yes) {
            return;
        }

        saveOptimizeState();
        useOpenGLCheck->setChecked(rec.gpuSpectrum);
        useOpenGLCheck2->setChecked(rec.gpuSpectrum);
        if (!rec.gpuSpectrum) useQRhiCheck->setChecked(false);
        if (gpu.isIntegrated) {
            mw->_waterfall3DEnabledCheck->setChecked(false);
            useQRhiWaterfall3DCheck->setChecked(false);
            // RX2 has its own 3D Terrain since 2026-09-24 - same recommendation applies to it
            mw->_waterfall3DEnabledCheck2->setChecked(false);
            useQRhiWaterfall3DCheck2->setChecked(false);
        }
        mw->_waterfall3DQualityCombo->setCurrentIndex(rec.quality3d);
        mw->_waterfall3DHistoryDepthSpin->setValue(rec.historyRows3d);
        mw->_waterfall3DQualityCombo2->setCurrentIndex(rec.quality3d);
        mw->_waterfall3DHistoryDepthSpin2->setValue(rec.historyRows3d);
        mw->_spectrumFpsSpin->setValue(rec.spectrumFps);
        optimizeUndoButton->setEnabled(true);

        QMessageBox::information(mw, "Optimize for This PC", "Settings applied. The Spectrum FPS applies at the next Connect.");
    });

    // Low power mode (2026-10-11, user: a preset for computers with only built-in shared graphics). One tick box: the CPU renderer
    // instead of the GPU ones, no 3D views, spectrum 20 fps, no live video wallpaper, no EQ animation. Unlike "Optimize for This PC" it is
    // reversible: ticking remembers the values it changes and unticking puts them back. The flag is the qApp property LowPowerMode
    // (video wallpapers: ReadSpectrumBgImageSetting; EQ animation: EqStyleWidget::SetAnimate). Spectrum FPS applies on the next Connect.
    {
        auto* lowPowerRow = new QWidget(guiTab);
        auto* lowPowerLayout = new QHBoxLayout(lowPowerRow);
        lowPowerLayout->setContentsMargins(0, 0, 0, 0);
        auto* lowPowerCheck = new QCheckBox("Low power mode", guiTab);
        lowPowerLayout->addWidget(lowPowerCheck);
        auto* lowPowerHint = new QLabel("Lighter drawing for shared graphics; untick to restore your settings", guiTab);
        lowPowerHint->setStyleSheet("color: gray;");
        lowPowerLayout->addWidget(lowPowerHint);
        lowPowerLayout->addStretch();
        renderingGroupLayout->addWidget(lowPowerRow);

        // Spectrum trace on another core (2026-11-06, experimental, OFF by default): the CPU spectrum's gradient fill and trace line are drawn
        // on a worker thread and the screen only copies the finished picture. Measured here it takes only a little off the interface thread
        // (about 2 points of a core) and uses MORE processor in total (the worker does more work than it saves), so it is not recommended unless
        // the interface thread is the bottleneck and cores are idle. HL2_NO_WORKER_RENDER=1 forces it off.
        {
            auto* workerRow = new QWidget(guiTab);
            auto* workerLayout = new QHBoxLayout(workerRow);
            workerLayout->setContentsMargins(0, 0, 0, 0);
            auto* workerCheck = new QCheckBox("Draw the spectrum trace on another core (experimental)", guiTab);
            workerLayout->addWidget(workerCheck);
            workerLayout->addStretch();
            renderingGroupLayout->addWidget(workerRow);
            const bool savedWorker = QSettings().value("gui/spectrumWorkerRender", false).toBool();
            qApp->setProperty("SpectrumWorkerRender", savedWorker);
            {
                QSignalBlocker block(workerCheck);
                workerCheck->setChecked(savedWorker);
            }
            connect(workerCheck, &QCheckBox::toggled, _mainWindow, [](bool on) {
                QSettings().setValue("gui/spectrumWorkerRender", on);
                qApp->setProperty("SpectrumWorkerRender", on);
            });
        }

        // Show waterfall (2026-10-16, user: "an option to turn off the waterfall display - would that reduce lag on slower machines"):
        // per receiver, remembered. Off = that receiver's waterfall is not fed or drawn and the spectrum takes its space.
        auto* waterfallRow = new QWidget(guiTab);
        auto* waterfallLayout = new QHBoxLayout(waterfallRow);
        waterfallLayout->setContentsMargins(0, 0, 0, 0);
        waterfallLayout->addWidget(new QLabel("Waterfall:", waterfallRow));
        auto addWaterfallCheck = [&](const QString& text, int rx, const char* key) {
            auto* box = new QCheckBox(text, waterfallRow);
            waterfallLayout->addWidget(box);
            box->setChecked(QSettings().value(key, true).toBool());
            _mainWindow->SetWaterfallShown(rx, box->isChecked());
            connect(box, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow, rx, key](bool on) {
                QSettings().setValue(key, on);
                mw->SetWaterfallShown(rx, on);
            });
        };
        addWaterfallCheck("Show RX1 waterfall", 1, "gui/showWaterfall");
        addWaterfallCheck("Show RX2 waterfall", 2, "gui/showWaterfall2");
        waterfallLayout->addStretch();
        renderingGroupLayout->addWidget(waterfallRow);

        const bool savedLowPower = QSettings().value("gui/lowPowerMode", false).toBool();
        qApp->setProperty("LowPowerMode", savedLowPower);
        {
            QSignalBlocker block(lowPowerCheck);
            lowPowerCheck->setChecked(savedLowPower);
        }

        // Everything Low power mode changes, keyed by its remembered name. Checks first, then the FPS spin.
        const std::vector<std::pair<QString, QCheckBox*>> checks = {
            {"useOpenGL", useOpenGLCheck}, {"useQRhi", useQRhiCheck}, {"useOpenGL2", useOpenGLCheck2},
            {"terrain3D", _mainWindow->_waterfall3DEnabledCheck}, {"terrain3D2", _mainWindow->_waterfall3DEnabledCheck2},
            {"qrhiTerrain3D", useQRhiWaterfall3DCheck}, {"qrhiTerrain3D2", useQRhiWaterfall3DCheck2},
        };
        // The body is a named function so the first-run wizard can switch Low power mode on without the message box (SetLowPowerMode below).
        auto applyLowPower = [mw = _mainWindow, checks](bool on, bool announce) {
            QSettings s;
            if (on) {
                // Already on (e.g. the setup wizard picks low power again): keep the ORIGINAL saved settings,
                // otherwise the "previous" values become the already-reduced ones and unticking restores nothing real.
                const bool alreadyOn = s.value("gui/lowPowerMode", false).toBool();
                for (const auto& [name, box] : checks) {
                    if (!alreadyOn) s.setValue("gui/lowPowerPrev/" + name, box->isChecked());
                    box->setChecked(false);
                }
                if (!alreadyOn) s.setValue("gui/lowPowerPrev/fps", mw->_spectrumFpsSpin->value());
                mw->_spectrumFpsSpin->setValue(20);
            } else {
                for (const auto& [name, box] : checks) {
                    const QVariant prev = s.value("gui/lowPowerPrev/" + name);
                    if (prev.isValid()) box->setChecked(prev.toBool());
                }
                const QVariant prevFps = s.value("gui/lowPowerPrev/fps");
                if (prevFps.isValid()) mw->_spectrumFpsSpin->setValue(prevFps.toInt());
                s.remove("gui/lowPowerPrev");
            }
            s.setValue("gui/lowPowerMode", on);
            qApp->setProperty("LowPowerMode", on);
            for (QWidget* top : QApplication::topLevelWidgets())
                for (EqStyleWidget* eq : top->findChildren<EqStyleWidget*>()) eq->ReapplyLowPower();
            if (announce)
                QMessageBox::information(mw, "Low power mode",
                    on ? "Low power mode is on. The spectrum frame rate takes effect the next time you connect."
                       : "Your previous display settings were restored. The spectrum frame rate takes effect the next time you connect.");
        };
        connect(lowPowerCheck, &QCheckBox::clicked, _mainWindow, [applyLowPower](bool on) { applyLowPower(on, true); });
        _setLowPowerMode = [lowPowerCheck, applyLowPower](bool on) {
            {
                QSignalBlocker block(lowPowerCheck);
                lowPowerCheck->setChecked(on);
            }
            applyLowPower(on, false);
        };
    }

    // Logo, 2026-09-21 (user: "an option to add a logo that can be freely moved about the screen with transparent
    // background"). A frameless, transparent, draggable window (see LogoWindow); a PNG/WebP with an alpha channel
    // gives a see-through logo. Self-contained group appended at the end of the GUI tab.
    {
        auto* logoGroup = new QGroupBox("Logo", guiTab);
        auto* logoLayout = new QVBoxLayout(logoGroup);
        _mainWindow->_logoWindow = new LogoWindow(_mainWindow);
        LogoWindow* logo = _mainWindow->_logoWindow;

        auto* enableCheck = new QCheckBox("Show logo", logoGroup);
        auto* pathEdit = new QLineEdit(logoGroup);
        pathEdit->setReadOnly(true);
        pathEdit->setPlaceholderText("No image");   // short enough to show in full in the narrow box
        auto* chooseButton = new QPushButton("Choose image...", logoGroup);
        auto* clearButton = new QPushButton("Clear", logoGroup);
        auto* pathRow = new QWidget(logoGroup);
        auto* pathRowLayout = new QHBoxLayout(pathRow);
        pathRowLayout->setContentsMargins(0, 0, 0, 0);
        pathRowLayout->addWidget(pathEdit, 1);
        pathRowLayout->addWidget(chooseButton);
        pathRowLayout->addWidget(clearButton);

        auto* sizeSlider = new QSlider(Qt::Horizontal, logoGroup);
        sizeSlider->setRange(5, 400);
        sizeSlider->setValue(50);
        auto* sizeLabel = new QLabel("50%", logoGroup);
        sizeLabel->setFixedWidth(44);
        auto* opacitySlider = new QSlider(Qt::Horizontal, logoGroup);
        opacitySlider->setRange(5, 100);
        opacitySlider->setValue(100);
        auto* logoOpacityLabel = new QLabel("100%", logoGroup);
        logoOpacityLabel->setFixedWidth(44);
        auto* topCheck = new QCheckBox("Always on top", logoGroup);
        topCheck->setChecked(true);
        auto* lockCheck = new QCheckBox("Lock in place (click-through)", logoGroup);
        auto* hintLabel = new QLabel("Drag the logo to move it. Ctrl+wheel over it resizes; right-click it for options.", logoGroup);
        WholeText::Keep(hintLabel);   // wraps in the narrow box, and keeps every line

        auto* sizeRow = new QWidget(logoGroup);
        auto* sizeRowLayout = new QHBoxLayout(sizeRow);
        sizeRowLayout->setContentsMargins(0, 0, 0, 0);
        sizeRowLayout->addWidget(new QLabel("Size:", logoGroup));
        sizeRowLayout->addWidget(sizeSlider, 1);
        sizeRowLayout->addWidget(sizeLabel);
        auto* logoOpacityRow = new QWidget(logoGroup);
        auto* opacityRowLayout = new QHBoxLayout(logoOpacityRow);
        opacityRowLayout->setContentsMargins(0, 0, 0, 0);
        opacityRowLayout->addWidget(new QLabel("Opacity:", logoGroup));
        opacityRowLayout->addWidget(opacitySlider, 1);
        opacityRowLayout->addWidget(logoOpacityLabel);
        auto* flagsRow = new QWidget(logoGroup);
        auto* flagsRowLayout = new QHBoxLayout(flagsRow);
        flagsRowLayout->setContentsMargins(0, 0, 0, 0);
        flagsRowLayout->addWidget(enableCheck);
        flagsRowLayout->addWidget(topCheck);
        flagsRowLayout->addStretch();
        logoLayout->addWidget(flagsRow);
        logoLayout->addWidget(lockCheck); // own row - its label is long and got clipped beside the others
        logoLayout->addWidget(pathRow);
        logoLayout->addWidget(sizeRow);
        logoLayout->addWidget(logoOpacityRow);
        logoLayout->addWidget(hintLabel);
        hintLabel->setWordWrap(true);
        // Same narrower, left-aligned rows as the rest of this tab (user, 2026-09-21).
        for (int i = 0; i < logoLayout->count(); i++) {
            if (QWidget* rowWidget = logoLayout->itemAt(i)->widget()) {
                rowWidget->setMaximumWidth(440);
                logoLayout->setAlignment(rowWidget, Qt::AlignLeft);
            }
        }
        guiLayout->addWidget(logoGroup, 0, Qt::AlignLeft);
        logoPageWidget = logoGroup;

        connect(sizeSlider, &QSlider::valueChanged, logo, [logo, sizeLabel](int v) {
            sizeLabel->setText(QString("%1%").arg(v));
            logo->SetScalePercent(v);
        });
        connect(opacitySlider, &QSlider::valueChanged, logo, [logo, logoOpacityLabel](int v) {
            logoOpacityLabel->setText(QString("%1%").arg(v));
            logo->SetOpacityPercent(v);
        });
        connect(topCheck, &QCheckBox::toggled, logo, &LogoWindow::SetAlwaysOnTop);
        connect(lockCheck, &QCheckBox::toggled, logo, &LogoWindow::SetLocked);
        connect(enableCheck, &QCheckBox::toggled, logo, &LogoWindow::SetLogoVisible);
        connect(chooseButton, &QPushButton::clicked, logoGroup, [this, logo, pathEdit, enableCheck] {
            const QString file = QFileDialog::getOpenFileName(this, "Choose logo image", pathEdit->text(),
                                                              "Images (*.png *.webp *.jpg *.jpeg *.bmp *.gif);;All files (*)");
            if (file.isEmpty()) return;
            if (!logo->SetImagePath(file)) {
                QMessageBox::warning(this, "Logo", "That image couldn't be read.");
                return;
            }
            pathEdit->setText(file); // persisted through PersistLineEdit below
            enableCheck->setChecked(true);
        });
        connect(clearButton, &QPushButton::clicked, logoGroup, [logo, pathEdit, enableCheck] {
            pathEdit->clear();
            logo->SetImagePath(QString());
            enableCheck->setChecked(false);
        });
        // The logo's own right-click menu / Ctrl+wheel feed back into these controls.
        connect(logo, &LogoWindow::LockedChanged, lockCheck, &QCheckBox::setChecked);
        connect(logo, &LogoWindow::HideRequested, enableCheck, [enableCheck] { enableCheck->setChecked(false); });
        connect(logo, &LogoWindow::ScalePercentChanged, sizeSlider, &QSlider::setValue);

        // Restore (each PersistX applies the saved value, firing the connections above), in dependency order:
        // image first, then look, then visibility last so it appears once, fully set up.
        PersistLineEdit(pathEdit, "logo/path");
        logo->SetImagePath(pathEdit->text());
        PersistSlider(sizeSlider, "logo/scalePercent");
        PersistSlider(opacitySlider, "logo/opacityPercent");
        PersistCheck(topCheck, "logo/alwaysOnTop");
        PersistCheck(lockCheck, "logo/locked");
        PersistCheck(enableCheck, "logo/enabled");
    }

    // Home location: nothing is pre-filled (the app ships without anyone's station location), so the Best DX list,
    // map/globe home marker and local weather stay blank until the operator enters their own.
    {
        auto* homeGroup = new QGroupBox("Home location (Best DX, maps, globe, weather)", guiTab);
        auto* homeForm = new QFormLayout(homeGroup);

        auto* locatorEdit = new QLineEdit(homeGroup);
        locatorEdit->setMaxLength(8);
        locatorEdit->setMaximumWidth(110);
        locatorEdit->setPlaceholderText("e.g. IO91wm");
        homeForm->addRow("Maidenhead locator:", locatorEdit);

        auto* latSpin = new QDoubleSpinBox(homeGroup);
        latSpin->setRange(-90.0, 90.0);
        latSpin->setDecimals(5);
        latSpin->setSuffix(QString::fromUtf8("\xC2\xB0"));
        homeForm->addRow("Latitude (north +):", latSpin);

        auto* lonSpin = new QDoubleSpinBox(homeGroup);
        lonSpin->setRange(-180.0, 180.0);
        lonSpin->setDecimals(5);
        lonSpin->setSuffix(QString::fromUtf8("\xC2\xB0"));
        homeForm->addRow("Longitude (east +):", lonSpin);

        auto* homeButtons = new QWidget(homeGroup);
        auto* homeButtonsLayout = new QHBoxLayout(homeButtons);
        homeButtonsLayout->setContentsMargins(0, 0, 0, 0);
        auto* saveButton = new QPushButton("Save location", homeButtons);
        auto* clearButton = new QPushButton("Clear", homeButtons);
        homeButtonsLayout->addWidget(saveButton);
        homeButtonsLayout->addWidget(clearButton);
        homeButtonsLayout->addStretch();
        homeForm->addRow(homeButtons);

        auto* homeStatus = new QLabel(homeGroup);
        homeStatus->setWordWrap(true);
        homeForm->addRow(homeStatus);
        auto* homeHint = new QLabel("Stored on this PC only. Map, globe and Best DX\n"
                                    "windows pick the new location up the next time\n"
                                    "they are opened.", homeGroup);
        homeForm->addRow(homeHint);

        auto showSaved = [latSpin, lonSpin, locatorEdit, homeStatus] {
            QSettings s;
            if (s.contains("stats/homeLat") && s.contains("stats/homeLon")) {
                const double lat = s.value("stats/homeLat").toDouble();
                const double lon = s.value("stats/homeLon").toDouble();
                latSpin->setValue(lat);
                lonSpin->setValue(lon);
                locatorEdit->setText(s.value("stats/homeLocator").toString());
                homeStatus->setText(QString("Saved: %1, %2").arg(lat, 0, 'f', 5).arg(lon, 0, 'f', 5));
            } else {
                homeStatus->setText("Not set.");
            }
        };
        showSaved();

        connect(locatorEdit, &QLineEdit::editingFinished, homeGroup, [locatorEdit, latSpin, lonSpin, homeStatus] {
            if (locatorEdit->text().trimmed().isEmpty()) return;
            const auto centre = MaidenheadToLatLon(locatorEdit->text());
            if (!centre) {
                homeStatus->setText("That is not a valid Maidenhead locator (for example IO91 or IO91wm).");
                return;
            }
            latSpin->setValue(centre->first);
            lonSpin->setValue(centre->second);
            homeStatus->setText("Locator decoded - press Save location to keep it.");
        });
        connect(saveButton, &QPushButton::clicked, homeGroup, [locatorEdit, latSpin, lonSpin, homeStatus] {
            QSettings s;
            s.setValue("stats/homeLat", latSpin->value());
            s.setValue("stats/homeLon", lonSpin->value());
            s.setValue("stats/homeLocator", locatorEdit->text().trimmed().toUpper());
            ShowNewHome();
            homeStatus->setText(QString("Saved: %1, %2").arg(latSpin->value(), 0, 'f', 5).arg(lonSpin->value(), 0, 'f', 5));
        });
        connect(clearButton, &QPushButton::clicked, homeGroup, [locatorEdit, latSpin, lonSpin, homeStatus] {
            QSettings s;
            s.remove("stats/homeLat");
            s.remove("stats/homeLon");
            s.remove("stats/homeLocator");
            ShowNewHome();
            locatorEdit->clear();
            latSpin->setValue(0.0);
            lonSpin->setValue(0.0);
            homeStatus->setText("Not set.");
        });
        guiLayout->addWidget(homeGroup);
        homePageWidget = homeGroup;
    }

    // YouTube Chat mini viewer enable/disable (2026-10-03, user: "the
    // youtube chat feature should have an enable or disable tab as not
    // everyone will want it or use it") - default OFF; hides the View
    // menu's own "YouTube Chat" entry entirely while off (see
    // OnYouTubeChatEnabledToggled's own remarks, main_window.cpp) rather
    // than just greying it out, so an operator who never streams never
    // sees it at all.
    auto* youTubeChatGroup = new QGroupBox("YouTube Chat", guiTab);
    auto* youTubeChatLayout = new QVBoxLayout(youTubeChatGroup);
    _mainWindow->_youTubeChatEnabledCheck = new QCheckBox("Enable YouTube Chat mini viewer", guiTab);
    connect(_mainWindow->_youTubeChatEnabledCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnYouTubeChatEnabledToggled);
    PersistCheck(_mainWindow->_youTubeChatEnabledCheck, "youtubeChat/enabled");
    youTubeChatLayout->addWidget(_mainWindow->_youTubeChatEnabledCheck);
    guiLayout->addWidget(youTubeChatGroup);

    guiLayout->addStretch();

    // Scrollable, 2026-09-03 (user: "the settings RX page needs scrollbar
    // for vertical") - this tab grew past a single screen's height once the
    // Meters/Spectrum/3D Terrain gradient boxes went inline (see
    // GradientBoxWidget's own remarks) on top of everything already here
    // (spectrum display, waterfall, 3D waterfall/globe settings). Same real
    // QScrollArea fix as the RX tab's own remarks just above (BuildRxTab) -
    // this tab never got that fix originally, and had no easy way to notice
    // it was missing until content actually overflowed today.
    // Split into pages (2026-10-05, settings tidy-up): this tab had eight unrelated groups on one long scrolling page. The groups
    // above are built exactly as before; here each is lifted out of the single column and put on its own page, so every control,
    // connection and saved setting is untouched - only where it is shown changes.
    auto addGuiPage = [&](const QString& title, std::initializer_list<QWidget*> widgets) {
        auto* page = new QWidget(tabs);
        auto* pageLayout = new QVBoxLayout(page);
        for (QWidget* w : widgets) {
            if (!w) continue;
            DetachFromLayout(w);
            pageLayout->addWidget(w, 0, Qt::AlignTop | Qt::AlignLeft);
        }
        pageLayout->addStretch();
        auto* scroll = new QScrollArea(tabs);
        page->setMaximumWidth(1100);
        scroll->setWidget(page);
        scroll->setWidgetResizable(true);
        tabs->addTab(scroll, title);
    };
    auto* terrainPair = new QWidget(tabs);
    auto* terrainPairLayout = new QVBoxLayout(terrainPair); // stacked: side by side they were wider than the page
    terrainPairLayout->setContentsMargins(0, 0, 0, 0);
    DetachFromLayout(terrain3DGroup);
    DetachFromLayout(terrain3DGroup2);
    terrainPairLayout->addWidget(terrain3DGroup, 1, Qt::AlignTop);
    terrainPairLayout->addWidget(terrain3DGroup2, 1, Qt::AlignTop);
    addGuiPage("Appearance", {accentBox, panelBgGroup, bgImageGroup, colorsGroup});
    addGuiPage("Rendering and 3D", {renderingGroup, terrainPair});
    auto* welcomeCheck = new QCheckBox("Say my callsign and a welcome when the app opens", guiTab);
    welcomeCheck->setChecked(true);
    PersistCheck(welcomeCheck, "gui/spokenWelcome");
    addGuiPage("Windows and Startup", {welcomeCheck, windowsBox, stackGroup, logoPageWidget});
    addGuiPage("Location and Chat", {homePageWidget, youTubeChatGroup});
    guiTab->hide(); // now an empty shell; its children were moved onto the pages above
}

void SettingsWindow::BuildRxEqPage(QTabWidget* tabs) {
    // One tab for both receivers' Graphic EQs (user, 2026-10-10: "move rx1 eq and rx2 eq to new tab labled RX1 / RX2 Graphic EQ, make them
    // fit the window"). The two EQs are stacked and share the height equally; the page scrolls only if the window is too short for both.
    auto* page = new QWidget;
    auto* pageLayout = new QVBoxLayout(page);
    pageLayout->setContentsMargins(4, 4, 4, 4);
    auto* rx1Group = new QGroupBox("Graphic EQ (RX1 and RX2)", page);
    auto* rx1Layout = new QVBoxLayout(rx1Group);
    rx1Layout->setContentsMargins(6, 6, 6, 6);
    rx1Layout->addWidget(BuildRxEqPanel());
    auto* rx2Group = new QGroupBox("RX2 Graphic EQ", page);
    auto* rx2Layout = new QVBoxLayout(rx2Group);
    rx2Layout->setContentsMargins(6, 6, 6, 6);
    rx2Layout->addWidget(BuildRxEqPanel2());
    pageLayout->addWidget(rx1Group, 1);
    // RX EQ Wizard (2026-10-22, user: put the wizard on this page): the wizard is its own window (it plays test tones and listens); this opens it.
    {
        auto* wizardGroup = new QGroupBox("RX EQ Wizard", page);
        wizardGroup->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);   // only as tall as its text and button, never stretched to fill the page
        auto* wizardLayout = new QVBoxLayout(wizardGroup);
        wizardLayout->setContentsMargins(0, 0, 0, 0);   // the group's own padding is enough
        auto* wizardNote = new QLabel("Tunes the equaliser above to your headphones or speakers and room: it plays a test tone in each band, listens with the "
                                      "microphone and suggests the band settings. Nothing is changed until you apply it.", wizardGroup);
        wizardNote->setWordWrap(true);
        auto* wizardButton = new QPushButton("Start RX EQ wizard...", wizardGroup);
        wizardButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        connect(wizardButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow] { mw->ShowRxEqWizardWindow(); });
        wizardLayout->addWidget(wizardNote);
        wizardLayout->addWidget(wizardButton, 0, Qt::AlignLeft);
        pageLayout->addWidget(wizardGroup);
    }
    pageLayout->addStretch(0);   // with the equaliser floating nothing else takes the spare room: it goes here, below the wizard section
    // RX2's equaliser always matches RX1's (user, 2026-10-12): its own panel is built but never shown, and every RX1 value
    // (enable, preamp, each band) is copied to it. The RX2 widgets still exist because the audio engine reads them.
    rx2Group->hide();
    {
        MainWindow* mw = _mainWindow;
        // Each RX1 control copies only ITS OWN value to its RX2 twin (a change to one band used to rewrite all twelve RX2 values).
        if (mw->_rxEqCheck2 && mw->_rxEqCheck) {
            connect(mw->_rxEqCheck, &QCheckBox::toggled, rx2Group, [mw](bool on) { mw->_rxEqCheck2->setChecked(on); });
            mw->_rxEqCheck2->setChecked(mw->_rxEqCheck->isChecked());
        }
        if (mw->_rxEqPreampSpin2 && mw->_rxEqPreampSpin) {
            connect(mw->_rxEqPreampSpin, &QSpinBox::valueChanged, rx2Group, [mw](int value) { mw->_rxEqPreampSpin2->setValue(value); });
            mw->_rxEqPreampSpin2->setValue(mw->_rxEqPreampSpin->value());
        }
        for (size_t i = 0; i < mw->_rxEqGainSpins.size(); ++i) {
            QSpinBox* source = mw->_rxEqGainSpins[i];
            QSpinBox* twin = mw->_rxEqGainSpins2[i];
            if (!source || !twin) continue;
            connect(source, &QSpinBox::valueChanged, rx2Group, [twin](int value) { twin->setValue(value); });
            twin->setValue(source->value());
        }
    }
    _rxEqFloatButton = AddFloatToggle(this, rx1Group, pageLayout, 1, "rxEqFloatWindow/geometry", 2, 560); // (the floating window keeps the title as its caption)
    rx1Group->setTitle(QString()); // no heading text on the box itself (user, 2026-10-16); the tab already says what it is
    rx1Group->setStyleSheet(kThinGroupBoxStyle); // thin border, like the Voice Keyer's
    rx1Layout->setContentsMargins(4, 4, 4, 4);
    auto* scroll = new QScrollArea(tabs);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidget(page);
    tabs->addTab(scroll, "RX1 / RX2 Graphic EQ");
}

QWidget* SettingsWindow::BuildRxEqPanel() {
    auto* rxEqTab = new QWidget;
    auto* rxEqLayout = new QVBoxLayout(rxEqTab);

    auto* rxEqTopRow = new QWidget(rxEqTab);
    auto* rxEqTopLayout = new QHBoxLayout(rxEqTopRow);
    rxEqTopLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_rxEqCheck = new QCheckBox("Enable", rxEqTab);
    _mainWindow->_rxEqCheck->setToolTip("Turns this receive equaliser on.");   // its own: kept when the panel floats
    _mainWindow->_rxEqCheck->setEnabled(false);
    connect(_mainWindow->_rxEqCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnRxEqSettingsChanged);
    PersistCheck(_mainWindow->_rxEqCheck, "rxeq/enabled");
    rxEqTopLayout->addWidget(_mainWindow->_rxEqCheck);
    rxEqTopLayout->addWidget(new QLabel("Preamp:", rxEqTab));
    _mainWindow->_rxEqPreampSpin = new QSpinBox(rxEqTab);
    _mainWindow->_rxEqPreampSpin->setRange(-20, 20);
    _mainWindow->_rxEqPreampSpin->setSuffix(" dB");
    _mainWindow->_rxEqPreampSpin->setValue(0); // real live reference default (flat)
    _mainWindow->_rxEqPreampSpin->setEnabled(false);
    connect(_mainWindow->_rxEqPreampSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnRxEqSettingsChanged);
    PersistSpin(_mainWindow->_rxEqPreampSpin, "rxeq/preampDb");
    rxEqTopLayout->addWidget(_mainWindow->_rxEqPreampSpin);
    // Display style (2026-10-09, user: "all of these with a user selectable one that they like"): the classic graph and sliders, or one of
    // nine modern looks (see EqStyleWidget).
    rxEqTopLayout->addSpacing(16);
    rxEqTopLayout->addWidget(new QLabel("Display style:", rxEqTab));
    auto* rxEqStyleCombo = new QComboBox(rxEqTab);
    rxEqStyleCombo->addItem("Classic (graph and sliders)", 0);
    for (int s = 0; s < EqStyleWidget::kStyleCount; ++s) rxEqStyleCombo->addItem(QString("%1. %2").arg(QChar('A' + s)).arg(EqStyleWidget::StyleName(static_cast<EqStyleWidget::Style>(s))), s + 1);
    PersistComboData(rxEqStyleCombo, "rxeq/displayStyle");
    rxEqTopLayout->addWidget(rxEqStyleCombo);
    auto* rxEqGradientCheck = new QCheckBox("Gradient fills", rxEqTab);
    PersistCheck(rxEqGradientCheck, "rxeq/gradientFills");
    rxEqTopLayout->addWidget(rxEqGradientCheck);
    auto* rxEqAnimateCheck = new QCheckBox("Animate", rxEqTab);
    rxEqAnimateCheck->setChecked(true);
    PersistCheck(rxEqAnimateCheck, "rxeq/animate");
    rxEqTopLayout->addWidget(rxEqAnimateCheck);
    // Right-click on the RX1 Graphic EQ (docked or floating): the graphics to choose from, listed in the menu.
    OfferHudInOptionsMenu(rxEqTab, "rxeq");
    EnableWindowOptionsMenu(rxEqTab, {false, {},
        {{"Gradient fills", [p = QPointer<QWidget>(rxEqGradientCheck)]() -> QWidget* { return p; }},
         {"Animate", [p = QPointer<QWidget>(rxEqAnimateCheck)]() -> QWidget* { return p; }}},
        false,
        {{"RX1 EQ graphic", [p = QPointer<QWidget>(rxEqStyleCombo)]() -> QWidget* { return p; }}}});
    auto* rxEqFreeCheck = new QCheckBox("Free curve", rxEqTab);
    rxEqFreeCheck->setToolTip("<qt>Draw your own curve instead of using the ten bands. Both receivers use the curve, and the ten band sliders of RX1 and "
                              "RX2 are not used while this is on. Preamp and Enable still apply. The EQ wizard and Reset to default switch this off.</qt>");
    _mainWindow->_rxEqFreeCheck = rxEqFreeCheck;
    PersistCheck(rxEqFreeCheck, "rxeq/freeCurveOn");
    rxEqTopLayout->addWidget(rxEqFreeCheck);
    rxEqTopLayout->addStretch();
    rxEqTopRow->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);   // no stretching: the extra height goes to the graph and the bands
    rxEqLayout->addWidget(rxEqTopRow, 0);

    // RX EQ curve graph (convert QSpinBox to QDoubleSpinBox for the graph)
    auto* rxEqGraph = new EqCurveWidget(rxEqTab);
    std::vector<double> rxEqFreqs(kRxEqFrequenciesHz.begin(), kRxEqFrequenciesHz.end());
    rxEqGraph->SetFrequencies(rxEqFreqs);
    rxEqLayout->addWidget(rxEqGraph, 3);

    // Convert preamp QSpinBox to QDoubleSpinBox for graph compatibility
    auto* rxEqPreampDouble = new QDoubleSpinBox(rxEqTab);
    rxEqPreampDouble->setRange(-20, 20); // same as the real spin; the default 0..99.99 clamped every cut to 0
    rxEqPreampDouble->setVisible(false);
    connect(_mainWindow->_rxEqPreampSpin, QOverload<int>::of(&QSpinBox::valueChanged), rxEqPreampDouble, [rxEqPreampDouble](int v) { rxEqPreampDouble->setValue(v); });
    rxEqPreampDouble->setValue(_mainWindow->_rxEqPreampSpin->value());

    auto* rxEqBandsRow = new QWidget(rxEqTab);
    auto* rxEqBandsLayout = new QHBoxLayout(rxEqBandsRow);
    rxEqBandsLayout->setContentsMargins(0, 0, 0, 0);
    std::vector<QDoubleSpinBox*> rxEqSpins;
    for (size_t i = 0; i < kRxEqFrequenciesHz.size(); i++) {
        auto* bandColumn = new QWidget(rxEqBandsRow);
        auto* bandLayout = new QVBoxLayout(bandColumn);
        bandLayout->setContentsMargins(2, 0, 2, 0);
        double freqHz = kRxEqFrequenciesHz[i];
        auto* freqLabel = new QLabel(freqHz >= 1000 ? QString("%1k").arg(freqHz / 1000.0) : QString::number(freqHz), bandColumn);
        freqLabel->setAlignment(Qt::AlignCenter);
        bandLayout->addWidget(freqLabel);
        auto* gainSpin = new QSpinBox(bandColumn);
        gainSpin->setAccessibleName("EQ band level");   // picks its tooltip
        gainSpin->setRange(-20, 20);
        gainSpin->setValue(0); // real live reference default (flat)
        gainSpin->setEnabled(false);
        connect(gainSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnRxEqSettingsChanged);
        PersistSpin(gainSpin, QString("rxeq/gain%1").arg(i));
        _mainWindow->_rxEqGainSpins[i] = gainSpin;

        // Also create hidden QDoubleSpinBox for graph
        auto* gainDouble = new QDoubleSpinBox(rxEqTab);
        gainDouble->setRange(-20, 20);
        gainDouble->setVisible(false);
        connect(gainSpin, QOverload<int>::of(&QSpinBox::valueChanged), gainDouble, [gainDouble](int v) { gainDouble->setValue(v); });
        // Dragging a band strip or graph dot sets this display copy; pass it on to the real band gain so the audio actually changes.
        connect(gainDouble, QOverload<double>::of(&QDoubleSpinBox::valueChanged), gainSpin, [gainSpin](double v) { gainSpin->setValue(static_cast<int>(std::lround(v))); });
        gainDouble->setValue(gainSpin->value());
        rxEqSpins.push_back(gainDouble);

        // Band meter, 2026-09-01 - see BuildTxProcessingTab's own identical remarks.
        // Mirrors the hidden gainDouble (already kept in sync with the real
        // gainSpin just above) rather than gainSpin directly, since
        // EqBandMeter/EqCurveWidget both work in doubles.
        auto* bandMeter = new EqBandMeter(bandColumn);
        bandMeter->SetSpin(gainDouble);
        bandMeter->SetBandIndex(static_cast<int>(i)); // see BuildTxProcessingTab's own identical remarks
        bandMeter->SetFrequencyHz(freqHz); // see EqBandMeter::SetFrequencyHz's own remarks
        bandLayout->addWidget(bandMeter);
        bandLayout->addWidget(gainSpin);

        rxEqBandsLayout->addWidget(bandColumn);
    }
    rxEqGraph->SetPreampSpin(rxEqPreampDouble);
    rxEqGraph->SetGainSpins(rxEqSpins);
    rxEqGraph->SetShowAppliedResponse(true);
    rxEqGraph->setToolTip("<qt>Drag a numbered point up or down to set that band. The line is the shape the equaliser really applies: it runs straight from band to band in Hz, so it bows on this scale, and falls away steeply beyond the end bands.</qt>");
    rxEqLayout->addWidget(rxEqBandsRow, 2);
    auto* rxEqStyleView = new EqStyleWidget(rxEqTab);
    rxEqStyleView->SetFrequencies(std::vector<double>(kRxEqFrequenciesHz.begin(), kRxEqFrequenciesHz.end()));
    rxEqStyleView->SetSpins(std::vector<QSpinBox*>(_mainWindow->_rxEqGainSpins.begin(), _mainWindow->_rxEqGainSpins.end()));
    rxEqLayout->addWidget(rxEqStyleView, 6);
    const auto applyBoth = [mw = _mainWindow] {
        mw->OnRxEqSettingsChanged();
        if (mw->_rxEqCheck2) mw->OnRxEqSettingsChanged2();
    };
    auto* rxEqFreeCurve = new hl2::gui::FreeEqCurveWidget("rxeq/freeCurve", applyBoth, rxEqTab);
    rxEqLayout->addWidget(rxEqFreeCurve, 6);
    auto applyRxEqStyle = [rxEqStyleCombo, rxEqStyleView, rxEqGraph, rxEqBandsRow, rxEqFreeCheck, rxEqFreeCurve]() {
        const int choice = rxEqStyleCombo->currentData().toInt();
        const bool free = rxEqFreeCheck->isChecked();
        const bool classic = choice == 0;
        rxEqFreeCurve->setVisible(free);
        rxEqStyleCombo->setEnabled(!free);
        rxEqGraph->setVisible(!free && classic);
        rxEqBandsRow->setVisible(!free && classic);
        rxEqStyleView->setVisible(!free && !classic);
        if (!classic) rxEqStyleView->SetStyle(static_cast<EqStyleWidget::Style>(choice - 1));
    };
    connect(rxEqGradientCheck, &QCheckBox::toggled, rxEqStyleView, &EqStyleWidget::SetGradientFills);
    rxEqStyleView->SetGradientFills(rxEqGradientCheck->isChecked());
    rxEqStyleView->SetLevelSource([mw = _mainWindow] { return mw->_rx1BandLevels.LevelsDb(); }, [mw = _mainWindow](bool on) { mw->_rx1BandLevelsWanted.store(on); });
    connect(rxEqAnimateCheck, &QCheckBox::toggled, rxEqStyleView, &EqStyleWidget::SetAnimate);
    rxEqStyleView->SetAnimate(rxEqAnimateCheck->isChecked());
    connect(rxEqStyleCombo, &QComboBox::currentIndexChanged, rxEqTab, [applyRxEqStyle](int) { applyRxEqStyle(); });
    connect(rxEqFreeCheck, &QCheckBox::toggled, rxEqTab, [applyRxEqStyle, applyBoth](bool) {
        applyRxEqStyle();
        applyBoth();
    });
    applyRxEqStyle();

    return rxEqTab;
}

QWidget* SettingsWindow::BuildRxEqPanel2() {
    // RX2's own independent Graphic EQ, 2026-09-17 - see
    // _rxEqCheck2's own header remarks (main_window.hpp) for why this
    // exists now (RX Graphic EQ being silently RX1-exclusive caused a
    // real multi-hour troubleshooting session). Exact mirror of
    // BuildRxEqTab above - see that method's own remarks for anything not
    // re-explained here.
    auto* rxEqTab2 = new QWidget;
    auto* rxEqLayout2 = new QVBoxLayout(rxEqTab2);

    auto* rxEqTopRow2 = new QWidget(rxEqTab2);
    auto* rxEqTopLayout2 = new QHBoxLayout(rxEqTopRow2);
    rxEqTopLayout2->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_rxEqCheck2 = new QCheckBox("Enable", rxEqTab2);
    _mainWindow->_rxEqCheck2->setToolTip("Turns this receive equaliser on.");
    _mainWindow->_rxEqCheck2->setEnabled(false);
    connect(_mainWindow->_rxEqCheck2, &QCheckBox::toggled, _mainWindow, &MainWindow::OnRxEqSettingsChanged2);
    PersistCheck(_mainWindow->_rxEqCheck2, "rxeq2/enabled");
    rxEqTopLayout2->addWidget(_mainWindow->_rxEqCheck2);
    rxEqTopLayout2->addWidget(new QLabel("Preamp:", rxEqTab2));
    _mainWindow->_rxEqPreampSpin2 = new QSpinBox(rxEqTab2);
    _mainWindow->_rxEqPreampSpin2->setRange(-20, 20);
    _mainWindow->_rxEqPreampSpin2->setSuffix(" dB");
    _mainWindow->_rxEqPreampSpin2->setValue(0); // real live reference default (flat), matches RX1's own
    _mainWindow->_rxEqPreampSpin2->setEnabled(false);
    connect(_mainWindow->_rxEqPreampSpin2, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnRxEqSettingsChanged2);
    PersistSpin(_mainWindow->_rxEqPreampSpin2, "rxeq2/preampDb");
    rxEqTopLayout2->addWidget(_mainWindow->_rxEqPreampSpin2);
    // Display style (2026-10-09, user: "all of these with a user selectable one that they like"): the classic graph and sliders, or one of
    // nine modern looks (see EqStyleWidget).
    rxEqTopLayout2->addSpacing(16);
    rxEqTopLayout2->addWidget(new QLabel("Display style:", rxEqTab2));
    auto* rxEqStyleCombo2 = new QComboBox(rxEqTab2);
    rxEqStyleCombo2->addItem("Classic (graph and sliders)", 0);
    for (int s = 0; s < EqStyleWidget::kStyleCount; ++s) rxEqStyleCombo2->addItem(QString("%1. %2").arg(QChar('A' + s)).arg(EqStyleWidget::StyleName(static_cast<EqStyleWidget::Style>(s))), s + 1);
    PersistComboData(rxEqStyleCombo2, "rxeq2/displayStyle");
    rxEqTopLayout2->addWidget(rxEqStyleCombo2);
    auto* rxEqGradientCheck2 = new QCheckBox("Gradient fills", rxEqTab2);
    PersistCheck(rxEqGradientCheck2, "rxeq2/gradientFills");
    rxEqTopLayout2->addWidget(rxEqGradientCheck2);
    auto* rxEqAnimateCheck2 = new QCheckBox("Animate", rxEqTab2);
    rxEqAnimateCheck2->setChecked(true);
    PersistCheck(rxEqAnimateCheck2, "rxeq2/animate");
    rxEqTopLayout2->addWidget(rxEqAnimateCheck2);
    // Right-click on the RX2 Graphic EQ (docked or floating): the graphics to choose from, listed in the menu.
    OfferHudInOptionsMenu(rxEqTab2, "rx2eq");
    EnableWindowOptionsMenu(rxEqTab2, {false, {},
        {{"Gradient fills", [p = QPointer<QWidget>(rxEqGradientCheck2)]() -> QWidget* { return p; }},
         {"Animate", [p = QPointer<QWidget>(rxEqAnimateCheck2)]() -> QWidget* { return p; }}},
        false,
        {{"RX2 EQ graphic", [p = QPointer<QWidget>(rxEqStyleCombo2)]() -> QWidget* { return p; }}}});
    rxEqTopLayout2->addStretch();
    rxEqTopRow2->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);   // no stretching: the extra height goes to the graph and the bands
    rxEqLayout2->addWidget(rxEqTopRow2, 0);

    auto* rxEqGraph2 = new EqCurveWidget(rxEqTab2);
    std::vector<double> rxEqFreqs2(kRxEqFrequenciesHz.begin(), kRxEqFrequenciesHz.end());
    rxEqGraph2->SetFrequencies(rxEqFreqs2);
    rxEqLayout2->addWidget(rxEqGraph2, 3);

    auto* rxEqPreampDouble2 = new QDoubleSpinBox(rxEqTab2);
    rxEqPreampDouble2->setRange(-20, 20);
    rxEqPreampDouble2->setVisible(false);
    connect(_mainWindow->_rxEqPreampSpin2, QOverload<int>::of(&QSpinBox::valueChanged), rxEqPreampDouble2, [rxEqPreampDouble2](int v) { rxEqPreampDouble2->setValue(v); });
    rxEqPreampDouble2->setValue(_mainWindow->_rxEqPreampSpin2->value());

    auto* rxEqBandsRow2 = new QWidget(rxEqTab2);
    auto* rxEqBandsLayout2 = new QHBoxLayout(rxEqBandsRow2);
    rxEqBandsLayout2->setContentsMargins(0, 0, 0, 0);
    std::vector<QDoubleSpinBox*> rxEqSpins2;
    for (size_t i = 0; i < kRxEqFrequenciesHz.size(); i++) {
        auto* bandColumn2 = new QWidget(rxEqBandsRow2);
        auto* bandLayout2 = new QVBoxLayout(bandColumn2);
        bandLayout2->setContentsMargins(2, 0, 2, 0);
        double freqHz = kRxEqFrequenciesHz[i];
        auto* freqLabel2 = new QLabel(freqHz >= 1000 ? QString("%1k").arg(freqHz / 1000.0) : QString::number(freqHz), bandColumn2);
        freqLabel2->setAlignment(Qt::AlignCenter);
        bandLayout2->setSpacing(2);
        bandLayout2->addWidget(freqLabel2, 0);
        auto* gainSpin2 = new QSpinBox(bandColumn2);
        gainSpin2->setAccessibleName("EQ band level");   // picks its tooltip
        gainSpin2->setRange(-20, 20);
        gainSpin2->setValue(0); // real live reference default (flat), matches RX1's own
        gainSpin2->setEnabled(false);
        connect(gainSpin2, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnRxEqSettingsChanged2);
        PersistSpin(gainSpin2, QString("rxeq2/gain%1").arg(i));
        _mainWindow->_rxEqGainSpins2[i] = gainSpin2;

        auto* gainDouble2 = new QDoubleSpinBox(rxEqTab2);
        gainDouble2->setRange(-20, 20);
        gainDouble2->setVisible(false);
        connect(gainSpin2, QOverload<int>::of(&QSpinBox::valueChanged), gainDouble2, [gainDouble2](int v) { gainDouble2->setValue(v); });
        connect(gainDouble2, QOverload<double>::of(&QDoubleSpinBox::valueChanged), gainSpin2, [gainSpin2](double v) { gainSpin2->setValue(static_cast<int>(std::lround(v))); });
        gainDouble2->setValue(gainSpin2->value());
        rxEqSpins2.push_back(gainDouble2);

        auto* bandMeter2 = new EqBandMeter(bandColumn2);
        bandMeter2->SetSpin(gainDouble2);
        bandMeter2->SetBandIndex(static_cast<int>(i)); // see BuildTxProcessingTab's own identical remarks
        bandMeter2->SetFrequencyHz(freqHz); // see EqBandMeter::SetFrequencyHz's own remarks
        bandLayout2->addWidget(bandMeter2, 1);
        bandLayout2->addWidget(gainSpin2, 0);

        rxEqBandsLayout2->addWidget(bandColumn2);
    }
    rxEqGraph2->SetPreampSpin(rxEqPreampDouble2);
    rxEqGraph2->SetGainSpins(rxEqSpins2);
    rxEqGraph2->SetShowAppliedResponse(true);
    rxEqGraph2->setToolTip("<qt>Drag a numbered point up or down to set that band. The line is the shape the equaliser really applies: it runs straight from band to band in Hz, so it bows on this scale, and falls away steeply beyond the end bands.</qt>");
    rxEqLayout2->addWidget(rxEqBandsRow2, 2);
    auto* rxEqStyleView2 = new EqStyleWidget(rxEqTab2);
    rxEqStyleView2->SetFrequencies(std::vector<double>(kRxEqFrequenciesHz.begin(), kRxEqFrequenciesHz.end()));
    rxEqStyleView2->SetSpins(std::vector<QSpinBox*>(_mainWindow->_rxEqGainSpins2.begin(), _mainWindow->_rxEqGainSpins2.end()));
    rxEqLayout2->addWidget(rxEqStyleView2, 6);
    auto applyRxEqStyle2 = [rxEqStyleCombo2, rxEqStyleView2, rxEqGraph2, rxEqBandsRow2]() {
        const int choice = rxEqStyleCombo2->currentData().toInt();
        const bool classic = choice == 0;
        rxEqGraph2->setVisible(classic);
        rxEqBandsRow2->setVisible(classic);
        rxEqStyleView2->setVisible(!classic);
        if (!classic) rxEqStyleView2->SetStyle(static_cast<EqStyleWidget::Style>(choice - 1));
    };
    connect(rxEqGradientCheck2, &QCheckBox::toggled, rxEqStyleView2, &EqStyleWidget::SetGradientFills);
    rxEqStyleView2->SetGradientFills(rxEqGradientCheck2->isChecked());
    rxEqStyleView2->SetLevelSource([mw = _mainWindow] { return mw->_rx2BandLevels.LevelsDb(); }, [mw = _mainWindow](bool on) { mw->_rx2BandLevelsWanted.store(on); });
    connect(rxEqAnimateCheck2, &QCheckBox::toggled, rxEqStyleView2, &EqStyleWidget::SetAnimate);
    rxEqStyleView2->SetAnimate(rxEqAnimateCheck2->isChecked());
    connect(rxEqStyleCombo2, &QComboBox::currentIndexChanged, rxEqTab2, [applyRxEqStyle2](int) { applyRxEqStyle2(); });
    applyRxEqStyle2();

    return rxEqTab2;
}

// NR3 and DFN here as well as in the NR Group menu (user, 2026-12-14: "i dont see settings for the dfn or nr3").
void SettingsWindow::AddVoiceNoiseRow(QWidget* parent, QFormLayout* form, bool rx2) {
    MainWindow* mw = _mainWindow;
    auto* row = new QWidget(parent);
    auto* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(new MirrorCheck(rx2 ? mw->_nr3Check2 : mw->_nr3Check, "NR3", row));
    layout->addWidget(new MirrorCheck(rx2 ? mw->_dfnCheck2 : mw->_dfnCheck, "DFN", row));
    layout->addWidget(new MirrorCheck(rx2 ? mw->_nr4Check2 : mw->_nr4Check, "NR4", row));
    auto* meters = new QPushButton("Effect meters...", row);
    connect(meters, &QPushButton::clicked, mw, [mw] { mw->ShowEffectMeters(); });
    layout->addWidget(meters);
    layout->addStretch(1);
    form->addRow(row);
    AddParamHeading(form, "Voice noise reduction", row);   // or it reads as part of NR2 above

    const QString prefix = rx2 ? "rx2/" : "rx/";
    const auto dial = [&](const QString& label, const char* key, double high, double step, int decimals, double standard,
                          const QString& suffix, ParamKind kind, const QString& tip) {
        auto* spin = new QDoubleSpinBox(parent);
        spin->setDecimals(decimals);
        spin->setRange(0.0, high);
        spin->setSingleStep(step);
        spin->setSuffix(suffix);
        spin->setToolTip("<qt>" + tip + "</qt>");
        const QString full = prefix + key;
        spin->setValue(QSettings().value(full, standard).toDouble());
        connect(spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), mw, [mw, full, rx2](double v) {
            QSettings().setValue(full, v);
            mw->ApplyDfnTuning(rx2 ? 1 : 0);
        });
        AddParamRow(form, label, spin, kind);
    };
    dial("DFN most noise removed", "dfnLimit", 100.0, 1.0, 0, 100.0, " dB", ParamKind::Strength,
         "The most that DFN may take off the noise. 100 dB is no limit, and is normal. Turn it down, to 20 dB or so, if speech "
         "sounds hollow or words get clipped; at 0 DFN removes nothing.");
    dial("DFN extra push", "dfnPostFilter", 0.05, 0.005, 3, 0.0, "", ParamKind::Strength,
         "A slight extra push on noise mixed in with speech. 0 is off, and is normal. The difference is small: for a change "
         "you can clearly hear, use the dial above.");
    const hl2::audio::SpectralNrSettings standard;
    dial("NR4 most noise removed", "nr4Reduction", 40.0, 1.0, 0, standard.reductionDb, " dB", ParamKind::Strength,
         "The most that NR4 may take off the noise. 15 dB is normal. More is quieter but can sound watery; at 0 NR4 removes "
         "nothing.");
    dial("NR4 smoothing", "nr4Smoothing", 100.0, 5.0, 0, standard.smoothing, "", ParamKind::Strength,
         "Steadies what is left of the noise, so it warbles less. 30 is normal. Too much dulls the start of words.");
    dial("NR4 even out hiss", "nr4Whitening", 100.0, 5.0, 0, standard.whitening, "", ParamKind::Strength,
         "Makes the noise that is left sound flat, like plain hiss, and not rumbly or sharp. 0 is off, and is normal.");
}

// NNR (WDSP 2.10 neural noise reduction) settings rows, 2026-09-24 (user: "add the NNR controls to the noise
// reduction settings" / "bring across all updates the wdsp 2.10 offers"). The on/off box itself is _nnrCheck in the
// NR Group dropdown; these are its model/position/tuning. Defaults are WDSP's own construction defaults (nnr.c/
// nnet.c): Standard model, post-AGC, strength 1.0, mask floor -25 dB, max gain 12 dB. Widgets start disabled and
// are enabled on connect (MainWindow::OnConnected), like every other NR2/NR row here.
void SettingsWindow::AddNnrRows(QWidget* parent, QFormLayout* form, bool rx2) {
    MainWindow* mw = _mainWindow;
    const QString prefix = rx2 ? "rx2/" : "rx/";
    void (MainWindow::*onChanged)() = rx2 ? &MainWindow::OnNnrSettingsChanged2 : &MainWindow::OnNnrSettingsChanged;
    QComboBox*& model = rx2 ? mw->_nnrModelCombo2 : mw->_nnrModelCombo;
    QCheckBox*& postAgc = rx2 ? mw->_nnrPostAgcCheck2 : mw->_nnrPostAgcCheck;
    QDoubleSpinBox*& strength = rx2 ? mw->_nnrStrengthSpin2 : mw->_nnrStrengthSpin;
    QDoubleSpinBox*& maskFloor = rx2 ? mw->_nnrMaskFloorSpin2 : mw->_nnrMaskFloorSpin;
    QDoubleSpinBox*& maxGain = rx2 ? mw->_nnrMaxGainSpin2 : mw->_nnrMaxGainSpin;

    model = new QComboBox(parent);
    model->addItem("Standard", 0);
    model->addItem("Premium (heavy on CPU)", 1);
    model->setEnabled(false);
    connect(model, QOverload<int>::of(&QComboBox::currentIndexChanged), mw, onChanged);
    PersistComboData(model, prefix + "nnrModel"); // after connect: the restore fires the (null-safe) handler
    form->addRow("NNR Model:", model);

    postAgc = new QCheckBox("NNR Post-AGC", parent);
    postAgc->setChecked(true); // WDSP's own construction default (position 1), set before PersistCheck restores any saved value
    postAgc->setEnabled(false);
    connect(postAgc, &QCheckBox::toggled, mw, onChanged);
    PersistCheck(postAgc, prefix + "nnrPostAgc");
    form->addRow("NNR Position:", postAgc);

    strength = new QDoubleSpinBox(parent);
    strength->setRange(0.0, 4.0);
    strength->setSingleStep(0.1);
    strength->setDecimals(1);
    strength->setValue(1.0);
    strength->setEnabled(false);
    connect(strength, QOverload<double>::of(&QDoubleSpinBox::valueChanged), mw, onChanged);
    PersistDoubleSpin(strength, prefix + "nnrStrength");
    AddParamRow(form, "NNR Strength", strength, ParamKind::Strength);

    maskFloor = new QDoubleSpinBox(parent);
    maskFloor->setRange(-60.0, -5.0);
    maskFloor->setSingleStep(1.0);
    maskFloor->setDecimals(0);
    maskFloor->setSuffix(" dB");
    maskFloor->setValue(-25.0);
    maskFloor->setEnabled(false);
    connect(maskFloor, QOverload<double>::of(&QDoubleSpinBox::valueChanged), mw, onChanged);
    PersistDoubleSpin(maskFloor, prefix + "nnrMaskFloor");
    AddParamRow(form, "NNR Mask Floor", maskFloor, ParamKind::Threshold);

    maxGain = new QDoubleSpinBox(parent);
    maxGain->setRange(0.0, 24.0);
    maxGain->setSingleStep(1.0);
    maxGain->setDecimals(0);
    maxGain->setSuffix(" dB");
    maxGain->setValue(12.0);
    maxGain->setEnabled(false);
    connect(maxGain, QOverload<double>::of(&QDoubleSpinBox::valueChanged), mw, onChanged);
    PersistDoubleSpin(maxGain, prefix + "nnrMaxGain");
    AddParamRow(form, "NNR Max Gain", maxGain, ParamKind::Gain);
}

// Expert values for neural noise reduction, the SNB noise blanker and the AGC. The defaults are WDSP's own.
void SettingsWindow::AddExpertDspRows(QWidget* parent, QFormLayout* form, bool rx2) {
    MainWindow* mw = _mainWindow;
    const QString prefix = rx2 ? "rx2/expert/" : "rx/expert/";
    const auto row = [&](const QString& label, const char* key, double low, double high, double step, int decimals, double standard,
                         const QString& suffix, ParamKind kind, const QString& tip) {
        auto* spin = new QDoubleSpinBox(parent);
        spin->setDecimals(decimals);
        spin->setRange(low, high);
        spin->setSingleStep(step);
        spin->setSuffix(suffix);
        spin->setToolTip("<qt>" + tip + "</qt>");
        const QString full = prefix + key;
        spin->setValue(QSettings().value(full, standard).toDouble());
        connect(spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), mw, [mw, full, rx2](double v) {
            QSettings().setValue(full, v);
            mw->ApplyExpertDsp(rx2);
        });
        AddParamRow(form, label, spin, kind);
    };
    AddParamHeading(form, "Expert: AGC, SNB and neural NR");
    row("AGC max input:", "agcMaxInput", -40, 12, 1, 0, 0, " dB", ParamKind::Threshold,
        "The strongest signal the AGC expects. 0 dB is full scale and the normal value.");
    row("SNB passes:", "snbPasses", 1, 8, 1, 0, 2, "", ParamKind::Count, "How many times the noise blanker looks over each block. More finds more, and uses more processor. Normal: 2.");
    row("SNB bridge:", "snbBridge", 0, 40, 1, 0, 10, " samples", ParamKind::Width, "Gaps this short between two clicks are treated as one click. Normal: 10.");
    row("SNB before click:", "snbBefore", 0, 10, 1, 0, 2, " samples", ParamKind::Width, "Also repairs this much just before each click. Normal: 2.");
    row("SNB after click:", "snbAfter", 0, 10, 1, 0, 2, " samples", ParamKind::Width, "Also repairs this much just after each click. Normal: 2.");
    row("SNB power multiplier:", "snbMultiplier", 0.05, 2, 0.05, 2, 0.5, "", ParamKind::Gain, "Sets how the noise level is judged when looking for clicks. Normal: 0.50.");
    row("NNR attack smoothing:", "nnrAttack", 0, 500, 5, 0, 0, " ms", ParamKind::Time, "Smooths how fast neural noise reduction lets sound through. 0 is normal. WDSP marks this as meant for testing.");
    row("NNR release smoothing:", "nnrRelease", 0, 500, 5, 0, 0, " ms", ParamKind::Time, "Smooths how fast neural noise reduction closes again. 0 is normal. WDSP marks this as meant for testing.");
    row("NNR level adaption:", "nnrAdapt", 0.05, 30, 0.5, 2, 2, " s", ParamKind::Time, "How quickly neural noise reduction follows changes in level. Normal: 2 s. WDSP marks this as meant for testing.");
    row("NNR strength knee:", "nnrKnee", 0, 40, 1, 0, 10, " dB", ParamKind::Threshold, "Where the strength setting starts to ease off. Normal: 10 dB. WDSP marks this as meant for testing.");
    AddParamHeading(form, "Expert: voice squelch (the Squelch box in the NR/Squelch dropdowns)");
    row("Voice squelch: close time:", "squelchTauMute", 0.1, 2.0, 0.05, 2, 0.5, " s", ParamKind::Time,
        "How slowly the voice squelch closes once speech stops. A longer time keeps the ends of words and the pauses between them, and makes the fade less noticeable. Normal: 0.50 s.");
    row("Voice squelch: open time:", "squelchTauUnmute", 0.1, 1.0, 0.05, 2, 0.2, " s", ParamKind::Time,
        "How slowly the voice squelch opens when speech starts. A shorter time keeps the first sound of a word. Normal: 0.20 s.");
    AddParamHeading(form, "Expert: Auto NR limits (dB above the noise)");
    row("Auto NR: NR2 on below:", "autoNrOn", 0, 40, 1, 0, 15, " dB", ParamKind::Threshold,
        "Auto NR switches NR2 on for a station weaker than this, measured as how far it is above the noise. Normal: 15 dB.");
    row("Auto NR: NR2 off above:", "autoNrOff", 0, 50, 1, 0, 22, " dB", ParamKind::Threshold,
        "Auto NR switches noise reduction off for a station stronger than this. Keep it a few dB above the line before, or it will flick on and off. Normal: 22 dB.");
    row("Auto NR: neural on below:", "autoNrNeural", -10, 30, 1, 0, 8, " dB", ParamKind::Threshold,
        "When Auto NR may use neural NR (right-click Auto NR), a station weaker than this gets it instead of NR2. Normal: 8 dB.");
    row("Auto NR: neural back to NR2 above:", "autoNrNeuralOff", -10, 40, 1, 0, 12, " dB", ParamKind::Threshold,
        "A station that rises above this goes back from neural NR to NR2. Normal: 12 dB. The limits are kept in order, with at least 1 dB between each.");
    if (rx2) return;   // the model files are shared by both receivers
    for (int slot = 0; slot < 2; ++slot) {
        const QString key = QString("nnr/modelFile%1").arg(slot);
        auto* edit = new QLineEdit(parent);
        edit->setPlaceholderText("Built-in model");
        edit->setText(QSettings().value(key).toString());
        edit->setToolTip("<qt>The full path of a neural noise reduction model file to use instead of the built-in one. Leave empty for the "
                         "built-in model. Takes effect the next time you connect. A file that cannot be read is ignored.</qt>");
        connect(edit, &QLineEdit::editingFinished, edit, [edit, key, slot] {
            const QString path = edit->text().trimmed();
            QSettings().setValue(key, path);
            hl2::wdsp::SetNeuralNoiseReductionModelFile(slot, path.toLocal8Bit().toStdString());
        });
        form->addRow(slot == 0 ? "NNR Standard model file:" : "NNR Premium model file:", edit);
    }
}

// The noise settings as dial rows (param_row.hpp), one setting to a row under small headings. Runs once every control of the tab exists.
void SettingsWindow::ShowNoiseControlsAsDials(QFormLayout* form, bool rx2) {
    MainWindow* mw = _mainWindow;
    auto* nrTapsSpin = rx2 ? mw->_nrTapsSpin2 : mw->_nrTapsSpin;
    auto* nrDelaySpin = rx2 ? mw->_nrDelaySpin2 : mw->_nrDelaySpin;
    auto* nrGainSpin = rx2 ? mw->_nrGainSpin2 : mw->_nrGainSpin;
    auto* nrLeakSpin = rx2 ? mw->_nrLeakSpin2 : mw->_nrLeakSpin;
    auto* anfTapsSpin = rx2 ? mw->_anfTapsSpin2 : mw->_anfTapsSpin;
    auto* anfDelaySpin = rx2 ? mw->_anfDelaySpin2 : mw->_anfDelaySpin;
    auto* anfGainSpin = rx2 ? mw->_anfGainSpin2 : mw->_anfGainSpin;
    auto* anfLeakSpin = rx2 ? mw->_anfLeakSpin2 : mw->_anfLeakSpin;
    auto* nr2AeThresholdSpin = rx2 ? mw->_nr2AeThresholdSpin2 : mw->_nr2AeThresholdSpin;
    auto* nr2AeReachSpin = rx2 ? mw->_nr2AeReachSpin2 : mw->_nr2AeReachSpin;
    auto* nr2PostProcLevelSpin = rx2 ? mw->_nr2PostProcLevelSpin2 : mw->_nr2PostProcLevelSpin;
    auto* nr2PostProcFactorSpin = rx2 ? mw->_nr2PostProcFactorSpin2 : mw->_nr2PostProcFactorSpin;
    auto* nr2PostProcRateSpin = rx2 ? mw->_nr2PostProcRateSpin2 : mw->_nr2PostProcRateSpin;
    auto* nr2PostProcTaperSpin = rx2 ? mw->_nr2PostProcTaperSpin2 : mw->_nr2PostProcTaperSpin;
    auto* nr2TrainT1Spin = rx2 ? mw->_nr2TrainT1Spin2 : mw->_nr2TrainT1Spin;
    auto* nr2TrainT2Spin = rx2 ? mw->_nr2TrainT2Spin2 : mw->_nr2TrainT2Spin;
    QWidget* gainMethodRow = (rx2 ? mw->_nr2GainMethodLinearRadio2 : mw->_nr2GainMethodLinearRadio)->parentWidget();
    if (!rx2) {   // RX2 has no noise blanker settings
        ShowAsParamRows({
            {mw->_nb1ThresholdSpin, "NB1 threshold", "x", ParamKind::Threshold},
            {mw->_nb1TauSpin, "NB1 tau", " s", ParamKind::Time},
        });
        ShowAsParamRows({
            {mw->_nb1HangtimeSpin, "NB1 hang time", " s", ParamKind::Time},
            {mw->_nb1AdvtimeSpin, "NB1 advance", " s", ParamKind::Time},
            {mw->_nb1BacktauSpin, "NB1 back tau", " s", ParamKind::Time},
        });
        ShowAsParamRows({
            {mw->_nb2ThresholdSpin, "NB2 threshold", "x", ParamKind::Threshold},
            {mw->_nb2TauSpin, "NB2 tau", " s", ParamKind::Time},
        });
        ShowAsParamRows({
            {mw->_nb2HangtimeSpin, "NB2 hang time", " s", ParamKind::Time},
            {mw->_nb2AdvtimeSpin, "NB2 advance", " s", ParamKind::Time},
            {mw->_nb2BacktauSpin, "NB2 back tau", " s", ParamKind::Time},
        });
        if (auto* label = qobject_cast<QLabel*>(form->labelForField(mw->_nb2ModeCombo->parentWidget()))) label->setText("NB2 mode:");
        AddParamHeading(form, "Noise blankers", mw->_nb1ThresholdSpin->parentWidget());
    }
    ShowAsParamRows({
        {nrTapsSpin, "NR taps", "", ParamKind::Count},
        {nrDelaySpin, "NR delay", "", ParamKind::Time},
    });
    ShowAsParamRows({
        {nrGainSpin, "NR gain", "", ParamKind::Gain},
        {nrLeakSpin, "NR leak", "", ParamKind::Strength},
    });
    ShowAsParamRows({
        {anfTapsSpin, "ANF taps", "", ParamKind::Count},
        {anfDelaySpin, "ANF delay", "", ParamKind::Time},
    });
    ShowAsParamRows({
        {anfGainSpin, "ANF gain", "", ParamKind::Gain},
        {anfLeakSpin, "ANF leak", "", ParamKind::Strength},
    });
    ShowAsParamRows({
        {nr2AeThresholdSpin, "NR2 artifact threshold", "", ParamKind::Threshold},
        {nr2AeReachSpin, "NR2 artifact reach", "", ParamKind::Width},
    });
    ShowAsParamRows({
        {nr2PostProcLevelSpin, "NR2 tidy-up level", "", ParamKind::Strength},
        {nr2PostProcFactorSpin, "NR2 tidy-up factor", "", ParamKind::Gain},
    });
    ShowAsParamRows({
        {nr2PostProcRateSpin, "NR2 tidy-up rate", "", ParamKind::Time},
        {nr2PostProcTaperSpin, "NR2 tidy-up taper", "", ParamKind::Width},
    });
    ShowAsParamRows({
        {nr2TrainT1Spin, "NR2 trained T1", "", ParamKind::Threshold},
        {nr2TrainT2Spin, "NR2 trained T2", "", ParamKind::Threshold},
    });
    AddParamHeading(form, "NR", nrTapsSpin->parentWidget());
    AddParamHeading(form, "Automatic notch", anfTapsSpin->parentWidget());
    AddParamHeading(form, "NR2", gainMethodRow);
    AddParamHeading(form, "Neural noise reduction", rx2 ? mw->_nnrModelCombo2 : mw->_nnrModelCombo);
}

// The AGC, FM, CW, RTTY and audio value boxes as dial rows too (2026-12-11, user: "continue with rest"). RX2 passes its one form three times.
void SettingsWindow::ShowReceiverControlsAsDials(QFormLayout* agc, QFormLayout* fm, QFormLayout* audio, bool rx2) {
    MainWindow* mw = _mainWindow;
    // Where the row of a box with an on / off switch (and the field the heading goes above) starts.
    const auto fieldOf = [](QFormLayout* form, QWidget* box) {
        while (box->parentWidget() && box->parentWidget() != form->parentWidget()) box = box->parentWidget();
        return box;
    };
    auto* slope = rx2 ? mw->_agcSlopeSpin2 : mw->_agcSlopeSpin;
    ShowAsParamRows({{slope, "AGC slope", " dB", ParamKind::Gain},
        {rx2 ? mw->_agcHangThresholdSpin2 : mw->_agcHangThresholdSpin, "AGC hang threshold", "", ParamKind::Threshold}});
    auto* threshold = rx2 ? mw->_agcThresholdSpin2 : mw->_agcThresholdSpin;
    if (rx2) {
        ShowAsParamRows({{threshold, "AGC threshold", " dBFS", ParamKind::Threshold},
            {mw->_agcDecaySpin2, "AGC decay", " ms", ParamKind::Time},
            {mw->_agcHangSpin2, "AGC hang", " ms", ParamKind::Time},
            {mw->_agcFixedGainSpin2, "AGC fixed gain", " dB", ParamKind::Gain},
            {mw->_agcAttackSpin2, "AGC attack", " ms", ParamKind::Time}});
    } else {
        ShowAsParamRows({{mw->_agcMaxGainSpin, "AGC max gain", " dB", ParamKind::Gain},
            {threshold, "AGC threshold", " dBFS", ParamKind::Threshold},
            {mw->_agcDecaySpin, "AGC decay", " ms", ParamKind::Time},
            {mw->_agcHangSpin, "AGC hang", " ms", ParamKind::Time},
            {mw->_agcFixedGainSpin, "AGC fixed gain", " dB", ParamKind::Gain},
            {mw->_agcAttackSpin, "AGC attack", " ms", ParamKind::Time}});
        ShowAsParamRows({{mw->_autoAttenuateHoldDelaySpin, "Auto attenuate hold", " s", ParamKind::Time}});
    }

    ShowAsParamRows({{rx2 ? mw->_fmSquelchThresholdSpin2 : mw->_fmSquelchThresholdSpin, "FM squelch level", "", ParamKind::Threshold}});
    ShowAsParamRows({{rx2 ? mw->_matchedCwFilterCenterSpin2 : mw->_matchedCwFilterCenterSpin, "CW peak centre", " Hz", ParamKind::Pitch},
        {rx2 ? mw->_matchedCwFilterBandwidthSpin2 : mw->_matchedCwFilterBandwidthSpin, "CW peak width", " Hz", ParamKind::Width},
        {rx2 ? mw->_matchedCwFilterGainSpin2 : mw->_matchedCwFilterGainSpin, "CW peak gain", "", ParamKind::Gain}});
    ShowAsParamRows({{rx2 ? mw->_ctcssToneFilterFreqSpin2 : mw->_ctcssToneFilterFreqSpin, "CTCSS tone", " Hz", ParamKind::Pitch}});
    ShowAsParamRows({{rx2 ? mw->_fmLimiterGainSpin2 : mw->_fmLimiterGainSpin, "FM limiter gain", " dB", ParamKind::Gain}});
    ShowAsParamRows({{rx2 ? mw->_fmAudioFilterLowSpin2 : mw->_fmAudioFilterLowSpin, "FM audio low", " Hz", ParamKind::Width},
        {rx2 ? mw->_fmAudioFilterHighSpin2 : mw->_fmAudioFilterHighSpin, "FM audio high", " Hz", ParamKind::Width}});
    ShowAsParamRows({{rx2 ? mw->_fmDeviationSpin2 : mw->_fmDeviationSpin, "FM Deviation", " Hz", ParamKind::Width}});
    if (!rx2) {
        ShowAsParamRows({{mw->_fmDeviationCbSpin, "FM Deviation (CB)", " Hz", ParamKind::Width}});
        ShowAsParamRows({{mw->_fmBandwidthCbSpin, "FM Bandwidth (CB)", " Hz", ParamKind::Width}});
    }
    ShowAsParamRows({{rx2 ? mw->_multiPeakMarkFreqSpin2 : mw->_multiPeakMarkFreqSpin, "RTTY mark", " Hz", ParamKind::Pitch},
        {rx2 ? mw->_multiPeakSpaceFreqSpin2 : mw->_multiPeakSpaceFreqSpin, "RTTY space", " Hz", ParamKind::Pitch},
        {rx2 ? mw->_multiPeakBandwidthSpin2 : mw->_multiPeakBandwidthSpin, "RTTY peak width", " Hz", ParamKind::Width}});
    ShowAsParamRows({{rx2 ? mw->_audioPanSpin2 : mw->_audioPanSpin, "Binaural pan", "", ParamKind::Width}});

    if (rx2) {
        AddParamHeading(agc, "AGC", slope->parentWidget());
        AddParamHeading(fm, "FM, CW and RTTY", fieldOf(fm, mw->_fmSquelchEnabledCheck2));
        AddParamHeading(audio, "Audio", fieldOf(audio, mw->_binauralEnabledCheck2));
    } else {
        ShowAsParamRows({{mw->_spotAnnounceGapSpin, "Minimum gap", " s", ParamKind::Time}});
    }
}

void SettingsWindow::BuildRxTab(QTabWidget* tabs) {
    auto* rxTab = new QWidget(tabs);
    auto* rxOuterLayout = new QVBoxLayout(rxTab);

    // Five sections below, populated in the same order the controls have
    // always existed in this function (only which container each control's
    // addRow()/parent targets has changed - no wiring touched) - grouped by
    // concern, then added to the outer layout in THIS order regardless of
    // where each control is constructed further down.
    auto* attenAgcGroup = new QGroupBox("AGC && Attenuation", rxTab);
    auto* attenAgcForm = new QFormLayout(attenAgcGroup);
    auto* amSamGroup = new QGroupBox("AM / SAM", rxTab);
    auto* amSamForm = new QFormLayout(amSamGroup);
    auto* fmDigitalGroup = new QGroupBox("FM && Digital Modes", rxTab);
    auto* fmDigitalForm = new QFormLayout(fmDigitalGroup);
    auto* noiseGroup = new QGroupBox("Noise Reduction", rxTab);
    auto* noiseForm = new QFormLayout(noiseGroup);
    auto* audioGroup = new QGroupBox("Audio", rxTab);
    auto* audioForm = new QFormLayout(audioGroup);

    // --- AGC & Attenuation ---
    // Auto Attenuate RX - real algorithm ported directly from a known-good reference implementation's own
    // console.cs (HERMESLITE branch) - see
    // MainWindow::_autoAttenuateController's own remarks. Lives in
    // SettingsWindow (not the always-visible ReceiverPanel).
    auto* autoAttRow = new QWidget(attenAgcGroup);
    auto* autoAttLayout = new QHBoxLayout(autoAttRow);
    autoAttLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_autoAttenuateEnabledCheck = new QCheckBox("Enable", attenAgcGroup);
    _mainWindow->_autoAttenuateEnabledCheck->setChecked(true); // real live reference value (chkAutoATTRx1), added 2026-08-16 - was previously defaulting to Qt's own unchecked state
    _mainWindow->_autoAttenuateEnabledCheck->setEnabled(false);
    connect(_mainWindow->_autoAttenuateEnabledCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnAutoAttenuateSettingsChanged);
    PersistCheck(_mainWindow->_autoAttenuateEnabledCheck, "rx/autoAttenuateEnabled");
    autoAttLayout->addWidget(_mainWindow->_autoAttenuateEnabledCheck);
    _mainWindow->_autoAttenuateUndoCheck = new QCheckBox("Undo", attenAgcGroup);
    _mainWindow->_autoAttenuateUndoCheck->setChecked(true); // real live reference value (chkAutoAttUndoRX1), added 2026-08-16 - was previously defaulting to Qt's own unchecked state
    _mainWindow->_autoAttenuateUndoCheck->setEnabled(false);
    connect(_mainWindow->_autoAttenuateUndoCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnAutoAttenuateSettingsChanged);
    PersistCheck(_mainWindow->_autoAttenuateUndoCheck, "rx/autoAttenuateUndo");
    autoAttLayout->addWidget(_mainWindow->_autoAttenuateUndoCheck);
    _mainWindow->_autoAttenuateHoldDelaySpin = new QDoubleSpinBox(attenAgcGroup);
    _mainWindow->_autoAttenuateHoldDelaySpin->setRange(0.1, 60.0);
    _mainWindow->_autoAttenuateHoldDelaySpin->setSuffix(" s hold");
    _mainWindow->_autoAttenuateHoldDelaySpin->setValue(5.0); // real reference default (_auto_att_hold_delay_rx1)
    _mainWindow->_autoAttenuateHoldDelaySpin->setEnabled(false);
    connect(_mainWindow->_autoAttenuateHoldDelaySpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnAutoAttenuateSettingsChanged);
    PersistDoubleSpin(_mainWindow->_autoAttenuateHoldDelaySpin, "rx/autoAttenuateHoldDelaySec");
    autoAttLayout->addWidget(_mainWindow->_autoAttenuateHoldDelaySpin);
    attenAgcForm->addRow("Auto Attenuate:", autoAttRow);

    // HERMES-LITE Step Attenuator - moved out to the Controls window,
    // 2026-09-07 (user request) - see MainWindow::BuildUi's own remarks
    // (constructed alongside TUNE/2-Tone/TX Power, same "genuine move, not
    // a duplicate" pattern and reasoning).

    // AGC:/AGC (adv):/AM/SAM: moved here from ReceiverPanel, 2026-08-13 -
    // user request, freeing up main-panel space for less-often-touched
    // tuning knobs. Widgets/signal wiring byte-for-byte unchanged from
    // ReceiverPanel::BuildUiRx1's own original construction - only the
    // parent widget/container changed (rxTab instead of the panel itself).
    auto* agcRow = new QWidget(attenAgcGroup);
    auto* agcLayout = new QHBoxLayout(agcRow);
    agcLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_agcSlopeSpin = new QSpinBox(attenAgcGroup);
    _mainWindow->_agcSlopeSpin->setRange(0, 100);
    _mainWindow->_agcSlopeSpin->setSuffix(" dB slope");
    _mainWindow->_agcSlopeSpin->setValue(0); // real live reference value (udDSPAGCSlope)
    _mainWindow->_agcSlopeSpin->setEnabled(false);
    connect(_mainWindow->_agcSlopeSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnAgcSettingsChanged);
    PersistSpin(_mainWindow->_agcSlopeSpin, "rx/agcSlopeDb");
    agcLayout->addWidget(_mainWindow->_agcSlopeSpin);
    _mainWindow->_agcHangThresholdSpin = new QSpinBox(attenAgcGroup);
    _mainWindow->_agcHangThresholdSpin->setRange(0, 100);
    _mainWindow->_agcHangThresholdSpin->setSuffix(" hang thr");
    _mainWindow->_agcHangThresholdSpin->setValue(0); // real live reference value (tbDSPAGCHangThreshold)
    _mainWindow->_agcHangThresholdSpin->setEnabled(false);
    connect(_mainWindow->_agcHangThresholdSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnAgcSettingsChanged);
    PersistSpin(_mainWindow->_agcHangThresholdSpin, "rx/agcHangThreshold");
    agcLayout->addWidget(_mainWindow->_agcHangThresholdSpin);
    attenAgcForm->addRow("AGC:", agcRow);

    auto* agcAdvContainer = new QWidget(attenAgcGroup);
    auto* agcAdvVLayout = new QVBoxLayout(agcAdvContainer);
    agcAdvVLayout->setContentsMargins(0, 0, 0, 0);
    agcAdvVLayout->setSpacing(4);
    auto* agcRow2a = new QWidget(agcAdvContainer);
    auto* agcLayout2a = new QHBoxLayout(agcRow2a);
    agcLayout2a->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_agcMaxGainSpin = new QSpinBox(attenAgcGroup);
    _mainWindow->_agcMaxGainSpin->setRange(-20, 120); // widened 2026-09-05 (code-review audit) to match Auto AGC's own real read-back clamp (RxChannel::GetAgcTop, matching the reference implementation's real agc_top bound) - a 0 floor was silently re-clamping legitimate negative ceilings
    _mainWindow->_agcMaxGainSpin->setSuffix(" dB max");
    _mainWindow->_agcMaxGainSpin->setValue(42); // real live reference value is 53, but hardware-confirmed 42 avoids crackling on strong signals - see ConnectWorker's own SetAgcMaxGain remarks (main_window.cpp) for the full story
    _mainWindow->_agcMaxGainSpin->setEnabled(false);
    connect(_mainWindow->_agcMaxGainSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnAgcSettingsChanged);
    PersistSpin(_mainWindow->_agcMaxGainSpin, "rx/agcMaxGainDb");
    agcLayout2a->addWidget(_mainWindow->_agcMaxGainSpin);
    // AGC Threshold, 2026-08-24 - was a hardcoded -100.0 dBFS literal with
    // no UI at all (see _agcThresholdSpin's own header remarks,
    // main_window.hpp, for the full story). Unlike Max Gain above (which
    // has no live WDSP effect any more), this IS the real, sole,
    // currently-active AGC ceiling control - kept enabled (not
    // Connect-gated) so it can be adjusted before connecting too, same
    // "always live" treatment Leveler Top's own spinbox gets.
    _mainWindow->_agcThresholdSpin = new QDoubleSpinBox(attenAgcGroup);
    _mainWindow->_agcThresholdSpin->setRange(-140.0, 0.0);
    _mainWindow->_agcThresholdSpin->setDecimals(1);
    _mainWindow->_agcThresholdSpin->setSuffix(" dBFS thr");
    _mainWindow->_agcThresholdSpin->setValue(-100.0); // matches that other project's own real kAgcThreshDbFs, this app's prior hardcoded literal
    connect(_mainWindow->_agcThresholdSpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnAgcSettingsChanged);
    PersistDoubleSpin(_mainWindow->_agcThresholdSpin, "rx/agcThresholdDbfs");
    agcLayout2a->addWidget(_mainWindow->_agcThresholdSpin);
    _mainWindow->_agcDecaySpin = new QSpinBox(attenAgcGroup);
    _mainWindow->_agcDecaySpin->setRange(0, 5000);
    _mainWindow->_agcDecaySpin->setSuffix(" ms decay");
    _mainWindow->_agcDecaySpin->setValue(250); // real live reference value
    _mainWindow->_agcDecaySpin->setEnabled(false);
    connect(_mainWindow->_agcDecaySpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnAgcSettingsChanged);
    PersistSpin(_mainWindow->_agcDecaySpin, "rx/agcDecayMs");
    agcLayout2a->addWidget(_mainWindow->_agcDecaySpin);
    agcAdvVLayout->addWidget(agcRow2a);
    auto* agcRow2b = new QWidget(agcAdvContainer);
    auto* agcLayout2b = new QHBoxLayout(agcRow2b);
    agcLayout2b->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_agcHangSpin = new QSpinBox(attenAgcGroup);
    _mainWindow->_agcHangSpin->setRange(0, 5000);
    _mainWindow->_agcHangSpin->setSuffix(" ms hang");
    _mainWindow->_agcHangSpin->setValue(250); // real live reference value
    _mainWindow->_agcHangSpin->setEnabled(false);
    connect(_mainWindow->_agcHangSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnAgcSettingsChanged);
    PersistSpin(_mainWindow->_agcHangSpin, "rx/agcHangMs");
    agcLayout2b->addWidget(_mainWindow->_agcHangSpin);
    _mainWindow->_agcFixedGainSpin = new QSpinBox(attenAgcGroup);
    _mainWindow->_agcFixedGainSpin->setRange(-20, 120); // widened 2026-09-05, same reason as _agcMaxGainSpin's own remarks just above
    _mainWindow->_agcFixedGainSpin->setSuffix(" dB fixed");
    _mainWindow->_agcFixedGainSpin->setValue(20); // real live reference value
    _mainWindow->_agcFixedGainSpin->setEnabled(false);
    connect(_mainWindow->_agcFixedGainSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnAgcSettingsChanged);
    PersistSpin(_mainWindow->_agcFixedGainSpin, "rx/agcFixedGainDb");
    agcLayout2b->addWidget(_mainWindow->_agcFixedGainSpin);
    agcAdvVLayout->addWidget(agcRow2b);
    // Attack, 2026-08-15 - rounds out this row (Max Gain/Decay/Hang/Fixed
    // already exposed) - real WDSP SetRXAAGCAttack, the one gap left over
    // from the original AGC(adv) pass.
    auto* agcRow2c = new QWidget(agcAdvContainer);
    auto* agcLayout2c = new QHBoxLayout(agcRow2c);
    agcLayout2c->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_agcAttackSpin = new QSpinBox(attenAgcGroup);
    _mainWindow->_agcAttackSpin->setRange(0, 100);
    _mainWindow->_agcAttackSpin->setSuffix(" ms attack");
    _mainWindow->_agcAttackSpin->setValue(1); // real WDSP construction default
    _mainWindow->_agcAttackSpin->setEnabled(false);
    connect(_mainWindow->_agcAttackSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnAgcSettingsChanged);
    PersistSpin(_mainWindow->_agcAttackSpin, "rx/agcAttackMs");
    agcLayout2c->addWidget(_mainWindow->_agcAttackSpin);
    agcAdvVLayout->addWidget(agcRow2c);
    attenAgcForm->addRow("AGC (adv):", agcAdvContainer);

    auto* amSamContainer = new QWidget(amSamGroup);
    auto* amSamVLayout = new QVBoxLayout(amSamContainer);
    amSamVLayout->setContentsMargins(0, 0, 0, 0);
    amSamVLayout->setSpacing(4);
    auto* amSamCheckRow = new QWidget(amSamContainer);
    auto* amSamCheckLayout = new QHBoxLayout(amSamCheckRow);
    amSamCheckLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_amSamFadeLevelerCheck = new QCheckBox("Fade Leveler", amSamGroup);
    _mainWindow->_amSamFadeLevelerCheck->setChecked(true); // real WDSP construction default AND live reference config
    _mainWindow->_amSamFadeLevelerCheck->setEnabled(false);
    connect(_mainWindow->_amSamFadeLevelerCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnAmSamSettingsChanged);
    PersistCheck(_mainWindow->_amSamFadeLevelerCheck, "rx/amSamFadeLeveler");
    amSamCheckLayout->addWidget(_mainWindow->_amSamFadeLevelerCheck);
    _mainWindow->_dcBlockCheck = new QCheckBox("DC Block", amSamGroup);
    _mainWindow->_dcBlockCheck->setChecked(true); // real live reference config (both RX1/RX2) - see SetDcBlockEnabled's own remarks
    _mainWindow->_dcBlockCheck->setEnabled(false);
    connect(_mainWindow->_dcBlockCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnAmSamSettingsChanged);
    PersistCheck(_mainWindow->_dcBlockCheck, "rx/dcBlock");
    amSamCheckLayout->addWidget(_mainWindow->_dcBlockCheck);
    amSamCheckLayout->addStretch();
    amSamVLayout->addWidget(amSamCheckRow);
    _mainWindow->_amSamSidebandCombo = new QComboBox(amSamGroup);
    _mainWindow->_amSamSidebandCombo->addItem("Both (SAM)", 0);
    _mainWindow->_amSamSidebandCombo->addItem("LSB (SAM)", 1);
    _mainWindow->_amSamSidebandCombo->addItem("USB (SAM)", 2);
    _mainWindow->_amSamSidebandCombo->setEnabled(false);
    connect(_mainWindow->_amSamSidebandCombo, &QComboBox::currentIndexChanged, _mainWindow, &MainWindow::OnAmSamSettingsChanged);
    PersistComboData(_mainWindow->_amSamSidebandCombo, "rx/amSamSideband");
    amSamVLayout->addWidget(_mainWindow->_amSamSidebandCombo);
    amSamForm->addRow("AM/SAM:", amSamContainer);

    // AM/SAM (RX2) - moved from RX2's own ReceiverPanel, 2026-08-13, same
    // request/treatment as RX1's just above. "(RX2)" suffix disambiguates
    // it from RX1's "AM/SAM:" row in this same form. Widgets/signal wiring
    // byte-for-byte unchanged from ReceiverPanel::BuildUiRx2's own
    // original construction.
    auto* amSamContainer2 = new QWidget(amSamGroup);
    auto* amSamVLayout2 = new QVBoxLayout(amSamContainer2);
    amSamVLayout2->setContentsMargins(0, 0, 0, 0);
    amSamVLayout2->setSpacing(4);
    auto* amSamCheckRow2 = new QWidget(amSamContainer2);
    auto* amSamCheckLayout2 = new QHBoxLayout(amSamCheckRow2);
    amSamCheckLayout2->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_amSamFadeLevelerCheck2 = new QCheckBox("Fade Leveler", amSamGroup);
    _mainWindow->_amSamFadeLevelerCheck2->setChecked(true); // real WDSP construction default AND live reference config, matches RX1
    _mainWindow->_amSamFadeLevelerCheck2->setEnabled(false);
    connect(_mainWindow->_amSamFadeLevelerCheck2, &QCheckBox::toggled, _mainWindow, &MainWindow::OnAmSamSettingsChanged2);
    PersistCheck(_mainWindow->_amSamFadeLevelerCheck2, "rx2/amSamFadeLeveler");
    amSamCheckLayout2->addWidget(_mainWindow->_amSamFadeLevelerCheck2);
    _mainWindow->_dcBlockCheck2 = new QCheckBox("DC Block", amSamGroup);
    _mainWindow->_dcBlockCheck2->setChecked(true); // real live reference config (both RX1/RX2)
    _mainWindow->_dcBlockCheck2->setEnabled(false);
    connect(_mainWindow->_dcBlockCheck2, &QCheckBox::toggled, _mainWindow, &MainWindow::OnAmSamSettingsChanged2);
    PersistCheck(_mainWindow->_dcBlockCheck2, "rx2/dcBlock");
    amSamCheckLayout2->addWidget(_mainWindow->_dcBlockCheck2);
    amSamCheckLayout2->addStretch();
    amSamVLayout2->addWidget(amSamCheckRow2);
    _mainWindow->_amSamSidebandCombo2 = new QComboBox(amSamGroup);
    _mainWindow->_amSamSidebandCombo2->addItem("Both (SAM)", 0);
    _mainWindow->_amSamSidebandCombo2->addItem("LSB (SAM)", 1);
    _mainWindow->_amSamSidebandCombo2->addItem("USB (SAM)", 2);
    _mainWindow->_amSamSidebandCombo2->setEnabled(false);
    connect(_mainWindow->_amSamSidebandCombo2, &QComboBox::currentIndexChanged, _mainWindow, &MainWindow::OnAmSamSettingsChanged2);
    PersistComboData(_mainWindow->_amSamSidebandCombo2, "rx2/amSamSideband");
    amSamVLayout2->addWidget(_mainWindow->_amSamSidebandCombo2);
    amSamForm->addRow("AM/SAM (RX2):", amSamContainer2);

    // FM Squelch + Matched CW filter, 2026-08-14 - two real WDSP modules
    // (fmsq.c/matchedCW.c) already compiled into the vendored library and
    // fully wired into RXA's own processing chain, but never exposed by
    // this app until now - see RxChannel::SetFmSquelchEnabled/
    // SetMatchedCwFilterEnabled's own header remarks (wdsp_channel.hpp)
    // for the real WDSP module details. Originally RX1 only, matching the
    // "secondary control, RX2's own scope is deliberately trimmed"
    // precedent established for AM Squelch/RX EQ above - mirrored to RX2
    // 2026-09-18 (see this tab's own RX2 section further below), reversing
    // that trim for this whole cluster.
    auto* fmSquelchRow = new QWidget(fmDigitalGroup);
    auto* fmSquelchLayout = new QHBoxLayout(fmSquelchRow);
    fmSquelchLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_fmSquelchEnabledCheck = new QCheckBox("Enable", fmDigitalGroup);
    _mainWindow->_fmSquelchEnabledCheck->setEnabled(false);
    connect(_mainWindow->_fmSquelchEnabledCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnFmSquelchSettingsChanged);
    PersistCheck(_mainWindow->_fmSquelchEnabledCheck, "rx/fmSquelchEnabled");
    fmSquelchLayout->addWidget(_mainWindow->_fmSquelchEnabledCheck);
    _mainWindow->_fmSquelchThresholdSpin = new QDoubleSpinBox(fmDigitalGroup);
    _mainWindow->_fmSquelchThresholdSpin->setRange(0.0, 1.0);
    _mainWindow->_fmSquelchThresholdSpin->setSingleStep(0.05);
    _mainWindow->_fmSquelchThresholdSpin->setValue(0.75); // real WDSP construction default (RXA.c create_fmsq's own tail_thresh)
    _mainWindow->_fmSquelchThresholdSpin->setEnabled(false);
    connect(_mainWindow->_fmSquelchThresholdSpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnFmSquelchSettingsChanged);
    PersistDoubleSpin(_mainWindow->_fmSquelchThresholdSpin, "rx/fmSquelchThreshold");
    fmSquelchLayout->addWidget(_mainWindow->_fmSquelchThresholdSpin);
    fmDigitalForm->addRow("FM Squelch:", fmSquelchRow);

    auto* matchedCwRow = new QWidget(fmDigitalGroup);
    auto* matchedCwLayout = new QHBoxLayout(matchedCwRow);
    matchedCwLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_matchedCwFilterEnabledCheck = new QCheckBox("Enable", fmDigitalGroup);
    _mainWindow->_matchedCwFilterEnabledCheck->setEnabled(false);
    connect(_mainWindow->_matchedCwFilterEnabledCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnMatchedCwFilterSettingsChanged);
    PersistCheck(_mainWindow->_matchedCwFilterEnabledCheck, "rx/matchedCwEnabled");
    matchedCwLayout->addWidget(_mainWindow->_matchedCwFilterEnabledCheck);
    _mainWindow->_cwPeakTypeCombo = MakeCwPeakTypeCombo(fmDigitalGroup);
    connect(_mainWindow->_cwPeakTypeCombo, &QComboBox::currentIndexChanged, _mainWindow, &MainWindow::OnMatchedCwFilterSettingsChanged);
    PersistComboData(_mainWindow->_cwPeakTypeCombo, "rx/cwPeakType");
    matchedCwLayout->addWidget(_mainWindow->_cwPeakTypeCombo);
    _mainWindow->_matchedCwFilterCenterSpin = new QSpinBox(fmDigitalGroup);
    _mainWindow->_matchedCwFilterCenterSpin->setRange(200, 2000);
    _mainWindow->_matchedCwFilterCenterSpin->setSuffix(" Hz center");
    _mainWindow->_matchedCwFilterCenterSpin->setValue(600); // real WDSP construction default (RXA.c create_matched) - standard CW sidetone pitch
    _mainWindow->_matchedCwFilterCenterSpin->setEnabled(false);
    connect(_mainWindow->_matchedCwFilterCenterSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnMatchedCwFilterSettingsChanged);
    PersistSpin(_mainWindow->_matchedCwFilterCenterSpin, "rx/matchedCwCenterHz");
    matchedCwLayout->addWidget(_mainWindow->_matchedCwFilterCenterSpin);
    _mainWindow->_matchedCwFilterBandwidthSpin = new QSpinBox(fmDigitalGroup);
    _mainWindow->_matchedCwFilterBandwidthSpin->setRange(20, 500);
    _mainWindow->_matchedCwFilterBandwidthSpin->setSuffix(" Hz wide");
    _mainWindow->_matchedCwFilterBandwidthSpin->setValue(100); // real WDSP construction default
    _mainWindow->_matchedCwFilterBandwidthSpin->setEnabled(false);
    connect(_mainWindow->_matchedCwFilterBandwidthSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnMatchedCwFilterSettingsChanged);
    PersistSpin(_mainWindow->_matchedCwFilterBandwidthSpin, "rx/matchedCwBandwidthHz");
    matchedCwLayout->addWidget(_mainWindow->_matchedCwFilterBandwidthSpin);
    _mainWindow->_matchedCwFilterGainSpin = new QDoubleSpinBox(fmDigitalGroup);
    _mainWindow->_matchedCwFilterGainSpin->setRange(0.0, 10.0);
    _mainWindow->_matchedCwFilterGainSpin->setSuffix(" gain");
    _mainWindow->_matchedCwFilterGainSpin->setValue(2.0); // real WDSP construction default (RXA.c create_matched)
    _mainWindow->_matchedCwFilterGainSpin->setEnabled(false);
    connect(_mainWindow->_matchedCwFilterGainSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), _mainWindow, &MainWindow::OnMatchedCwFilterSettingsChanged);
    PersistDoubleSpin(_mainWindow->_matchedCwFilterGainSpin, "rx/matchedCwGain");
    matchedCwLayout->addWidget(_mainWindow->_matchedCwFilterGainSpin);
    fmDigitalForm->addRow("CW Peak Filter:", matchedCwRow);

    // FM demod completion, 2026-08-14 - see RxChannel::SetCtcssToneFilterEnabled/
    // SetFmLimiterEnabled/SetFmAudioFilterEdges/SetFmDeviation's own header
    // remarks (wdsp_channel.hpp). Same "construct all widgets first, batch
    // PersistX at the end" pattern as BuildPureSignalTab/Auto Attenuate -
    // OnFmDemodSettingsChanged reads all seven widgets together.
    auto* ctcssToneRow = new QWidget(fmDigitalGroup);
    auto* ctcssToneLayout = new QHBoxLayout(ctcssToneRow);
    ctcssToneLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_ctcssToneFilterEnabledCheck = new QCheckBox("Enable", fmDigitalGroup);
    _mainWindow->_ctcssToneFilterEnabledCheck->setChecked(true); // real WDSP construction default (RXA.c create_fmd's own sntch_run=1)
    _mainWindow->_ctcssToneFilterEnabledCheck->setEnabled(false);
    connect(_mainWindow->_ctcssToneFilterEnabledCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnFmDemodSettingsChanged);
    ctcssToneLayout->addWidget(_mainWindow->_ctcssToneFilterEnabledCheck);
    _mainWindow->_ctcssToneFilterFreqSpin = new QDoubleSpinBox(fmDigitalGroup);
    _mainWindow->_ctcssToneFilterFreqSpin->setRange(60.0, 260.0);
    _mainWindow->_ctcssToneFilterFreqSpin->setSuffix(" Hz");
    _mainWindow->_ctcssToneFilterFreqSpin->setValue(254.1); // real WDSP construction default (RXA.c create_fmd)
    _mainWindow->_ctcssToneFilterFreqSpin->setEnabled(false);
    connect(_mainWindow->_ctcssToneFilterFreqSpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnFmDemodSettingsChanged);
    ctcssToneLayout->addWidget(_mainWindow->_ctcssToneFilterFreqSpin);
    fmDigitalForm->addRow("CTCSS Tone Filter:", ctcssToneRow);

    auto* fmLimiterRow = new QWidget(fmDigitalGroup);
    auto* fmLimiterLayout = new QHBoxLayout(fmLimiterRow);
    fmLimiterLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_fmLimiterEnabledCheck = new QCheckBox("Enable", fmDigitalGroup);
    _mainWindow->_fmLimiterEnabledCheck->setEnabled(false);
    connect(_mainWindow->_fmLimiterEnabledCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnFmDemodSettingsChanged);
    fmLimiterLayout->addWidget(_mainWindow->_fmLimiterEnabledCheck);
    _mainWindow->_fmLimiterGainSpin = new QDoubleSpinBox(fmDigitalGroup);
    _mainWindow->_fmLimiterGainSpin->setRange(-20.0, 20.0);
    _mainWindow->_fmLimiterGainSpin->setSuffix(" dB");
    _mainWindow->_fmLimiterGainSpin->setValue(0.0);
    _mainWindow->_fmLimiterGainSpin->setEnabled(false);
    connect(_mainWindow->_fmLimiterGainSpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnFmDemodSettingsChanged);
    fmLimiterLayout->addWidget(_mainWindow->_fmLimiterGainSpin);
    fmDigitalForm->addRow("FM Limiter:", fmLimiterRow);

    auto* fmAudioFilterRow = new QWidget(fmDigitalGroup);
    auto* fmAudioFilterLayout = new QHBoxLayout(fmAudioFilterRow);
    fmAudioFilterLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_fmAudioFilterLowSpin = new QSpinBox(fmDigitalGroup);
    _mainWindow->_fmAudioFilterLowSpin->setRange(50, 2000);
    _mainWindow->_fmAudioFilterLowSpin->setSuffix(" Hz low");
    _mainWindow->_fmAudioFilterLowSpin->setValue(300); // real WDSP construction default
    _mainWindow->_fmAudioFilterLowSpin->setEnabled(false);
    connect(_mainWindow->_fmAudioFilterLowSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnFmDemodSettingsChanged);
    fmAudioFilterLayout->addWidget(_mainWindow->_fmAudioFilterLowSpin);
    _mainWindow->_fmAudioFilterHighSpin = new QSpinBox(fmDigitalGroup);
    _mainWindow->_fmAudioFilterHighSpin->setRange(1000, 6000);
    _mainWindow->_fmAudioFilterHighSpin->setSuffix(" Hz high");
    _mainWindow->_fmAudioFilterHighSpin->setValue(3000); // real WDSP construction default
    _mainWindow->_fmAudioFilterHighSpin->setEnabled(false);
    connect(_mainWindow->_fmAudioFilterHighSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnFmDemodSettingsChanged);
    fmAudioFilterLayout->addWidget(_mainWindow->_fmAudioFilterHighSpin);
    // The ranges overlap (low up to 2000, high from 1000), so keep low <= high: moving one past the other drags the other along.
    connect(_mainWindow->_fmAudioFilterLowSpin, &QSpinBox::valueChanged, _mainWindow, [mw = _mainWindow](int lo) {
        if (lo >= mw->_fmAudioFilterHighSpin->value()) mw->_fmAudioFilterHighSpin->setValue(lo + 1);
    });
    connect(_mainWindow->_fmAudioFilterHighSpin, &QSpinBox::valueChanged, _mainWindow, [mw = _mainWindow](int hi) {
        if (hi <= mw->_fmAudioFilterLowSpin->value()) mw->_fmAudioFilterLowSpin->setValue(hi - 1);
    });
    fmDigitalForm->addRow("FM Audio Filter:", fmAudioFilterRow);

    _mainWindow->_fmDeviationSpin = new QSpinBox(fmDigitalGroup);
    _mainWindow->_fmDeviationSpin->setRange(1000, 15000);
    _mainWindow->_fmDeviationSpin->setSuffix(" Hz");
    _mainWindow->_fmDeviationSpin->setValue(5000); // real WDSP construction default, standard ham NBFM
    _mainWindow->_fmDeviationSpin->setEnabled(false);
    connect(_mainWindow->_fmDeviationSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnFmDemodSettingsChanged);
    fmDigitalForm->addRow("FM Deviation:", _mainWindow->_fmDeviationSpin);

    // CB FM Settings, 2026-09-12 (user request) - see _fmCbSettingsCheck's
    // own header remarks (main_window.hpp) for the full "toggle, not
    // automatic per-band" design. Independent deviation + RX/TX bandwidth
    // pair, only applied in place of the normal FM values above when this
    // checkbox is on - normal FM is untouched either way.
    _mainWindow->_fmCbSettingsCheck = new QCheckBox("Use CB FM Settings (11m)", fmDigitalGroup);
    _mainWindow->_fmCbSettingsCheck->setEnabled(false);
    connect(_mainWindow->_fmCbSettingsCheck, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow](bool) {
        mw->OnFmDemodSettingsChanged();
        mw->OnRxFilterWidthChanged();
        if (mw->_txModeCombo) mw->OnTxModeChanged(mw->_txModeCombo->currentIndex());
    });
    fmDigitalForm->addRow(_mainWindow->_fmCbSettingsCheck);

    _mainWindow->_fmDeviationCbSpin = new QSpinBox(fmDigitalGroup);
    _mainWindow->_fmDeviationCbSpin->setRange(1000, 15000);
    _mainWindow->_fmDeviationCbSpin->setSuffix(" Hz");
    _mainWindow->_fmDeviationCbSpin->setValue(2500); // narrowband FM starting point - typical CB/export-radio deviation, adjust to your region's regulations
    _mainWindow->_fmDeviationCbSpin->setEnabled(false);
    connect(_mainWindow->_fmDeviationCbSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnFmDemodSettingsChanged);
    fmDigitalForm->addRow("FM Deviation (CB):", _mainWindow->_fmDeviationCbSpin);

    _mainWindow->_fmBandwidthCbSpin = new QSpinBox(fmDigitalGroup);
    _mainWindow->_fmBandwidthCbSpin->setRange(2000, 16000);
    _mainWindow->_fmBandwidthCbSpin->setSuffix(" Hz");
    _mainWindow->_fmBandwidthCbSpin->setValue(6000); // matches normal FM's existing implicit TX width (2x kAmFmHalfWidthHz) - narrow further if your region's CB channel spacing needs it
    _mainWindow->_fmBandwidthCbSpin->setEnabled(false);
    connect(_mainWindow->_fmBandwidthCbSpin, &QSpinBox::valueChanged, _mainWindow, [mw = _mainWindow](int) {
        mw->OnRxFilterWidthChanged();
        if (mw->_txModeCombo) mw->OnTxModeChanged(mw->_txModeCombo->currentIndex());
    });
    fmDigitalForm->addRow("FM Bandwidth (CB):", _mainWindow->_fmBandwidthCbSpin);

    // Every widget above now exists - safe to batch every PersistX call.
    PersistCheck(_mainWindow->_ctcssToneFilterEnabledCheck, "rx/ctcssToneFilterEnabled");
    PersistDoubleSpin(_mainWindow->_ctcssToneFilterFreqSpin, "rx/ctcssToneFilterFreqHz");
    PersistCheck(_mainWindow->_fmLimiterEnabledCheck, "rx/fmLimiterEnabled");
    PersistDoubleSpin(_mainWindow->_fmLimiterGainSpin, "rx/fmLimiterGainDb");
    PersistSpin(_mainWindow->_fmAudioFilterLowSpin, "rx/fmAudioFilterLowHz");
    PersistSpin(_mainWindow->_fmAudioFilterHighSpin, "rx/fmAudioFilterHighHz");
    PersistSpin(_mainWindow->_fmDeviationSpin, "rx/fmDeviationHz");
    PersistCheck(_mainWindow->_fmCbSettingsCheck, "rx/fmCbSettingsEnabled");
    PersistSpin(_mainWindow->_fmDeviationCbSpin, "rx/fmDeviationCbHz");
    PersistSpin(_mainWindow->_fmBandwidthCbSpin, "rx/fmBandwidthCbHz");

    // Multi-peak (RTTY mark/space) filter, 2026-08-14 - see
    // RxChannel::SetMultiPeakEnabled's own header remarks (wdsp_channel.hpp)
    // for why this exposes exactly two fixed peaks rather than a variable
    // count. Same "construct all widgets first, batch PersistX at the end"
    // pattern as every other multi-widget handler added this session -
    // OnMultiPeakSettingsChanged reads all four together.
    auto* multiPeakRow = new QWidget(fmDigitalGroup);
    auto* multiPeakLayout = new QHBoxLayout(multiPeakRow);
    multiPeakLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_multiPeakEnabledCheck = new QCheckBox("Enable", fmDigitalGroup);
    _mainWindow->_multiPeakEnabledCheck->setEnabled(false);
    connect(_mainWindow->_multiPeakEnabledCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnMultiPeakSettingsChanged);
    multiPeakLayout->addWidget(_mainWindow->_multiPeakEnabledCheck);
    _mainWindow->_multiPeakMarkFreqSpin = new QSpinBox(fmDigitalGroup);
    _mainWindow->_multiPeakMarkFreqSpin->setRange(300, 4000);
    _mainWindow->_multiPeakMarkFreqSpin->setSuffix(" Hz mark");
    _mainWindow->_multiPeakMarkFreqSpin->setValue(2125); // real WDSP construction default (RXA.c create_mpeak) - standard RTTY mark tone
    _mainWindow->_multiPeakMarkFreqSpin->setEnabled(false);
    connect(_mainWindow->_multiPeakMarkFreqSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnMultiPeakSettingsChanged);
    multiPeakLayout->addWidget(_mainWindow->_multiPeakMarkFreqSpin);
    _mainWindow->_multiPeakSpaceFreqSpin = new QSpinBox(fmDigitalGroup);
    _mainWindow->_multiPeakSpaceFreqSpin->setRange(300, 4000);
    _mainWindow->_multiPeakSpaceFreqSpin->setSuffix(" Hz space");
    _mainWindow->_multiPeakSpaceFreqSpin->setValue(2295); // real WDSP construction default - standard RTTY space tone (170Hz shift from mark)
    _mainWindow->_multiPeakSpaceFreqSpin->setEnabled(false);
    connect(_mainWindow->_multiPeakSpaceFreqSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnMultiPeakSettingsChanged);
    multiPeakLayout->addWidget(_mainWindow->_multiPeakSpaceFreqSpin);
    _mainWindow->_multiPeakBandwidthSpin = new QSpinBox(fmDigitalGroup);
    _mainWindow->_multiPeakBandwidthSpin->setRange(10, 500);
    _mainWindow->_multiPeakBandwidthSpin->setSuffix(" Hz wide");
    _mainWindow->_multiPeakBandwidthSpin->setValue(75); // real WDSP construction default, both peaks
    _mainWindow->_multiPeakBandwidthSpin->setEnabled(false);
    connect(_mainWindow->_multiPeakBandwidthSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnMultiPeakSettingsChanged);
    multiPeakLayout->addWidget(_mainWindow->_multiPeakBandwidthSpin);
    fmDigitalForm->addRow("Multi-Peak (RTTY):", multiPeakRow);

    // CW APF mode, 2026-08-16 - reuses this exact same WDSP mpeak engine
    // (see RxChannel::SetMultiPeakFilterEnabled's own header remarks) as
    // a single-peak Audio Peak Filter for CW instead of the dual-peak
    // RTTY mark/space (Dolly) pairing above: disables peak 1 (space) via
    // the real WDSP SetRXAmpeakFilEnable call, leaving peak 0 (the "mark"
    // freq spinbox above) as an adjustable single peaking filter - set it
    // to the CW sidetone pitch. Same overall Enable/bandwidth controls
    // above still apply; this only changes how many peaks are active.
    _mainWindow->_multiPeakCwApfModeCheck = new QCheckBox(
        "CW APF Mode (single peak - use \"mark\" freq as CW pitch)", fmDigitalGroup);
    _mainWindow->_multiPeakCwApfModeCheck->setEnabled(false);
    connect(_mainWindow->_multiPeakCwApfModeCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnMultiPeakSettingsChanged);
    fmDigitalForm->addRow("", _mainWindow->_multiPeakCwApfModeCheck);

    PersistCheck(_mainWindow->_multiPeakEnabledCheck, "rx/multiPeakEnabled");
    PersistSpin(_mainWindow->_multiPeakMarkFreqSpin, "rx/multiPeakMarkHz");
    PersistSpin(_mainWindow->_multiPeakSpaceFreqSpin, "rx/multiPeakSpaceHz");
    PersistSpin(_mainWindow->_multiPeakBandwidthSpin, "rx/multiPeakBandwidthHz");
    PersistCheck(_mainWindow->_multiPeakCwApfModeCheck, "rx/multiPeakCwApfMode");

    // Binaural/Pan, 2026-08-14 - see RxChannel::SetBinauralEnabled's own
    // header remarks (wdsp_channel.hpp): correctly wired, currently INERT
    // - this app's audio output is mono, so there's no audible effect
    // until that pipeline carries a real stereo pair. Hint label matches
    // the same "real controls, no effect yet" treatment already used on
    // the PureSignal tab.
    auto* binauralHint = new QLabel(
        "Binaural/Pan audio. These controls are real and correctly wired "
        "to WDSP, but currently have no audible effect: this app's audio "
        "output is mono (Q channel is computed but never reaches "
        "speakers). Safe to leave configured for when stereo output "
        "exists.",
        audioGroup);
    binauralHint->setWordWrap(true);
    audioForm->addRow(binauralHint);

    auto* binauralRow = new QWidget(audioGroup);
    auto* binauralLayout = new QHBoxLayout(binauralRow);
    binauralLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_binauralEnabledCheck = new QCheckBox("Enable", audioGroup);
    _mainWindow->_binauralEnabledCheck->setEnabled(false);
    connect(_mainWindow->_binauralEnabledCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnBinauralSettingsChanged);
    binauralLayout->addWidget(_mainWindow->_binauralEnabledCheck);
    _mainWindow->_audioPanSpin = new QDoubleSpinBox(audioGroup);
    _mainWindow->_audioPanSpin->setRange(0.0, 1.0);
    _mainWindow->_audioPanSpin->setSingleStep(0.05);
    _mainWindow->_audioPanSpin->setValue(0.5); // centered
    _mainWindow->_audioPanSpin->setEnabled(false);
    connect(_mainWindow->_audioPanSpin, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnBinauralSettingsChanged);
    binauralLayout->addWidget(_mainWindow->_audioPanSpin);
    audioForm->addRow("Binaural:", binauralRow);

    PersistCheck(_mainWindow->_binauralEnabledCheck, "rx/binauralEnabled");
    PersistDoubleSpin(_mainWindow->_audioPanSpin, "rx/audioPan");

    // Tier 5 secondary knobs, 2026-08-15 - RX bandpass FIR window type +
    // ANR/ANF pre/post-AGC position. See RxChannel::SetBandpassWindow/
    // SetNoiseReductionPosition/SetNotchFilterPosition's own header
    // remarks (wdsp_channel.hpp).
    _mainWindow->_rxBandpassWindowSpin = new QSpinBox(noiseGroup);
    _mainWindow->_rxBandpassWindowSpin->setRange(0, 4);
    _mainWindow->_rxBandpassWindowSpin->setValue(1); // real WDSP construction default
    _mainWindow->_rxBandpassWindowSpin->setEnabled(false);
    connect(_mainWindow->_rxBandpassWindowSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnRxAdvancedFilterSettingsChanged);
    PersistSpin(_mainWindow->_rxBandpassWindowSpin, "rx/bandpassWindowType");
    noiseForm->addRow("Bandpass Window:", BandpassWindowRow(_mainWindow->_rxBandpassWindowSpin, noiseGroup));

    auto* positionRow = new QWidget(noiseGroup);
    auto* positionLayout = new QHBoxLayout(positionRow);
    positionLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_anrPostAgcCheck = new QCheckBox("NR Post-AGC", noiseGroup);
    _mainWindow->_anrPostAgcCheck->setEnabled(false);
    connect(_mainWindow->_anrPostAgcCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnRxAdvancedFilterSettingsChanged);
    PersistCheck(_mainWindow->_anrPostAgcCheck, "rx/anrPostAgc");
    positionLayout->addWidget(_mainWindow->_anrPostAgcCheck);
    _mainWindow->_anfPostAgcCheck = new QCheckBox("Notch Post-AGC", noiseGroup);
    _mainWindow->_anfPostAgcCheck->setEnabled(false);
    connect(_mainWindow->_anfPostAgcCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnRxAdvancedFilterSettingsChanged);
    PersistCheck(_mainWindow->_anfPostAgcCheck, "rx/anfPostAgc");
    positionLayout->addWidget(_mainWindow->_anfPostAgcCheck);
    noiseForm->addRow("Filter Position:", positionRow);

    // NB1/NB2 (classic time-domain "ANB"/"NOB" blankers) tunable
    // parameters, 2026-08-16 - real WDSP nob.c/nobII.c calls (see
    // RxChannel::SetNoiseBlanker1Tau's own header remarks for the full
    // real API). Enable checkboxes live on ReceiverPanel itself (matching
    // Notch/NR/NR2/SNB's own "toggle on the always-visible panel, tune
    // here" split) - only the tunable knobs live here. Tau/Hangtime/
    // Advtime ranges capped at 2ms (0.002s) - WDSP's own real hard
    // MAX_TAU/MAX_ADVTIME/MAX_HANG_TIME buffer-size ceiling (nob.c/
    // nobII.c, confirmed by direct source read) - exceeding it writes
    // past the end of WDSP's own fixed-size internal delay-line buffer,
    // not just "works less well".
    auto* nb1Row1 = new QWidget(noiseGroup);
    auto* nb1Layout1 = new QHBoxLayout(nb1Row1);
    nb1Layout1->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_nb1ThresholdSpin = new QDoubleSpinBox(noiseGroup);
    _mainWindow->_nb1ThresholdSpin->setRange(1.0, 100.0);
    _mainWindow->_nb1ThresholdSpin->setSuffix("x threshold");
    _mainWindow->_nb1ThresholdSpin->setValue(30.0); // real live reference value, corrected 2026-08-16
    _mainWindow->_nb1ThresholdSpin->setEnabled(false);
    connect(_mainWindow->_nb1ThresholdSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), _mainWindow, &MainWindow::OnNoiseBlankerSettingsChanged);
    nb1Layout1->addWidget(_mainWindow->_nb1ThresholdSpin);
    _mainWindow->_nb1TauSpin = new QDoubleSpinBox(noiseGroup);
    _mainWindow->_nb1TauSpin->setDecimals(5);
    _mainWindow->_nb1TauSpin->setRange(0.00001, 0.002);
    _mainWindow->_nb1TauSpin->setSuffix(" s tau");
    _mainWindow->_nb1TauSpin->setValue(0.00001); // real live reference value (0.01ms), corrected 2026-08-16, verified safe against this project's own vendored WDSP (2.10) MAX_TAU=0.002s cap
    _mainWindow->_nb1TauSpin->setEnabled(false);
    connect(_mainWindow->_nb1TauSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), _mainWindow, &MainWindow::OnNoiseBlankerSettingsChanged);
    nb1Layout1->addWidget(_mainWindow->_nb1TauSpin);
    noiseForm->addRow("NB1 Threshold/Tau:", nb1Row1);

    auto* nb1Row2 = new QWidget(noiseGroup);
    auto* nb1Layout2 = new QHBoxLayout(nb1Row2);
    nb1Layout2->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_nb1HangtimeSpin = new QDoubleSpinBox(noiseGroup);
    _mainWindow->_nb1HangtimeSpin->setDecimals(5);
    _mainWindow->_nb1HangtimeSpin->setRange(0.00001, 0.002);
    _mainWindow->_nb1HangtimeSpin->setSuffix(" s hang");
    _mainWindow->_nb1HangtimeSpin->setValue(0.00001); // real live reference value (0.01ms), corrected 2026-08-16
    _mainWindow->_nb1HangtimeSpin->setEnabled(false);
    connect(_mainWindow->_nb1HangtimeSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), _mainWindow, &MainWindow::OnNoiseBlankerSettingsChanged);
    nb1Layout2->addWidget(_mainWindow->_nb1HangtimeSpin);
    _mainWindow->_nb1AdvtimeSpin = new QDoubleSpinBox(noiseGroup);
    _mainWindow->_nb1AdvtimeSpin->setDecimals(5);
    _mainWindow->_nb1AdvtimeSpin->setRange(0.00001, 0.002);
    _mainWindow->_nb1AdvtimeSpin->setSuffix(" s adv");
    _mainWindow->_nb1AdvtimeSpin->setValue(0.00001); // real live reference value (0.01ms), corrected 2026-08-16
    _mainWindow->_nb1AdvtimeSpin->setEnabled(false);
    connect(_mainWindow->_nb1AdvtimeSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), _mainWindow, &MainWindow::OnNoiseBlankerSettingsChanged);
    nb1Layout2->addWidget(_mainWindow->_nb1AdvtimeSpin);
    _mainWindow->_nb1BacktauSpin = new QDoubleSpinBox(noiseGroup);
    _mainWindow->_nb1BacktauSpin->setDecimals(3);
    _mainWindow->_nb1BacktauSpin->setRange(0.001, 1.0);
    _mainWindow->_nb1BacktauSpin->setSuffix(" s backtau");
    _mainWindow->_nb1BacktauSpin->setValue(0.01); // this channel's own construction default
    _mainWindow->_nb1BacktauSpin->setEnabled(false);
    connect(_mainWindow->_nb1BacktauSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), _mainWindow, &MainWindow::OnNoiseBlankerSettingsChanged);
    nb1Layout2->addWidget(_mainWindow->_nb1BacktauSpin);
    noiseForm->addRow("NB1 Hang/Adv/Backtau:", nb1Row2);

    auto* nb2Row1 = new QWidget(noiseGroup);
    auto* nb2Layout1 = new QHBoxLayout(nb2Row1);
    nb2Layout1->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_nb2ThresholdSpin = new QDoubleSpinBox(noiseGroup);
    _mainWindow->_nb2ThresholdSpin->setRange(1.0, 100.0);
    _mainWindow->_nb2ThresholdSpin->setSuffix("x threshold");
    _mainWindow->_nb2ThresholdSpin->setValue(30.0); // real live reference value, corrected 2026-08-16
    _mainWindow->_nb2ThresholdSpin->setEnabled(false);
    connect(_mainWindow->_nb2ThresholdSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), _mainWindow, &MainWindow::OnNoiseBlankerSettingsChanged);
    nb2Layout1->addWidget(_mainWindow->_nb2ThresholdSpin);
    _mainWindow->_nb2TauSpin = new QDoubleSpinBox(noiseGroup);
    _mainWindow->_nb2TauSpin->setDecimals(5);
    _mainWindow->_nb2TauSpin->setRange(0.00001, 0.002);
    _mainWindow->_nb2TauSpin->setSuffix(" s tau");
    _mainWindow->_nb2TauSpin->setValue(0.00001); // real live reference value (0.01ms), corrected 2026-08-16
    _mainWindow->_nb2TauSpin->setEnabled(false);
    connect(_mainWindow->_nb2TauSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), _mainWindow, &MainWindow::OnNoiseBlankerSettingsChanged);
    nb2Layout1->addWidget(_mainWindow->_nb2TauSpin);
    _mainWindow->_nb2ModeCombo = new QComboBox(noiseGroup);
    _mainWindow->_nb2ModeCombo->addItem("Zero (hard blanking)", 0);
    _mainWindow->_nb2ModeCombo->addItem("Mode 1", 1);
    _mainWindow->_nb2ModeCombo->addItem("Mode 2", 2);
    _mainWindow->_nb2ModeCombo->addItem("Mode 3", 3);
    _mainWindow->_nb2ModeCombo->addItem("Mode 4", 4);
    _mainWindow->_nb2ModeCombo->setEnabled(false);
    connect(_mainWindow->_nb2ModeCombo, &QComboBox::currentIndexChanged, _mainWindow, &MainWindow::OnNoiseBlankerSettingsChanged);
    nb2Layout1->addWidget(_mainWindow->_nb2ModeCombo);
    noiseForm->addRow("NB2 Threshold/Tau/Mode:", nb2Row1);

    auto* nb2Row2 = new QWidget(noiseGroup);
    auto* nb2Layout2 = new QHBoxLayout(nb2Row2);
    nb2Layout2->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_nb2HangtimeSpin = new QDoubleSpinBox(noiseGroup);
    _mainWindow->_nb2HangtimeSpin->setDecimals(5);
    _mainWindow->_nb2HangtimeSpin->setRange(0.00001, 0.002);
    _mainWindow->_nb2HangtimeSpin->setSuffix(" s hang");
    _mainWindow->_nb2HangtimeSpin->setValue(0.00001); // real live reference value (0.01ms), corrected 2026-08-16
    _mainWindow->_nb2HangtimeSpin->setEnabled(false);
    connect(_mainWindow->_nb2HangtimeSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), _mainWindow, &MainWindow::OnNoiseBlankerSettingsChanged);
    nb2Layout2->addWidget(_mainWindow->_nb2HangtimeSpin);
    _mainWindow->_nb2AdvtimeSpin = new QDoubleSpinBox(noiseGroup);
    _mainWindow->_nb2AdvtimeSpin->setDecimals(5);
    _mainWindow->_nb2AdvtimeSpin->setRange(0.00001, 0.002);
    _mainWindow->_nb2AdvtimeSpin->setSuffix(" s adv");
    _mainWindow->_nb2AdvtimeSpin->setValue(0.00001); // real live reference value (0.01ms), corrected 2026-08-16
    _mainWindow->_nb2AdvtimeSpin->setEnabled(false);
    connect(_mainWindow->_nb2AdvtimeSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), _mainWindow, &MainWindow::OnNoiseBlankerSettingsChanged);
    nb2Layout2->addWidget(_mainWindow->_nb2AdvtimeSpin);
    _mainWindow->_nb2BacktauSpin = new QDoubleSpinBox(noiseGroup);
    _mainWindow->_nb2BacktauSpin->setDecimals(3);
    _mainWindow->_nb2BacktauSpin->setRange(0.001, 1.0);
    _mainWindow->_nb2BacktauSpin->setSuffix(" s backtau");
    _mainWindow->_nb2BacktauSpin->setValue(0.01); // this channel's own construction default
    _mainWindow->_nb2BacktauSpin->setEnabled(false);
    connect(_mainWindow->_nb2BacktauSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), _mainWindow, &MainWindow::OnNoiseBlankerSettingsChanged);
    nb2Layout2->addWidget(_mainWindow->_nb2BacktauSpin);
    noiseForm->addRow("NB2 Hang/Adv/Backtau:", nb2Row2);

    // Every NB1/NB2 widget above now exists - safe to batch every
    // PersistX call (OnNoiseBlankerSettingsChanged reads all of them
    // together).
    PersistDoubleSpin(_mainWindow->_nb1ThresholdSpin, "rx/nb1ThresholdMult");
    PersistDoubleSpin(_mainWindow->_nb1TauSpin, "rx/nb1TauSec");
    PersistDoubleSpin(_mainWindow->_nb1HangtimeSpin, "rx/nb1HangtimeSec");
    PersistDoubleSpin(_mainWindow->_nb1AdvtimeSpin, "rx/nb1AdvtimeSec");
    PersistDoubleSpin(_mainWindow->_nb1BacktauSpin, "rx/nb1BacktauSec");
    PersistDoubleSpin(_mainWindow->_nb2ThresholdSpin, "rx/nb2ThresholdMult");
    PersistDoubleSpin(_mainWindow->_nb2TauSpin, "rx/nb2TauSec");
    PersistDoubleSpin(_mainWindow->_nb2HangtimeSpin, "rx/nb2HangtimeSec");
    PersistDoubleSpin(_mainWindow->_nb2AdvtimeSpin, "rx/nb2AdvtimeSec");
    PersistDoubleSpin(_mainWindow->_nb2BacktauSpin, "rx/nb2BacktauSec");
    PersistComboData(_mainWindow->_nb2ModeCombo, "rx/nb2Mode");

    // NR/ANF/NR2 full tunable surface, 2026-08-28 (user shared a real
    // known-good reference implementation's Setup > DSP > NR/ANF screenshot and asked for "the ability to
    // change the settings"). Ranges/defaults/UI-to-WDSP scaling all
    // confirmed directly against a known-good reference implementation's own real source
    // (setup.cs/setup.Designer.cs: udLMSNR*/udLMSANF*/grpDSPNR2*/
    // nudNR2PostProc_*_rx1/udDSPNR2train*), not guessed - see
    // OnNrAnfValsSettingsChanged/OnNr2SettingsChanged (main_window.cpp)
    // for where these get pushed to WDSP.
    auto* nrRow1 = new QWidget(noiseGroup);
    auto* nrLayout1 = new QHBoxLayout(nrRow1);
    nrLayout1->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_nrTapsSpin = new QSpinBox(noiseGroup);
    _mainWindow->_nrTapsSpin->setRange(1, 1024);
    _mainWindow->_nrTapsSpin->setValue(64); // real live reference default
    _mainWindow->_nrTapsSpin->setPrefix("Taps: ");
    _mainWindow->_nrTapsSpin->setEnabled(false);
    connect(_mainWindow->_nrTapsSpin, QOverload<int>::of(&QSpinBox::valueChanged), _mainWindow, &MainWindow::OnNrAnfValsSettingsChanged);
    nrLayout1->addWidget(_mainWindow->_nrTapsSpin);
    _mainWindow->_nrDelaySpin = new QSpinBox(noiseGroup);
    _mainWindow->_nrDelaySpin->setRange(1, 1023);
    _mainWindow->_nrDelaySpin->setValue(16);
    _mainWindow->_nrDelaySpin->setPrefix("Delay: ");
    _mainWindow->_nrDelaySpin->setEnabled(false);
    connect(_mainWindow->_nrDelaySpin, QOverload<int>::of(&QSpinBox::valueChanged), _mainWindow, &MainWindow::OnNrAnfValsSettingsChanged);
    nrLayout1->addWidget(_mainWindow->_nrDelaySpin);
    noiseForm->addRow("NR Taps/Delay:", nrRow1);

    auto* nrRow2 = new QWidget(noiseGroup);
    auto* nrLayout2 = new QHBoxLayout(nrRow2);
    nrLayout2->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_nrGainSpin = new QSpinBox(noiseGroup);
    _mainWindow->_nrGainSpin->setRange(1, 1000);
    _mainWindow->_nrGainSpin->setValue(100);
    _mainWindow->_nrGainSpin->setPrefix("Gain: ");
    _mainWindow->_nrGainSpin->setEnabled(false);
    connect(_mainWindow->_nrGainSpin, QOverload<int>::of(&QSpinBox::valueChanged), _mainWindow, &MainWindow::OnNrAnfValsSettingsChanged);
    nrLayout2->addWidget(_mainWindow->_nrGainSpin);
    _mainWindow->_nrLeakSpin = new QSpinBox(noiseGroup);
    _mainWindow->_nrLeakSpin->setRange(1, 1000);
    _mainWindow->_nrLeakSpin->setValue(100);
    _mainWindow->_nrLeakSpin->setPrefix("Leak: ");
    _mainWindow->_nrLeakSpin->setEnabled(false);
    connect(_mainWindow->_nrLeakSpin, QOverload<int>::of(&QSpinBox::valueChanged), _mainWindow, &MainWindow::OnNrAnfValsSettingsChanged);
    nrLayout2->addWidget(_mainWindow->_nrLeakSpin);
    noiseForm->addRow("NR Gain/Leak:", nrRow2);

    auto* anfRow1 = new QWidget(noiseGroup);
    auto* anfLayout1 = new QHBoxLayout(anfRow1);
    anfLayout1->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_anfTapsSpin = new QSpinBox(noiseGroup);
    _mainWindow->_anfTapsSpin->setRange(1, 1024);
    _mainWindow->_anfTapsSpin->setValue(64);
    _mainWindow->_anfTapsSpin->setPrefix("Taps: ");
    _mainWindow->_anfTapsSpin->setEnabled(false);
    connect(_mainWindow->_anfTapsSpin, QOverload<int>::of(&QSpinBox::valueChanged), _mainWindow, &MainWindow::OnNrAnfValsSettingsChanged);
    anfLayout1->addWidget(_mainWindow->_anfTapsSpin);
    _mainWindow->_anfDelaySpin = new QSpinBox(noiseGroup);
    _mainWindow->_anfDelaySpin->setRange(1, 1023);
    _mainWindow->_anfDelaySpin->setValue(16);
    _mainWindow->_anfDelaySpin->setPrefix("Delay: ");
    _mainWindow->_anfDelaySpin->setEnabled(false);
    connect(_mainWindow->_anfDelaySpin, QOverload<int>::of(&QSpinBox::valueChanged), _mainWindow, &MainWindow::OnNrAnfValsSettingsChanged);
    anfLayout1->addWidget(_mainWindow->_anfDelaySpin);
    noiseForm->addRow("ANF Taps/Delay:", anfRow1);

    auto* anfRow2 = new QWidget(noiseGroup);
    auto* anfLayout2 = new QHBoxLayout(anfRow2);
    anfLayout2->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_anfGainSpin = new QSpinBox(noiseGroup);
    _mainWindow->_anfGainSpin->setRange(1, 1000);
    _mainWindow->_anfGainSpin->setValue(100);
    _mainWindow->_anfGainSpin->setPrefix("Gain: ");
    _mainWindow->_anfGainSpin->setEnabled(false);
    connect(_mainWindow->_anfGainSpin, QOverload<int>::of(&QSpinBox::valueChanged), _mainWindow, &MainWindow::OnNrAnfValsSettingsChanged);
    anfLayout2->addWidget(_mainWindow->_anfGainSpin);
    _mainWindow->_anfLeakSpin = new QSpinBox(noiseGroup);
    _mainWindow->_anfLeakSpin->setRange(1, 1000);
    _mainWindow->_anfLeakSpin->setValue(100);
    _mainWindow->_anfLeakSpin->setPrefix("Leak: ");
    _mainWindow->_anfLeakSpin->setEnabled(false);
    connect(_mainWindow->_anfLeakSpin, QOverload<int>::of(&QSpinBox::valueChanged), _mainWindow, &MainWindow::OnNrAnfValsSettingsChanged);
    anfLayout2->addWidget(_mainWindow->_anfLeakSpin);
    noiseForm->addRow("ANF Gain/Leak:", anfRow2);

    PersistSpin(_mainWindow->_nrTapsSpin, "rx/nrTaps");
    PersistSpin(_mainWindow->_nrDelaySpin, "rx/nrDelay");
    PersistSpin(_mainWindow->_nrGainSpin, "rx/nrGain");
    PersistSpin(_mainWindow->_nrLeakSpin, "rx/nrLeak");
    PersistSpin(_mainWindow->_anfTapsSpin, "rx/anfTaps");
    PersistSpin(_mainWindow->_anfDelaySpin, "rx/anfDelay");
    PersistSpin(_mainWindow->_anfGainSpin, "rx/anfGain");
    PersistSpin(_mainWindow->_anfLeakSpin, "rx/anfLeak");

    // NR2 (EMNR) Gain Method - hand-written radio group, matching this
    // file's own real _ocSplit4x3Radio/_ocSplit3x4Radio precedent (no
    // generic PersistX helper for multi-way exclusive choices).
    auto* nr2GainMethodRow = new QWidget(noiseGroup);
    auto* nr2GainMethodLayout = new QHBoxLayout(nr2GainMethodRow);
    nr2GainMethodLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_nr2GainMethodLinearRadio = new QRadioButton("Linear", noiseGroup);
    _mainWindow->_nr2GainMethodLogRadio = new QRadioButton("Log", noiseGroup);
    _mainWindow->_nr2GainMethodGammaRadio = new QRadioButton("Gamma", noiseGroup);
    _mainWindow->_nr2GainMethodTrainedRadio = new QRadioButton("Trained", noiseGroup);
    for (auto* r : {_mainWindow->_nr2GainMethodLinearRadio, _mainWindow->_nr2GainMethodLogRadio,
                     _mainWindow->_nr2GainMethodGammaRadio, _mainWindow->_nr2GainMethodTrainedRadio}) {
        r->setEnabled(false);
        nr2GainMethodLayout->addWidget(r);
    }
    {
        QSettings settings;
        _mainWindow->_nr2GainMethod = std::clamp(settings.value("rx/nr2GainMethod", 2).toInt(), 0, 3);
    }
    switch (_mainWindow->_nr2GainMethod) {
    case 0: _mainWindow->_nr2GainMethodLinearRadio->setChecked(true); break;
    case 1: _mainWindow->_nr2GainMethodLogRadio->setChecked(true); break;
    case 3: _mainWindow->_nr2GainMethodTrainedRadio->setChecked(true); break;
    default: _mainWindow->_nr2GainMethodGammaRadio->setChecked(true); break;
    }
    connect(_mainWindow->_nr2GainMethodLinearRadio, &QRadioButton::toggled, _mainWindow, [this](bool checked) {
        if (!checked) return;
        _mainWindow->_nr2GainMethod = 0;
        QSettings().setValue("rx/nr2GainMethod", 0);
        _mainWindow->OnNr2SettingsChanged();
    });
    connect(_mainWindow->_nr2GainMethodLogRadio, &QRadioButton::toggled, _mainWindow, [this](bool checked) {
        if (!checked) return;
        _mainWindow->_nr2GainMethod = 1;
        QSettings().setValue("rx/nr2GainMethod", 1);
        _mainWindow->OnNr2SettingsChanged();
    });
    connect(_mainWindow->_nr2GainMethodGammaRadio, &QRadioButton::toggled, _mainWindow, [this](bool checked) {
        if (!checked) return;
        _mainWindow->_nr2GainMethod = 2;
        QSettings().setValue("rx/nr2GainMethod", 2);
        _mainWindow->OnNr2SettingsChanged();
    });
    connect(_mainWindow->_nr2GainMethodTrainedRadio, &QRadioButton::toggled, _mainWindow, [this](bool checked) {
        if (!checked) return;
        _mainWindow->_nr2GainMethod = 3;
        QSettings().setValue("rx/nr2GainMethod", 3);
        _mainWindow->OnNr2SettingsChanged();
    });
    noiseForm->addRow("NR2 Gain Method:", nr2GainMethodRow);

    auto* nr2NpeMethodRow = new QWidget(noiseGroup);
    auto* nr2NpeMethodLayout = new QHBoxLayout(nr2NpeMethodRow);
    nr2NpeMethodLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_nr2NpeMethodOsmsRadio = new QRadioButton("OSMS", noiseGroup);
    _mainWindow->_nr2NpeMethodMmseRadio = new QRadioButton("MMSE", noiseGroup);
    _mainWindow->_nr2NpeMethodNstatRadio = new QRadioButton("NSTAT", noiseGroup);
    for (auto* r : {_mainWindow->_nr2NpeMethodOsmsRadio, _mainWindow->_nr2NpeMethodMmseRadio, _mainWindow->_nr2NpeMethodNstatRadio}) {
        r->setEnabled(false);
        nr2NpeMethodLayout->addWidget(r);
    }
    {
        QSettings settings;
        _mainWindow->_nr2NpeMethod = std::clamp(settings.value("rx/nr2NpeMethod", 0).toInt(), 0, 2);
    }
    switch (_mainWindow->_nr2NpeMethod) {
    case 1: _mainWindow->_nr2NpeMethodMmseRadio->setChecked(true); break;
    case 2: _mainWindow->_nr2NpeMethodNstatRadio->setChecked(true); break;
    default: _mainWindow->_nr2NpeMethodOsmsRadio->setChecked(true); break;
    }
    connect(_mainWindow->_nr2NpeMethodOsmsRadio, &QRadioButton::toggled, _mainWindow, [this](bool checked) {
        if (!checked) return;
        _mainWindow->_nr2NpeMethod = 0;
        QSettings().setValue("rx/nr2NpeMethod", 0);
        _mainWindow->OnNr2SettingsChanged();
    });
    connect(_mainWindow->_nr2NpeMethodMmseRadio, &QRadioButton::toggled, _mainWindow, [this](bool checked) {
        if (!checked) return;
        _mainWindow->_nr2NpeMethod = 1;
        QSettings().setValue("rx/nr2NpeMethod", 1);
        _mainWindow->OnNr2SettingsChanged();
    });
    connect(_mainWindow->_nr2NpeMethodNstatRadio, &QRadioButton::toggled, _mainWindow, [this](bool checked) {
        if (!checked) return;
        _mainWindow->_nr2NpeMethod = 2;
        QSettings().setValue("rx/nr2NpeMethod", 2);
        _mainWindow->OnNr2SettingsChanged();
    });
    noiseForm->addRow("NR2 NPE Method:", nr2NpeMethodRow);

    _mainWindow->_nr2AeFilterCheck = new QCheckBox("AE Filter", noiseGroup);
    _mainWindow->_nr2AeFilterCheck->setEnabled(false);
    connect(_mainWindow->_nr2AeFilterCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnNr2SettingsChanged);
    PersistCheck(_mainWindow->_nr2AeFilterCheck, "rx/nr2AeFilterEnabled");
    // real live app default (main_window.cpp ConnectWorker); only when nothing is saved, so an unticked box stays unticked
    if (!QSettings().contains("rx/nr2AeFilterEnabled")) _mainWindow->_nr2AeFilterCheck->setChecked(true);
    noiseForm->addRow("NR2 Artifact Elim.:", _mainWindow->_nr2AeFilterCheck);

    {   // NR2 artifact eliminator tuning (WDSP's own figures to start with)
        auto* row = new QWidget(noiseGroup);
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        const auto spin = [this, rowLayout, parent = noiseGroup](QDoubleSpinBox*& member, double low, double high, double step, int decimals,
                                                       double value, const char* label, const char* key) {
            member = new QDoubleSpinBox(parent);
            member->setRange(low, high);
            member->setSingleStep(step);
            member->setDecimals(decimals);
            member->setValue(value);
            member->setPrefix(label);
            member->setEnabled(false);
            connect(member, QOverload<double>::of(&QDoubleSpinBox::valueChanged), _mainWindow, &MainWindow::OnNr2SettingsChanged);
            rowLayout->addWidget(member);
            PersistDoubleSpin(member, key);
        };
        spin(_mainWindow->_nr2AeThresholdSpin, 0.05, 1.0, 0.05, 2, 0.75, "Threshold: ", "rx/nr2AeThreshold");
        spin(_mainWindow->_nr2AeReachSpin, 0.0, 60.0, 1.0, 0, 20.0, "Reach: ", "rx/nr2AeReach");
        noiseForm->addRow("NR2 Artifact Tuning:", row);
    }

    _mainWindow->_nr2PostAgcCheck = new QCheckBox("NR2 Post-AGC", noiseGroup);
    _mainWindow->_nr2PostAgcCheck->setEnabled(false);
    connect(_mainWindow->_nr2PostAgcCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnNr2SettingsChanged);
    PersistCheck(_mainWindow->_nr2PostAgcCheck, "rx/nr2PostAgc");
    noiseForm->addRow("NR2 Position:", _mainWindow->_nr2PostAgcCheck);
    _mainWindow->_nrAgcAllowCheck = new QCheckBox("Allow for AGC", noiseGroup);
    _mainWindow->_nrAgcAllowCheck->setChecked(true);
    connect(_mainWindow->_nrAgcAllowCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnNr2SettingsChanged);
    PersistCheck(_mainWindow->_nrAgcAllowCheck, "rx/nrAgcAllow");
    noiseForm->addRow("NR2 and NNR:", _mainWindow->_nrAgcAllowCheck);

    auto* nr2PostProcRow1 = new QWidget(noiseGroup);
    auto* nr2PostProcLayout1 = new QHBoxLayout(nr2PostProcRow1);
    nr2PostProcLayout1->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_nr2PostProcCheck = new QCheckBox("Noise Post Proc", noiseGroup);
    _mainWindow->_nr2PostProcCheck->setEnabled(false);
    connect(_mainWindow->_nr2PostProcCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnNr2SettingsChanged);
    nr2PostProcLayout1->addWidget(_mainWindow->_nr2PostProcCheck);
    noiseForm->addRow("NR2 Post-Proc:", nr2PostProcRow1);

    auto* nr2PostProcRow2 = new QWidget(noiseGroup);
    auto* nr2PostProcLayout2 = new QHBoxLayout(nr2PostProcRow2);
    nr2PostProcLayout2->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_nr2PostProcLevelSpin = new QDoubleSpinBox(noiseGroup);
    _mainWindow->_nr2PostProcLevelSpin->setRange(0.0, 100.0);
    _mainWindow->_nr2PostProcLevelSpin->setDecimals(1);
    _mainWindow->_nr2PostProcLevelSpin->setValue(15.0);
    _mainWindow->_nr2PostProcLevelSpin->setPrefix("Level: ");
    _mainWindow->_nr2PostProcLevelSpin->setEnabled(false);
    connect(_mainWindow->_nr2PostProcLevelSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), _mainWindow, &MainWindow::OnNr2SettingsChanged);
    nr2PostProcLayout2->addWidget(_mainWindow->_nr2PostProcLevelSpin);
    _mainWindow->_nr2PostProcFactorSpin = new QDoubleSpinBox(noiseGroup);
    _mainWindow->_nr2PostProcFactorSpin->setRange(0.0, 100.0);
    _mainWindow->_nr2PostProcFactorSpin->setDecimals(1);
    _mainWindow->_nr2PostProcFactorSpin->setValue(15.0);
    _mainWindow->_nr2PostProcFactorSpin->setPrefix("Factor: ");
    _mainWindow->_nr2PostProcFactorSpin->setEnabled(false);
    connect(_mainWindow->_nr2PostProcFactorSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), _mainWindow, &MainWindow::OnNr2SettingsChanged);
    nr2PostProcLayout2->addWidget(_mainWindow->_nr2PostProcFactorSpin);
    noiseForm->addRow("NR2 Post-Proc Level/Factor:", nr2PostProcRow2);

    auto* nr2PostProcRow3 = new QWidget(noiseGroup);
    auto* nr2PostProcLayout3 = new QHBoxLayout(nr2PostProcRow3);
    nr2PostProcLayout3->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_nr2PostProcRateSpin = new QDoubleSpinBox(noiseGroup);
    _mainWindow->_nr2PostProcRateSpin->setRange(0.0, 100.0);
    _mainWindow->_nr2PostProcRateSpin->setDecimals(1);
    _mainWindow->_nr2PostProcRateSpin->setValue(5.0);
    _mainWindow->_nr2PostProcRateSpin->setPrefix("Rate: ");
    _mainWindow->_nr2PostProcRateSpin->setEnabled(false);
    connect(_mainWindow->_nr2PostProcRateSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), _mainWindow, &MainWindow::OnNr2SettingsChanged);
    nr2PostProcLayout3->addWidget(_mainWindow->_nr2PostProcRateSpin);
    _mainWindow->_nr2PostProcTaperSpin = new QSpinBox(noiseGroup);
    _mainWindow->_nr2PostProcTaperSpin->setRange(0, 100);
    _mainWindow->_nr2PostProcTaperSpin->setValue(12);
    _mainWindow->_nr2PostProcTaperSpin->setPrefix("Taper: ");
    _mainWindow->_nr2PostProcTaperSpin->setEnabled(false);
    connect(_mainWindow->_nr2PostProcTaperSpin, QOverload<int>::of(&QSpinBox::valueChanged), _mainWindow, &MainWindow::OnNr2SettingsChanged);
    nr2PostProcLayout3->addWidget(_mainWindow->_nr2PostProcTaperSpin);
    noiseForm->addRow("NR2 Post-Proc Rate/Taper:", nr2PostProcRow3);

    // Real live app default (main_window.cpp ConnectWorker, 2026-08-24
    // that-other-project-comparison fix) is ON, diverging from a known-good reference implementation's own real
    // default (OFF) - see this checkbox's own header remarks. Set AFTER
    // PersistCheck so a genuinely saved OFF choice still wins.
    PersistCheck(_mainWindow->_nr2PostProcCheck, "rx/nr2PostProcEnabled");
    if (!QSettings().contains("rx/nr2PostProcEnabled")) _mainWindow->_nr2PostProcCheck->setChecked(true);
    PersistDoubleSpin(_mainWindow->_nr2PostProcLevelSpin, "rx/nr2PostProcLevel");
    PersistDoubleSpin(_mainWindow->_nr2PostProcFactorSpin, "rx/nr2PostProcFactor");
    PersistDoubleSpin(_mainWindow->_nr2PostProcRateSpin, "rx/nr2PostProcRate");
    PersistSpin(_mainWindow->_nr2PostProcTaperSpin, "rx/nr2PostProcTaper");

    auto* nr2TrainRow = new QWidget(noiseGroup);
    auto* nr2TrainLayout = new QHBoxLayout(nr2TrainRow);
    nr2TrainLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_nr2TrainT1Spin = new QDoubleSpinBox(noiseGroup);
    _mainWindow->_nr2TrainT1Spin->setRange(-5.0, 5.0);
    _mainWindow->_nr2TrainT1Spin->setDecimals(1);
    _mainWindow->_nr2TrainT1Spin->setValue(-0.5);
    _mainWindow->_nr2TrainT1Spin->setPrefix("T1: ");
    _mainWindow->_nr2TrainT1Spin->setEnabled(false);
    connect(_mainWindow->_nr2TrainT1Spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), _mainWindow, &MainWindow::OnNr2SettingsChanged);
    nr2TrainLayout->addWidget(_mainWindow->_nr2TrainT1Spin);
    _mainWindow->_nr2TrainT2Spin = new QDoubleSpinBox(noiseGroup);
    _mainWindow->_nr2TrainT2Spin->setRange(0.02, 0.30);
    _mainWindow->_nr2TrainT2Spin->setDecimals(2);
    _mainWindow->_nr2TrainT2Spin->setValue(0.20);
    _mainWindow->_nr2TrainT2Spin->setPrefix("T2: ");
    _mainWindow->_nr2TrainT2Spin->setEnabled(false);
    connect(_mainWindow->_nr2TrainT2Spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), _mainWindow, &MainWindow::OnNr2SettingsChanged);
    nr2TrainLayout->addWidget(_mainWindow->_nr2TrainT2Spin);
    noiseForm->addRow("NR2 Trained T1/T2:", nr2TrainRow);
    PersistDoubleSpin(_mainWindow->_nr2TrainT1Spin, "rx/nr2TrainT1");
    PersistDoubleSpin(_mainWindow->_nr2TrainT2Spin, "rx/nr2TrainT2");

    AddVoiceNoiseRow(noiseGroup, noiseForm, /*rx2=*/false);
    AddNnrRows(noiseGroup, noiseForm, /*rx2=*/false); // NNR (WDSP 2.10), RX1
    AddExpertDspRows(noiseGroup, noiseForm, /*rx2=*/false);
    ShowNoiseControlsAsDials(noiseForm, /*rx2=*/false);

    rxOuterLayout->addWidget(attenAgcGroup);
    rxOuterLayout->addWidget(amSamGroup);
    rxOuterLayout->addWidget(fmDigitalGroup);
    rxOuterLayout->addWidget(noiseGroup);
    rxOuterLayout->addWidget(audioGroup);

    // RIT / IF Shift, 2026-09-19 - these widgets were built by ReceiverPanel but never added to any
    // layout after the 2026-09-17 reorg, yet their saved values (rx/rit, rx/ifShiftHz, rx2/...) are
    // still applied at every connect. A stale IF Shift of -75 Hz silently shifted RX1's audio pitch with
    // no control anywhere to see or clear it. Shown here so the value is always visible/adjustable.
    auto* offsetGroup = new QGroupBox("RIT && IF Shift", rxTab);
    auto* offsetForm = new QFormLayout(offsetGroup);
    auto addOffsetRow = [&](const QString& label, std::initializer_list<QWidget*> widgets) {
        auto* row = new QWidget(offsetGroup);
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        for (QWidget* w : widgets) if (w) rowLayout->addWidget(w);
        offsetForm->addRow(label, row);
    };
    addOffsetRow("RX1 RIT:", {_mainWindow->_ritCheck, _mainWindow->_ritOffsetSlider, _mainWindow->_ritOffsetLabel});
    addOffsetRow("RX1 IF Shift:", {_mainWindow->_ifShiftSlider, _mainWindow->_ifShiftLabel});
    addOffsetRow("RX2 RIT:", {_mainWindow->_ritCheck2, _mainWindow->_ritOffsetSlider2, _mainWindow->_ritOffsetLabel2});
    addOffsetRow("RX2 IF Shift:", {_mainWindow->_ifShiftSlider2, _mainWindow->_ifShiftLabel2});
    rxOuterLayout->addWidget(offsetGroup);
    // Spot Announcements (2026-10-05): a spoken notice for each new DX spot on a receiver's band, in the "Heart - US woman" voice (the most
    // natural one) through the Spoken translation voice. Off by default; needs the voice downloaded (View > Live Translation).
    auto* spotAnnounceGroup = new QGroupBox("Spot Announcements", rxTab);
    auto* spotAnnounceForm = new QFormLayout(spotAnnounceGroup);
    // The on / off switch is in the DX Spots window, in the row with the RX1 and RX2 tabs (user, 2026-11-22); only the gap between announcements is here.
    spotAnnounceForm->addRow(new QLabel("Turn spoken spots on or off with \"Speak new spots\" in the DX Spots window.", spotAnnounceGroup));
    _mainWindow->_spotAnnounceGapSpin = new QSpinBox(spotAnnounceGroup);
    _mainWindow->_spotAnnounceGapSpin->setRange(2, 60);
    _mainWindow->_spotAnnounceGapSpin->setValue(5);
    _mainWindow->_spotAnnounceGapSpin->setSuffix(" s");
    PersistSpin(_mainWindow->_spotAnnounceGapSpin, "rx/spotAnnounceGapSec");
    spotAnnounceForm->addRow("Minimum gap:", _mainWindow->_spotAnnounceGapSpin);
    rxOuterLayout->addWidget(spotAnnounceGroup);
    ShowReceiverControlsAsDials(attenAgcForm, fmDigitalForm, audioForm, /*rx2=*/false);
    // Foldable sections (2026-10-05, settings tidy-up): click a title to fold or unfold it; remembered between runs.
    MakeCollapsible(attenAgcGroup, "rx/agc", true);
    MakeCollapsible(amSamGroup, "rx/amsam", false);
    MakeCollapsible(fmDigitalGroup, "rx/fmdigital", false);
    MakeCollapsible(noiseGroup, "rx/noise", true);
    MakeCollapsible(audioGroup, "rx/audio", false);
    MakeCollapsible(offsetGroup, "rx/offset", false);
    MakeCollapsible(spotAnnounceGroup, "rx/spotannounce", true);
    rxOuterLayout->addStretch(1);   // spare room goes below the sections, not inside them

    // Scrollable, 2026-08-28 (user: "that settings panel is to long now so
    // need up and down scroll bars") - the RX tab grew past a single
    // screen's height once the NR/ANF/NR2 panel above was added. Unlike
    // the DSP tab's own real QScrollArea-viewport-drive gotcha (this
    // file's own BuildDspTab remarks - simulated/automated input
    // couldn't move that viewport), this is a genuine real-mouse-wheel
    // usability fix, not something driven by automation - QScrollArea's
    // real scrollbar works fine for an actual user.
    auto* rxScroll = new QScrollArea(tabs);
    rxTab->setMaximumWidth(780);
    rxScroll->setWidget(rxTab);
    rxScroll->setWidgetResizable(true);
    tabs->addTab(rxScroll, "RX");

    // RX2 tab, 2026-08-28 - NR/ANF/NR2 tunable surface only (RX2 has no
    // other Settings-window presence at all beyond AGC Mode - see
    // MainWindow's own "deliberate scope trim" remarks, main_window.hpp -
    // this is that trim's real, asked-for follow-up for exactly the
    // controls the user asked about, not a full RX2 parity rebuild).
    // Structurally an exact mirror of the RX tab's own NR/ANF/NR2 block
    // just above, hand-duplicated (not a shared helper) matching this
    // file's own "hand-duplicate for exactly two real instances"
    // precedent (_vac2EnabledCheck etc.) - targets _rx2/the "2"-suffixed
    // widget set/OnNrAnfValsSettingsChanged2/OnNr2SettingsChanged2
    // throughout.
    auto* rx2Tab = new QWidget(tabs);
    auto* rx2Form = new QFormLayout(rx2Tab);

    auto* positionRow2 = new QWidget(rx2Tab);
    auto* positionLayout2 = new QHBoxLayout(positionRow2);
    positionLayout2->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_anrPostAgcCheck2 = new QCheckBox("NR Post-AGC", rx2Tab);
    _mainWindow->_anrPostAgcCheck2->setEnabled(false);
    connect(_mainWindow->_anrPostAgcCheck2, &QCheckBox::toggled, _mainWindow, &MainWindow::OnNrAnfValsSettingsChanged2);
    PersistCheck(_mainWindow->_anrPostAgcCheck2, "rx2/anrPostAgc");
    positionLayout2->addWidget(_mainWindow->_anrPostAgcCheck2);
    _mainWindow->_anfPostAgcCheck2 = new QCheckBox("Notch Post-AGC", rx2Tab);
    _mainWindow->_anfPostAgcCheck2->setEnabled(false);
    connect(_mainWindow->_anfPostAgcCheck2, &QCheckBox::toggled, _mainWindow, &MainWindow::OnNrAnfValsSettingsChanged2);
    PersistCheck(_mainWindow->_anfPostAgcCheck2, "rx2/anfPostAgc");
    positionLayout2->addWidget(_mainWindow->_anfPostAgcCheck2);
    rx2Form->addRow("Filter Position:", positionRow2);

    // RX2's own Bandpass Window Type, 2026-09-17 (user: "add the bandpass
    // window type to rx2") - mirror of RX1's own _rxBandpassWindowSpin
    // (BuildRxTab above).
    _mainWindow->_rxBandpassWindowSpin2 = new QSpinBox(rx2Tab);
    _mainWindow->_rxBandpassWindowSpin2->setRange(0, 4);
    _mainWindow->_rxBandpassWindowSpin2->setValue(1); // real WDSP construction default, matches RX1's own
    _mainWindow->_rxBandpassWindowSpin2->setEnabled(false);
    connect(_mainWindow->_rxBandpassWindowSpin2, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnRxBandpassWindowChanged2);
    PersistSpin(_mainWindow->_rxBandpassWindowSpin2, "rx2/bandpassWindowType");
    rx2Form->addRow("Bandpass Window:", BandpassWindowRow(_mainWindow->_rxBandpassWindowSpin2, rx2Tab));

    // RX2's own manual AGC parameter surface, 2026-09-17 - mirrors RX1's
    // own "AGC:"/"AGC (adv):" rows (attenAgcGroup above) exactly, minus
    // the Max Gain spinner (see _agcSlopeSpin2's own header remarks,
    // main_window.hpp, for why that one's deliberately skipped). Flat
    // form rows here rather than a GroupBox, matching this tab's own
    // existing style (Filter Position/Bandpass Window above).
    auto* agcRow2 = new QWidget(rx2Tab);
    auto* agcLayoutRx2 = new QHBoxLayout(agcRow2);
    agcLayoutRx2->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_agcSlopeSpin2 = new QSpinBox(rx2Tab);
    _mainWindow->_agcSlopeSpin2->setRange(0, 100);
    _mainWindow->_agcSlopeSpin2->setSuffix(" dB slope");
    _mainWindow->_agcSlopeSpin2->setValue(0); // matches RX1's own real default
    _mainWindow->_agcSlopeSpin2->setEnabled(false);
    connect(_mainWindow->_agcSlopeSpin2, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnAgcSettingsChanged2);
    PersistSpin(_mainWindow->_agcSlopeSpin2, "rx2/agcSlopeDb");
    agcLayoutRx2->addWidget(_mainWindow->_agcSlopeSpin2);
    _mainWindow->_agcHangThresholdSpin2 = new QSpinBox(rx2Tab);
    _mainWindow->_agcHangThresholdSpin2->setRange(0, 100);
    _mainWindow->_agcHangThresholdSpin2->setSuffix(" hang thr");
    _mainWindow->_agcHangThresholdSpin2->setValue(0); // matches RX1's own real default
    _mainWindow->_agcHangThresholdSpin2->setEnabled(false);
    connect(_mainWindow->_agcHangThresholdSpin2, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnAgcSettingsChanged2);
    PersistSpin(_mainWindow->_agcHangThresholdSpin2, "rx2/agcHangThreshold");
    agcLayoutRx2->addWidget(_mainWindow->_agcHangThresholdSpin2);
    rx2Form->addRow("AGC:", agcRow2);

    auto* agcAdvContainer2 = new QWidget(rx2Tab);
    auto* agcAdvVLayout2 = new QVBoxLayout(agcAdvContainer2);
    agcAdvVLayout2->setContentsMargins(0, 0, 0, 0);
    agcAdvVLayout2->setSpacing(4);
    auto* agcAdvRow2a = new QWidget(agcAdvContainer2);
    auto* agcAdvLayout2a = new QHBoxLayout(agcAdvRow2a);
    agcAdvLayout2a->setContentsMargins(0, 0, 0, 0);
    // AGC Threshold, kept always-enabled (not Connect-gated) - same "the
    // real, sole, currently-active AGC ceiling control" treatment RX1's
    // own _agcThresholdSpin gets.
    _mainWindow->_agcThresholdSpin2 = new QDoubleSpinBox(rx2Tab);
    _mainWindow->_agcThresholdSpin2->setRange(-140.0, 0.0);
    _mainWindow->_agcThresholdSpin2->setDecimals(1);
    _mainWindow->_agcThresholdSpin2->setSuffix(" dBFS thr");
    _mainWindow->_agcThresholdSpin2->setValue(-100.0); // matches RX1's own real default
    connect(_mainWindow->_agcThresholdSpin2, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnAgcSettingsChanged2);
    PersistDoubleSpin(_mainWindow->_agcThresholdSpin2, "rx2/agcThresholdDbfs");
    agcAdvLayout2a->addWidget(_mainWindow->_agcThresholdSpin2);
    _mainWindow->_agcDecaySpin2 = new QSpinBox(rx2Tab);
    _mainWindow->_agcDecaySpin2->setRange(0, 5000);
    _mainWindow->_agcDecaySpin2->setSuffix(" ms decay");
    _mainWindow->_agcDecaySpin2->setValue(250); // matches RX1's own real default
    _mainWindow->_agcDecaySpin2->setEnabled(false);
    connect(_mainWindow->_agcDecaySpin2, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnAgcSettingsChanged2);
    PersistSpin(_mainWindow->_agcDecaySpin2, "rx2/agcDecayMs");
    agcAdvLayout2a->addWidget(_mainWindow->_agcDecaySpin2);
    agcAdvVLayout2->addWidget(agcAdvRow2a);
    auto* agcAdvRow2b = new QWidget(agcAdvContainer2);
    auto* agcAdvLayout2b = new QHBoxLayout(agcAdvRow2b);
    agcAdvLayout2b->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_agcHangSpin2 = new QSpinBox(rx2Tab);
    _mainWindow->_agcHangSpin2->setRange(0, 5000);
    _mainWindow->_agcHangSpin2->setSuffix(" ms hang");
    _mainWindow->_agcHangSpin2->setValue(250); // matches RX1's own real default
    _mainWindow->_agcHangSpin2->setEnabled(false);
    connect(_mainWindow->_agcHangSpin2, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnAgcSettingsChanged2);
    PersistSpin(_mainWindow->_agcHangSpin2, "rx2/agcHangMs");
    agcAdvLayout2b->addWidget(_mainWindow->_agcHangSpin2);
    _mainWindow->_agcFixedGainSpin2 = new QSpinBox(rx2Tab);
    _mainWindow->_agcFixedGainSpin2->setRange(-20, 120);
    _mainWindow->_agcFixedGainSpin2->setSuffix(" dB fixed");
    _mainWindow->_agcFixedGainSpin2->setValue(20); // matches RX1's own real default
    _mainWindow->_agcFixedGainSpin2->setEnabled(false);
    connect(_mainWindow->_agcFixedGainSpin2, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnAgcSettingsChanged2);
    PersistSpin(_mainWindow->_agcFixedGainSpin2, "rx2/agcFixedGainDb");
    agcAdvLayout2b->addWidget(_mainWindow->_agcFixedGainSpin2);
    agcAdvVLayout2->addWidget(agcAdvRow2b);
    auto* agcAdvRow2c = new QWidget(agcAdvContainer2);
    auto* agcAdvLayout2c = new QHBoxLayout(agcAdvRow2c);
    agcAdvLayout2c->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_agcAttackSpin2 = new QSpinBox(rx2Tab);
    _mainWindow->_agcAttackSpin2->setRange(0, 100);
    _mainWindow->_agcAttackSpin2->setSuffix(" ms attack");
    _mainWindow->_agcAttackSpin2->setValue(1); // matches RX1's own real default
    _mainWindow->_agcAttackSpin2->setEnabled(false);
    connect(_mainWindow->_agcAttackSpin2, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnAgcSettingsChanged2);
    PersistSpin(_mainWindow->_agcAttackSpin2, "rx2/agcAttackMs");
    agcAdvLayout2c->addWidget(_mainWindow->_agcAttackSpin2);
    agcAdvVLayout2->addWidget(agcAdvRow2c);
    rx2Form->addRow("AGC (adv):", agcAdvContainer2);

    auto* nrRow1b = new QWidget(rx2Tab);
    auto* nrLayout1b = new QHBoxLayout(nrRow1b);
    nrLayout1b->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_nrTapsSpin2 = new QSpinBox(rx2Tab);
    _mainWindow->_nrTapsSpin2->setRange(1, 1024);
    _mainWindow->_nrTapsSpin2->setValue(64);
    _mainWindow->_nrTapsSpin2->setPrefix("Taps: ");
    _mainWindow->_nrTapsSpin2->setEnabled(false);
    connect(_mainWindow->_nrTapsSpin2, QOverload<int>::of(&QSpinBox::valueChanged), _mainWindow, &MainWindow::OnNrAnfValsSettingsChanged2);
    nrLayout1b->addWidget(_mainWindow->_nrTapsSpin2);
    _mainWindow->_nrDelaySpin2 = new QSpinBox(rx2Tab);
    _mainWindow->_nrDelaySpin2->setRange(1, 1023);
    _mainWindow->_nrDelaySpin2->setValue(16);
    _mainWindow->_nrDelaySpin2->setPrefix("Delay: ");
    _mainWindow->_nrDelaySpin2->setEnabled(false);
    connect(_mainWindow->_nrDelaySpin2, QOverload<int>::of(&QSpinBox::valueChanged), _mainWindow, &MainWindow::OnNrAnfValsSettingsChanged2);
    nrLayout1b->addWidget(_mainWindow->_nrDelaySpin2);
    rx2Form->addRow("NR Taps/Delay:", nrRow1b);

    auto* nrRow2b = new QWidget(rx2Tab);
    auto* nrLayout2b = new QHBoxLayout(nrRow2b);
    nrLayout2b->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_nrGainSpin2 = new QSpinBox(rx2Tab);
    _mainWindow->_nrGainSpin2->setRange(1, 1000);
    _mainWindow->_nrGainSpin2->setValue(100);
    _mainWindow->_nrGainSpin2->setPrefix("Gain: ");
    _mainWindow->_nrGainSpin2->setEnabled(false);
    connect(_mainWindow->_nrGainSpin2, QOverload<int>::of(&QSpinBox::valueChanged), _mainWindow, &MainWindow::OnNrAnfValsSettingsChanged2);
    nrLayout2b->addWidget(_mainWindow->_nrGainSpin2);
    _mainWindow->_nrLeakSpin2 = new QSpinBox(rx2Tab);
    _mainWindow->_nrLeakSpin2->setRange(1, 1000);
    _mainWindow->_nrLeakSpin2->setValue(100);
    _mainWindow->_nrLeakSpin2->setPrefix("Leak: ");
    _mainWindow->_nrLeakSpin2->setEnabled(false);
    connect(_mainWindow->_nrLeakSpin2, QOverload<int>::of(&QSpinBox::valueChanged), _mainWindow, &MainWindow::OnNrAnfValsSettingsChanged2);
    nrLayout2b->addWidget(_mainWindow->_nrLeakSpin2);
    rx2Form->addRow("NR Gain/Leak:", nrRow2b);

    auto* anfRow1b = new QWidget(rx2Tab);
    auto* anfLayout1b = new QHBoxLayout(anfRow1b);
    anfLayout1b->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_anfTapsSpin2 = new QSpinBox(rx2Tab);
    _mainWindow->_anfTapsSpin2->setRange(1, 1024);
    _mainWindow->_anfTapsSpin2->setValue(64);
    _mainWindow->_anfTapsSpin2->setPrefix("Taps: ");
    _mainWindow->_anfTapsSpin2->setEnabled(false);
    connect(_mainWindow->_anfTapsSpin2, QOverload<int>::of(&QSpinBox::valueChanged), _mainWindow, &MainWindow::OnNrAnfValsSettingsChanged2);
    anfLayout1b->addWidget(_mainWindow->_anfTapsSpin2);
    _mainWindow->_anfDelaySpin2 = new QSpinBox(rx2Tab);
    _mainWindow->_anfDelaySpin2->setRange(1, 1023);
    _mainWindow->_anfDelaySpin2->setValue(16);
    _mainWindow->_anfDelaySpin2->setPrefix("Delay: ");
    _mainWindow->_anfDelaySpin2->setEnabled(false);
    connect(_mainWindow->_anfDelaySpin2, QOverload<int>::of(&QSpinBox::valueChanged), _mainWindow, &MainWindow::OnNrAnfValsSettingsChanged2);
    anfLayout1b->addWidget(_mainWindow->_anfDelaySpin2);
    rx2Form->addRow("ANF Taps/Delay:", anfRow1b);

    auto* anfRow2b = new QWidget(rx2Tab);
    auto* anfLayout2b = new QHBoxLayout(anfRow2b);
    anfLayout2b->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_anfGainSpin2 = new QSpinBox(rx2Tab);
    _mainWindow->_anfGainSpin2->setRange(1, 1000);
    _mainWindow->_anfGainSpin2->setValue(100);
    _mainWindow->_anfGainSpin2->setPrefix("Gain: ");
    _mainWindow->_anfGainSpin2->setEnabled(false);
    connect(_mainWindow->_anfGainSpin2, QOverload<int>::of(&QSpinBox::valueChanged), _mainWindow, &MainWindow::OnNrAnfValsSettingsChanged2);
    anfLayout2b->addWidget(_mainWindow->_anfGainSpin2);
    _mainWindow->_anfLeakSpin2 = new QSpinBox(rx2Tab);
    _mainWindow->_anfLeakSpin2->setRange(1, 1000);
    _mainWindow->_anfLeakSpin2->setValue(100);
    _mainWindow->_anfLeakSpin2->setPrefix("Leak: ");
    _mainWindow->_anfLeakSpin2->setEnabled(false);
    connect(_mainWindow->_anfLeakSpin2, QOverload<int>::of(&QSpinBox::valueChanged), _mainWindow, &MainWindow::OnNrAnfValsSettingsChanged2);
    anfLayout2b->addWidget(_mainWindow->_anfLeakSpin2);
    rx2Form->addRow("ANF Gain/Leak:", anfRow2b);

    PersistSpin(_mainWindow->_nrTapsSpin2, "rx2/nrTaps");
    PersistSpin(_mainWindow->_nrDelaySpin2, "rx2/nrDelay");
    PersistSpin(_mainWindow->_nrGainSpin2, "rx2/nrGain");
    PersistSpin(_mainWindow->_nrLeakSpin2, "rx2/nrLeak");
    PersistSpin(_mainWindow->_anfTapsSpin2, "rx2/anfTaps");
    PersistSpin(_mainWindow->_anfDelaySpin2, "rx2/anfDelay");
    PersistSpin(_mainWindow->_anfGainSpin2, "rx2/anfGain");
    PersistSpin(_mainWindow->_anfLeakSpin2, "rx2/anfLeak");

    auto* nr2GainMethodRow2 = new QWidget(rx2Tab);
    auto* nr2GainMethodLayout2 = new QHBoxLayout(nr2GainMethodRow2);
    nr2GainMethodLayout2->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_nr2GainMethodLinearRadio2 = new QRadioButton("Linear", rx2Tab);
    _mainWindow->_nr2GainMethodLogRadio2 = new QRadioButton("Log", rx2Tab);
    _mainWindow->_nr2GainMethodGammaRadio2 = new QRadioButton("Gamma", rx2Tab);
    _mainWindow->_nr2GainMethodTrainedRadio2 = new QRadioButton("Trained", rx2Tab);
    for (auto* r : {_mainWindow->_nr2GainMethodLinearRadio2, _mainWindow->_nr2GainMethodLogRadio2,
                     _mainWindow->_nr2GainMethodGammaRadio2, _mainWindow->_nr2GainMethodTrainedRadio2}) {
        r->setEnabled(false);
        nr2GainMethodLayout2->addWidget(r);
    }
    {
        QSettings settings;
        _mainWindow->_nr2GainMethod2 = std::clamp(settings.value("rx2/nr2GainMethod", 2).toInt(), 0, 3);
    }
    switch (_mainWindow->_nr2GainMethod2) {
    case 0: _mainWindow->_nr2GainMethodLinearRadio2->setChecked(true); break;
    case 1: _mainWindow->_nr2GainMethodLogRadio2->setChecked(true); break;
    case 3: _mainWindow->_nr2GainMethodTrainedRadio2->setChecked(true); break;
    default: _mainWindow->_nr2GainMethodGammaRadio2->setChecked(true); break;
    }
    connect(_mainWindow->_nr2GainMethodLinearRadio2, &QRadioButton::toggled, _mainWindow, [this](bool checked) {
        if (!checked) return;
        _mainWindow->_nr2GainMethod2 = 0;
        QSettings().setValue("rx2/nr2GainMethod", 0);
        _mainWindow->OnNr2SettingsChanged2();
    });
    connect(_mainWindow->_nr2GainMethodLogRadio2, &QRadioButton::toggled, _mainWindow, [this](bool checked) {
        if (!checked) return;
        _mainWindow->_nr2GainMethod2 = 1;
        QSettings().setValue("rx2/nr2GainMethod", 1);
        _mainWindow->OnNr2SettingsChanged2();
    });
    connect(_mainWindow->_nr2GainMethodGammaRadio2, &QRadioButton::toggled, _mainWindow, [this](bool checked) {
        if (!checked) return;
        _mainWindow->_nr2GainMethod2 = 2;
        QSettings().setValue("rx2/nr2GainMethod", 2);
        _mainWindow->OnNr2SettingsChanged2();
    });
    connect(_mainWindow->_nr2GainMethodTrainedRadio2, &QRadioButton::toggled, _mainWindow, [this](bool checked) {
        if (!checked) return;
        _mainWindow->_nr2GainMethod2 = 3;
        QSettings().setValue("rx2/nr2GainMethod", 3);
        _mainWindow->OnNr2SettingsChanged2();
    });
    rx2Form->addRow("NR2 Gain Method:", nr2GainMethodRow2);

    auto* nr2NpeMethodRow2 = new QWidget(rx2Tab);
    auto* nr2NpeMethodLayout2 = new QHBoxLayout(nr2NpeMethodRow2);
    nr2NpeMethodLayout2->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_nr2NpeMethodOsmsRadio2 = new QRadioButton("OSMS", rx2Tab);
    _mainWindow->_nr2NpeMethodMmseRadio2 = new QRadioButton("MMSE", rx2Tab);
    _mainWindow->_nr2NpeMethodNstatRadio2 = new QRadioButton("NSTAT", rx2Tab);
    for (auto* r : {_mainWindow->_nr2NpeMethodOsmsRadio2, _mainWindow->_nr2NpeMethodMmseRadio2, _mainWindow->_nr2NpeMethodNstatRadio2}) {
        r->setEnabled(false);
        nr2NpeMethodLayout2->addWidget(r);
    }
    {
        QSettings settings;
        _mainWindow->_nr2NpeMethod2 = std::clamp(settings.value("rx2/nr2NpeMethod", 0).toInt(), 0, 2);
    }
    switch (_mainWindow->_nr2NpeMethod2) {
    case 1: _mainWindow->_nr2NpeMethodMmseRadio2->setChecked(true); break;
    case 2: _mainWindow->_nr2NpeMethodNstatRadio2->setChecked(true); break;
    default: _mainWindow->_nr2NpeMethodOsmsRadio2->setChecked(true); break;
    }
    connect(_mainWindow->_nr2NpeMethodOsmsRadio2, &QRadioButton::toggled, _mainWindow, [this](bool checked) {
        if (!checked) return;
        _mainWindow->_nr2NpeMethod2 = 0;
        QSettings().setValue("rx2/nr2NpeMethod", 0);
        _mainWindow->OnNr2SettingsChanged2();
    });
    connect(_mainWindow->_nr2NpeMethodMmseRadio2, &QRadioButton::toggled, _mainWindow, [this](bool checked) {
        if (!checked) return;
        _mainWindow->_nr2NpeMethod2 = 1;
        QSettings().setValue("rx2/nr2NpeMethod", 1);
        _mainWindow->OnNr2SettingsChanged2();
    });
    connect(_mainWindow->_nr2NpeMethodNstatRadio2, &QRadioButton::toggled, _mainWindow, [this](bool checked) {
        if (!checked) return;
        _mainWindow->_nr2NpeMethod2 = 2;
        QSettings().setValue("rx2/nr2NpeMethod", 2);
        _mainWindow->OnNr2SettingsChanged2();
    });
    rx2Form->addRow("NR2 NPE Method:", nr2NpeMethodRow2);

    _mainWindow->_nr2AeFilterCheck2 = new QCheckBox("AE Filter", rx2Tab);
    _mainWindow->_nr2AeFilterCheck2->setEnabled(false);
    connect(_mainWindow->_nr2AeFilterCheck2, &QCheckBox::toggled, _mainWindow, &MainWindow::OnNr2SettingsChanged2);
    PersistCheck(_mainWindow->_nr2AeFilterCheck2, "rx2/nr2AeFilterEnabled");
    // matches RX1's real live default; only when nothing is saved
    if (!QSettings().contains("rx2/nr2AeFilterEnabled")) _mainWindow->_nr2AeFilterCheck2->setChecked(true);
    rx2Form->addRow("NR2 Artifact Elim.:", _mainWindow->_nr2AeFilterCheck2);

    {   // NR2 artifact eliminator tuning (WDSP's own figures to start with)
        auto* row = new QWidget(rx2Tab);
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        const auto spin = [this, rowLayout, parent = rx2Tab](QDoubleSpinBox*& member, double low, double high, double step, int decimals,
                                                       double value, const char* label, const char* key) {
            member = new QDoubleSpinBox(parent);
            member->setRange(low, high);
            member->setSingleStep(step);
            member->setDecimals(decimals);
            member->setValue(value);
            member->setPrefix(label);
            member->setEnabled(false);
            connect(member, QOverload<double>::of(&QDoubleSpinBox::valueChanged), _mainWindow, &MainWindow::OnNr2SettingsChanged2);
            rowLayout->addWidget(member);
            PersistDoubleSpin(member, key);
        };
        spin(_mainWindow->_nr2AeThresholdSpin2, 0.05, 1.0, 0.05, 2, 0.75, "Threshold: ", "rx2/nr2AeThreshold");
        spin(_mainWindow->_nr2AeReachSpin2, 0.0, 60.0, 1.0, 0, 20.0, "Reach: ", "rx2/nr2AeReach");
        rx2Form->addRow("NR2 Artifact Tuning:", row);
    }

    _mainWindow->_nr2PostAgcCheck2 = new QCheckBox("NR2 Post-AGC", rx2Tab);
    _mainWindow->_nr2PostAgcCheck2->setEnabled(false);
    connect(_mainWindow->_nr2PostAgcCheck2, &QCheckBox::toggled, _mainWindow, &MainWindow::OnNr2SettingsChanged2);
    PersistCheck(_mainWindow->_nr2PostAgcCheck2, "rx2/nr2PostAgc");
    rx2Form->addRow("NR2 Position:", _mainWindow->_nr2PostAgcCheck2);
    _mainWindow->_nrAgcAllowCheck2 = new QCheckBox("Allow for AGC", rx2Tab);
    _mainWindow->_nrAgcAllowCheck2->setChecked(true);
    connect(_mainWindow->_nrAgcAllowCheck2, &QCheckBox::toggled, _mainWindow, &MainWindow::OnNr2SettingsChanged2);
    PersistCheck(_mainWindow->_nrAgcAllowCheck2, "rx2/nrAgcAllow");
    rx2Form->addRow("NR2 and NNR:", _mainWindow->_nrAgcAllowCheck2);

    auto* nr2PostProcRow1b = new QWidget(rx2Tab);
    auto* nr2PostProcLayout1b = new QHBoxLayout(nr2PostProcRow1b);
    nr2PostProcLayout1b->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_nr2PostProcCheck2 = new QCheckBox("Noise Post Proc", rx2Tab);
    _mainWindow->_nr2PostProcCheck2->setEnabled(false);
    connect(_mainWindow->_nr2PostProcCheck2, &QCheckBox::toggled, _mainWindow, &MainWindow::OnNr2SettingsChanged2);
    nr2PostProcLayout1b->addWidget(_mainWindow->_nr2PostProcCheck2);
    rx2Form->addRow("NR2 Post-Proc:", nr2PostProcRow1b);

    auto* nr2PostProcRow2b = new QWidget(rx2Tab);
    auto* nr2PostProcLayout2b = new QHBoxLayout(nr2PostProcRow2b);
    nr2PostProcLayout2b->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_nr2PostProcLevelSpin2 = new QDoubleSpinBox(rx2Tab);
    _mainWindow->_nr2PostProcLevelSpin2->setRange(0.0, 100.0);
    _mainWindow->_nr2PostProcLevelSpin2->setDecimals(1);
    _mainWindow->_nr2PostProcLevelSpin2->setValue(15.0);
    _mainWindow->_nr2PostProcLevelSpin2->setPrefix("Level: ");
    _mainWindow->_nr2PostProcLevelSpin2->setEnabled(false);
    connect(_mainWindow->_nr2PostProcLevelSpin2, QOverload<double>::of(&QDoubleSpinBox::valueChanged), _mainWindow, &MainWindow::OnNr2SettingsChanged2);
    nr2PostProcLayout2b->addWidget(_mainWindow->_nr2PostProcLevelSpin2);
    _mainWindow->_nr2PostProcFactorSpin2 = new QDoubleSpinBox(rx2Tab);
    _mainWindow->_nr2PostProcFactorSpin2->setRange(0.0, 100.0);
    _mainWindow->_nr2PostProcFactorSpin2->setDecimals(1);
    _mainWindow->_nr2PostProcFactorSpin2->setValue(15.0);
    _mainWindow->_nr2PostProcFactorSpin2->setPrefix("Factor: ");
    _mainWindow->_nr2PostProcFactorSpin2->setEnabled(false);
    connect(_mainWindow->_nr2PostProcFactorSpin2, QOverload<double>::of(&QDoubleSpinBox::valueChanged), _mainWindow, &MainWindow::OnNr2SettingsChanged2);
    nr2PostProcLayout2b->addWidget(_mainWindow->_nr2PostProcFactorSpin2);
    rx2Form->addRow("NR2 Post-Proc Level/Factor:", nr2PostProcRow2b);

    auto* nr2PostProcRow3b = new QWidget(rx2Tab);
    auto* nr2PostProcLayout3b = new QHBoxLayout(nr2PostProcRow3b);
    nr2PostProcLayout3b->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_nr2PostProcRateSpin2 = new QDoubleSpinBox(rx2Tab);
    _mainWindow->_nr2PostProcRateSpin2->setRange(0.0, 100.0);
    _mainWindow->_nr2PostProcRateSpin2->setDecimals(1);
    _mainWindow->_nr2PostProcRateSpin2->setValue(5.0);
    _mainWindow->_nr2PostProcRateSpin2->setPrefix("Rate: ");
    _mainWindow->_nr2PostProcRateSpin2->setEnabled(false);
    connect(_mainWindow->_nr2PostProcRateSpin2, QOverload<double>::of(&QDoubleSpinBox::valueChanged), _mainWindow, &MainWindow::OnNr2SettingsChanged2);
    nr2PostProcLayout3b->addWidget(_mainWindow->_nr2PostProcRateSpin2);
    _mainWindow->_nr2PostProcTaperSpin2 = new QSpinBox(rx2Tab);
    _mainWindow->_nr2PostProcTaperSpin2->setRange(0, 100);
    _mainWindow->_nr2PostProcTaperSpin2->setValue(12);
    _mainWindow->_nr2PostProcTaperSpin2->setPrefix("Taper: ");
    _mainWindow->_nr2PostProcTaperSpin2->setEnabled(false);
    connect(_mainWindow->_nr2PostProcTaperSpin2, QOverload<int>::of(&QSpinBox::valueChanged), _mainWindow, &MainWindow::OnNr2SettingsChanged2);
    nr2PostProcLayout3b->addWidget(_mainWindow->_nr2PostProcTaperSpin2);
    rx2Form->addRow("NR2 Post-Proc Rate/Taper:", nr2PostProcRow3b);

    PersistCheck(_mainWindow->_nr2PostProcCheck2, "rx2/nr2PostProcEnabled");
    if (!QSettings().contains("rx2/nr2PostProcEnabled")) _mainWindow->_nr2PostProcCheck2->setChecked(true);
    PersistDoubleSpin(_mainWindow->_nr2PostProcLevelSpin2, "rx2/nr2PostProcLevel");
    PersistDoubleSpin(_mainWindow->_nr2PostProcFactorSpin2, "rx2/nr2PostProcFactor");
    PersistDoubleSpin(_mainWindow->_nr2PostProcRateSpin2, "rx2/nr2PostProcRate");
    PersistSpin(_mainWindow->_nr2PostProcTaperSpin2, "rx2/nr2PostProcTaper");

    auto* nr2TrainRow2 = new QWidget(rx2Tab);
    auto* nr2TrainLayout2 = new QHBoxLayout(nr2TrainRow2);
    nr2TrainLayout2->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_nr2TrainT1Spin2 = new QDoubleSpinBox(rx2Tab);
    _mainWindow->_nr2TrainT1Spin2->setRange(-5.0, 5.0);
    _mainWindow->_nr2TrainT1Spin2->setDecimals(1);
    _mainWindow->_nr2TrainT1Spin2->setValue(-0.5);
    _mainWindow->_nr2TrainT1Spin2->setPrefix("T1: ");
    _mainWindow->_nr2TrainT1Spin2->setEnabled(false);
    connect(_mainWindow->_nr2TrainT1Spin2, QOverload<double>::of(&QDoubleSpinBox::valueChanged), _mainWindow, &MainWindow::OnNr2SettingsChanged2);
    nr2TrainLayout2->addWidget(_mainWindow->_nr2TrainT1Spin2);
    _mainWindow->_nr2TrainT2Spin2 = new QDoubleSpinBox(rx2Tab);
    _mainWindow->_nr2TrainT2Spin2->setRange(0.02, 0.30);
    _mainWindow->_nr2TrainT2Spin2->setDecimals(2);
    _mainWindow->_nr2TrainT2Spin2->setValue(0.20);
    _mainWindow->_nr2TrainT2Spin2->setPrefix("T2: ");
    _mainWindow->_nr2TrainT2Spin2->setEnabled(false);
    connect(_mainWindow->_nr2TrainT2Spin2, QOverload<double>::of(&QDoubleSpinBox::valueChanged), _mainWindow, &MainWindow::OnNr2SettingsChanged2);
    nr2TrainLayout2->addWidget(_mainWindow->_nr2TrainT2Spin2);
    rx2Form->addRow("NR2 Trained T1/T2:", nr2TrainRow2);
    PersistDoubleSpin(_mainWindow->_nr2TrainT1Spin2, "rx2/nr2TrainT1");
    PersistDoubleSpin(_mainWindow->_nr2TrainT2Spin2, "rx2/nr2TrainT2");

    AddVoiceNoiseRow(rx2Tab, rx2Form, /*rx2=*/true);
    AddNnrRows(rx2Tab, rx2Form, /*rx2=*/true); // NNR (WDSP 2.10), RX2's own
    AddExpertDspRows(rx2Tab, rx2Form, /*rx2=*/true);
    ShowNoiseControlsAsDials(rx2Form, /*rx2=*/true);

    // FM Squelch + Matched CW filter (RX2 mirror), 2026-09-18 - reverses
    // the 2026-08-14 "RX1 only, RX2's own scope is deliberately trimmed"
    // precedent (see BuildRxTab's own RX1 fmSquelchRow/matchedCwRow above)
    // as part of tonight's full RX1/RX2 symmetry pass. Same widgets/
    // ranges/defaults, targeting OnFmSquelchSettingsChanged2/
    // OnMatchedCwFilterSettingsChanged2 instead.
    auto* fmSquelchRow2 = new QWidget(rx2Tab);
    auto* fmSquelchLayout2 = new QHBoxLayout(fmSquelchRow2);
    fmSquelchLayout2->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_fmSquelchEnabledCheck2 = new QCheckBox("Enable", rx2Tab);
    _mainWindow->_fmSquelchEnabledCheck2->setEnabled(false);
    connect(_mainWindow->_fmSquelchEnabledCheck2, &QCheckBox::toggled, _mainWindow, &MainWindow::OnFmSquelchSettingsChanged2);
    PersistCheck(_mainWindow->_fmSquelchEnabledCheck2, "rx2/fmSquelchEnabled");
    fmSquelchLayout2->addWidget(_mainWindow->_fmSquelchEnabledCheck2);
    _mainWindow->_fmSquelchThresholdSpin2 = new QDoubleSpinBox(rx2Tab);
    _mainWindow->_fmSquelchThresholdSpin2->setRange(0.0, 1.0);
    _mainWindow->_fmSquelchThresholdSpin2->setSingleStep(0.05);
    _mainWindow->_fmSquelchThresholdSpin2->setValue(0.75); // matches RX1's own real WDSP construction default
    _mainWindow->_fmSquelchThresholdSpin2->setEnabled(false);
    connect(_mainWindow->_fmSquelchThresholdSpin2, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnFmSquelchSettingsChanged2);
    PersistDoubleSpin(_mainWindow->_fmSquelchThresholdSpin2, "rx2/fmSquelchThreshold");
    fmSquelchLayout2->addWidget(_mainWindow->_fmSquelchThresholdSpin2);
    rx2Form->addRow("FM Squelch:", fmSquelchRow2);

    auto* matchedCwRow2 = new QWidget(rx2Tab);
    auto* matchedCwLayout2 = new QHBoxLayout(matchedCwRow2);
    matchedCwLayout2->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_matchedCwFilterEnabledCheck2 = new QCheckBox("Enable", rx2Tab);
    _mainWindow->_matchedCwFilterEnabledCheck2->setEnabled(false);
    connect(_mainWindow->_matchedCwFilterEnabledCheck2, &QCheckBox::toggled, _mainWindow, &MainWindow::OnMatchedCwFilterSettingsChanged2);
    PersistCheck(_mainWindow->_matchedCwFilterEnabledCheck2, "rx2/matchedCwEnabled");
    matchedCwLayout2->addWidget(_mainWindow->_matchedCwFilterEnabledCheck2);
    _mainWindow->_cwPeakTypeCombo2 = MakeCwPeakTypeCombo(rx2Tab);
    connect(_mainWindow->_cwPeakTypeCombo2, &QComboBox::currentIndexChanged, _mainWindow, &MainWindow::OnMatchedCwFilterSettingsChanged2);
    PersistComboData(_mainWindow->_cwPeakTypeCombo2, "rx2/cwPeakType");
    matchedCwLayout2->addWidget(_mainWindow->_cwPeakTypeCombo2);
    _mainWindow->_matchedCwFilterCenterSpin2 = new QSpinBox(rx2Tab);
    _mainWindow->_matchedCwFilterCenterSpin2->setRange(200, 2000);
    _mainWindow->_matchedCwFilterCenterSpin2->setSuffix(" Hz center");
    _mainWindow->_matchedCwFilterCenterSpin2->setValue(600); // matches RX1's own real WDSP construction default - standard CW sidetone pitch
    _mainWindow->_matchedCwFilterCenterSpin2->setEnabled(false);
    connect(_mainWindow->_matchedCwFilterCenterSpin2, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnMatchedCwFilterSettingsChanged2);
    PersistSpin(_mainWindow->_matchedCwFilterCenterSpin2, "rx2/matchedCwCenterHz");
    matchedCwLayout2->addWidget(_mainWindow->_matchedCwFilterCenterSpin2);
    _mainWindow->_matchedCwFilterBandwidthSpin2 = new QSpinBox(rx2Tab);
    _mainWindow->_matchedCwFilterBandwidthSpin2->setRange(20, 500);
    _mainWindow->_matchedCwFilterBandwidthSpin2->setSuffix(" Hz wide");
    _mainWindow->_matchedCwFilterBandwidthSpin2->setValue(100); // matches RX1's own real WDSP construction default
    _mainWindow->_matchedCwFilterBandwidthSpin2->setEnabled(false);
    connect(_mainWindow->_matchedCwFilterBandwidthSpin2, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnMatchedCwFilterSettingsChanged2);
    PersistSpin(_mainWindow->_matchedCwFilterBandwidthSpin2, "rx2/matchedCwBandwidthHz");
    matchedCwLayout2->addWidget(_mainWindow->_matchedCwFilterBandwidthSpin2);
    _mainWindow->_matchedCwFilterGainSpin2 = new QDoubleSpinBox(rx2Tab);
    _mainWindow->_matchedCwFilterGainSpin2->setRange(0.0, 10.0);
    _mainWindow->_matchedCwFilterGainSpin2->setSuffix(" gain");
    _mainWindow->_matchedCwFilterGainSpin2->setValue(2.0); // matches RX1's own real WDSP construction default
    _mainWindow->_matchedCwFilterGainSpin2->setEnabled(false);
    connect(_mainWindow->_matchedCwFilterGainSpin2, QOverload<double>::of(&QDoubleSpinBox::valueChanged), _mainWindow, &MainWindow::OnMatchedCwFilterSettingsChanged2);
    PersistDoubleSpin(_mainWindow->_matchedCwFilterGainSpin2, "rx2/matchedCwGain");
    matchedCwLayout2->addWidget(_mainWindow->_matchedCwFilterGainSpin2);
    rx2Form->addRow("CW Peak Filter:", matchedCwRow2);

    // FM demod completion (RX2 mirror), 2026-09-18 - same reversal as just
    // above, mirroring BuildRxTab's own RX1 ctcssToneRow/fmLimiterRow/
    // fmAudioFilterRow/_fmDeviationSpin. No RX2 equivalent of CB FM
    // Settings - see _fmDeviationSpin2's own header remarks (main_window.
    // hpp) for why that toggle stays RX1/TX-scoped.
    auto* ctcssToneRow2 = new QWidget(rx2Tab);
    auto* ctcssToneLayout2 = new QHBoxLayout(ctcssToneRow2);
    ctcssToneLayout2->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_ctcssToneFilterEnabledCheck2 = new QCheckBox("Enable", rx2Tab);
    _mainWindow->_ctcssToneFilterEnabledCheck2->setChecked(true); // matches RX1's own real WDSP construction default (RXA.c create_fmd's own sntch_run=1)
    _mainWindow->_ctcssToneFilterEnabledCheck2->setEnabled(false);
    connect(_mainWindow->_ctcssToneFilterEnabledCheck2, &QCheckBox::toggled, _mainWindow, &MainWindow::OnFmDemodSettingsChanged2);
    ctcssToneLayout2->addWidget(_mainWindow->_ctcssToneFilterEnabledCheck2);
    _mainWindow->_ctcssToneFilterFreqSpin2 = new QDoubleSpinBox(rx2Tab);
    _mainWindow->_ctcssToneFilterFreqSpin2->setRange(60.0, 260.0);
    _mainWindow->_ctcssToneFilterFreqSpin2->setSuffix(" Hz");
    _mainWindow->_ctcssToneFilterFreqSpin2->setValue(254.1); // matches RX1's own real WDSP construction default (RXA.c create_fmd)
    _mainWindow->_ctcssToneFilterFreqSpin2->setEnabled(false);
    connect(_mainWindow->_ctcssToneFilterFreqSpin2, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnFmDemodSettingsChanged2);
    ctcssToneLayout2->addWidget(_mainWindow->_ctcssToneFilterFreqSpin2);
    rx2Form->addRow("CTCSS Tone Filter:", ctcssToneRow2);

    auto* fmLimiterRow2 = new QWidget(rx2Tab);
    auto* fmLimiterLayout2 = new QHBoxLayout(fmLimiterRow2);
    fmLimiterLayout2->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_fmLimiterEnabledCheck2 = new QCheckBox("Enable", rx2Tab);
    _mainWindow->_fmLimiterEnabledCheck2->setEnabled(false);
    connect(_mainWindow->_fmLimiterEnabledCheck2, &QCheckBox::toggled, _mainWindow, &MainWindow::OnFmDemodSettingsChanged2);
    fmLimiterLayout2->addWidget(_mainWindow->_fmLimiterEnabledCheck2);
    _mainWindow->_fmLimiterGainSpin2 = new QDoubleSpinBox(rx2Tab);
    _mainWindow->_fmLimiterGainSpin2->setRange(-20.0, 20.0);
    _mainWindow->_fmLimiterGainSpin2->setSuffix(" dB");
    _mainWindow->_fmLimiterGainSpin2->setValue(0.0);
    _mainWindow->_fmLimiterGainSpin2->setEnabled(false);
    connect(_mainWindow->_fmLimiterGainSpin2, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnFmDemodSettingsChanged2);
    fmLimiterLayout2->addWidget(_mainWindow->_fmLimiterGainSpin2);
    rx2Form->addRow("FM Limiter:", fmLimiterRow2);

    auto* fmAudioFilterRow2 = new QWidget(rx2Tab);
    auto* fmAudioFilterLayout2 = new QHBoxLayout(fmAudioFilterRow2);
    fmAudioFilterLayout2->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_fmAudioFilterLowSpin2 = new QSpinBox(rx2Tab);
    _mainWindow->_fmAudioFilterLowSpin2->setRange(50, 2000);
    _mainWindow->_fmAudioFilterLowSpin2->setSuffix(" Hz low");
    _mainWindow->_fmAudioFilterLowSpin2->setValue(300); // matches RX1's own real WDSP construction default
    _mainWindow->_fmAudioFilterLowSpin2->setEnabled(false);
    connect(_mainWindow->_fmAudioFilterLowSpin2, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnFmDemodSettingsChanged2);
    fmAudioFilterLayout2->addWidget(_mainWindow->_fmAudioFilterLowSpin2);
    _mainWindow->_fmAudioFilterHighSpin2 = new QSpinBox(rx2Tab);
    _mainWindow->_fmAudioFilterHighSpin2->setRange(1000, 6000);
    _mainWindow->_fmAudioFilterHighSpin2->setSuffix(" Hz high");
    _mainWindow->_fmAudioFilterHighSpin2->setValue(3000); // matches RX1's own real WDSP construction default
    _mainWindow->_fmAudioFilterHighSpin2->setEnabled(false);
    connect(_mainWindow->_fmAudioFilterHighSpin2, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnFmDemodSettingsChanged2);
    fmAudioFilterLayout2->addWidget(_mainWindow->_fmAudioFilterHighSpin2);
    connect(_mainWindow->_fmAudioFilterLowSpin2, &QSpinBox::valueChanged, _mainWindow, [mw = _mainWindow](int lo) {
        if (lo >= mw->_fmAudioFilterHighSpin2->value()) mw->_fmAudioFilterHighSpin2->setValue(lo + 1);
    });
    connect(_mainWindow->_fmAudioFilterHighSpin2, &QSpinBox::valueChanged, _mainWindow, [mw = _mainWindow](int hi) {
        if (hi <= mw->_fmAudioFilterLowSpin2->value()) mw->_fmAudioFilterLowSpin2->setValue(hi - 1);
    });
    rx2Form->addRow("FM Audio Filter:", fmAudioFilterRow2);

    _mainWindow->_fmDeviationSpin2 = new QSpinBox(rx2Tab);
    _mainWindow->_fmDeviationSpin2->setRange(1000, 15000);
    _mainWindow->_fmDeviationSpin2->setSuffix(" Hz");
    _mainWindow->_fmDeviationSpin2->setValue(5000); // matches RX1's own real WDSP construction default, standard ham NBFM
    _mainWindow->_fmDeviationSpin2->setEnabled(false);
    connect(_mainWindow->_fmDeviationSpin2, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnFmDemodSettingsChanged2);
    rx2Form->addRow("FM Deviation:", _mainWindow->_fmDeviationSpin2);

    PersistCheck(_mainWindow->_ctcssToneFilterEnabledCheck2, "rx2/ctcssToneFilterEnabled");
    PersistDoubleSpin(_mainWindow->_ctcssToneFilterFreqSpin2, "rx2/ctcssToneFilterFreqHz");
    PersistCheck(_mainWindow->_fmLimiterEnabledCheck2, "rx2/fmLimiterEnabled");
    PersistDoubleSpin(_mainWindow->_fmLimiterGainSpin2, "rx2/fmLimiterGainDb");
    PersistSpin(_mainWindow->_fmAudioFilterLowSpin2, "rx2/fmAudioFilterLowHz");
    PersistSpin(_mainWindow->_fmAudioFilterHighSpin2, "rx2/fmAudioFilterHighHz");
    PersistSpin(_mainWindow->_fmDeviationSpin2, "rx2/fmDeviationHz");

    // Multi-peak (RTTY mark/space) filter (RX2 mirror), 2026-09-18 - same
    // reversal as above, mirroring BuildRxTab's own RX1 multiPeakRow/
    // _multiPeakCwApfModeCheck.
    auto* multiPeakRow2 = new QWidget(rx2Tab);
    auto* multiPeakLayout2 = new QHBoxLayout(multiPeakRow2);
    multiPeakLayout2->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_multiPeakEnabledCheck2 = new QCheckBox("Enable", rx2Tab);
    _mainWindow->_multiPeakEnabledCheck2->setEnabled(false);
    connect(_mainWindow->_multiPeakEnabledCheck2, &QCheckBox::toggled, _mainWindow, &MainWindow::OnMultiPeakSettingsChanged2);
    multiPeakLayout2->addWidget(_mainWindow->_multiPeakEnabledCheck2);
    _mainWindow->_multiPeakMarkFreqSpin2 = new QSpinBox(rx2Tab);
    _mainWindow->_multiPeakMarkFreqSpin2->setRange(300, 4000);
    _mainWindow->_multiPeakMarkFreqSpin2->setSuffix(" Hz mark");
    _mainWindow->_multiPeakMarkFreqSpin2->setValue(2125); // matches RX1's own real WDSP construction default - standard RTTY mark tone
    _mainWindow->_multiPeakMarkFreqSpin2->setEnabled(false);
    connect(_mainWindow->_multiPeakMarkFreqSpin2, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnMultiPeakSettingsChanged2);
    multiPeakLayout2->addWidget(_mainWindow->_multiPeakMarkFreqSpin2);
    _mainWindow->_multiPeakSpaceFreqSpin2 = new QSpinBox(rx2Tab);
    _mainWindow->_multiPeakSpaceFreqSpin2->setRange(300, 4000);
    _mainWindow->_multiPeakSpaceFreqSpin2->setSuffix(" Hz space");
    _mainWindow->_multiPeakSpaceFreqSpin2->setValue(2295); // matches RX1's own real WDSP construction default - standard RTTY space tone (170Hz shift from mark)
    _mainWindow->_multiPeakSpaceFreqSpin2->setEnabled(false);
    connect(_mainWindow->_multiPeakSpaceFreqSpin2, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnMultiPeakSettingsChanged2);
    multiPeakLayout2->addWidget(_mainWindow->_multiPeakSpaceFreqSpin2);
    _mainWindow->_multiPeakBandwidthSpin2 = new QSpinBox(rx2Tab);
    _mainWindow->_multiPeakBandwidthSpin2->setRange(10, 500);
    _mainWindow->_multiPeakBandwidthSpin2->setSuffix(" Hz wide");
    _mainWindow->_multiPeakBandwidthSpin2->setValue(75); // matches RX1's own real WDSP construction default, both peaks
    _mainWindow->_multiPeakBandwidthSpin2->setEnabled(false);
    connect(_mainWindow->_multiPeakBandwidthSpin2, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnMultiPeakSettingsChanged2);
    multiPeakLayout2->addWidget(_mainWindow->_multiPeakBandwidthSpin2);
    rx2Form->addRow("Multi-Peak (RTTY):", multiPeakRow2);

    _mainWindow->_multiPeakCwApfModeCheck2 = new QCheckBox(
        "CW APF Mode (single peak - use \"mark\" freq as CW pitch)", rx2Tab);
    _mainWindow->_multiPeakCwApfModeCheck2->setEnabled(false);
    connect(_mainWindow->_multiPeakCwApfModeCheck2, &QCheckBox::toggled, _mainWindow, &MainWindow::OnMultiPeakSettingsChanged2);
    rx2Form->addRow("", _mainWindow->_multiPeakCwApfModeCheck2);

    PersistCheck(_mainWindow->_multiPeakEnabledCheck2, "rx2/multiPeakEnabled");
    PersistSpin(_mainWindow->_multiPeakMarkFreqSpin2, "rx2/multiPeakMarkHz");
    PersistSpin(_mainWindow->_multiPeakSpaceFreqSpin2, "rx2/multiPeakSpaceHz");
    PersistSpin(_mainWindow->_multiPeakBandwidthSpin2, "rx2/multiPeakBandwidthHz");
    PersistCheck(_mainWindow->_multiPeakCwApfModeCheck2, "rx2/multiPeakCwApfMode");

    // Binaural/Pan (RX2 mirror), 2026-09-18 - same reversal as above,
    // mirroring BuildRxTab's own RX1 binauralRow. Still real-but-inert on
    // RX2 too - see _binauralEnabledCheck2's own header remarks (main_
    // window.hpp).
    auto* binauralRow2 = new QWidget(rx2Tab);
    auto* binauralLayout2 = new QHBoxLayout(binauralRow2);
    binauralLayout2->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_binauralEnabledCheck2 = new QCheckBox("Enable", rx2Tab);
    _mainWindow->_binauralEnabledCheck2->setEnabled(false);
    connect(_mainWindow->_binauralEnabledCheck2, &QCheckBox::toggled, _mainWindow, &MainWindow::OnBinauralSettingsChanged2);
    binauralLayout2->addWidget(_mainWindow->_binauralEnabledCheck2);
    _mainWindow->_audioPanSpin2 = new QDoubleSpinBox(rx2Tab);
    _mainWindow->_audioPanSpin2->setRange(0.0, 1.0);
    _mainWindow->_audioPanSpin2->setSingleStep(0.05);
    _mainWindow->_audioPanSpin2->setValue(0.5); // centered
    _mainWindow->_audioPanSpin2->setEnabled(false);
    connect(_mainWindow->_audioPanSpin2, &QDoubleSpinBox::valueChanged, _mainWindow, &MainWindow::OnBinauralSettingsChanged2);
    binauralLayout2->addWidget(_mainWindow->_audioPanSpin2);
    rx2Form->addRow("Binaural:", binauralRow2);

    PersistCheck(_mainWindow->_binauralEnabledCheck2, "rx2/binauralEnabled");
    PersistDoubleSpin(_mainWindow->_audioPanSpin2, "rx2/audioPan");

    // Scrollable, 2026-08-28 - same real usability fix as the RX tab's own
    // remarks just above.
    ShowReceiverControlsAsDials(rx2Form, rx2Form, rx2Form, /*rx2=*/true);
    auto* rx2Scroll = new QScrollArea(tabs);
    rx2Tab->setMaximumWidth(780);
    rx2Scroll->setWidget(rx2Tab);
    rx2Scroll->setWidgetResizable(true);
    tabs->addTab(rx2Scroll, "RX2");
}

// External Devices tab, 2026-09-10 - merges what used to be 3 separate
// tabs (Antenna Switch/Amplifier/ATR-1000, see this file's own git
// history for each one's original BuildXxxTab), part of this session's
// menu/tab tidy-up (user: "menu and control tabs tidy up so everything
// flows and make things easier and quicker to find and use"). All three
// shared an identical "opt-in accessory, Show-panel checkbox" shape and
// were each under 60 lines - three near-empty tabs a user had to already
// know to check separately, flagged during the tidy-up inventory pass.
// Each sub-section below is verbatim the same construction/wiring/
// persistence logic its own original BuildXxxTab had - only the
// container each field's own form layout attaches to changed (a
// QGroupBox here instead of the whole tab widget), plus a couple of
// local variable names (`settings`/`showPanelCheck`) uniquified now that
// all three live in one function scope instead of three separate ones.
void SettingsWindow::BuildExternalDevicesTab(QTabWidget* tabs) {
    auto* devicesTab = new QWidget(tabs);
    auto* devicesLayout = new QVBoxLayout(devicesTab);

    // Antenna Switch / Amplifier / ATR-1000 sit side by side in one row (2026-09-22, user ask) instead of stacked -
    // all three are the same small "opt-in accessory" shape, so a row reads as one group at a glance.
    auto* topRow = new QWidget(devicesTab);
    topRow->setObjectName("accessoryRow"); // exempts it from the generic single-column max-width cap below - it holds 3 side-by-side panels, not one narrow form
    auto* topRowLayout = new QHBoxLayout(topRow);
    topRowLayout->setContentsMargins(0, 0, 0, 0);
    topRowLayout->setSpacing(24);

    // --- Antenna Switch ---
    auto* antennaGroup = new QGroupBox("Antenna Switch", devicesTab);
    antennaGroup->setMinimumWidth(320); // wide enough that "Show Antenna Switch panel" and the IP field don't crowd
    auto* antennaSetupForm = new QFormLayout(antennaGroup);
    {
        const QMargins m = antennaSetupForm->contentsMargins();
        antennaSetupForm->setContentsMargins(m.left(), m.top() + 10, m.right(), m.bottom());
    }
    auto* antennaIntro = new QLabel(
        "For a specific DIY ESP32-based antenna switch (plain WebSocket, JSON messages) - not a generic "
        "commercial switch. Optional: only connect if you actually have one; everything else in this app "
        "works without it.",
        antennaGroup);
    antennaIntro->setWordWrap(true);
    antennaSetupForm->addRow(antennaIntro);
    _mainWindow->_antennaSwitchIpEdit = new QLineEdit(antennaGroup);
    _mainWindow->_antennaSwitchIpEdit->setPlaceholderText("192.168.0.50");
    {
        QSettings antennaSettings;
        _mainWindow->_antennaSwitchIpEdit->setText(antennaSettings.value("antennaSwitch/ip", "").toString());
    }
    connect(_mainWindow->_antennaSwitchIpEdit, &QLineEdit::textChanged, _mainWindow, [](const QString& text) {
        QSettings().setValue("antennaSwitch/ip", text);
    });
    antennaSetupForm->addRow("IP:", _mainWindow->_antennaSwitchIpEdit);
    _mainWindow->_antennaSwitchConnectButton = new QPushButton("Connect", antennaGroup);
    connect(_mainWindow->_antennaSwitchConnectButton, &QPushButton::clicked, _mainWindow, &MainWindow::OnAntennaSwitchConnectClicked);
    antennaSetupForm->addRow(_mainWindow->_antennaSwitchConnectButton);

    // One "Show <device> panel" tick box: saves the choice, keeps Windows and Startup in step, shows or hides the panel (created on first use),
    // runs the device's own extra step, and refuses to open a panel whose optional hardware was not installed (it unticks itself and says why).
    auto makePanelToggle = [this](QCheckBox* check, const QString& startupName, const char* shownKey, hl2::gui::OptionalDevice device,
                                  std::function<QWidget*()> create, std::function<QWidget*()> existing, std::function<void(bool)> extra) {
        auto apply = [mw = _mainWindow, check, startupName, shownKey, device, create, existing, extra](bool checked) {
            if (checked && !hl2::gui::OptionalDeviceEnabled(device)) {
                mw->statusBar()->showMessage(startupName + " was not installed with the program. Run the installer again and tick it under the optional hardware.", 10000);
                checked = false;
                const QSignalBlocker blocker(check);
                check->setChecked(false);
            }
            QSettings().setValue(shownKey, checked);
            if (QCheckBox* startupBox = mw->_windowAutoOpenChecks.count(startupName) ? mw->_windowAutoOpenChecks.at(startupName) : nullptr) {
                const QSignalBlocker blocker(startupBox);   // keep Windows and Startup in step
                startupBox->setChecked(checked);
            }
            if (checked) {
                QWidget* window = create();
                window->show();
                window->raise();
                window->activateWindow();
            } else if (QWidget* window = existing()) {
                window->hide();
            }
            if (extra) extra(checked);
        };
        check->setChecked(QSettings().value(shownKey, false).toBool());
        connect(check, &QCheckBox::toggled, _mainWindow, apply);
        if (check->isChecked() && hl2::gui::OptionalDeviceEnabled(device)) apply(true);   // reopened at start-up only when the hardware is installed
    };
    auto* antennaShowPanelCheck = new QCheckBox("Show Antenna Switch panel", antennaGroup);
    makePanelToggle(antennaShowPanelCheck, "Antenna Switch", "antennaSwitchWindow/shown", hl2::gui::OptionalDevice::AntennaSwitch,
                    [mw = _mainWindow]() -> QWidget* { if (!mw->_antennaSwitchWindow) mw->_antennaSwitchWindow = std::make_unique<AntennaSwitchWindow>(mw); return mw->_antennaSwitchWindow.get(); },
                    [mw = _mainWindow]() -> QWidget* { return mw->_antennaSwitchWindow.get(); }, nullptr);
    antennaSetupForm->addRow(antennaShowPanelCheck);
    topRowLayout->addWidget(antennaGroup);

    // --- Amplifier ---
    auto* ampGroup = new QGroupBox("Amplifier", devicesTab);
    ampGroup->setMinimumWidth(320); // matches Antenna Switch/ATR-1000 so the row reads evenly, and fits "Show Amplifier panel"
    auto* ampSetupForm = new QFormLayout(ampGroup);
    {
        const QMargins m = ampSetupForm->contentsMargins();
        ampSetupForm->setContentsMargins(m.left(), m.top() + 10, m.right(), m.bottom());
    }
    auto* ampIntro = new QLabel(
        "For a Juma PA100D amplifier specifically (its own real serial status protocol) - not a generic "
        "amplifier interface. Optional: only connect if you actually have one; everything else in this app "
        "works without it.",
        ampGroup);
    ampIntro->setWordWrap(true);
    ampSetupForm->addRow(ampIntro);
    _mainWindow->_amplifierPortCombo = new QComboBox(ampGroup);
    for (const auto& info : QSerialPortInfo::availablePorts()) _mainWindow->_amplifierPortCombo->addItem(info.portName());
    _mainWindow->_amplifierPortCombo->installEventFilter(new PortListRefresher(_mainWindow->_amplifierPortCombo));
    _mainWindow->_amplifierPortCombo->setEditable(true); // real COM port may not be plugged in yet - allow typing one
    ampSetupForm->addRow("Port:", _mainWindow->_amplifierPortCombo);
    _mainWindow->_amplifierBaudCombo = new QComboBox(ampGroup);
    _mainWindow->_amplifierBaudCombo->addItems({"9600", "19200", "38400"});
    _mainWindow->_amplifierBaudCombo->setCurrentText("19200"); // JumaController::DefaultBaud
    ampSetupForm->addRow("Baud:", _mainWindow->_amplifierBaudCombo);
    // Persisted, 2026-08-14 (user: "have the radio, amplifier and antenna
    // switch default to connect on loading the app") - Port/Baud
    // previously had NO QSettings read/write at all (Port silently fell
    // back to whichever COM port happened to enumerate first, Baud always
    // reset to the hardcoded 19200 default). Read AFTER the port-
    // enumeration loop above so a saved port not currently plugged in
    // still shows (setCurrentText on an editable combo just types it in,
    // same as the user typing it themselves).
    {
        QSettings ampSettings;
        const QString savedPort = ampSettings.value("amplifier/port", "").toString();
        if (!savedPort.isEmpty()) _mainWindow->_amplifierPortCombo->setCurrentText(savedPort);
        const QString savedBaud = ampSettings.value("amplifier/baud", "").toString();
        if (!savedBaud.isEmpty()) _mainWindow->_amplifierBaudCombo->setCurrentText(savedBaud);
    }
    connect(_mainWindow->_amplifierPortCombo, &QComboBox::currentTextChanged, _mainWindow, [](const QString& text) {
        QSettings().setValue("amplifier/port", text);
    });
    connect(_mainWindow->_amplifierBaudCombo, &QComboBox::currentTextChanged, _mainWindow, [](const QString& text) {
        QSettings().setValue("amplifier/baud", text);
    });
    _mainWindow->_amplifierConnectButton = new QPushButton("Connect", ampGroup);
    connect(_mainWindow->_amplifierConnectButton, &QPushButton::clicked, _mainWindow, &MainWindow::OnAmplifierConnectClicked);
    ampSetupForm->addRow(_mainWindow->_amplifierConnectButton);

    // Opt-in visibility - same pattern as Antenna Switch above.
    auto* ampShowPanelCheck = new QCheckBox("Show Amplifier panel", ampGroup);
    _ampShowPanelCheck = ampShowPanelCheck;
    makePanelToggle(ampShowPanelCheck, "Amplifier", "amplifierWindow/shown", hl2::gui::OptionalDevice::Amplifier,
                    [mw = _mainWindow]() -> QWidget* { if (!mw->_amplifierWindow) mw->_amplifierWindow = std::make_unique<AmplifierWindow>(mw); return mw->_amplifierWindow.get(); },
                    [mw = _mainWindow]() -> QWidget* { return mw->_amplifierWindow.get(); }, nullptr);
    ampSetupForm->addRow(ampShowPanelCheck);
    topRowLayout->addWidget(ampGroup);

    // --- Rotator ---
    auto* rotatorGroup = new QGroupBox("Rotator", devicesTab);
    rotatorGroup->setMinimumWidth(320); // matches Antenna Switch/Amplifier/ATR-1000 so the row reads evenly
    auto* rotatorSetupForm = new QFormLayout(rotatorGroup);
    {
        const QMargins m = rotatorSetupForm->contentsMargins();
        rotatorSetupForm->setContentsMargins(m.left(), m.top() + 10, m.right(), m.bottom());
    }
    auto* rotatorIntro = new QLabel(
        "Only needed if you have a rotator. Choose the kind of controller; for the two network kinds, type "
        "an address such as 127.0.0.1 in place of the port.",
        rotatorGroup);
    rotatorIntro->setWordWrap(true);
    rotatorSetupForm->addRow(rotatorIntro);
    auto* rotatorKindCombo = new QComboBox(rotatorGroup);
    rotatorKindCombo->addItems({"Yaesu GS-232 (serial)", "Hy-Gain DCU-1 / Rotor-EZ (serial)", "Easycomm II (serial)", "Hamlib rotctld (network)",
                                "PstRotator (network)"});   // the order of RotatorProtocol
    rotatorKindCombo->setCurrentIndex(std::clamp(QSettings().value("rotator/protocol", 0).toInt(), 0, rotatorKindCombo->count() - 1));
    rotatorKindCombo->setToolTip("What your rotator controller speaks. Hamlib's rotctld and PstRotator are programs that drive many more kinds of rotator. Changing this disconnects.");
    connect(rotatorKindCombo, &QComboBox::currentIndexChanged, _mainWindow, [mw = _mainWindow](int kind) {
        QSettings().setValue("rotator/protocol", kind);
        mw->ApplyRotatorSetup();
    });
    rotatorSetupForm->addRow("Type:", rotatorKindCombo);
    _mainWindow->_rotatorPortCombo = new QComboBox(rotatorGroup);
    for (const auto& info : QSerialPortInfo::availablePorts()) _mainWindow->_rotatorPortCombo->addItem(info.portName());
    _mainWindow->_rotatorPortCombo->installEventFilter(new PortListRefresher(_mainWindow->_rotatorPortCombo));
    _mainWindow->_rotatorPortCombo->setEditable(true); // real COM port may not be plugged in yet - allow typing one
    rotatorSetupForm->addRow("Port:", _mainWindow->_rotatorPortCombo);
    _mainWindow->_rotatorBaudCombo = new QComboBox(rotatorGroup);
    _mainWindow->_rotatorBaudCombo->addItems({"4800", "9600"});
    _mainWindow->_rotatorBaudCombo->setCurrentText("4800"); // RotatorController::DefaultBaud - real GS-232B factory default
    rotatorSetupForm->addRow("Baud:", _mainWindow->_rotatorBaudCombo);
    {
        QSettings rotatorSettings;
        const QString savedPort = rotatorSettings.value("rotator/port", "").toString();
        if (!savedPort.isEmpty()) _mainWindow->_rotatorPortCombo->setCurrentText(savedPort);
        const QString savedBaud = rotatorSettings.value("rotator/baud", "").toString();
        if (!savedBaud.isEmpty()) _mainWindow->_rotatorBaudCombo->setCurrentText(savedBaud);
    }
    connect(_mainWindow->_rotatorPortCombo, &QComboBox::currentTextChanged, _mainWindow, [](const QString& text) {
        QSettings().setValue("rotator/port", text);
    });
    connect(_mainWindow->_rotatorBaudCombo, &QComboBox::currentTextChanged, _mainWindow, [](const QString& text) {
        QSettings().setValue("rotator/baud", text);
    });
    _mainWindow->_rotatorConnectButton = new QPushButton("Connect", rotatorGroup);
    connect(_mainWindow->_rotatorConnectButton, &QPushButton::clicked, _mainWindow, &MainWindow::OnRotatorConnectClicked);
    rotatorSetupForm->addRow(_mainWindow->_rotatorConnectButton);
    {
        const auto number = [this, rotatorGroup, rotatorSetupForm](const QString& label, const QString& key, int low, int high, int start,
                                                                   const QString& tip) {
            auto* spin = new QSpinBox(rotatorGroup);
            spin->setRange(low, high);
            spin->setSuffix(QString::fromUtf8("°"));
            spin->setValue(QSettings().value(key, start).toInt());
            spin->setToolTip(tip);
            connect(spin, &QSpinBox::valueChanged, _mainWindow, [mw = _mainWindow, key](int value) {
                QSettings().setValue(key, value);
                mw->ApplyRotatorSetup();
                mw->UpdateRotatorMap();
                for (QWidget* widget : QApplication::allWidgets())
                    if (auto* dial = dynamic_cast<RotatorDialWidget*>(widget)) dial->ReloadHome();
            });
            rotatorSetupForm->addRow(label, spin);
        };
        number("Antenna offset:", "rotator/offsetDeg", -180, 180, 0,
               "Degrees added to what the rotator reads, to give where the antenna really points. Use it if the antenna was fitted turned on the mast.");
        number("Lowest reading:", "rotator/minDeg", 0, 359, 0, "The rotator is never sent below this reading (its own scale, before the offset).");
        number("Highest reading:", "rotator/maxDeg", 0, 359, 359, "The rotator is never sent above this reading. Keep it no lower than the lowest.");
        number("Beam width:", "rotator/beamDeg", 0, 180, 60, "How wide your antenna's main beam is, shaded on the maps. 0 hides it.");
    }

    // Demo mode (2026-10-09): a simulated rotator, so the panel can be tried or shown off with no hardware. Never saved as on.
    _mainWindow->_rotatorDemoCheck = new QCheckBox("Demo mode (simulated rotator, no hardware)", rotatorGroup);
    connect(_mainWindow->_rotatorDemoCheck, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow](bool on) {
        if (!mw->_rotator) return;
        if (on) mw->_rotator->StartDemo();
        else if (mw->_rotator->IsDemo()) mw->_rotator->Disconnect();
    });
    rotatorSetupForm->addRow(_mainWindow->_rotatorDemoCheck);

    // Opt-in visibility - same pattern as Amplifier above.
    auto* rotatorShowPanelCheck = new QCheckBox("Show Rotator panel", rotatorGroup);
    makePanelToggle(rotatorShowPanelCheck, "Rotator", "rotatorWindow/shown", hl2::gui::OptionalDevice::Rotator,
                    [mw = _mainWindow]() -> QWidget* { if (!mw->_rotatorWindow) mw->_rotatorWindow = std::make_unique<RotatorWindow>(mw); return mw->_rotatorWindow.get(); },
                    [mw = _mainWindow]() -> QWidget* { return mw->_rotatorWindow.get(); }, nullptr);
    rotatorSetupForm->addRow(rotatorShowPanelCheck);
    topRowLayout->addWidget(rotatorGroup);

    // --- ATR-1000 ---
    auto* atr1000Group = new QGroupBox("ATR-1000", devicesTab);
    atr1000Group->setMinimumWidth(320); // matches Antenna Switch/Amplifier so the row reads evenly, room for the info label to wrap cleanly
    auto* atr1000Form = new QFormLayout(atr1000Group);
    {
        const QMargins m = atr1000Form->contentsMargins();
        atr1000Form->setContentsMargins(m.left(), m.top() + 10, m.right(), m.bottom());
    }

    // No IP/port fields, unlike Antenna Switch/Amplifier above -
    // ws://127.0.0.1:60001 is fixed (Atr1000Controller::DefaultPort, see
    // its own header remarks), and this app's own single-machine setup
    // only ever has exactly one ATR-1000 tuner. Real, confirmed vendor
    // config: C:\...\ATR_Control_beta5.5\Config\Tuner.json already names
    // it "ATR-1000".
    auto* infoLabel = new QLabel(
        "Connects to the vendor's own ATR_Control.exe bridge app at "
        "ws://127.0.0.1:60001 - that program must already be running in "
        "the background for this panel to show live tuner data. Nothing "
        "to configure here; this app's setup always has exactly one "
        "ATR-1000 tuner on the local machine.",
        atr1000Group);
    infoLabel->setWordWrap(true);
    atr1000Form->addRow(infoLabel);

    // Opt-in, same "Show ... panel" checkbox pattern as Antenna Switch/
    // Amplifier above, EXCEPT this checkbox is also the sole
    // connect/disconnect gate for Atr1000Controller itself - there is no
    // separate Connect button/IP field like those two (nothing to
    // configure, see this section's own remarks above), so unchecking it
    // genuinely disconnects rather than just hiding an otherwise-still-
    // live connection. Matches the "external hardware must be optional"
    // standing rule as directly as possible for a fixed-address local
    // link with no discovery/config surface of its own.
    auto* atr1000ShowPanelCheck = new QCheckBox("Show ATR-1000 panel", atr1000Group);
    makePanelToggle(atr1000ShowPanelCheck, "ATR-1000", "atr1000Window/shown", hl2::gui::OptionalDevice::AntennaTuner,
                    [mw = _mainWindow]() -> QWidget* { if (!mw->_atr1000Window) mw->_atr1000Window = std::make_unique<Atr1000Window>(mw); return mw->_atr1000Window.get(); },
                    [mw = _mainWindow]() -> QWidget* { return mw->_atr1000Window.get(); },
                    [mw = _mainWindow](bool shown) { if (mw->_atr1000) { if (shown) mw->_atr1000->Connect(); else mw->_atr1000->Disconnect(); } });
    atr1000Form->addRow(atr1000ShowPanelCheck);
    topRowLayout->addWidget(atr1000Group);
    // The four accessory sections sit side by side, each only as tall as its content: pin them to the top, or the shorter ones float to the middle.
    for (QWidget* group : std::initializer_list<QWidget*>{antennaGroup, ampGroup, atr1000Group, rotatorGroup}) topRowLayout->setAlignment(group, Qt::AlignTop);
    devicesLayout->addWidget(topRow);

    // Optional hardware (2026-10-09): tick only the accessories you have. An unticked one is hidden here, never connected to at start-up and
    // left out of the touch console; ticking it brings it back at once. The installer sets the first state, so a fresh install shows only
    // what was chosen there.
    {
        using hl2::gui::OptionalDevice;
        auto* hardwareBox = new QGroupBox("Optional hardware - tick the accessories you have", devicesTab);
        auto* hardwareLayout = new QHBoxLayout(hardwareBox);
        struct Entry { OptionalDevice device; QGroupBox* group; QCheckBox* showCheck; };
        const Entry entries[] = {
            {OptionalDevice::AntennaSwitch, antennaGroup, antennaShowPanelCheck},
            {OptionalDevice::Amplifier, ampGroup, ampShowPanelCheck},
            {OptionalDevice::AntennaTuner, atr1000Group, atr1000ShowPanelCheck},
            {OptionalDevice::Rotator, rotatorGroup, rotatorShowPanelCheck},
        };
        for (const Entry& e : entries) {
            const auto addon = std::find_if(_mainWindow->_accessories.begin(), _mainWindow->_accessories.end(),
                                            [&e](const auto& a) { return a.device == e.device; });
            if (addon == _mainWindow->_accessories.end()) continue;
            auto* check = new QCheckBox(addon->label, hardwareBox);
            check->setChecked(hl2::gui::OptionalDeviceEnabled(e.device));
            e.group->setVisible(check->isChecked());
            connect(check, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow, e, disconnect = addon->disconnect](bool on) {
                hl2::gui::SetOptionalDeviceEnabled(e.device, on);
                e.group->setVisible(on);
                if (!on) {
                    // Switch it off properly: hide its panel and drop any connection it had.
                    e.showCheck->setChecked(false);
                    disconnect();
                }
                mw->ApplyOptionalHardwareVisibility();
            });
            hardwareLayout->addWidget(check);
        }
        hardwareLayout->addStretch();
        devicesLayout->insertWidget(0, hardwareBox);
    }

    // --- MIDI ---
    // 2026-11-27 (user: MIDI to work the way Thetis does it): controllers and their mappings have their own window.
    auto* midiGroup = new QGroupBox("MIDI", devicesTab);
    auto* midiLayout = new QVBoxLayout(midiGroup);
    auto* midiStatus = new QLabel(midiGroup);
    midiStatus->setWordWrap(true);
    auto showMidiStatus = [this, midiStatus] {
        const QStringList open = _mainWindow->Midi()->OpenDevices();
        // Windows puts a port number after each name ("Loupedeck CT 0"): it means nothing to the operator.
        QStringList names;
        for (const QString& port : open) names << hl2::midi::BaseDeviceName(port);
        midiStatus->setText(open.isEmpty() ? QString("No MIDI controller in use.") : "In use: " + names.join(", "));
    };
    connect(_mainWindow->Midi(), &hl2::midi::MidiController::devicesChanged, midiStatus, showMidiStatus);
    showMidiStatus();
    midiLayout->addWidget(midiStatus);
    auto* midiSetupButton = new QPushButton("MIDI setup...", midiGroup);
    midiSetupButton->setToolTip("Choose your MIDI controllers and what each of their knobs and buttons does. Thetis mapping files "
                                "can be imported there.");
    connect(midiSetupButton, &QPushButton::clicked, this, [this] {
        if (!_midiSetupWindow) {
            QStringList bandNames;
            if (_mainWindow->_bandCombo) {
                for (int i = 0; i < _mainWindow->_bandCombo->count(); i++) bandNames << _mainWindow->_bandCombo->itemText(i);
            }
            _midiSetupWindow = new hl2::gui::MidiSetupWindow(_mainWindow->Midi(), bandNames, this);
            _midiSetupWindow->setAttribute(Qt::WA_DeleteOnClose);
        }
        _midiSetupWindow->show();
        _midiSetupWindow->raise();
        _midiSetupWindow->activateWindow();
    });
    midiSetupButton->setMinimumWidth(180);
    midiLayout->addWidget(midiSetupButton, 0, Qt::AlignLeft);
    midiGroup->setMinimumWidth(360);   // left to itself this box shrank until the name broke over two lines and the button was cramped

    devicesLayout->addWidget(midiGroup);

    devicesLayout->addStretch();
    // Narrower, left-aligned boxes (user, 2026-09-21: same as the Audio tab).
    for (int i = 0; i < devicesLayout->count(); i++) {
        if (QWidget* boxWidget = devicesLayout->itemAt(i)->widget()) {
            if (boxWidget->objectName() == "accessoryRow") {
                // 3 panels side by side, not a single narrow form - let it size to its own content instead of the
                // single-column cap below (that cap is what was squeezing/overlapping the 3 panels together).
                devicesLayout->setAlignment(boxWidget, Qt::AlignLeft);
                continue;
            }
            boxWidget->setMaximumWidth(520);
            devicesLayout->setAlignment(boxWidget, Qt::AlignLeft);
        }
    }

    // Scrollable, 2026-09-13 - same real usability fix as every other long
    // tab in this file (RX/RX2/TX/GUI/HL2 Options/Audio); missed during the
    // 2026-09-10 tab-merge that created this tab, so MIDI mappings could
    // grow past the dialog's fixed height with no way to scroll to them.
    // Foldable sections (2026-10-05, settings tidy-up); the big, rarely-opened ones start folded.
    MakeCollapsible(antennaGroup, "devices/antenna", true);
    MakeCollapsible(ampGroup, "devices/amp", true);
    MakeCollapsible(atr1000Group, "devices/atr1000", true);
    MakeCollapsible(rotatorGroup, "devices/rotator", false);
    MakeCollapsible(midiGroup, "devices/midi", false);
    auto* devicesScroll = new QScrollArea(tabs);
    devicesScroll->setWidget(devicesTab);
    devicesScroll->setWidgetResizable(true);
    tabs->addTab(devicesScroll, "Hardware");

    // CAT control (Kenwood TS-2000): 3 serial ports + 1 loopback-only TCP, on a page of its own.
    auto* catPage = new QWidget(tabs);
    auto* catLayout = new QVBoxLayout(catPage);
    QWidget* catSection = BuildCatSection(catPage);
    catSection->setMaximumWidth(760);   // it holds 2 columns of 320 px wide CAT panels
    catLayout->addWidget(catSection, 0, Qt::AlignLeft);
    catLayout->addStretch();
    auto* catScroll = new QScrollArea(tabs);
    catScroll->setWidget(catPage);
    catScroll->setWidgetResizable(true);
    tabs->addTab(catScroll, "CAT");
}

QGroupBox* SettingsWindow::BuildPaSettingsTab(QWidget* parent) {
    // PA Settings, 2026-08-21 (real reference Setup > PA Settings tab - "PA
    // Gain By Band" table + "Watt Meter Trim"). Adapted, not a blind port -
    // see radio_constants.hpp's own RawForwardPowerWatts/
    // CorrectedForwardPowerWatts remarks for why: HL2's real forward-power
    // bridge and ~0-10W stock output range don't match a known-good reference implementation's own
    // 10W/100W/200W multi-point trim (built for much higher-power radios),
    // and this app doesn't have the reference implementation's per-band memory system the "Band
    // for..." combo+sync-button pattern elsewhere in this file relies on -
    // a plain per-band spinbox list is the right fit here instead.
    //
    // Folded into the HL2 Options tab as one titled QGroupBox, 2026-09-11
    // (user: "place the pa settings and oc control tabs in hl2 options
    // tab") - was its own top-level tab before. `paTab` itself IS the
    // group now (was a bare QWidget) so every existing PA Control/Watt
    // Meter Trim/PA Gain By Band sub-group below is untouched verbatim -
    // only the outer container and how the caller attaches it changed.
    auto* paTab = new QGroupBox("PA Settings", parent);
    auto* paLayout = new QVBoxLayout(paTab);

    // PA Control - "Enable PA" maps to RadioSession::StartTx's own
    // paEnabled dry-run parameter, see MainWindow::_hl2PaEnabledCheck's
    // own header remarks. Checked by default (normal operation - this is
    // NOT a safety-default-off control like _hwPttInputEnabledCheck,
    // since disabling it is the UNUSUAL case a user deliberately opts
    // into for dry-run testing, not something that could fire
    // unexpectedly on its own). MOVED here from HL2 Options, 2026-09-10
    // (part of this session's tab tidy-up) - "Amplifier" settings were
    // split 3 ways: this checkbox (HL2's own internal PA enable/disable),
    // the Watt Meter Trim/PA Gain By Band groups just below (HL2's own
    // internal PA calibration), and the completely separate physical
    // Amplifier accessory now in Settings > Devices > External Devices (a different
    // serial-connected device entirely - deliberately NOT merged in here,
    // see project memory a project note
    // for why lumping "anything with PA/amplifier in the name" together
    // would conflate genuinely different things). This tab is now the
    // single home for everything about HL2's OWN built-in PA specifically.
    auto* paControlGroup = new QGroupBox("PA Control", paTab);
    auto* paControlLayout = new QVBoxLayout(paControlGroup);
    _mainWindow->_hl2PaEnabledCheck = new QCheckBox("Enable PA", paControlGroup);
    _mainWindow->_hl2PaEnabledCheck->setChecked(true);
    _mainWindow->_hl2PaEnabledCheck->setEnabled(false);
    PersistCheck(_mainWindow->_hl2PaEnabledCheck, "hl2/paEnabled");
    paControlLayout->addWidget(_mainWindow->_hl2PaEnabledCheck);
    paLayout->addWidget(paControlGroup);

    // Watt Meter Trim - single-point calibration (user's own real setup:
    // key up at a known reference power, measured by an external
    // wattmeter or the Juma amp's own bridge, enter that value, capture).
    auto* trimGroup = new QGroupBox("Watt Meter Trim", paTab);
    auto* trimForm = new QFormLayout(trimGroup);
    _mainWindow->_wattMeterRefPowerSpin = new QDoubleSpinBox(trimGroup);
    _mainWindow->_wattMeterRefPowerSpin->setRange(0.1, 20.0);
    _mainWindow->_wattMeterRefPowerSpin->setDecimals(2);
    _mainWindow->_wattMeterRefPowerSpin->setSuffix(" W");
    _mainWindow->_wattMeterRefPowerSpin->setValue(5.0);
    PersistDoubleSpin(_mainWindow->_wattMeterRefPowerSpin, "tx/wattMeterRefPower");
    trimForm->addRow("Reference Power (measured):", _mainWindow->_wattMeterRefPowerSpin);

    _mainWindow->_wattMeterTrimStatusLabel = new QLabel(trimGroup);
    QSettings trimSettings;
    _mainWindow->_wattMeterTrimFactor = trimSettings.value("tx/wattMeterTrimFactor", 1.0).toDouble();
    // A saved 0, negative, NaN or absurd trim would blank or wildly scale the forward power meter (and the PA gain helper divides by it).
    if (!std::isfinite(_mainWindow->_wattMeterTrimFactor) || _mainWindow->_wattMeterTrimFactor < 0.05 || _mainWindow->_wattMeterTrimFactor > 20.0) {
        _mainWindow->_wattMeterTrimFactor = 1.0;
    }
    _mainWindow->_wattMeterTrimStatusLabel->setText(
        QString("Current trim: %1x").arg(_mainWindow->_wattMeterTrimFactor, 0, 'f', 3));
    trimForm->addRow("", _mainWindow->_wattMeterTrimStatusLabel);

    auto* captureButton = new QPushButton("Capture Current Reading", trimGroup);
    connect(captureButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow]() {
        // Reads the RAW (uncorrected) formula directly, NOT the currently-
        // displayed (possibly already-trimmed) meter value - recalibrating
        // always starts fresh from the base physics formula so repeated
        // calibration attempts don't compound on top of a stale trim.
        double rawWatts = mw->_connectedRadioCapabilities
            ? RawForwardPowerWatts(static_cast<int>(std::lround(mw->_forwardPowerPeakRaw.load())), *mw->_connectedRadioCapabilities)
            : RawForwardPowerWatts(static_cast<int>(std::lround(mw->_forwardPowerPeakRaw.load())));
        if (rawWatts < 0.01) {
            QMessageBox::warning(
                mw, "Watt Meter Trim",
                "No forward power detected right now - key up (PTT or TUNE) at the reference power first, "
                "then click Capture while still keyed.");
            return;
        }
        double refWatts = mw->_wattMeterRefPowerSpin->value();
        const double newTrim = refWatts / rawWatts;
        if (!std::isfinite(newTrim) || newTrim < 0.05 || newTrim > 20.0) {
            QMessageBox::warning(mw, "Watt Meter Trim",
                                 "That reference power and the current reading are too far apart to be a real calibration "
                                 "(the trim would be outside 0.05x - 20x). Check the Reference Power value and that you are keyed at that power.");
            return;
        }
        mw->_wattMeterTrimFactor = newTrim;
        QSettings().setValue("tx/wattMeterTrimFactor", mw->_wattMeterTrimFactor);
        mw->_wattMeterTrimStatusLabel->setText(
            QString("Current trim: %1x (captured: raw %2W -> %3W)")
                .arg(mw->_wattMeterTrimFactor, 0, 'f', 3)
                .arg(rawWatts, 0, 'f', 2)
                .arg(refWatts, 0, 'f', 2));
    });
    trimForm->addRow(captureButton);

    // A capture made against the wrong reference power leaves the meter reading a fraction of the real output
    // (and there was no way back to "uncorrected"), so offer a plain reset to 1.0.
    auto* resetTrimButton = new QPushButton("Reset Trim to 1.0", trimGroup);
    connect(resetTrimButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow]() {
        mw->_wattMeterTrimFactor = 1.0;
        QSettings().setValue("tx/wattMeterTrimFactor", mw->_wattMeterTrimFactor);
        mw->_wattMeterTrimStatusLabel->setText("Current trim: 1.000x (reset)");
    });
    trimForm->addRow(resetTrimButton);
    paLayout->addWidget(trimGroup);

    // PA Gain By Band - a small per-band correction on top of the
    // single global trim above, for any band that reads noticeably off
    // from the others once the trim itself is set correctly.
    // Percentage (2026-10-08, user: "change those settings to use percentage"): 100 % = no correction, 110 % reads 10 % more power.
    // It is a power ratio, so it maps to the dB value the meter code uses as 10*log10(percent/100); that dB value stays the internal
    // form (_paGainByBandDb). Saved as tx/paGainPercent/<band>; a value saved in dB by an earlier version is converted the first time.
    auto* gainGroup = new QGroupBox("PA Gain By Band", paTab);
    auto* gainForm = new QFormLayout(gainGroup);
    QSettings gainSettings;
    for (size_t i = 0; i < kBands.size(); i++) {
        auto* spin = new QDoubleSpinBox(gainGroup);
        spin->setRange(25.0, 400.0);
        spin->setDecimals(1);
        spin->setSingleStep(1.0);
        spin->setSuffix(" %");
        const QString percentKey = QString("tx/paGainPercent/%1").arg(kBands[i].Name);
        double savedPercent = 100.0;
        if (gainSettings.contains(percentKey)) {
            savedPercent = gainSettings.value(percentKey).toDouble();
        } else {
            const double oldDb = gainSettings.value(QString("tx/paGainDb/%1").arg(kBands[i].Name), 0.0).toDouble();
            savedPercent = 100.0 * std::pow(10.0, oldDb / 10.0);
        }
        savedPercent = std::clamp(savedPercent, 25.0, 400.0);
        spin->setValue(savedPercent);
        _mainWindow->_paGainByBandDb[i] = 10.0 * std::log10(savedPercent / 100.0);
        _mainWindow->_paGainByBandSpins[i] = spin;
        connect(spin, &QDoubleSpinBox::valueChanged, _mainWindow, [mw = _mainWindow, i](double percent) {
            mw->_paGainByBandDb[i] = 10.0 * std::log10(percent / 100.0);
            QSettings().setValue(QString("tx/paGainPercent/%1").arg(kBands[i].Name), percent);
        });
        // Per-band watts helper (2026-10-08, user: percentages plus a per-band watts helper): key the transmitter into a dummy load on THIS band,
        // read the power on an accurate external watt meter, type it in, and click Set - the percentage is worked out so the meter shows that
        // power. Like Capture Current Reading above, it starts from the raw uncorrected reading and includes the Watt Meter Trim.
        auto* rowWidget = new QWidget(gainGroup);
        auto* rowLayout = new QHBoxLayout(rowWidget);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->addWidget(spin);
        rowLayout->addSpacing(12);
        rowLayout->addWidget(new QLabel("Measured:", rowWidget));
        auto* measuredSpin = new QDoubleSpinBox(rowWidget);
        measuredSpin->setRange(0.1, 20.0);
        measuredSpin->setDecimals(2);
        measuredSpin->setSuffix(" W");
        measuredSpin->setValue(5.0);
        PersistDoubleSpin(measuredSpin, QString("tx/paGainRefWatts/%1").arg(kBands[i].Name));
        rowLayout->addWidget(measuredSpin);
        auto* setButton = new QPushButton("Set from reading", rowWidget);
        connect(setButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow, i, spin, measuredSpin]() {
            const double rawWatts = mw->_connectedRadioCapabilities
                ? RawForwardPowerWatts(static_cast<int>(std::lround(mw->_forwardPowerPeakRaw.load())), *mw->_connectedRadioCapabilities)
                : RawForwardPowerWatts(static_cast<int>(std::lround(mw->_forwardPowerPeakRaw.load())));
            if (rawWatts < 0.01) {
                QMessageBox::warning(mw, "PA Gain By Band",
                                     "No forward power detected right now - key up (TUNE is easiest) into a dummy load on this band at a "
                                     "steady power, read your external watt meter, then click Set while still keyed.");
                return;
            }
            bool freqOk = false;
            const double mhz = mw->_frequencyEdit ? mw->_frequencyEdit->text().toDouble(&freqOk) : 0.0;
            const uint32_t txFreqHz = mw->_txFrequencyOverrideHz.value_or(static_cast<uint32_t>(mhz * 1'000'000.0));
            const int bandNow = freqOk ? MainWindow::OcBandIndexForFreq(kBands, txFreqHz) : -1;
            if (bandNow != static_cast<int>(i)) {
                QMessageBox::warning(mw, "PA Gain By Band",
                                     QString("The radio is not on the %1 band, so this reading belongs to a different band. Tune to %1, key up "
                                             "into the dummy load, and try again.").arg(kBands[i].Name));
                return;
            }
            const double percent = 100.0 * measuredSpin->value() / (rawWatts * mw->_wattMeterTrimFactor);
            spin->setValue(std::clamp(percent, spin->minimum(), spin->maximum()));
        });
        rowLayout->addWidget(setButton);
        rowLayout->addStretch(1);
        gainForm->addRow(kBands[i].Name + ":", rowWidget);
    }
    paLayout->addWidget(gainGroup);

    return paTab;
}

void SettingsWindow::BuildDspTab(QTabWidget* tabs) {
    // real reference Setup > DSP tab - Buffer Size (WDSP's internal DSP block
    // size, RxChannel::SetDspBufferSize/TxChannel::SetDspBufferSize),
    // Filter Size (bandpass tap count) and Filter Type (Linear Phase vs
    // Low Latency/minimum-phase), grouped into 4 mode categories - see
    // radio_constants.hpp's own DspBufferCategory remarks for the exact
    // real console.cs switch this mirrors and every default value's real
    // sourcing. Buffer Size genuinely wasn't live-adjustable in this app's
    // own WDSP wrapper before now (OpenChannel bakes an initial dsp_size in
    // at construction) - WDSP's own real `SetDSPBuffsize` (channel.c,
    // confirmed by direct source read) rebuilds only the pre_main/post_main
    // stages, safe to call live, same as bandpass filter taps already are.
    // 2x2 grid (not stacked vertically), 2026-08-23 - 4 categories x 3
    // rows each (after the RX/TX row-pairing below) still doesn't fit
    // this dialog's own fixed 640x560 BuildUi() size stacked in one
    // column - a QScrollArea was tried first, but its scrollbar proved
    // genuinely unreliable to drive (UIA found zero ScrollBar-typed
    // elements in the tree, and simulated wheel/PageDown/scrollbar-track
    // input never moved the viewport in testing) - a 2x2 grid halves the
    // required height again and fits directly, sidestepping the scroll
    // mechanism entirely rather than depending on it.
    auto* dspTab = new QWidget(tabs);
    auto* dspLayout = new QGridLayout(dspTab);
    dspLayout->setHorizontalSpacing(24); // wider gaps between the 4 category panels, 2026-09-22 (user ask)
    dspLayout->setVerticalSpacing(16);

    struct CategoryInfo {
        DspBufferCategory category;
        const char* label;
        bool hasTx; // Cw has no TX control at all - see radio_constants.hpp's own remarks
    };
    constexpr std::array<CategoryInfo, kDspCategoryCount> kCategories = {{
        {DspBufferCategory::Phone, "SSB/AM", true},
        {DspBufferCategory::Cw, "CW", false},
        {DspBufferCategory::Digital, "Digital", true},
        {DspBufferCategory::Fm, "FM", true},
    }};

    // One shared options-combo builder for Buffer Size/Filter Size (both
    // are "pick one of these sample counts" - only the option list/default/
    // QSettings key differ) - avoids ~24 near-identical populate+persist+
    // connect blocks (4 categories x up to 2 directions x 2 dimensions),
    // same "loop over the repeated shape" reasoning as BuildPaSettingsTab's
    // own per-band loop just above. Returns the built combo - the caller
    // assigns it into the right per-category array slot itself, rather
    // than this lambda taking the array by reference (MSVC has real
    // trouble parsing a `std::array<T*, N>&` lambda parameter type here).
    auto addOptionCombo = [this, dspTab](std::span<const int> options, int defaultValue, const QString& key) {
        auto* combo = new QComboBox(dspTab);
        for (int v : options) combo->addItem(QString::number(v), v);
        int idx = combo->findData(defaultValue);
        combo->setCurrentIndex(idx >= 0 ? idx : 0);
        // Real bug root-caused 2026-09-12 (see OnDspSettingsChanged's own
        // remarks, main_window.cpp, for the full vendored-WDSP-source
        // story) - Buffer Size and Filter Size (this builder covers both)
        // are genuinely unsafe to apply live, unlike Filter Type, which
        // WAS re-enabled. Choice/value still saves and reloads correctly,
        // but nothing currently reads it - honest about that in the UI
        // rather than leaving what looks like a live control silently
        // inert.
        connect(combo, &QComboBox::currentIndexChanged, _mainWindow, &MainWindow::OnDspSettingsChanged);
        PersistComboData(combo, key);
        return combo;
    };
    // Filter Type is Linear Phase (0)/Low Latency (1), not a sample-count
    // list - separate builder, same shape otherwise.
    auto addFilterTypeCombo = [this, dspTab](const QString& key) {
        auto* combo = new QComboBox(dspTab);
        combo->addItem("Linear Phase", 0);
        combo->addItem("Low Latency", 1);
        combo->setCurrentIndex(kDspFilterLowLatencyDefault ? 1 : 0);
        connect(combo, &QComboBox::currentIndexChanged, _mainWindow, &MainWindow::OnDspSettingsChanged);
        PersistComboData(combo, key);
        return combo;
    };

    // RX/TX combos share one row each (RX:/TX: sub-labels, same pairing
    // style as BuildFmTab's own CTCSS row) rather than each getting its
    // own full form row - halves this tab's total height (3 rows per
    // category instead of 6), needed so all 4 categories actually fit
    // without the dialog's own DSP tab overflowing (this is the densest
    // tab in the file - 4 categories x 3 dimensions is more controls than
    // any other single tab here manages).
    auto addRxTxRow = [dspTab](QFormLayout* form, const QString& label, QComboBox* rx, QComboBox* tx) {
        if (!tx) {
            form->addRow(label, rx);
            return;
        }
        auto* row = new QWidget(dspTab);
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->addWidget(new QLabel("RX:", row));
        rowLayout->addWidget(rx);
        rowLayout->addWidget(new QLabel("TX:", row));
        rowLayout->addWidget(tx);
        form->addRow(label, row);
    };

    for (const auto& info : kCategories) {
        int i = static_cast<int>(info.category);
        QString catKey = QString::fromLatin1(info.label).toLower().replace('/', '_');

        auto* group = new QGroupBox(info.label, dspTab);
        auto* form = new QFormLayout(group);

        _mainWindow->_dspBufSizeRxCombos[i] =
            addOptionCombo(kDspBufSizeOptions, kDspBufSizeRxDefaults[i], "dsp/bufferSize/" + catKey + "/rx");
        if (info.hasTx) {
            _mainWindow->_dspBufSizeTxCombos[i] =
                addOptionCombo(kDspBufSizeOptions, kDspBufSizeTxDefaults[i], "dsp/bufferSize/" + catKey + "/tx");
        }
        addRxTxRow(form, "Buffer Size:", _mainWindow->_dspBufSizeRxCombos[i], _mainWindow->_dspBufSizeTxCombos[i]);

        _mainWindow->_dspFilterSizeRxCombos[i] =
            addOptionCombo(kDspFilterSizeOptions, kDspFilterSizeDefault, "dsp/filterSize/" + catKey + "/rx");
        if (info.hasTx) {
            _mainWindow->_dspFilterSizeTxCombos[i] =
                addOptionCombo(kDspFilterSizeOptions, kDspFilterSizeDefault, "dsp/filterSize/" + catKey + "/tx");
        }
        addRxTxRow(form, "Filter Size:", _mainWindow->_dspFilterSizeRxCombos[i], _mainWindow->_dspFilterSizeTxCombos[i]);

        _mainWindow->_dspFilterTypeRxCombos[i] = addFilterTypeCombo("dsp/filterType/" + catKey + "/rx");
        if (info.hasTx) {
            _mainWindow->_dspFilterTypeTxCombos[i] = addFilterTypeCombo("dsp/filterType/" + catKey + "/tx");
        }
        addRxTxRow(form, "Filter Type:", _mainWindow->_dspFilterTypeRxCombos[i], _mainWindow->_dspFilterTypeTxCombos[i]);

        dspLayout->addWidget(group, i / 2, i % 2);
    }
    // Without this, QGridLayout splits ALL leftover vertical space evenly
    // across rows 0/1 even though neither has an explicit stretch factor
    // (a real Qt default-stretch gotcha) - each group box was rendering
    // with a large empty gap below its 3 real rows, pushing Digital/FM's
    // own content further down than necessary. A dedicated stretch row
    // absorbs the leftover space instead, so the groups size to their
    // actual content.
    _mainWindow->_dspLowDelayAllCheck = new QCheckBox("Lowest delay (every filter)", dspTab);
    connect(_mainWindow->_dspLowDelayAllCheck, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow](bool) {
        mw->OnDspSettingsChanged();
        mw->OnDspSettingsChanged2();
    });
    PersistCheck(_mainWindow->_dspLowDelayAllCheck, "dsp/lowDelayAll");
    dspLayout->addWidget(_mainWindow->_dspLowDelayAllCheck, 2, 0, 1, 2);
    dspLayout->setRowStretch(3, 1);

    // Missing QScrollArea wrapper, found 2026-09-14 - same bug class as
    // BuildExternalDevicesTab's own 2026-08-13 fix (commit 7a96247): this
    // is explicitly "the densest tab in the file" (see addRxTxRow's own
    // remarks above) with its 2x2 grid of group boxes hand-tuned to just
    // fit the dialog's default size, but SettingsWindow itself has no
    // setMinimumSize and persists its geometry across restarts - any
    // saved/dragged height below what the grid needs silently clips the
    // bottom row (Digital/FM) with no way to scroll down to it.
    auto* dspScroll = new QScrollArea(tabs);
    dspTab->setMaximumWidth(900);
    dspScroll->setWidget(dspTab);
    dspScroll->setWidgetResizable(true);
    tabs->addTab(dspScroll, "DSP");
}

namespace {
// real reference default (console.cs m_nTCIPort) with 0.0.0.0 (listen on
// every interface) for the IP half - this server's own previous
// hardcoded QHostAddress::Any behavior before this field existed.
constexpr const char* kTciBindDefault = "0.0.0.0:0";   // port 0 = not chosen yet: the server will not start until a port is typed (user, 2026-10-12)
} // namespace

void SettingsWindow::BuildTciTab(QTabWidget* tabs) {
    auto* tciTab = new QWidget(tabs);
    auto* tciForm = new QFormLayout(tciTab);
    // Bind IP:Port - combined text entry, 2026-09-07 (user: "have user
    // entry for custom ip and ports", matching real reference's own Setup >
    // Serial/Network/Midi CAT > Network > TCI Server "Bind IP:Port" field
    // - see MainWindow::OnTciStartStopClicked's own remarks for how this
    // gets parsed back into an address+port pair). A specific IP (e.g.
    // 127.0.0.1 for localhost-only, or one NIC's address on a multi-homed
    // machine) is opt-in - the "Def" button restores the previous
    // listen-on-everything default.
    auto* bindRow = new QWidget(tciTab);
    auto* bindLayout = new QHBoxLayout(bindRow);
    bindLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_tciBindEdit = new QLineEdit(kTciBindDefault, tciTab);
    bindLayout->addWidget(_mainWindow->_tciBindEdit);
    // IPv4 picker, 2026-09-07 (user: "can we have a drop down menu to use
    // ipv4 etc") - a snapshot of this machine's own real local IPv4
    // addresses (QNetworkInterface, not a live-refreshing list - matches
    // the "Def" button's own one-shot simplicity, and NIC hot-plug mid-
    // Settings-session isn't a real scenario worth handling), plus the
    // two special binds (Any/Loopback) real reference's own field supports.
    // Picking an entry replaces only the IP half of the combined field,
    // preserving whatever port the user already has typed.
    auto* tciIpv4Combo = new QComboBox(tciTab);
    tciIpv4Combo->addItem("0.0.0.0 (Any)", "0.0.0.0");
    tciIpv4Combo->addItem("127.0.0.1 (Localhost)", "127.0.0.1");
    for (const QHostAddress& addr : QNetworkInterface::allAddresses()) {
        if (addr.protocol() != QAbstractSocket::IPv4Protocol) continue;
        if (addr.isLoopback()) continue;
        const QString ip = addr.toString();
        if (tciIpv4Combo->findData(ip) >= 0) continue;
        tciIpv4Combo->addItem(ip, ip);
    }
    connect(tciIpv4Combo, &QComboBox::activated, _mainWindow->_tciBindEdit, [edit = _mainWindow->_tciBindEdit, tciIpv4Combo](int index) {
        const QString port = edit->text().section(':', 1, 1).trimmed();
        edit->setText(tciIpv4Combo->itemData(index).toString() + ":" + (port.isEmpty() ? "50001" : port)); // 50001 = TCI default, same as "Copy address"
    });
    bindLayout->addWidget(tciIpv4Combo);
    auto* tciBindDefButton = new QPushButton("Def", tciTab);
    connect(tciBindDefButton, &QPushButton::clicked, _mainWindow->_tciBindEdit,
            [edit = _mainWindow->_tciBindEdit] { edit->setText(kTciBindDefault); });
    bindLayout->addWidget(tciBindDefButton);
    PersistLineEdit(_mainWindow->_tciBindEdit, "tci/bindHostPort");
    tciForm->addRow("Bind IP:Port:", bindRow);

    // Access token for phone/remote clients, 2026-09-19 (remote-operation
    // groundwork) - see tci_access_policy.hpp. Blank = no token required, so
    // token-less legacy TCI clients keep working; connections from outside the
    // local network are refused either way. A client presents it as
    // ws://<pc-ip>:<port>/?token=<token>.
    auto* tokenRow = new QWidget(tciTab);
    auto* tokenLayout = new QHBoxLayout(tokenRow);
    tokenLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_tciTokenEdit = new QLineEdit(tciTab);
    _mainWindow->_tciTokenEdit->setPlaceholderText("blank = no token (local network only)");
    tokenLayout->addWidget(_mainWindow->_tciTokenEdit);
    connect(_mainWindow->_tciTokenEdit, &QLineEdit::editingFinished, _mainWindow, &MainWindow::OnTciTokenEdited);
    auto* tokenGenerate = new QPushButton("Generate", tciTab);
    connect(tokenGenerate, &QPushButton::clicked, _mainWindow->_tciTokenEdit, [mw = _mainWindow] {
        mw->_tciTokenEdit->setText(hl2::tci::GenerateAccessToken());
        mw->OnTciTokenEdited(); // apply now - a generated token that isn't enforced would be misleading
    });
    tokenLayout->addWidget(tokenGenerate);
    auto* tokenCopy = new QPushButton("Copy address", tciTab);
    connect(tokenCopy, &QPushButton::clicked, _mainWindow, [mw = _mainWindow] {
        mw->OnTciTokenEdited(); // make sure the token being copied is the one actually enforced
        QString host = "<pc-ip>";
        for (const QHostAddress& addr : QNetworkInterface::allAddresses()) {
            if (addr.protocol() == QAbstractSocket::IPv4Protocol && !addr.isLoopback() &&
                hl2::tci::IsLocalNetworkAddress(addr)) {
                host = addr.toString();
                break;
            }
        }
        const QString port = mw->_tciBindEdit->text().section(':', 1, 1).trimmed();
        QString url = QString("ws://%1:%2/").arg(host, port.isEmpty() ? "50001" : port);
        if (!mw->_tciTokenEdit->text().trimmed().isEmpty()) url += "?token=" + mw->_tciTokenEdit->text().trimmed();
        QGuiApplication::clipboard()->setText(url);
    });
    tokenLayout->addWidget(tokenCopy);
    PersistLineEdit(_mainWindow->_tciTokenEdit, "tci/accessToken");
    tciForm->addRow("Access token:", tokenRow);

    // Remote access over Tailscale, 2026-09-20 (user wants to use the phone app away from home). OFF by default:
    // the server otherwise only accepts local-network peers, and stays that way for the public internet either way.
    _mainWindow->_tciAllowTailscaleCheck = new QCheckBox("Allow remote access over Tailscale (needs an access token)", tciTab);
    _mainWindow->_tciAllowTailscaleCheck->setChecked(false);
    connect(_mainWindow->_tciAllowTailscaleCheck, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow](bool checked) {
        if (mw->_tciServer) mw->_tciServer->SetAllowTailscale(checked);
    });
    PersistCheck(_mainWindow->_tciAllowTailscaleCheck, "tci/allowTailscale");
    tciForm->addRow(_mainWindow->_tciAllowTailscaleCheck);

    // The Loupedeck CT dial plugged into this PC needs no token (user, 2026-11-30). See TciServer::SetAllowLocalDial.
    auto* localDialCheck = new QCheckBox("Let the Loupedeck CT dial on this PC connect without a token", tciTab);
    localDialCheck->setChecked(true);
    connect(localDialCheck, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow](bool checked) {
        if (mw->_tciServer) mw->_tciServer->SetAllowLocalDial(checked);
    });
    PersistCheck(localDialCheck, "tci/allowLocalDial");
    tciForm->addRow(localDialCheck);
    if (!hl2::gui::LoupedeckInstalled()) {   // not installed: not offered, and nothing is let in without a token (the saved choice is kept)
        localDialCheck->setVisible(false);
        if (_mainWindow->_tciServer) _mainWindow->_tciServer->SetAllowLocalDial(false);
    }

    // Phone discovery (2026-10-09): the phone app can find this PC by itself. Only takes effect when the server is started.
    _mainWindow->_tciAnswerDiscoveryCheck = new QCheckBox("Let the phone app find this PC on my network", tciTab);
    _mainWindow->_tciAnswerDiscoveryCheck->setChecked(true);
    PersistCheck(_mainWindow->_tciAnswerDiscoveryCheck, "tci/answerDiscovery");
    tciForm->addRow(_mainWindow->_tciAnswerDiscoveryCheck);
    // Protocol/device emulation, 2026-09-07 - real root cause of
    // ATR_Control.exe connecting but never showing frequency/mode: this
    // server always advertised itself as "Transmission One SDR (C++23)", but real TCI
    // clients are built against the actual reference implementation and
    // check for it by name - see TciServer::SetEmulateExpertSdr3Protocol's
    // own remarks (tci_server.hpp) for the full story, confirmed directly
    // against real reference's own TCIServer.cs. Defaults match a known-good reference implementation's own
    // real defaults exactly (ExpertSDR3 protocol on, SunSDR2PRO device
    // off - HERMESLITE is already this hardware's correct real name).
    _mainWindow->_tciEmulateExpertSdr3Check = new QCheckBox("Emulate ExpertSDR3 protocol", tciTab);
    _mainWindow->_tciEmulateExpertSdr3Check->setChecked(true);
    connect(_mainWindow->_tciEmulateExpertSdr3Check, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow](bool checked) {
        if (mw->_tciServer) mw->_tciServer->SetEmulateExpertSdr3Protocol(checked);
    });
    PersistCheck(_mainWindow->_tciEmulateExpertSdr3Check, "tci/emulateExpertSdr3Protocol");
    tciForm->addRow(_mainWindow->_tciEmulateExpertSdr3Check);

    _mainWindow->_tciEmulateSunSdr2ProCheck = new QCheckBox("Emulate SunSDR2Pro device", tciTab);
    _mainWindow->_tciEmulateSunSdr2ProCheck->setChecked(false);
    connect(_mainWindow->_tciEmulateSunSdr2ProCheck, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow](bool checked) {
        if (mw->_tciServer) mw->_tciServer->SetEmulateSunSdr2Pro(checked);
    });
    PersistCheck(_mainWindow->_tciEmulateSunSdr2ProCheck, "tci/emulateSunSdr2Pro");
    tciForm->addRow(_mainWindow->_tciEmulateSunSdr2ProCheck);

    _mainWindow->_tciStartStopButton = new QPushButton("Start", tciTab);
    connect(_mainWindow->_tciStartStopButton, &QPushButton::clicked, _mainWindow, &MainWindow::OnTciStartStopClicked);
    tciForm->addRow(_mainWindow->_tciStartStopButton);
    _mainWindow->_tciStatusLabel = new QLabel("Stopped", tciTab);
    tciForm->addRow("Status:", _mainWindow->_tciStatusLabel);

    // Off by default (user, 2026-11-30: so the Loupedeck CT dial connects without pressing Start each time). Read at start-up by
    // MainWindow::showEvent, which presses the same Start button, with the same address, token and permissions.
    auto* startOnOpenCheck = new QCheckBox("Start the TCI server when Transmission One opens", tciTab);
    startOnOpenCheck->setChecked(false);
    PersistCheck(startOnOpenCheck, "tci/startOnLaunch");
    tciForm->addRow(startOnOpenCheck);

    // ---- Remote access, 2026-11-07 ----
    // What the phone (or another program using the access token) may do, who is connected, and a
    // kill switch. A red banner also shows on the main window while anyone remote is connected. Listening is always allowed.
    auto* accessGroup = new QGroupBox("Remote access", tciTab);
    auto* accessLayout = new QVBoxLayout(accessGroup);
    auto* accessHint = new QLabel(
        "Applies to the phone app and any other program that connects WITH the access token. Listening is always allowed. "
        "Programs on your own network that connect without a token are not affected by this switch.",
        accessGroup);
    accessHint->setWordWrap(true);
    accessLayout->addWidget(accessHint);
    _mainWindow->_remoteControlsCheck = new QCheckBox("Allow tuning, mode and receiver controls", accessGroup);
    _mainWindow->_remoteControlsCheck->setChecked(true);   // on by default: the phone could always do this
    connect(_mainWindow->_remoteControlsCheck, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow] { mw->ApplyRemotePermissions(); });
    PersistCheck(_mainWindow->_remoteControlsCheck, "tci/remote/allowControls");
    accessLayout->addWidget(_mainWindow->_remoteControlsCheck);
    accessLayout->addWidget(new QLabel("Connected now:", accessGroup));
    _mainWindow->_remoteRosterTable = new QTableWidget(0, 3, accessGroup);
    _mainWindow->_remoteRosterTable->setHorizontalHeaderLabels({"Address", "Access", "Connected for"});
    _mainWindow->_remoteRosterTable->horizontalHeader()->setStretchLastSection(true);
    _mainWindow->_remoteRosterTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _mainWindow->_remoteRosterTable->setSelectionMode(QAbstractItemView::NoSelection);
    _mainWindow->_remoteRosterTable->setMinimumHeight(90);
    _mainWindow->_remoteRosterTable->setMaximumHeight(140);
    accessLayout->addWidget(_mainWindow->_remoteRosterTable);
    _mainWindow->_remoteDisconnectAllButton = new QPushButton("Disconnect all", accessGroup);
    _mainWindow->_remoteDisconnectAllButton->setEnabled(false);
    connect(_mainWindow->_remoteDisconnectAllButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow] { mw->OnRemoteDisconnectAllClicked(); });
    accessLayout->addWidget(_mainWindow->_remoteDisconnectAllButton, 0, Qt::AlignLeft);
    tciForm->addRow(accessGroup);

    // ---- Remote transmit (a phone/TCI client transmitting through this app), 2026-09-19 ----
    // All rules are enforced by RemoteTxGate (tci_remote_tx_gate.hpp); this group is the operator's
    // control panel for it. The master switch is deliberately NOT persisted - it is OFF every launch.
    auto* remoteGroup = new QGroupBox("Remote transmit (phone)", tciTab);
    auto* remoteForm = new QFormLayout(remoteGroup);
    auto* remoteHint = new QLabel(
        "Lets a connected phone/TCI client key this radio. It needs an access token that the client presented (unless the "
        "testing box below is ticked). PTT must name signal source TCI (so your room microphone is never transmitted), and the phone's "
        "own audio replaces the microphone. The phone must keep sending something valid (a heartbeat) or transmission "
        "stops; it also stops at the time limits below, if the phone disconnects, if you press PTT/TUNE off, or on "
        "any local safety trip. Frequency, mode and drive are frozen while it transmits. Pressing PTT locally always "
        "takes priority. The app's own 3-minute TX timer and SWR trip stay active underneath.",
        remoteGroup);
    remoteHint->setWordWrap(true);
    remoteForm->addRow(remoteHint);

    _mainWindow->_remoteTxEnableCheck = new QCheckBox("Allow remote TX", remoteGroup);
    _mainWindow->_remoteTxEnableCheck->setChecked(false); // never persisted, never defaulted on
    connect(_mainWindow->_remoteTxEnableCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnRemoteTxEnableToggled);
    _mainWindow->_remoteTxEnableCheck->setToolTip("Master switch for remote transmit. Off every time the program starts.\n"
                                                  "Needs an access token unless the testing box below is ticked.");
    remoteForm->addRow(_mainWindow->_remoteTxEnableCheck);

    _mainWindow->_remoteTxNoTokenCheck = new QCheckBox("Testing: no token needed on the local network", remoteGroup);
    _mainWindow->_remoteTxNoTokenCheck->setChecked(false); // never persisted
    _mainWindow->_remoteTxNoTokenCheck->setToolTip("Lets any app on this PC or your local network connect and transmit without the access token.\n"
                                                   "Web pages and Tailscale are not included. Off every time the program starts.\n"
                                                   "Does nothing unless 'Allow remote TX' is also ticked. 'Controls' being off applies to these apps too.");
    connect(_mainWindow->_remoteTxNoTokenCheck, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow](bool on) {
        // Without a token the master switch cannot stay on once this is off.
        if (!on && mw->_tciTokenEdit && mw->_tciTokenEdit->text().trimmed().isEmpty()) mw->_remoteTxEnableCheck->setChecked(false);
        mw->ApplyRemoteTxPolicy();
    });
    remoteForm->addRow(_mainWindow->_remoteTxNoTokenCheck);

    _mainWindow->_remoteTxMaxPttSpin = new QSpinBox(remoteGroup);
    _mainWindow->_remoteTxMaxPttSpin->setRange(5, 180); // the app's own TX timer is 3 minutes; this can only be shorter
    _mainWindow->_remoteTxMaxPttSpin->setValue(60);
    _mainWindow->_remoteTxMaxPttSpin->setSuffix(" s");
    PersistSpin(_mainWindow->_remoteTxMaxPttSpin, "tci/remoteTx/maxPttSeconds");
    connect(_mainWindow->_remoteTxMaxPttSpin, &QSpinBox::valueChanged, _mainWindow, [mw = _mainWindow] { mw->ApplyRemoteTxPolicy(); });
    remoteForm->addRow("Max remote PTT time:", _mainWindow->_remoteTxMaxPttSpin);

    _mainWindow->_remoteTxMaxTuneSpin = new QSpinBox(remoteGroup);
    _mainWindow->_remoteTxMaxTuneSpin->setRange(2, 60);
    _mainWindow->_remoteTxMaxTuneSpin->setValue(10);
    _mainWindow->_remoteTxMaxTuneSpin->setSuffix(" s");
    PersistSpin(_mainWindow->_remoteTxMaxTuneSpin, "tci/remoteTx/maxTuneSeconds");
    connect(_mainWindow->_remoteTxMaxTuneSpin, &QSpinBox::valueChanged, _mainWindow, [mw = _mainWindow] { mw->ApplyRemoteTxPolicy(); });
    remoteForm->addRow("Max remote TUNE time:", _mainWindow->_remoteTxMaxTuneSpin);

    _mainWindow->_remoteTxHeartbeatSpin = new QSpinBox(remoteGroup);
    _mainWindow->_remoteTxHeartbeatSpin->setRange(500, 5000);
    _mainWindow->_remoteTxHeartbeatSpin->setSingleStep(100);
    _mainWindow->_remoteTxHeartbeatSpin->setValue(1500);
    _mainWindow->_remoteTxHeartbeatSpin->setSuffix(" ms");
    PersistSpin(_mainWindow->_remoteTxHeartbeatSpin, "tci/remoteTx/heartbeatMs");
    connect(_mainWindow->_remoteTxHeartbeatSpin, &QSpinBox::valueChanged, _mainWindow, [mw = _mainWindow] { mw->ApplyRemoteTxPolicy(); });
    remoteForm->addRow("Heartbeat timeout:", _mainWindow->_remoteTxHeartbeatSpin);

    _mainWindow->_remoteTxDriveCapSpin = new QSpinBox(remoteGroup);
    _mainWindow->_remoteTxDriveCapSpin->setRange(1, 100);
    _mainWindow->_remoteTxDriveCapSpin->setValue(20);
    _mainWindow->_remoteTxDriveCapSpin->setSuffix(" %");
    PersistSpin(_mainWindow->_remoteTxDriveCapSpin, "tci/remoteTx/driveCapPercent");
    remoteForm->addRow("Remote drive limit:", _mainWindow->_remoteTxDriveCapSpin);

    _mainWindow->_remoteTxStatusLabel = new QLabel("OFF", remoteGroup);
    remoteForm->addRow("Remote TX:", _mainWindow->_remoteTxStatusLabel);
    tciForm->addRow(remoteGroup);
    tciForm->insertRow(0, new QLabel("<b>TCI server</b>", tciTab));
    tciForm->addRow(BuildWsjtxLinkSection(tciTab));

    // Narrower, left-aligned form (user, 2026-09-21: same as the Audio / External Devices tabs).
    tabs->addTab(NarrowLeftAlignedPage(tciTab, 600, tabs), "Network");
    _mainWindow->ApplyRemoteTxPolicy(); // start from the (switched-off) UI state, with the saved limits
}

// CAT control tab, 2026-09-21 (user reversed the earlier no-CAT decision so the app works with older accessories:
// loggers, band decoders, amps, tuners). Three independent serial ports, each fully user-configurable (COM port,
// baud, data bits, parity, stop bits, flow control, and which rig ID it reports), all speaking Kenwood TS-2000 CAT
// (see hl2::cat::KenwoodCatParser). Any change applies immediately and is remembered; an enabled port opens at
// launch and reopens by itself if its adapter is unplugged and returns.
QGroupBox* SettingsWindow::BuildWsjtxLinkSection(QWidget* parent) {
    auto* box = new QGroupBox("WSJT-X Link", parent);
    box->setObjectName("wsjtxLinkSection");
    auto* form = new QFormLayout(box);
    const QSettings settings;

    auto* intro = new QLabel(
        "Takes the messages WSJT-X (or JTDX) sends over the network: contacts you log there go into this logbook, and its decodes "
        "show in Digital Decodes and on the globe. In WSJT-X, Settings > Reporting > UDP Server must match the address and port here. "
        "It only listens; it does not control the radio (use CAT or TCI for that).",
        box);
    intro->setWordWrap(true);
    form->addRow(intro);

    auto* enable = new QCheckBox("Listen for WSJT-X", box);
    enable->setChecked(settings.value("wsjtxLink/enabled", false).toBool());
    enable->setToolTip("Receive messages from WSJT-X on the address and port below.");
    form->addRow(enable);

    auto* address = new QLineEdit(settings.value("wsjtxLink/address", "127.0.0.1").toString(), box);
    address->setToolTip("127.0.0.1 for WSJT-X on this PC. A multicast address such as 224.0.0.1 lets several programs share the messages.");
    form->addRow("Listening address:", address);

    auto* port = new QSpinBox(box);
    port->setRange(1, 65535);
    port->setValue(settings.value("wsjtxLink/port", 2237).toInt());
    port->setToolTip("WSJT-X sends to port 2237 unless you have changed it.");
    form->addRow("Port:", port);

    auto* logContacts = new QCheckBox("Add logged contacts to the logbook", box);
    logContacts->setChecked(settings.value("wsjtxLink/logContacts", true).toBool());
    logContacts->setToolTip("A contact logged in WSJT-X is added here, and uploaded to any log services you have switched on.");
    form->addRow(logContacts);

    auto* showDecodes = new QCheckBox("Show decodes and the station being worked", box);
    showDecodes->setChecked(settings.value("wsjtxLink/showDecodes", true).toBool());
    showDecodes->setToolTip("WSJT-X decodes appear in Digital Decodes, and stations that give a grid square appear on the globe.");
    form->addRow(showDecodes);

    auto* status = new QLabel(_mainWindow->WsjtxLinkStatusText(), box);
    status->setWordWrap(true);
    form->addRow("Status:", status);
    auto* statusTimer = new QTimer(box);
    connect(statusTimer, &QTimer::timeout, status, [this, status] {
        if (status->isVisible()) status->setText(_mainWindow->WsjtxLinkStatusText());
    });
    statusTimer->start(1000);

    const auto apply = [this, status] {
        _mainWindow->ApplyWsjtxLinkSettings();
        status->setText(_mainWindow->WsjtxLinkStatusText());
    };
    connect(enable, &QCheckBox::toggled, box, [apply](bool on) { QSettings().setValue("wsjtxLink/enabled", on); apply(); });
    connect(address, &QLineEdit::editingFinished, box, [apply, address] {
        if (QSettings().value("wsjtxLink/address", "127.0.0.1").toString() == address->text().trimmed()) return;
        QSettings().setValue("wsjtxLink/address", address->text().trimmed());
        apply();
    });
    connect(port, &QSpinBox::editingFinished, box, [apply, port] {
        if (QSettings().value("wsjtxLink/port", 2237).toInt() == port->value()) return;
        QSettings().setValue("wsjtxLink/port", port->value());
        apply();
    });
    connect(logContacts, &QCheckBox::toggled, box, [](bool on) { QSettings().setValue("wsjtxLink/logContacts", on); });
    connect(showDecodes, &QCheckBox::toggled, box, [](bool on) { QSettings().setValue("wsjtxLink/showDecodes", on); });
    return box;
}

QGroupBox* SettingsWindow::BuildCatSection(QWidget* parent) {
    _mainWindow->EnsureCatPorts();

    // User (2026-09-21): CAT lives inside the External Devices tab, not as a tab of its own.
    auto* catTab = new QGroupBox("CAT Control", parent);
    catTab->setObjectName("catSection");
    auto* catLayout = new QVBoxLayout(catTab);

    auto* intro = new QLabel(
        "CAT lets loggers, band decoders, amplifiers and tuners follow and tune Transmission One SDR over a serial port "
        "(Kenwood TS-2000 commands, the same as most SDR console software). For software on this PC, use one half of a virtual COM "
        "port pair (e.g. com0com) and point the software at the other half, or use CAT 4 below (a plain TCP "
        "connection, no virtual COM port needed - loopback only, this PC only). Reading and tuning always work; "
        "transmitting (PTT) is off until you switch it on below.",
        catTab);
    intro->setWordWrap(true);
    catLayout->addWidget(intro);

    // Transmit (PTT) from CAT, stage 2. The master switch is OFF at every launch (never persisted): a program that
    // can key the transmitter has to be armed on purpose, each time. The dead-man time limit is remembered.
    auto* txGroup = new QGroupBox("Transmit (PTT) from CAT", catTab);
    auto* txForm = new QFormLayout(txGroup);
    _mainWindow->_catAllowPttCheck = new QCheckBox("Allow CAT PTT (off at every launch)", txGroup);
    _mainWindow->_catAllowPttCheck->setChecked(false);
    txForm->addRow(_mainWindow->_catAllowPttCheck);
    _mainWindow->_catMaxTxSpin = new QSpinBox(txGroup);
    _mainWindow->_catMaxTxSpin->setRange(1, 600);
    _mainWindow->_catMaxTxSpin->setValue(120);
    _mainWindow->_catMaxTxSpin->setSuffix(" s");
    PersistSpin(_mainWindow->_catMaxTxSpin, "cat/maxTxSeconds");
    txForm->addRow("Max transmit time:", _mainWindow->_catMaxTxSpin);
    _mainWindow->_catTxStatusLabel = new QLabel("OFF", txGroup);
    txForm->addRow("Status:", _mainWindow->_catTxStatusLabel);
    auto* txHint = new QLabel(
        "A CAT transmission also ends immediately when the RX; command arrives, when the port that started it closes "
        "or is unplugged, when you switch this off, or when you press PTT off yourself. A program that keeps sending "
        "TX; after a forced end is locked out until it stops.",
        txGroup);
    txHint->setWordWrap(true);
    txForm->addRow(txHint);
    connect(_mainWindow->_catMaxTxSpin, &QSpinBox::valueChanged, _mainWindow, [mw = _mainWindow](int) { mw->ApplyCatTxPolicy(); });
    connect(_mainWindow->_catAllowPttCheck, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow, this](bool on) {
        if (on) {
            const auto answer = QMessageBox::question(
                this, "Allow CAT PTT",
                "This lets any program connected to an enabled CAT port key your transmitter (TX audio comes from your "
                "normal TX source).\n\nIt ends after the time limit, when the port closes, or when you press PTT off.\n\n"
                "Enable CAT PTT?",
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
            if (answer != QMessageBox::Yes) {
                QSignalBlocker blocker(mw->_catAllowPttCheck);
                mw->_catAllowPttCheck->setChecked(false);
                return;
            }
            mw->statusBar()->showMessage("CAT PTT is ENABLED - a connected CAT program can transmit", 8000);
        } else {
            mw->statusBar()->showMessage("CAT PTT switched off", 5000);
        }
        mw->ApplyCatTxPolicy(); // switching OFF ends any running CAT TX at once
    });
    _mainWindow->ApplyCatTxPolicy(); // start from the (switched-off) state with the saved time limit
    catLayout->addWidget(txGroup);

    // Live CAT traffic monitor (stage 3): what each port received ("<") and answered (">"), to see at a glance what a
    // connected program is asking for. Hidden until ticked; keeps only the last few hundred lines.
    auto* trafficCheck = new QCheckBox("Show CAT traffic", catTab);
    auto* trafficLog = new QPlainTextEdit(catTab);
    trafficLog->setReadOnly(true);
    trafficLog->setMaximumBlockCount(400);
    trafficLog->setMinimumHeight(140);
    trafficLog->setMaximumHeight(200);
    trafficLog->setPlaceholderText("Nothing received yet");
    trafficLog->setVisible(false);
    connect(trafficCheck, &QCheckBox::toggled, trafficLog, &QWidget::setVisible);
    for (int i = 0; i < 3; i++) {
        if (CatSerialPort* port = _mainWindow->CatPort(i)) {
            connect(port, &CatSerialPort::Traffic, trafficLog, [trafficLog, trafficCheck](int index, bool received, const QString& text) {
                if (!trafficCheck->isChecked()) return; // only pay for formatting while it is being watched
                trafficLog->appendPlainText(QString("CAT%1 %2 %3").arg(index + 1).arg(received ? "<" : ">").arg(text));
            });
        }
    }
    if (CatTcpServer* tcp = _mainWindow->CatTcp()) {
        connect(tcp, &CatTcpServer::Traffic, trafficLog, [trafficLog, trafficCheck](int index, bool received, const QString& text) {
            if (!trafficCheck->isChecked()) return;
            trafficLog->appendPlainText(QString("CAT%1 %2 %3").arg(index + 1).arg(received ? "<" : ">").arg(text));
        });
    }
    catLayout->addWidget(trafficCheck);
    catLayout->addWidget(trafficLog);

    auto refreshPortList = [](QComboBox* combo, const QString& keep) {
        combo->blockSignals(true);
        combo->clear();
        for (const QSerialPortInfo& info : QSerialPortInfo::availablePorts()) {
            const QString text = info.description().isEmpty() ? info.portName()
                                                              : QString("%1 - %2").arg(info.portName(), info.description());
            combo->addItem(text, info.portName());
        }
        // A saved port that is not currently present (adapter unplugged) stays selectable so the setting is not lost.
        if (!keep.isEmpty() && combo->findData(keep) < 0) combo->addItem(keep + " (not present)", keep);
        const int idx = combo->findData(keep);
        combo->setCurrentIndex(idx >= 0 ? idx : -1);
        combo->blockSignals(false);
    };

    // CAT 1-4 laid out 2 per row instead of stacked top to bottom (2026-09-22, user ask).
    auto* catGrid = new QWidget(catTab);
    auto* catGridLayout = new QGridLayout(catGrid);
    catGridLayout->setHorizontalSpacing(24);
    catGridLayout->setVerticalSpacing(16);
    catLayout->addWidget(catGrid);

    for (int i = 0; i < 3; i++) {
        CatSerialPort* port = _mainWindow->CatPort(i);
        const CatPortConfig saved = port ? port->Config() : CatPortConfig::Load(i);

        auto* group = new QGroupBox(QString("CAT %1").arg(i + 1), catTab);
        group->setMinimumWidth(320); // matches the accessory panels above - room for "Software (XON/XOFF)" etc. to display clean
        auto* form = new QFormLayout(group);

        auto* enableCheck = new QCheckBox("Enable", group);
        enableCheck->setChecked(saved.enabled);
        form->addRow(enableCheck);

        auto* portCombo = new QComboBox(group);
        auto* refreshButton = new QPushButton("Refresh", group);
        auto* portRow = new QWidget(group);
        auto* portRowLayout = new QHBoxLayout(portRow);
        portRowLayout->setContentsMargins(0, 0, 0, 0);
        portRowLayout->addWidget(portCombo, 1);
        portRowLayout->addWidget(refreshButton);
        form->addRow("COM port:", portRow);
        refreshPortList(portCombo, saved.portName);

        auto* baudCombo = new QComboBox(group);
        for (int b : {1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200}) baudCombo->addItem(QString::number(b), b);
        if (baudCombo->findData(saved.baud) < 0) baudCombo->addItem(QString::number(saved.baud), saved.baud);
        baudCombo->setCurrentIndex(baudCombo->findData(saved.baud));
        form->addRow("Baud rate:", baudCombo);

        auto* dataBitsCombo = new QComboBox(group);
        dataBitsCombo->addItem("8", 8);
        dataBitsCombo->addItem("7", 7);
        dataBitsCombo->setCurrentIndex(dataBitsCombo->findData(saved.dataBits));
        form->addRow("Data bits:", dataBitsCombo);

        auto* parityCombo = new QComboBox(group);
        parityCombo->addItem("None", 0);
        parityCombo->addItem("Even", 1);
        parityCombo->addItem("Odd", 2);
        parityCombo->setCurrentIndex(parityCombo->findData(saved.parity));
        form->addRow("Parity:", parityCombo);

        auto* stopBitsCombo = new QComboBox(group);
        stopBitsCombo->addItem("1", 1);
        stopBitsCombo->addItem("2", 2);
        stopBitsCombo->setCurrentIndex(stopBitsCombo->findData(saved.stopBits));
        form->addRow("Stop bits:", stopBitsCombo);

        auto* flowCombo = new QComboBox(group);
        flowCombo->addItem("None", 0);
        flowCombo->addItem("Hardware (RTS/CTS)", 1);
        flowCombo->addItem("Software (XON/XOFF)", 2);
        flowCombo->setCurrentIndex(flowCombo->findData(saved.flowControl));
        form->addRow("Flow control:", flowCombo);

        auto* rigCombo = new QComboBox(group);
        rigCombo->addItem("Kenwood TS-2000 (ID 019)", 19);
        rigCombo->addItem("Kenwood TS-480 (ID 020)", 20);
        rigCombo->addItem("Kenwood TS-50S (ID 013)", 13);
        rigCombo->addItem("SDR-1000 (ID 900)", 900);
        rigCombo->setCurrentIndex(std::max(0, rigCombo->findData(saved.rigId)));
        form->addRow("Reports as:", rigCombo);

        auto* statusLabel = new QLabel(port ? port->Status() : QString("Off"), group);
        statusLabel->setWordWrap(true);
        form->addRow("Status:", statusLabel);

        // Collect the widgets into a config, remember it, and (re)open the port - on every change.
        auto apply = [i, port, enableCheck, portCombo, baudCombo, dataBitsCombo, parityCombo, stopBitsCombo, flowCombo, rigCombo]() {
            CatPortConfig c;
            c.enabled = enableCheck->isChecked();
            c.portName = portCombo->currentData().toString();
            c.baud = baudCombo->currentData().toInt();
            c.dataBits = dataBitsCombo->currentData().toInt();
            c.parity = parityCombo->currentData().toInt();
            c.stopBits = stopBitsCombo->currentData().toInt();
            c.flowControl = flowCombo->currentData().toInt();
            c.rigId = rigCombo->currentData().toInt();
            c.Save(i);
            if (port) port->Apply(c);
        };
        connect(enableCheck, &QCheckBox::toggled, group, apply);
        connect(portCombo, &QComboBox::currentIndexChanged, group, apply);
        for (QComboBox* combo : {baudCombo, dataBitsCombo, parityCombo, stopBitsCombo, flowCombo, rigCombo})
            connect(combo, &QComboBox::currentIndexChanged, group, apply);
        connect(refreshButton, &QPushButton::clicked, group, [refreshPortList, portCombo]() {
            refreshPortList(portCombo, portCombo->currentData().toString());
        });

        if (port) {
            // Live status, plus a running count of commands answered.
            auto update = [port, statusLabel]() {
                QString text = port->Status();
                if (port->IsOpen()) text += QString(" - %1 commands").arg(port->CommandCount());
                statusLabel->setText(text);
            };
            connect(port, &CatSerialPort::StatusChanged, group, [update](int, const QString&) { update(); });
            auto* timer = new QTimer(group);
            timer->setInterval(1000);
            connect(timer, &QTimer::timeout, group, update);
            timer->start();
            update();
        }

        catGridLayout->addWidget(group, i / 2, i % 2);
    }

    // CAT 4: TCP CAT, 2026-09-22 - a network socket for software that expects a TCP CAT connection instead of a
    // virtual COM port. Loopback-only (127.0.0.1), no LAN option - see CatTcpServer's own header remarks for why.
    if (CatTcpServer* tcp = _mainWindow->CatTcp()) {
        const CatTcpConfig saved = tcp->Config();
        auto* group = new QGroupBox("CAT 4 (TCP, this PC only)", catTab);
        group->setMinimumWidth(320); // matches CAT 1-3 and the accessory panels above
        auto* form = new QFormLayout(group);

        auto* enableCheck = new QCheckBox("Enable", group);
        enableCheck->setChecked(saved.enabled);
        form->addRow(enableCheck);

        auto* portSpin = new QSpinBox(group);
        portSpin->setRange(0, 65535);   // 0 = not chosen yet
        portSpin->setValue(saved.tcpPort);
        form->addRow("TCP port:", portSpin);

        auto* protocolCombo = new QComboBox(group);
        protocolCombo->addItem("Kenwood TS-2000 CAT", 0);
        protocolCombo->addItem("Hamlib rigctl (NET rigctl, port 4532)", 1);
        protocolCombo->setCurrentIndex(std::max(0, protocolCombo->findData(saved.protocol)));
        form->addRow("Protocol:", protocolCombo);

        auto* rigCombo = new QComboBox(group);
        rigCombo->addItem("Kenwood TS-2000 (ID 019)", 19);
        rigCombo->addItem("Kenwood TS-480 (ID 020)", 20);
        rigCombo->addItem("Kenwood TS-50S (ID 013)", 13);
        rigCombo->addItem("SDR-1000 (ID 900)", 900);
        rigCombo->setCurrentIndex(std::max(0, rigCombo->findData(saved.rigId)));
        form->addRow("Reports as:", rigCombo);

        auto* hint = new QLabel(
            "Connects to 127.0.0.1 only - never reachable from another PC or over the network, even with Tailscale "
            "on, because a CAT connection can key the transmitter.",
            group);
        hint->setWordWrap(true);
        form->addRow(hint);

        auto* statusLabel = new QLabel(tcp->Status(), group);
        statusLabel->setWordWrap(true);
        form->addRow("Status:", statusLabel);

        auto apply = [tcp, enableCheck, portSpin, protocolCombo, rigCombo]() {
            CatTcpConfig c;
            c.enabled = enableCheck->isChecked();
            c.tcpPort = static_cast<quint16>(portSpin->value());
            c.protocol = protocolCombo->currentData().toInt();
            c.rigId = rigCombo->currentData().toInt();
            rigCombo->setEnabled(c.protocol == 0); // "Reports as" is a Kenwood ID; Hamlib has no such field
            c.Save();
            tcp->Apply(c);
        };
        rigCombo->setEnabled(saved.protocol == 0);
        connect(enableCheck, &QCheckBox::toggled, group, apply);
        connect(portSpin, &QSpinBox::valueChanged, group, apply);
        connect(protocolCombo, &QComboBox::currentIndexChanged, group, apply);
        connect(rigCombo, &QComboBox::currentIndexChanged, group, apply);

        auto update = [tcp, statusLabel]() {
            QString text = tcp->Status();
            if (tcp->IsConnected()) text += QString(" - %1 commands").arg(tcp->CommandCount());
            statusLabel->setText(text);
        };
        connect(tcp, &CatTcpServer::StatusChanged, group, [update](const QString&) { update(); });
        auto* timer = new QTimer(group);
        timer->setInterval(1000);
        connect(timer, &QTimer::timeout, group, update);
        timer->start();

        catGridLayout->addWidget(group, 3 / 2, 3 % 2); // row 1, col 1 - the 4th of a 2x2 grid
    }

    return catTab;
}

void SettingsWindow::BuildAudioTab(QTabWidget* tabs) {
    auto* audioTab = new QWidget(tabs);
    auto* audioOuterLayout = new QVBoxLayout(audioTab);

    // --- Devices ---
    auto* devicesGroup = new QGroupBox("Devices", audioTab);
    auto* audioForm = new QFormLayout(devicesGroup);
    _mainWindow->_audioOutputCombo = new QComboBox(devicesGroup);
    audioForm->addRow("Output (speaker):", _mainWindow->_audioOutputCombo);
    _mainWindow->_audioInputCombo = new QComboBox(devicesGroup);
    audioForm->addRow("Input (mic):", _mainWindow->_audioInputCombo);
    auto* audioRefreshButton = new QPushButton("Refresh device list", devicesGroup);
    connect(audioRefreshButton, &QPushButton::clicked, _mainWindow, &MainWindow::PopulateAudioDeviceCombos);
    audioForm->addRow(audioRefreshButton);
    // Output buffer (2026-10-28, user: lag between tuning and hearing it): the speaker output's own WASAPI buffer, was fixed at 100 ms.
    auto* outputBufferSpin = new QSpinBox(devicesGroup);
    outputBufferSpin->setRange(10, 500);
    outputBufferSpin->setSuffix(" ms");
    outputBufferSpin->setValue(40);
    PersistSpin(outputBufferSpin, "audio/outputBufferMs");
    audioForm->addRow("Output buffer:", outputBufferSpin);
    auto* audioHint = new QLabel("Applies the next time you Connect.", devicesGroup);
    audioHint->setWordWrap(true);
    audioForm->addRow(audioHint);
    _mainWindow->PopulateAudioDeviceCombos();
    connect(_mainWindow->_audioOutputCombo, &QComboBox::currentIndexChanged, _mainWindow, [mw = _mainWindow](int) {
        if (!mw->_audioOutputCombo->currentData().isValid()) return;
        QSettings settings;
        settings.setValue("audio/outputDeviceId", mw->_audioOutputCombo->currentData().toString());
    });
    connect(_mainWindow->_audioInputCombo, &QComboBox::currentIndexChanged, _mainWindow, [mw = _mainWindow](int) {
        if (!mw->_audioInputCombo->currentData().isValid()) return;
        QSettings settings;
        settings.setValue("audio/inputDeviceId", mw->_audioInputCombo->currentData().toString());
        // Each microphone has its own wizard profiles: show this one's in the TX Profile list. Nothing is loaded.
        mw->RefreshTxProfileCombo();
    });

    // RX2's own independent audio output device, 2026-08-13 - see
    // MainWindow::_rx2AudioOutputCombo's own remarks (main_window.hpp) for
    // why this is output-only (RX2 is RX-only, no second TX/mic chain).
    _mainWindow->_rx2AudioOutputCombo = new QComboBox(devicesGroup);
    audioForm->addRow("RX2 Output (speaker):", _mainWindow->_rx2AudioOutputCombo);
    _mainWindow->PopulateRx2AudioDeviceCombo();
    connect(audioRefreshButton, &QPushButton::clicked, _mainWindow, &MainWindow::PopulateRx2AudioDeviceCombo);
    connect(_mainWindow->_rx2AudioOutputCombo, &QComboBox::currentIndexChanged, _mainWindow, [mw = _mainWindow](int) {
        if (!mw->_rx2AudioOutputCombo->currentData().isValid()) return;
        QSettings settings;
        settings.setValue("audio/rx2OutputDeviceId", mw->_rx2AudioOutputCombo->currentData().toString());
    });

    // ASIO backend selection, 2026-08-16 (see asio_device.hpp's own
    // remarks, and this project's own 2026-08-16 review of the reference implementation's
    // cmASIO settings screenshot for the IN/OUT pair + MIC source
    // design). A SEPARATE backend from the WASAPI Output/Input combos
    // above - selecting an ASIO driver here means those two combos are
    // simply not used at Connect time (ASIO owns both directions on one
    // device, see AsioDuplexDevice's own header remarks on why ASIO
    // can't split output/input across two different devices the way
    // WASAPI can).
    auto* asioGroup = new QGroupBox("ASIO", audioTab);
    auto* asioForm = new QFormLayout(asioGroup);

    // Real bug found 2026-09-19 (RX audio off-pitch, intermittent, only some launches): this used to call
    // ListAsioDrivers() right here at every startup. That starts PortAudio, which INITIALISES every
    // registered ASIO driver (MOTU CoreUAC, Focusrite x2 were all found loaded in the process even
    // with ASIO switched off) - a driver init can reset the interface's clock underneath the WASAPI
    // stream the app is opening at the same moment, playing RX audio at the wrong pitch. Startup must
    // not touch ASIO unless ASIO is the chosen backend: only the SAVED driver is listed here (no
    // enumeration), and the drivers are scanned on demand with the button below.
    _mainWindow->_audioBackendCombo = new QComboBox(audioTab);
    _mainWindow->_audioBackendCombo->addItem("WASAPI (Output/Input above)", QString());
    {
        QSettings savedBackend;
        const QString savedAsio = savedBackend.value("audio/asioDriverName").toString();
        if (savedBackend.value("audio/useAsio", false).toBool() && !savedAsio.isEmpty())
            _mainWindow->_audioBackendCombo->addItem(QString("ASIO: %1").arg(savedAsio), savedAsio);
    }
    auto* scanAsioButton = new QPushButton("Scan for ASIO drivers", audioTab);
    connect(scanAsioButton, &QPushButton::clicked, _mainWindow, [combo = _mainWindow->_audioBackendCombo]() {
        const QString current = combo->currentData().toString();
        const auto drivers = hl2::audio::ListAsioDrivers();
        QSignalBlocker blocker(combo); // clearing must not fire currentIndexChanged (it would save "ASIO off")
        combo->clear();
        combo->addItem("WASAPI (Output/Input above)", QString());
        for (const auto& d : drivers)
            combo->addItem(QString("ASIO: %1").arg(QString::fromStdString(d.name)), QString::fromStdString(d.id));
        if (!current.isEmpty() && combo->findData(current) < 0) combo->addItem(QString("ASIO: %1 (not detected)").arg(current), current);
        const int idx = combo->findData(current);
        combo->setCurrentIndex(idx >= 0 ? idx : 0);
    });
    auto* backendRow = new QWidget(audioTab);
    auto* backendLayout = new QHBoxLayout(backendRow);
    backendLayout->setContentsMargins(0, 0, 0, 0);
    backendLayout->addWidget(_mainWindow->_audioBackendCombo, 1);
    backendLayout->addWidget(scanAsioButton);
    asioForm->addRow("Backend:", backendRow);

    _mainWindow->_asioInputPairCombo = new QComboBox(audioTab);
    asioForm->addRow("IN pair:", _mainWindow->_asioInputPairCombo);
    _mainWindow->_asioOutputPairCombo = new QComboBox(audioTab);
    asioForm->addRow("OUT pair:", _mainWindow->_asioOutputPairCombo);

    auto* micSourceRow = new QWidget(audioTab);
    auto* micSourceLayout = new QHBoxLayout(micSourceRow);
    micSourceLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_asioMicSourceLeftRadio = new QRadioButton("Left (ch1)", audioTab);
    _mainWindow->_asioMicSourceRightRadio = new QRadioButton("Right (ch2)", audioTab);
    _mainWindow->_asioMicSourceBothRadio = new QRadioButton("Both", audioTab);
    auto* micSourceGroup = new QButtonGroup(audioTab);
    micSourceGroup->addButton(_mainWindow->_asioMicSourceLeftRadio, static_cast<int>(hl2::audio::AsioMicSource::Left));
    micSourceGroup->addButton(_mainWindow->_asioMicSourceRightRadio, static_cast<int>(hl2::audio::AsioMicSource::Right));
    micSourceGroup->addButton(_mainWindow->_asioMicSourceBothRadio, static_cast<int>(hl2::audio::AsioMicSource::Both));
    micSourceLayout->addWidget(_mainWindow->_asioMicSourceLeftRadio);
    micSourceLayout->addWidget(_mainWindow->_asioMicSourceRightRadio);
    micSourceLayout->addWidget(_mainWindow->_asioMicSourceBothRadio);
    micSourceLayout->addStretch();
    asioForm->addRow("MIC source:", micSourceRow);

    // Buffer size (2026-10-13, user: the MOTU M2 should run at 64 but showed 256): the ASIO buffer size requested from the driver at
    // Connect. "Driver default" leaves it to the driver's own control panel. The label shows what the driver is really running.
    auto* asioBufferRow = new QWidget(audioTab);
    auto* asioBufferLayout = new QHBoxLayout(asioBufferRow);
    asioBufferLayout->setContentsMargins(0, 0, 0, 0);
    auto* asioBufferCombo = new QComboBox(audioTab);
    asioBufferCombo->addItem("Driver default", 0);
    for (int frames : {32, 64, 128, 256, 512, 1024}) asioBufferCombo->addItem(QString("%1 samples").arg(frames), frames);
    PersistComboData(asioBufferCombo, "audio/asioBufferFrames");
    auto* asioBufferNow = new QLabel(audioTab);
    asioBufferNow->setStyleSheet("color: gray;");
    auto* asioBufferTimer = new QTimer(asioBufferNow);
    connect(asioBufferTimer, &QTimer::timeout, asioBufferNow, [mw = _mainWindow, asioBufferNow] {
        const int frames = mw->_asioDevice ? mw->_asioDevice->NativeBufferFrames() : 0;
        asioBufferNow->setText(frames > 0 ? QString("running at %1 samples").arg(frames) : QString());
    });
    asioBufferTimer->start(1000);
    asioBufferLayout->addWidget(asioBufferCombo);
    asioBufferLayout->addWidget(asioBufferNow);
    asioBufferLayout->addStretch();
    asioForm->addRow("Buffer size:", asioBufferRow);
    connect(_mainWindow->_audioBackendCombo, &QComboBox::currentIndexChanged, asioBufferCombo,
            [combo = _mainWindow->_audioBackendCombo, asioBufferCombo] { asioBufferCombo->setEnabled(!combo->currentData().toString().isEmpty()); });
    asioBufferCombo->setEnabled(!_mainWindow->_audioBackendCombo->currentData().toString().isEmpty());
    auto* asioRateRow = new QWidget(audioTab);
    auto* asioRateLayout = new QHBoxLayout(asioRateRow);
    asioRateLayout->setContentsMargins(0, 0, 0, 0);
    auto* asioRateCombo = new QComboBox(audioTab);
    asioRateCombo->addItem("48000 Hz (same as the radio)", 0);
    asioRateCombo->addItem("96000 Hz", 96000);
    asioRateCombo->addItem("192000 Hz", 192000);
    PersistComboData(asioRateCombo, "audio/asioSampleRate");
    auto* asioRateNow = new QLabel(audioTab);
    asioRateNow->setStyleSheet("color: gray;");
    auto* asioRateTimer = new QTimer(asioRateNow);
    connect(asioRateTimer, &QTimer::timeout, asioRateNow, [mw = _mainWindow, asioRateNow] {
        const int rate = mw->_asioDevice ? mw->_asioDevice->NativeSampleRate() : 0;
        asioRateNow->setText(rate > 0 ? QString("running at %1 Hz").arg(rate) : QString());
    });
    asioRateTimer->start(1000);
    asioRateLayout->addWidget(asioRateCombo);
    asioRateLayout->addWidget(asioRateNow);
    asioRateLayout->addStretch();
    asioForm->addRow("Sample rate:", asioRateRow);
    connect(_mainWindow->_audioBackendCombo, &QComboBox::currentIndexChanged, asioRateCombo,
            [combo = _mainWindow->_audioBackendCombo, asioRateCombo] { asioRateCombo->setEnabled(!combo->currentData().toString().isEmpty()); });
    asioRateCombo->setEnabled(!_mainWindow->_audioBackendCombo->currentData().toString().isEmpty());

    auto* asioHint = new QLabel(
        "ASIO uses ONE selected driver for both output and input together, replacing the WASAPI Output/Input above. "
        "Applies the next time you Connect.",
        audioTab);
    asioHint->setWordWrap(true);
    asioForm->addRow(asioHint);

    asioGroup->setLayout(asioForm);
    // Narrower, left-aligned groups (user, 2026-09-21: reduce the width of all the boxes on the Audio tab, like the
    // GUI tab). The combos inside shrink with their group.
    QGroupBox* virtualCablesGroup = BuildVirtualAudioCablesGroup(audioTab);
    for (QGroupBox* g : {devicesGroup, asioGroup, virtualCablesGroup}) {
        g->setMaximumWidth(g == devicesGroup ? 520 : 640); // ASIO hint text and the VAC rows need a little more
        audioOuterLayout->addWidget(g); // fills up to its maximum width, from the left
    }
    audioOuterLayout->addStretch();

    auto populateAsioPairs = [mw = _mainWindow](const std::string& driverName) {
        // Empty name = WASAPI backend: there is no ASIO driver to query (GetAsioChannelCounts("") would
        // resolve to the FIRST installed ASIO driver and initialise it - see the Backend combo's remarks).
        auto counts = driverName.empty() ? hl2::audio::AsioChannelCounts{} : hl2::audio::GetAsioChannelCounts(driverName);
        QComboBox* inCombo = mw->_asioInputPairCombo;
        QComboBox* outCombo = mw->_asioOutputPairCombo;
        // Repopulating must NOT save: clear()/addItem() would otherwise fire the pair combos' handlers and overwrite the
        // saved channel pairs with index 0 (e.g. ASIO ch3+4 -> WASAPI -> ASIO lost ch3+4). Block signals, then reselect
        // the saved pair if the driver still offers it.
        const QSignalBlocker inBlock(inCombo);
        const QSignalBlocker outBlock(outCombo);
        inCombo->clear();
        for (int ch = 0; ch + 1 < counts.inputChannels; ch += 2)
            inCombo->addItem(QString("ch%1+%2").arg(ch + 1).arg(ch + 2), ch);
        if (inCombo->count() == 0) inCombo->addItem("ch1+2", 0); // driver query failed/not selected - still show a usable default
        outCombo->clear();
        for (int ch = 0; ch + 1 < counts.outputChannels; ch += 2)
            outCombo->addItem(QString("ch%1+%2").arg(ch + 1).arg(ch + 2), ch);
        if (outCombo->count() == 0) outCombo->addItem("ch1+2", 0);
        QSettings saved;
        const int inIdx = inCombo->findData(saved.value("audio/asioInputChannel", 0).toInt());
        inCombo->setCurrentIndex(inIdx >= 0 ? inIdx : 0);
        const int outIdx = outCombo->findData(saved.value("audio/asioOutputChannel", 0).toInt());
        outCombo->setCurrentIndex(outIdx >= 0 ? outIdx : 0);
    };

    auto updateAsioRowsEnabled = [mw = _mainWindow]() {
        bool isAsio = !mw->_audioBackendCombo->currentData().toString().isEmpty();
        mw->_asioInputPairCombo->setEnabled(isAsio);
        mw->_asioOutputPairCombo->setEnabled(isAsio);
        mw->_asioMicSourceLeftRadio->setEnabled(isAsio);
        mw->_asioMicSourceRightRadio->setEnabled(isAsio);
        mw->_asioMicSourceBothRadio->setEnabled(isAsio);
    };

    // Restore, 2026-08-16 - same "read once at construction" pattern as
    // every other Audio tab control.
    QSettings asioSettings;
    bool useAsio = asioSettings.value("audio/useAsio", false).toBool();
    QString savedDriver = asioSettings.value("audio/asioDriverName").toString();
    if (useAsio) {
        int idx = _mainWindow->_audioBackendCombo->findData(savedDriver);
        _mainWindow->_audioBackendCombo->setCurrentIndex(idx >= 0 ? idx : 0);
    } else {
        _mainWindow->_audioBackendCombo->setCurrentIndex(0);
    }
    populateAsioPairs(_mainWindow->_audioBackendCombo->currentData().toString().toStdString());

    int savedInCh = asioSettings.value("audio/asioInputChannel", 0).toInt();
    int savedOutCh = asioSettings.value("audio/asioOutputChannel", 0).toInt();
    int inIdx = _mainWindow->_asioInputPairCombo->findData(savedInCh);
    _mainWindow->_asioInputPairCombo->setCurrentIndex(inIdx >= 0 ? inIdx : 0);
    int outIdx = _mainWindow->_asioOutputPairCombo->findData(savedOutCh);
    _mainWindow->_asioOutputPairCombo->setCurrentIndex(outIdx >= 0 ? outIdx : 0);

    int savedMicSource = asioSettings.value("audio/asioMicSource", static_cast<int>(hl2::audio::AsioMicSource::Both)).toInt();
    if (savedMicSource == static_cast<int>(hl2::audio::AsioMicSource::Left)) _mainWindow->_asioMicSourceLeftRadio->setChecked(true);
    else if (savedMicSource == static_cast<int>(hl2::audio::AsioMicSource::Right)) _mainWindow->_asioMicSourceRightRadio->setChecked(true);
    else _mainWindow->_asioMicSourceBothRadio->setChecked(true);

    updateAsioRowsEnabled();

    connect(
        _mainWindow->_audioBackendCombo, &QComboBox::currentIndexChanged, _mainWindow,
        [mw = _mainWindow, populateAsioPairs, updateAsioRowsEnabled](int) {
            QString driverId = mw->_audioBackendCombo->currentData().toString();
            QSettings settings;
            settings.setValue("audio/useAsio", !driverId.isEmpty());
            settings.setValue("audio/asioDriverName", driverId);
            populateAsioPairs(driverId.toStdString());
            updateAsioRowsEnabled();
        });
    connect(_mainWindow->_asioInputPairCombo, &QComboBox::currentIndexChanged, _mainWindow, [mw = _mainWindow](int) {
        if (!mw->_asioInputPairCombo->currentData().isValid()) return;
        QSettings().setValue("audio/asioInputChannel", mw->_asioInputPairCombo->currentData().toInt());
    });
    connect(_mainWindow->_asioOutputPairCombo, &QComboBox::currentIndexChanged, _mainWindow, [mw = _mainWindow](int) {
        if (!mw->_asioOutputPairCombo->currentData().isValid()) return;
        QSettings().setValue("audio/asioOutputChannel", mw->_asioOutputPairCombo->currentData().toInt());
    });
    connect(_mainWindow->_asioMicSourceLeftRadio, &QRadioButton::toggled, _mainWindow, [](bool checked) {
        if (checked) QSettings().setValue("audio/asioMicSource", static_cast<int>(hl2::audio::AsioMicSource::Left));
    });
    connect(_mainWindow->_asioMicSourceRightRadio, &QRadioButton::toggled, _mainWindow, [](bool checked) {
        if (checked) QSettings().setValue("audio/asioMicSource", static_cast<int>(hl2::audio::AsioMicSource::Right));
    });
    connect(_mainWindow->_asioMicSourceBothRadio, &QRadioButton::toggled, _mainWindow, [](bool checked) {
        if (checked) QSettings().setValue("audio/asioMicSource", static_cast<int>(hl2::audio::AsioMicSource::Both));
    });

    // Scrollable, 2026-09-11 - same real QScrollArea fix as BuildTxTab/
    // BuildRxTab/BuildGuiTab/BuildHl2OptionsTab's own remarks: three full
    // groups (Devices/ASIO/Virtual Audio Cables, the latter folded in
    // this same session) no longer fit a normal screen in one column.
    auto* audioScroll = new QScrollArea(tabs);
    audioScroll->setWidget(audioTab);
    audioScroll->setWidgetResizable(true);
    tabs->addTab(audioScroll, "Audio");
}

QGroupBox* SettingsWindow::BuildVirtualAudioCablesGroup(QWidget* parent) {
    // Folded into the Audio tab, 2026-09-11 (user: "move virtual audio
    // cables into the audio tab") - was its own top-level tab before.
    // `vacTab` itself IS the group now (was a bare QWidget) - every
    // existing VAC 1/VAC 2 sub-group below is untouched verbatim, only
    // the outer container and how the caller attaches it changed.
    auto* vacTab = new QGroupBox("Virtual Audio Cables", parent);
    auto* vacLayout = new QVBoxLayout(vacTab);

    // --- VAC 1 ---
    auto* vacGroup = new QGroupBox("VAC 1", vacTab);
    auto* vacForm = new QFormLayout(vacGroup);
    _mainWindow->_vacEnabledCheck = new QCheckBox(vacGroup);
    _mainWindow->_vacEnabledCheck->setChecked(false); // deliberately not defaulted to the live reference session's own VAC1-on state - see MainWindow::_vacEnabledCheck's own remarks
    vacForm->addRow("Enable:", _mainWindow->_vacEnabledCheck);
    // Real bug found+fixed 2026-08-23 (systematic settings-persistence
    // audit) - this manual connect only ever SAVED on change, never
    // RESTORED the persisted value at construction, so the Settings
    // window always displayed the hardcoded false/0.0/13.0 defaults
    // regardless of what was actually saved (ConnectWorker itself read
    // the real saved value correctly the whole time, main_window.cpp -
    // only this dialog's own display/edit path was broken, silently
    // overwriting the real saved value the moment the user touched the
    // wrong-looking control). PersistCheck both restores AND saves,
    // fixing both halves with the same real "vac/enabled" key.
    PersistCheck(_mainWindow->_vacEnabledCheck, "vac/enabled");
    _mainWindow->_vacOutputCombo = new QComboBox(vacGroup);
    vacForm->addRow("Output (RX audio to):", _mainWindow->_vacOutputCombo);
    _mainWindow->_vacInputCombo = new QComboBox(vacGroup);
    vacForm->addRow("Input (TX audio from):", _mainWindow->_vacInputCombo);
    auto* vacRefreshButton = new QPushButton("Refresh device list", vacGroup);
    connect(vacRefreshButton, &QPushButton::clicked, _mainWindow, &MainWindow::PopulateVacDeviceCombos);
    vacForm->addRow(vacRefreshButton);
    _mainWindow->_vacRxGainSpin = new QDoubleSpinBox(vacGroup);
    _mainWindow->_vacRxGainSpin->setRange(-20.0, 40.0);
    _mainWindow->_vacRxGainSpin->setSuffix(" dB");
    _mainWindow->_vacRxGainSpin->setValue(0.0); // real live reference VAC1_RX_Gain
    vacForm->addRow("RX Gain:", _mainWindow->_vacRxGainSpin);
    // Same real bug/fix as _vacEnabledCheck just above.
    PersistDoubleSpin(_mainWindow->_vacRxGainSpin, "vac/rxGainDb");
    _mainWindow->_vacTxGainSpin = new QDoubleSpinBox(vacGroup);
    _mainWindow->_vacTxGainSpin->setRange(-20.0, 40.0);
    _mainWindow->_vacTxGainSpin->setSuffix(" dB");
    _mainWindow->_vacTxGainSpin->setValue(13.0); // real live reference VAC1_TX_Gain
    vacForm->addRow("TX Gain:", _mainWindow->_vacTxGainSpin);
    // Same real bug/fix as _vacEnabledCheck just above.
    PersistDoubleSpin(_mainWindow->_vacTxGainSpin, "vac/txGainDb");
    // Buffer Size, 2026-08-23 - see _vacBufferMsSpin's own header remarks
    // (main_window.hpp) for the full real reference field provenance.
    _mainWindow->_vacBufferMsSpin = new QSpinBox(vacGroup);
    _mainWindow->_vacBufferMsSpin->setRange(10, 500);
    _mainWindow->_vacBufferMsSpin->setSuffix(" ms");
    _mainWindow->_vacBufferMsSpin->setValue(100); // matches WasapiPlayer/WasapiCapture's own long-standing default exactly
    PersistSpin(_mainWindow->_vacBufferMsSpin, "vac/bufferMs");
    vacForm->addRow("Buffer Size:", _mainWindow->_vacBufferMsSpin);
    {
        auto* matchCheck = new QCheckBox(vacGroup);
        matchCheck->setToolTip("<qt>Keeps this cable in step with the radio's audio, whose clock differs slightly: about 80 ms is held back and played "
                               "a hair fast or slow, so that the delay does not creep up and gaps do not build in over a long session. Affects the audio "
                               "sent to the cable (not Direct I/Q, and not transmit audio coming back). Applies the next time you Connect.</qt>");
        PersistCheck(matchCheck, "vac/clockMatch");
        vacForm->addRow("Clock matching:", matchCheck);
    }
    // Auto Enable for Digital modes, 2026-08-17 (real reference field
    // VAC1_Auto_On) - see _vacAutoEnableCheck's own header remarks.
    _mainWindow->_vacAutoEnableCheck = new QCheckBox(vacGroup);
    vacForm->addRow("Auto Enable for Digital modes:", _mainWindow->_vacAutoEnableCheck);
    PersistCheck(_mainWindow->_vacAutoEnableCheck, "vac/autoEnable");
    // Exclusive In/Out, 2026-08-17 (real reference fields VAC1_Exclusive_Out/
    // VAC1_Exclusive_In) - see _vacExclusiveOutCheck/_vacExclusiveInCheck's
    // own header remarks. Applies the next time you Connect, same as the
    // device combos above.
    _mainWindow->_vacExclusiveOutCheck = new QCheckBox(vacGroup);
    vacForm->addRow("Exclusive Output:", _mainWindow->_vacExclusiveOutCheck);
    PersistCheck(_mainWindow->_vacExclusiveOutCheck, "vac/exclusiveOut");
    _mainWindow->_vacExclusiveInCheck = new QCheckBox(vacGroup);
    vacForm->addRow("Exclusive Input:", _mainWindow->_vacExclusiveInCheck);
    PersistCheck(_mainWindow->_vacExclusiveInCheck, "vac/exclusiveIn");
    // Direct I/Q, 2026-08-21 - see MainWindow::_vacDirectIqCheck's own
    // header remarks. Applies the next time you Connect, same as every
    // other checkbox in this tab.
    auto* vacIqRow = new QWidget(vacGroup);
    auto* vacIqLayout = new QHBoxLayout(vacIqRow);
    vacIqLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_vacDirectIqCheck = new QCheckBox("Direct I/Q", vacGroup);
    PersistCheck(_mainWindow->_vacDirectIqCheck, "vac/directIq");
    vacIqLayout->addWidget(_mainWindow->_vacDirectIqCheck);
    _mainWindow->_vacSwapIqCheck = new QCheckBox("Swap I/Q", vacGroup);
    PersistCheck(_mainWindow->_vacSwapIqCheck, "vac/swapIq");
    vacIqLayout->addWidget(_mainWindow->_vacSwapIqCheck);
    _mainWindow->_vacUseRx2Check = new QCheckBox("Use RX2", vacGroup);
    PersistCheck(_mainWindow->_vacUseRx2Check, "vac/useRx2");
    vacIqLayout->addWidget(_mainWindow->_vacUseRx2Check);
    vacForm->addRow("Direct I/Q:", vacIqRow);
    auto* vacHint = new QLabel(
        "Duplicates RX audio to a second output device and mixes in TX audio from a second input device - "
        "for feeding digital-mode software (WSJT-X etc.) without repatching cables. Applies the next time you Connect. "
        "PTT is NOT auto-triggered by VAC audio - key up normally.");
    WholeText::Keep(vacHint);
    vacForm->addRow(vacHint);
    _mainWindow->PopulateVacDeviceCombos();
    connect(_mainWindow->_vacOutputCombo, &QComboBox::currentIndexChanged, _mainWindow, [mw = _mainWindow](int) {
        if (!mw->_vacOutputCombo->currentData().isValid()) return;
        QSettings settings;
        settings.setValue("vac/outputDeviceId", mw->_vacOutputCombo->currentData().toString());
    });
    connect(_mainWindow->_vacInputCombo, &QComboBox::currentIndexChanged, _mainWindow, [mw = _mainWindow](int) {
        if (!mw->_vacInputCombo->currentData().isValid()) return;
        QSettings settings;
        settings.setValue("vac/inputDeviceId", mw->_vacInputCombo->currentData().toString());
    });
    vacLayout->addWidget(vacGroup);

    // --- VAC 2 ---
    auto* vac2Group = new QGroupBox("VAC 2", vacTab);
    auto* vac2Form = new QFormLayout(vac2Group);
    _mainWindow->_vac2EnabledCheck = new QCheckBox(vac2Group);
    _mainWindow->_vac2EnabledCheck->setChecked(false);
    vac2Form->addRow("Enable:", _mainWindow->_vac2EnabledCheck);
    // Same real bug/fix as VAC1's own _vacEnabledCheck above.
    PersistCheck(_mainWindow->_vac2EnabledCheck, "vac2/enabled");
    _mainWindow->_vac2OutputCombo = new QComboBox(vac2Group);
    vac2Form->addRow("Output (RX audio to):", _mainWindow->_vac2OutputCombo);
    _mainWindow->_vac2InputCombo = new QComboBox(vac2Group);
    vac2Form->addRow("Input (TX audio from):", _mainWindow->_vac2InputCombo);
    auto* vac2RefreshButton = new QPushButton("Refresh device list", vac2Group);
    connect(vac2RefreshButton, &QPushButton::clicked, _mainWindow, &MainWindow::PopulateVac2DeviceCombos);
    vac2Form->addRow(vac2RefreshButton);
    _mainWindow->_vac2RxGainSpin = new QDoubleSpinBox(vac2Group);
    _mainWindow->_vac2RxGainSpin->setRange(-20.0, 40.0);
    _mainWindow->_vac2RxGainSpin->setSuffix(" dB");
    _mainWindow->_vac2RxGainSpin->setValue(0.0); // real live reference VAC2_RX_Gain
    vac2Form->addRow("RX Gain:", _mainWindow->_vac2RxGainSpin);
    PersistDoubleSpin(_mainWindow->_vac2RxGainSpin, "vac2/rxGainDb");
    _mainWindow->_vac2TxGainSpin = new QDoubleSpinBox(vac2Group);
    _mainWindow->_vac2TxGainSpin->setRange(-20.0, 40.0);
    _mainWindow->_vac2TxGainSpin->setSuffix(" dB");
    _mainWindow->_vac2TxGainSpin->setValue(0.0); // real live reference VAC2_TX_Gain (unity - NOT VAC1's own +13dB)
    vac2Form->addRow("TX Gain:", _mainWindow->_vac2TxGainSpin);
    PersistDoubleSpin(_mainWindow->_vac2TxGainSpin, "vac2/txGainDb");
    // Buffer Size RX2 - see VAC1's own _vacBufferMsSpin remarks.
    _mainWindow->_vac2BufferMsSpin = new QSpinBox(vac2Group);
    _mainWindow->_vac2BufferMsSpin->setRange(10, 500);
    _mainWindow->_vac2BufferMsSpin->setSuffix(" ms");
    _mainWindow->_vac2BufferMsSpin->setValue(100);
    PersistSpin(_mainWindow->_vac2BufferMsSpin, "vac2/bufferMs");
    vac2Form->addRow("Buffer Size:", _mainWindow->_vac2BufferMsSpin);
    {
        auto* matchCheck = new QCheckBox(vac2Group);
        matchCheck->setToolTip("<qt>Keeps this cable in step with the radio's audio, whose clock differs slightly: about 80 ms is held back and played "
                               "a hair fast or slow, so that the delay does not creep up and gaps do not build in over a long session. Affects the audio "
                               "sent to the cable (not Direct I/Q, and not transmit audio coming back). Applies the next time you Connect.</qt>");
        PersistCheck(matchCheck, "vac2/clockMatch");
        vac2Form->addRow("Clock matching:", matchCheck);
    }
    // Same real reference fields as VAC1's own - see _vacAutoEnableCheck/
    // _vacExclusiveOutCheck/_vacExclusiveInCheck's own header remarks.
    _mainWindow->_vac2AutoEnableCheck = new QCheckBox(vac2Group);
    vac2Form->addRow("Auto Enable for Digital modes:", _mainWindow->_vac2AutoEnableCheck);
    PersistCheck(_mainWindow->_vac2AutoEnableCheck, "vac2/autoEnable");
    _mainWindow->_vac2ExclusiveOutCheck = new QCheckBox(vac2Group);
    vac2Form->addRow("Exclusive Output:", _mainWindow->_vac2ExclusiveOutCheck);
    PersistCheck(_mainWindow->_vac2ExclusiveOutCheck, "vac2/exclusiveOut");
    _mainWindow->_vac2ExclusiveInCheck = new QCheckBox(vac2Group);
    vac2Form->addRow("Exclusive Input:", _mainWindow->_vac2ExclusiveInCheck);
    PersistCheck(_mainWindow->_vac2ExclusiveInCheck, "vac2/exclusiveIn");
    // Direct I/Q - see VAC1's own remarks (main_window.hpp, settings_window.cpp).
    auto* vac2IqRow = new QWidget(vac2Group);
    auto* vac2IqLayout = new QHBoxLayout(vac2IqRow);
    vac2IqLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_vac2DirectIqCheck = new QCheckBox("Direct I/Q", vac2Group);
    PersistCheck(_mainWindow->_vac2DirectIqCheck, "vac2/directIq");
    vac2IqLayout->addWidget(_mainWindow->_vac2DirectIqCheck);
    _mainWindow->_vac2SwapIqCheck = new QCheckBox("Swap I/Q", vac2Group);
    PersistCheck(_mainWindow->_vac2SwapIqCheck, "vac2/swapIq");
    vac2IqLayout->addWidget(_mainWindow->_vac2SwapIqCheck);
    _mainWindow->_vac2UseRx2Check = new QCheckBox("Use RX2", vac2Group);
    PersistCheck(_mainWindow->_vac2UseRx2Check, "vac2/useRx2");
    vac2IqLayout->addWidget(_mainWindow->_vac2UseRx2Check);
    vac2Form->addRow("Direct I/Q:", vac2IqRow);
    auto* vac2Hint = new QLabel(
        "A second, independent VAC path. Split is linked to it: "
        "engaging Split auto-enables VAC2 here too, if a real device is picked for both directions. "
        "Applies the next time you Connect.");
    WholeText::Keep(vac2Hint);
    vac2Form->addRow(vac2Hint);
    _mainWindow->PopulateVac2DeviceCombos();
    connect(_mainWindow->_vac2OutputCombo, &QComboBox::currentIndexChanged, _mainWindow, [mw = _mainWindow](int) {
        if (!mw->_vac2OutputCombo->currentData().isValid()) return;
        QSettings settings;
        settings.setValue("vac2/outputDeviceId", mw->_vac2OutputCombo->currentData().toString());
    });
    connect(_mainWindow->_vac2InputCombo, &QComboBox::currentIndexChanged, _mainWindow, [mw = _mainWindow](int) {
        if (!mw->_vac2InputCombo->currentData().isValid()) return;
        QSettings settings;
        settings.setValue("vac2/inputDeviceId", mw->_vac2InputCombo->currentData().toString());
    });
    vacLayout->addWidget(vac2Group);

    return vacTab;
}

void SettingsWindow::BuildDigitalServicesTab(QTabWidget* tabs) {
    // Digital Services, 2026-10-02 (user: "rename the freedv tab as digital
    // services and place freedv, ft8, ft4 all under the new digital
    // services tab") - a single outer tab holding its own inner QTabWidget
    // with FreeDV/FT8/FT4 as sub-tabs, rather than three separate top-level
    // tabs. BuildFt8Tab/BuildFt4Tab are unchanged - each
    // just gets the INNER tab widget passed as its own `tabs` parameter
    // instead of the dialog's outer one, so every addTab() call inside
    // them already does the right thing with no changes of their own
    // needed (NarrowLeftAlignedPage only needs *a* QWidget parent, not
    // specifically the outermost one).
    auto* digitalTab = new QWidget(tabs);
    auto* digitalLayout = new QVBoxLayout(digitalTab);
    digitalLayout->setContentsMargins(0, 0, 0, 0);
    auto* innerTabs = new QTabWidget(digitalTab);
    digitalLayout->addWidget(innerTabs);
    BuildFt8Tab(innerTabs);
    BuildFt4Tab(innerTabs);
    BuildJtTab(innerTabs);
    BuildWsprTab(innerTabs);
    BuildJttyTab(innerTabs);
    BuildCwTab(innerTabs);
    BuildTextModesTab(innerTabs);
    BuildSstvTab(innerTabs);
    tabs->addTab(digitalTab, "Digital Services");
}

void SettingsWindow::BuildFt8Tab(QTabWidget* tabs) {
    // FT8 (2026-10-02) - first wiring pass, receive-only. Same conceptual
    // family as FreeDV just above (a digital-mode-over-the-radio feature),
    // but a genuinely different architecture underneath: FT8 decodes an
    // independent 15-second slot at a time rather than running a
    // continuous codec, and (for now) only TAPS the RX audio rather than
    // replacing it - see the RX callback's own FT8 remarks (main_window.cpp)
    // and Ft8RxController's own header remarks for the full picture.
    auto* ft8Tab = new QWidget(tabs);
    auto* ft8Form = new QFormLayout(ft8Tab);

    _mainWindow->_ft8EnabledCheck = new QCheckBox(ft8Tab);
    ft8Form->addRow("Enable FT8 decode:", _mainWindow->_ft8EnabledCheck);
    // connect() before PersistCheck - same restore-fires-toggled-
    // synchronously reasoning as _freeDvEnabledCheck's own remarks above.
    connect(_mainWindow->_ft8EnabledCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnFt8EnabledToggled);
    PersistCheck(_mainWindow->_ft8EnabledCheck, "ft8/enabled");

    _mainWindow->_ft8UseRx2Check = new QCheckBox(_mainWindow->_ft8EnabledCheck->parentWidget());
    ft8Form->addRow("Use RX2 (leave RX1 free):", _mainWindow->_ft8UseRx2Check);
    connect(_mainWindow->_ft8UseRx2Check, &QCheckBox::toggled, _mainWindow, &MainWindow::OnFt8UseRx2Toggled);
    _mainWindow->_ft8UseRx2Check->setChecked(true);   // RX2 is the default receiver for FT8 (user, 2026-11-04); a saved choice still wins
    PersistCheck(_mainWindow->_ft8UseRx2Check, "ft8/useRx2");

    _mainWindow->_ft8FollowBandCheck = new QCheckBox(ft8Tab);
    ft8Form->addRow("Band buttons go to the FT8 frequency:", _mainWindow->_ft8FollowBandCheck);
    PersistCheck(_mainWindow->_ft8FollowBandCheck, "ft8/followBand");

    _mainWindow->_ft8DecodeList = new QListWidget(ft8Tab);
    hl2::gui::AttachPointAntennaMenu(_mainWindow->_ft8DecodeList, [list = _mainWindow->_ft8DecodeList](int row) {
        hl2::gui::PointSpec spec;
        if (const QListWidgetItem* item = list->item(row)) {
            spec.call = item->data(Qt::UserRole).toString();   // the sender
            const QString last = item->text().section(' ', -1, -1, QString::SectionSkipEmpty);
            if (hl2::gui::LooksLikeGrid(last) && last != "RR73") spec.grid = last;
        }
        return spec;
    });
    _mainWindow->_ft8DecodeList->setMinimumHeight(220);
    connect(_mainWindow->_ft8DecodeList, &QListWidget::itemDoubleClicked, _mainWindow, &MainWindow::OnFt8DecodeItemActivated);
    ft8Form->addRow(_mainWindow->_ft8DecodeList);

    auto* ft8Hint = new QLabel(
        "Receives and transmits, built natively (not a WSJT-X bridge - no virtual audio cable needed). Decodes one 15-second "
        "UTC slot at a time; a slot with nothing decodable simply adds no line. Searches the full FT8 sub-band "
        "(200-2900 Hz) via an FFT-based block detector, not just a narrow slice. Still a simpler single-symbol "
        "detector than WSJT-X's own hybrid BP+OSD decoder, though, so it won't pull as weak a signal out of "
        "noise as WSJT-X can.");
    ft8Hint->setWordWrap(true);
    ft8Form->addRow(ft8Hint);

    // Composer, 2026-10-02 - builds and previews the six standard QSO
    // messages (QEX paper Section 7's own Tx1-Tx6 sequence), exported as a
    // WAV file to actually hear. No Send/keying button exists - see
    // _ft8ComposedMessage's own header remarks for why that's deliberate.
    _mainWindow->_ft8MyCallEdit = new QLineEdit(ft8Tab);
    ft8Form->addRow("My Call:", _mainWindow->_ft8MyCallEdit);
    PersistLineEdit(_mainWindow->_ft8MyCallEdit, "ft8/myCall");

    _mainWindow->_ft8MyGridEdit = new QLineEdit(ft8Tab);
    ft8Form->addRow("My Grid:", _mainWindow->_ft8MyGridEdit);
    PersistLineEdit(_mainWindow->_ft8MyGridEdit, "ft8/myGrid");

    _mainWindow->_ft8DxCallEdit = new QLineEdit(ft8Tab);
    ft8Form->addRow("DX Call:", _mainWindow->_ft8DxCallEdit);

    _mainWindow->_ft8ReportEdit = new QLineEdit(ft8Tab);
    _mainWindow->_ft8ReportEdit->setPlaceholderText("e.g. -10");
    ft8Form->addRow("Report:", _mainWindow->_ft8ReportEdit);

    auto* macroRow = new QWidget(ft8Tab);
    auto* macroLayout = new QGridLayout(macroRow);   // two rows of three: six in one row cut the labels off
    macroLayout->setContentsMargins(0, 0, 0, 0);
    struct MacroButton { const char* label; int macro; };
    const MacroButton macroButtons[] = {
        {"CQ", 0}, {"Reply", 1}, {"Report", 2}, {"R+Report", 3}, {"RRR", 4}, {"73", 5},
    };
    for (const auto& mb : macroButtons) {
        auto* button = new QPushButton(mb.label, macroRow);
        connect(button, &QPushButton::clicked, _mainWindow, [mw = _mainWindow, macro = mb.macro] { mw->OnFt8ComposeClicked(macro); });
        macroLayout->addWidget(button, mb.macro / 3, mb.macro % 3);
    }
    ft8Form->addRow("Compose:", macroRow);

    _mainWindow->_ft8ComposedPreview = new QLabel("(nothing composed yet)", ft8Tab);
    WholeText::Keep(_mainWindow->_ft8ComposedPreview);
    ft8Form->addRow("Message:", _mainWindow->_ft8ComposedPreview);

    _mainWindow->_ft8ExportButton = new QPushButton("Export preview WAV...", ft8Tab);
    _mainWindow->_ft8ExportButton->setEnabled(false);
    connect(_mainWindow->_ft8ExportButton, &QPushButton::clicked, _mainWindow, &MainWindow::OnFt8ExportPreviewClicked);
    ft8Form->addRow(_mainWindow->_ft8ExportButton);

    // Auto TX (2026-10-03, user: "lets get the tx done") - a real
    // auto-sequencer that keys the radio automatically on a 15s-slot
    // schedule and advances through the standard Tx1-Tx6 exchange as
    // decodes arrive (see ft8_tx_sequencer.hpp's own remarks). "Enable
    // FT8 TX" is a master safety switch, OFF every launch and NEVER
    // PERSISTED - unlike every other checkbox on this tab, no
    // PersistCheck call here is deliberate, same technique
    // _remoteTxEnableCheck already uses (see its own setChecked(false)
    // remark, settings_window.cpp's Remote TX section) and for the same
    // reason: this automates PTT without a button press per
    // transmission, so the operator must deliberately re-arm it every
    // session rather than it silently coming back on from last time.
    _mainWindow->_ft8TxEnableCheck = new QCheckBox("Enable FT8 TX (arms the auto-sequencer)", ft8Tab);
    _mainWindow->_ft8TxEnableCheck->setChecked(false); // never persisted, never defaulted on
    connect(_mainWindow->_ft8TxEnableCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnFt8TxEnableToggled);
    ft8Form->addRow(_mainWindow->_ft8TxEnableCheck);

    auto* ft8TxRow = new QWidget(ft8Tab);
    auto* ft8TxLayout = new QHBoxLayout(ft8TxRow);
    ft8TxLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_ft8StartAutoTxButton = new QPushButton("Start Auto TX", ft8TxRow);
    _mainWindow->_ft8StartAutoTxButton->setEnabled(false);
    connect(_mainWindow->_ft8StartAutoTxButton, &QPushButton::clicked, _mainWindow, &MainWindow::OnFt8StartAutoTxClicked);
    ft8TxLayout->addWidget(_mainWindow->_ft8StartAutoTxButton);
    _mainWindow->_ft8StopAutoTxButton = new QPushButton("Stop", ft8TxRow);
    connect(_mainWindow->_ft8StopAutoTxButton, &QPushButton::clicked, _mainWindow, &MainWindow::OnFt8StopAutoTxClicked);
    ft8TxLayout->addWidget(_mainWindow->_ft8StopAutoTxButton);
    ft8Form->addRow(ft8TxRow);

    _mainWindow->_ft8TxStatusLabel = new QLabel("Auto TX: Idle", ft8Tab);
    ft8Form->addRow(_mainWindow->_ft8TxStatusLabel);

    // Auto-log (2026-10-02, user: "auto-log FT8 QSOs to the existing
    // Logbook") - opt-in, default OFF. No longer dormant now that real
    // FT8 TX (just above) can actually complete a genuine two-way
    // exchange.
    _mainWindow->_ft8AutoLogCheck = new QCheckBox(ft8Tab);
    ft8Form->addRow("Auto-log completed QSOs:", _mainWindow->_ft8AutoLogCheck);
    PersistCheck(_mainWindow->_ft8AutoLogCheck, "ft8/autoLog");

    // PSK Reporter upload (2026-10-02, user: "upload your decoded WSPR/
    // FT8 spots to the real worldwide propagation-reporting network") -
    // opt-in, default OFF. Uses My Call/My Grid above as the reporting
    // station's own identity. See pskreporter_uploader.hpp's own remarks
    // for the real wire protocol (verified against WSJT-X's own source).
    _mainWindow->_ft8PskReporterUploadCheck = new QCheckBox(ft8Tab);
    ft8Form->addRow("Upload spots to PSK Reporter:", _mainWindow->_ft8PskReporterUploadCheck);
    PersistCheck(_mainWindow->_ft8PskReporterUploadCheck, "ft8/pskReporterUploadEnabled");

    // QRZ Logbook upload of auto-logged FT8/FT4 QSOs: opt-in, off by default; the key is the operator's own and is never exported with a profile.
    auto* qrzCheck = new QCheckBox(ft8Tab);
    PersistCheck(qrzCheck, "qrz/uploadEnabled");
    ft8Form->addRow("Upload new QSOs to QRZ Logbook:", qrzCheck);
    auto* qrzKeyEdit = new QLineEdit(ft8Tab);
    qrzKeyEdit->setEchoMode(QLineEdit::Password);
    qrzKeyEdit->setPlaceholderText("QRZ Logbook API key");
    PersistLineEdit(qrzKeyEdit, "qrz/logbookApiKey");
    ft8Form->addRow("QRZ Logbook API key:", qrzKeyEdit);
    // More log upload services (2026-10-23): all opt-in and off by default; passwords/keys stay on this PC and out of exported files.
    auto addCheck = [&](const char* key, const QString& label, const QString& /*tip: the tooltip catalogue supplies it*/) {
        auto* c = new QCheckBox(ft8Tab);
        PersistCheck(c, key);
        ft8Form->addRow(label, c);
    };
    auto addText = [&](const char* key, const QString& label, const QString& /*tip: the tooltip catalogue supplies it*/, bool secret = false) {
        auto* e = new QLineEdit(ft8Tab);
        if (secret) e->setEchoMode(QLineEdit::Password);
        PersistLineEdit(e, key);
        ft8Form->addRow(label, e);
    };
    addCheck("clublog/uploadEnabled", "Upload new QSOs to Club Log:",
             "Sends each newly logged QSO to Club Log's real-time upload. This sends your contacts to a third party outside this app.");
    addText("clublog/email", "Club Log e-mail:", "The e-mail address of your Club Log account.");
    addText("clublog/password", "Club Log application password:", "An application password made in Club Log (Settings > App Passwords), not your normal password.", true);
    addText("clublog/callsign", "Club Log callsign:", "The callsign the log belongs to in Club Log.");
    addText("clublog/apiKey", "Club Log API key:", "The application API key Club Log issued for this program (request one from Club Log support).", true);
    addCheck("eqsl/uploadEnabled", "Upload new QSOs to eQSL:",
             "Sends each newly logged QSO to your eQSL.cc account. This sends your contacts and your eQSL login to a third party outside this app.");
    addText("eqsl/user", "eQSL user name:", "Your eQSL.cc user name.");
    addText("eqsl/password", "eQSL password:", "Your eQSL.cc password. Stored on this PC only and left out of exported settings files.", true);
    addCheck("lotw/uploadEnabled", "Upload new QSOs to LoTW (via TQSL):",
             "Hands each newly logged QSO to ARRL's TrustedQSL program, which signs it with your own LoTW certificate and uploads it. TrustedQSL must be installed and set up.");
    addText("lotw/tqslPath", "TQSL program (optional):", "Full path to tqsl.exe. Leave empty to use the normal install folder.");
    addText("lotw/stationLocation", "TQSL station location name:", "The exact name of the Station Location you created in TrustedQSL.");
    addCheck("clusterdx/uploadEnabled", "Upload new CB (11 m) QSOs to ClusterDX:",
             "Sends each newly logged contact made on the 11 m CB band to your ClusterDX logbook (clusterdx.org), with its date, time, frequency, mode, report, grid and comment. "
             "This sends your contacts and your ClusterDX token to a third party outside this app. A contact that cannot be sent (no internet) is kept and sent later.");
    addText("clusterdx/apiToken", "ClusterDX Desktop API token:", "Your own token, made in your ClusterDX account settings (Desktop API). Stored on this PC only and left out of exported settings files.", true);
    addCheck("clusterdx/autoSendEqsl", "ClusterDX: also send an eQSL:",
             "Asks ClusterDX to send an eQSL card for each uploaded contact. It is sent only when the station you worked is a ClusterDX member who accepts incoming eQSL cards.");
    addCheck("clusterdx/spotsEnabled", "Show ClusterDX spots in the DX Cluster list:",
             "Fetches the spots people put on ClusterDX every few seconds and lists them with the cluster spots (source CLUSTERDX), on the map and on the spectrum like any other spot. "
             "Uses the same token as above. Spots you send are made with Tools > Spot to ClusterDX.");
    {
        auto* testClusterDx = new QPushButton("Test ClusterDX connection", ft8Tab);
        connect(testClusterDx, &QPushButton::clicked, this, [this] { _mainWindow->TestClusterDxConnection(); });
        ft8Form->addRow(QString(), testClusterDx);
    }

    AddDigitalHopControls(ft8Form, ft8Tab, 0);
    tabs->addTab(NarrowLeftAlignedPage(ft8Tab, 620, tabs), "FT8");
}

void SettingsWindow::AddDigitalHopControls(QFormLayout* form, QWidget* parent, int which) {
    struct Band { const char* label; uint32_t dialHz; };
    static const Band kFt8[] = {{"160m - 1.840 MHz", 1'840'000}, {"80m - 3.573 MHz", 3'573'000}, {"60m - 5.357 MHz", 5'357'000},
                                {"40m - 7.074 MHz", 7'074'000},  {"30m - 10.136 MHz", 10'136'000}, {"20m - 14.074 MHz", 14'074'000},
                                {"17m - 18.100 MHz", 18'100'000}, {"15m - 21.074 MHz", 21'074'000}, {"12m - 24.915 MHz", 24'915'000},
                                {"11m - 27.265 MHz", 27'265'000}, {"10m - 28.074 MHz", 28'074'000}};
    static const Band kFt4[] = {{"80m - 3.575 MHz", 3'575'000},  {"40m - 7.048 MHz", 7'047'500},  {"30m - 10.140 MHz", 10'140'000},
                                {"20m - 14.080 MHz", 14'080'000}, {"17m - 18.104 MHz", 18'104'000}, {"15m - 21.140 MHz", 21'140'000},
                                {"12m - 24.919 MHz", 24'919'000}, {"10m - 28.180 MHz", 28'180'000}};
    const char* name = which == 0 ? "FT8" : "FT4";
    const QString key = which == 0 ? "ft8" : "ft4";
    auto& hop = _mainWindow->_digitalHop[static_cast<size_t>(which)];

    hop.check = new QCheckBox(QString("Hop between the %1 bands ticked below (receive only)").arg(name), parent);
    hop.check->setChecked(false);   // never saved as on: the radio should not start moving by itself
    form->addRow(hop.check);

    hop.bandList = new QListWidget(parent);
    hop.bandList->setMaximumHeight(150);
    const QStringList saved = QSettings().value(key + "/hopBands", QStringList()).toStringList();
    const bool haveSaved = QSettings().contains(key + "/hopBands");
    auto addBand = [&](const Band& b, bool defaultOn) {
        auto* item = new QListWidgetItem(b.label, hop.bandList);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setData(Qt::UserRole, b.dialHz);
        item->setCheckState((haveSaved ? saved.contains(QString::number(b.dialHz)) : defaultOn) ? Qt::Checked : Qt::Unchecked);
    };
    if (which == 0) { int i = 0; for (const auto& b : kFt8) { addBand(b, i >= 3 && i <= 6); ++i; } }   // 40m 30m 20m 17m
    else { int i = 0; for (const auto& b : kFt4) { addBand(b, i >= 1 && i <= 4); ++i; } }
    connect(hop.bandList, &QListWidget::itemChanged, hop.bandList, [list = hop.bandList, key](QListWidgetItem*) {
        QStringList on;
        for (int i = 0; i < list->count(); ++i) {
            if (list->item(i)->checkState() == Qt::Checked) on << QString::number(list->item(i)->data(Qt::UserRole).toUInt());
        }
        QSettings().setValue(key + "/hopBands", on);
    });
    form->addRow("Hop bands:", hop.bandList);

    hop.dwellMinutes = new QSpinBox(parent);
    hop.dwellMinutes->setRange(1, 60);
    hop.dwellMinutes->setValue(5);
    hop.dwellMinutes->setSuffix(" min");
    form->addRow("Stay on each band for:", hop.dwellMinutes);
    PersistSpin(hop.dwellMinutes, key + "/hopMinutes");

    hop.statusLabel = new QLabel("Band hopping is off.", parent);
    connect(hop.check, &QCheckBox::toggled, hop.statusLabel, [label = hop.statusLabel](bool on) { if (!on) label->setText("Band hopping is off."); });
    form->addRow(hop.statusLabel);
}

void SettingsWindow::BuildFt4Tab(QTabWidget* tabs) {
    // FT4 (2026-10-02, TX 2026-10-03) - sibling of BuildFt8Tab just
    // above, identical structure including the auto-sequencer. The one
    // real difference worth calling out to the operator: FT4's T/R period
    // is 7.5 seconds, not FT8's 15.
    auto* ft4Tab = new QWidget(tabs);
    auto* ft4Form = new QFormLayout(ft4Tab);

    _mainWindow->_ft4EnabledCheck = new QCheckBox(ft4Tab);
    ft4Form->addRow("Enable FT4 decode:", _mainWindow->_ft4EnabledCheck);
    connect(_mainWindow->_ft4EnabledCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnFt4EnabledToggled);
    PersistCheck(_mainWindow->_ft4EnabledCheck, "ft4/enabled");

    _mainWindow->_ft4UseRx2Check = new QCheckBox(ft4Tab);
    ft4Form->addRow("Use RX2 (leave RX1 free):", _mainWindow->_ft4UseRx2Check);
    connect(_mainWindow->_ft4UseRx2Check, &QCheckBox::toggled, _mainWindow, &MainWindow::OnFt4UseRx2Toggled);
    PersistCheck(_mainWindow->_ft4UseRx2Check, "ft4/useRx2");

    _mainWindow->_ft4DecodeList = new QListWidget(ft4Tab);
    hl2::gui::AttachPointAntennaMenu(_mainWindow->_ft4DecodeList, [list = _mainWindow->_ft4DecodeList](int row) {
        hl2::gui::PointSpec spec;
        if (const QListWidgetItem* item = list->item(row)) {
            spec.call = item->data(Qt::UserRole).toString();   // the sender
            const QString last = item->text().section(' ', -1, -1, QString::SectionSkipEmpty);
            if (hl2::gui::LooksLikeGrid(last) && last != "RR73") spec.grid = last;
        }
        return spec;
    });
    _mainWindow->_ft4DecodeList->setMinimumHeight(220);
    connect(_mainWindow->_ft4DecodeList, &QListWidget::itemDoubleClicked, _mainWindow, &MainWindow::OnFt4DecodeItemActivated);
    ft4Form->addRow(_mainWindow->_ft4DecodeList);

    auto* ft4Hint = new QLabel(
        "Receives and transmits, built natively. Decodes one 7.5-second UTC slot at a time (half FT8's 15s - FT4 is built "
        "for speed) and searches the full FT4 sub-band via the same FFT-based block detector as FT8.");
    ft4Hint->setWordWrap(true);
    ft4Form->addRow(ft4Hint);

    _mainWindow->_ft4MyCallEdit = new QLineEdit(ft4Tab);
    ft4Form->addRow("My Call:", _mainWindow->_ft4MyCallEdit);
    PersistLineEdit(_mainWindow->_ft4MyCallEdit, "ft4/myCall");

    _mainWindow->_ft4MyGridEdit = new QLineEdit(ft4Tab);
    ft4Form->addRow("My Grid:", _mainWindow->_ft4MyGridEdit);
    PersistLineEdit(_mainWindow->_ft4MyGridEdit, "ft4/myGrid");

    _mainWindow->_ft4DxCallEdit = new QLineEdit(ft4Tab);
    ft4Form->addRow("DX Call:", _mainWindow->_ft4DxCallEdit);

    _mainWindow->_ft4ReportEdit = new QLineEdit(ft4Tab);
    _mainWindow->_ft4ReportEdit->setPlaceholderText("e.g. -10");
    ft4Form->addRow("Report:", _mainWindow->_ft4ReportEdit);

    auto* macroRow = new QWidget(ft4Tab);
    auto* macroLayout = new QGridLayout(macroRow);   // two rows of three: six in one row cut the labels off
    macroLayout->setContentsMargins(0, 0, 0, 0);
    struct MacroButton { const char* label; int macro; };
    const MacroButton macroButtons[] = {
        {"CQ", 0}, {"Reply", 1}, {"Report", 2}, {"R+Report", 3}, {"RRR", 4}, {"73", 5},
    };
    for (const auto& mb : macroButtons) {
        auto* button = new QPushButton(mb.label, macroRow);
        connect(button, &QPushButton::clicked, _mainWindow, [mw = _mainWindow, macro = mb.macro] { mw->OnFt4ComposeClicked(macro); });
        macroLayout->addWidget(button, mb.macro / 3, mb.macro % 3);
    }
    ft4Form->addRow("Compose:", macroRow);

    _mainWindow->_ft4ComposedPreview = new QLabel("(nothing composed yet)", ft4Tab);
    WholeText::Keep(_mainWindow->_ft4ComposedPreview);
    ft4Form->addRow("Message:", _mainWindow->_ft4ComposedPreview);

    _mainWindow->_ft4ExportButton = new QPushButton("Export preview WAV...", ft4Tab);
    _mainWindow->_ft4ExportButton->setEnabled(false);
    connect(_mainWindow->_ft4ExportButton, &QPushButton::clicked, _mainWindow, &MainWindow::OnFt4ExportPreviewClicked);
    ft4Form->addRow(_mainWindow->_ft4ExportButton);

    // Auto TX - see BuildFt8Tab's own identical remarks, same mechanism
    // against FT4's own 7.5s slots.
    _mainWindow->_ft4TxEnableCheck = new QCheckBox("Enable FT4 TX (arms the auto-sequencer)", ft4Tab);
    _mainWindow->_ft4TxEnableCheck->setChecked(false); // never persisted, never defaulted on
    connect(_mainWindow->_ft4TxEnableCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnFt4TxEnableToggled);
    ft4Form->addRow(_mainWindow->_ft4TxEnableCheck);

    auto* ft4TxRow = new QWidget(ft4Tab);
    auto* ft4TxLayout = new QHBoxLayout(ft4TxRow);
    ft4TxLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_ft4StartAutoTxButton = new QPushButton("Start Auto TX", ft4TxRow);
    _mainWindow->_ft4StartAutoTxButton->setEnabled(false);
    connect(_mainWindow->_ft4StartAutoTxButton, &QPushButton::clicked, _mainWindow, &MainWindow::OnFt4StartAutoTxClicked);
    ft4TxLayout->addWidget(_mainWindow->_ft4StartAutoTxButton);
    _mainWindow->_ft4StopAutoTxButton = new QPushButton("Stop", ft4TxRow);
    connect(_mainWindow->_ft4StopAutoTxButton, &QPushButton::clicked, _mainWindow, &MainWindow::OnFt4StopAutoTxClicked);
    ft4TxLayout->addWidget(_mainWindow->_ft4StopAutoTxButton);
    ft4Form->addRow(ft4TxRow);

    _mainWindow->_ft4TxStatusLabel = new QLabel("Auto TX: Idle", ft4Tab);
    ft4Form->addRow(_mainWindow->_ft4TxStatusLabel);

    // Auto-log - see BuildFt8Tab's own identical remarks.
    _mainWindow->_ft4AutoLogCheck = new QCheckBox(ft4Tab);
    ft4Form->addRow("Auto-log completed QSOs:", _mainWindow->_ft4AutoLogCheck);
    PersistCheck(_mainWindow->_ft4AutoLogCheck, "ft4/autoLog");

    // PSK Reporter upload - see BuildFt8Tab's own identical remarks.
    _mainWindow->_ft4PskReporterUploadCheck = new QCheckBox(ft4Tab);
    ft4Form->addRow("Upload spots to PSK Reporter:", _mainWindow->_ft4PskReporterUploadCheck);
    PersistCheck(_mainWindow->_ft4PskReporterUploadCheck, "ft4/pskReporterUploadEnabled");

    AddDigitalHopControls(ft4Form, ft4Tab, 1);
    // FT4 was hidden by the user on 2026-10-19 and brought back on 2026-11-01 (its decode is no longer forced off).
    tabs->addTab(NarrowLeftAlignedPage(ft4Tab, 620, tabs), "FT4");
}

// JT9 and JT65 (2026-11-01): receive only for now. Both are 60-second modes that start one second into each UTC minute; the decoder works on each whole minute
// after it ends and lists every signal in the Digital Decodes window.
void SettingsWindow::BuildJtTab(QTabWidget* tabs) {
    auto* jtTab = new QWidget(tabs);
    auto* form = new QFormLayout(jtTab);

    auto* note = new QLabel(
        "JT9 and JT65 are weak-signal modes for HF and below: each message takes a whole minute (one second after the UTC minute starts), so the PC clock must be right. "
        "Use USB with a wide filter (about 3 kHz) and the noise reduction, notch and noise blanker off; the usual frequencies are 14.076 MHz for JT65 and 14.078 MHz for "
        "JT9 on 20 m. Each minute is decoded when it ends and the results appear in View > Digital Modes > Digital Decodes. Receive only. Standard "
        "messages and free text are decoded (not callsigns with a prefix or suffix). Uploading to PSK Reporter uses the My Call and My Grid set on the FT8 tab.",
        jtTab);
    note->setWordWrap(true);
    form->addRow(note);

    _mainWindow->_jt9EnabledCheck = new QCheckBox(jtTab);
    form->addRow("Enable JT9 decode:", _mainWindow->_jt9EnabledCheck);
    connect(_mainWindow->_jt9EnabledCheck, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow](bool on) { mw->OnJtEnabledToggled(9, on); });
    PersistCheck(_mainWindow->_jt9EnabledCheck, "jt9/enabled");

    _mainWindow->_jt65EnabledCheck = new QCheckBox(jtTab);
    form->addRow("Enable JT65 decode:", _mainWindow->_jt65EnabledCheck);
    connect(_mainWindow->_jt65EnabledCheck, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow](bool on) { mw->OnJtEnabledToggled(65, on); });
    PersistCheck(_mainWindow->_jt65EnabledCheck, "jt65/enabled");

    _mainWindow->_jtUseRx2Check = new QCheckBox(jtTab);
    form->addRow("Use RX2 for JT9 and JT65 (leave RX1 free):", _mainWindow->_jtUseRx2Check);
    connect(_mainWindow->_jtUseRx2Check, &QCheckBox::toggled, _mainWindow, &MainWindow::OnJtUseRx2Toggled);
    PersistCheck(_mainWindow->_jtUseRx2Check, "jt/useRx2");

    _mainWindow->_jtPskReporterUploadCheck = new QCheckBox(jtTab);
    form->addRow("Upload spots to PSK Reporter:", _mainWindow->_jtPskReporterUploadCheck);
    PersistCheck(_mainWindow->_jtPskReporterUploadCheck, "jt/pskReporterUploadEnabled");

    auto* submode = new QComboBox(jtTab);
    submode->addItem("JT65A (HF, tones 2.7 Hz apart)", 1);
    submode->addItem("JT65B (tones 5.4 Hz apart, usual for moonbounce)", 2);
    submode->addItem("JT65C (tones 10.8 Hz apart)", 4);
    submode->setCurrentIndex(std::max(0, submode->findData(QSettings().value("jt65/toneMultiplier", 1).toInt())));
    connect(submode, QOverload<int>::of(&QComboBox::currentIndexChanged), _mainWindow, [mw = _mainWindow, submode](int) {
        const int multiplier = submode->currentData().toInt();
        QSettings().setValue("jt65/toneMultiplier", multiplier);
        mw->OnJt65SubmodeChanged(multiplier);
    });
    _mainWindow->OnJt65SubmodeChanged(submode->currentData().toInt());
    form->addRow("JT65 submode:", submode);

    tabs->addTab(NarrowLeftAlignedPage(jtTab, 620, tabs), "JT9 / JT65");
}

// CW decoder (2026-10-19, user: "add a cw decoder", listed with the other digital decoders). Receive only.
void SettingsWindow::BuildCwTab(QTabWidget* tabs) {
    auto* cwTab = new QWidget(tabs);
    auto* cwForm = new QFormLayout(cwTab);

    _mainWindow->_cwEnabledCheck = new QCheckBox(cwTab);
    cwForm->addRow("Enable CW decode:", _mainWindow->_cwEnabledCheck);
    connect(_mainWindow->_cwEnabledCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnCwEnabledToggled);
    PersistCheck(_mainWindow->_cwEnabledCheck, "cw/enabled");

    _mainWindow->_cwUseRx2Check = new QCheckBox(cwTab);
    cwForm->addRow("Use RX2 (leave RX1 free):", _mainWindow->_cwUseRx2Check);
    connect(_mainWindow->_cwUseRx2Check, &QCheckBox::toggled, _mainWindow, &MainWindow::OnCwUseRx2Toggled);
    PersistCheck(_mainWindow->_cwUseRx2Check, "cw/useRx2");

    auto* cwStatus = new QLabel("Off", cwTab);
    cwStatus->setWordWrap(true);
    cwForm->addRow("Status:", cwStatus);
    auto* cwTest = new QPushButton("Test decode", cwTab);
    connect(cwTest, &QPushButton::clicked, _mainWindow, [mw = _mainWindow] { mw->RunCwTestDecode(); });
    cwForm->addRow(cwTest);
    auto* cwStatusTimer = new QTimer(cwTab);
    cwStatusTimer->setInterval(500);
    connect(cwStatusTimer, &QTimer::timeout, cwTab, [this, cwStatus] { cwStatus->setText(_mainWindow->CwStatusText()); });
    cwStatusTimer->start();

    auto* cwHint = new QLabel(
        "Tune a CW signal so its tone sits between 350 and 1100 Hz (a narrow CW filter helps a lot). The decoder finds the tone and the "
        "sending speed by itself. Each line of text is listed in the Digital Decodes window (View > Digital Modes > Digital Decodes) after a few seconds "
        "of silence, with the speed in words per minute. It reads clean, steady Morse well; hand-keyed or very noisy signals will contain mistakes.");
    cwHint->setWordWrap(true);
    cwForm->addRow(cwHint);
    // Transmit (2026-10-20). The radio makes the Morse; typing a message and pressing Send keys it. The Enable switch is off at every
    // launch and is never remembered; it switches itself off after 20 minutes.
    auto* txGroup = new QGroupBox("Transmit", cwTab);
    auto* txForm = new QFormLayout(txGroup);
    auto* txWarning = new QLabel(
        "This keys your transmitter. Try it into a dummy load first, set the transmit mode to CW-U or CW-L, and set TX Power low. Stay with "
        "the radio while it sends. Nothing is sent until you tick Enable and press Send. The radio's own Morse keyer makes the dots and "
        "dashes, so this needs the Hermes Lite 2 gateware's CW support; check it on a dummy load and with a monitor receiver before going on air.");
    txWarning->setWordWrap(true);
    txForm->addRow(txWarning);

    _mainWindow->_cwTxEnableCheck = new QCheckBox(txGroup);
    txForm->addRow("Enable CW transmit:", _mainWindow->_cwTxEnableCheck);

    _mainWindow->_cwTxMessageEdit = new QLineEdit(txGroup);
    _mainWindow->_cwTxMessageEdit->setMaxLength(200);
    _mainWindow->_cwTxMessageEdit->setPlaceholderText("Message, for example CQ CQ DE N0CALL K  (prosigns in <>, for example <AR>)");
    txForm->addRow("Message:", _mainWindow->_cwTxMessageEdit);

    auto addSpin = [&](QSpinBox*& member, const QString& label, int lo, int hi, int value, const QString& suffix, const QString& key, const QString& /*tip: the tooltip catalogue supplies it*/) {
        member = new QSpinBox(txGroup);
        member->setRange(lo, hi);
        member->setValue(value);
        member->setSuffix(suffix);
        PersistSpin(member, key);
        txForm->addRow(label, member);
    };
    addSpin(_mainWindow->_cwTxSpeedSpin, "Speed:", 5, 50, 18, " WPM", "cw/txSpeedWpm", "Sending speed in words per minute (the PARIS standard).");
    addSpin(_mainWindow->_cwTxWeightSpin, "Weight:", 30, 70, 50, "", "cw/txWeight", "50 is the standard 1:3 dot to gap ratio; higher makes the signal heavier, lower lighter.");
    addSpin(_mainWindow->_cwTxSidetoneSpin, "Sidetone pitch:", 300, 1200, 700, " Hz", "cw/txSidetoneHz", "Pitch of the sidetone the radio plays while you send.");
    addSpin(_mainWindow->_cwTxSidetoneLevelSpin, "Sidetone volume:", 0, 127, 40, "", "cw/txSidetoneLevel", "0 is silent.");
    addSpin(_mainWindow->_cwTxHangSpin, "Hang time:", 0, 1000, 300, " ms", "cw/txHangMs", "How long the transmitter stays keyed after the last element before it drops back to receive.");
    addSpin(_mainWindow->_cwTxRfDelaySpin, "RF delay:", 0, 255, 30, " ms", "cw/txRfDelayMs", "Delay between keying the transmitter and the first Morse element, so a relay or amplifier can switch first.");

    auto* txButtons = new QWidget(txGroup);
    auto* txButtonsLayout = new QHBoxLayout(txButtons);
    txButtonsLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_cwTxCqButton = new QPushButton("CQ", txButtons);
    _mainWindow->_cwTxSendButton = new QPushButton("Send", txButtons);
    _mainWindow->_cwTxStopButton = new QPushButton("Stop", txButtons);
    _mainWindow->_cwTxCqButton->setEnabled(false);
    _mainWindow->_cwTxSendButton->setEnabled(false);
    txButtonsLayout->addWidget(_mainWindow->_cwTxCqButton);
    txButtonsLayout->addWidget(_mainWindow->_cwTxSendButton);
    txButtonsLayout->addWidget(_mainWindow->_cwTxStopButton);
    txButtonsLayout->addStretch(1);
    txForm->addRow(txButtons);

    _mainWindow->_cwTxStatusLabel = new QLabel(txGroup);
    txForm->addRow(_mainWindow->_cwTxStatusLabel);
    cwForm->addRow(txGroup);

    connect(_mainWindow->_cwTxEnableCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnCwTxEnableToggled);
    connect(_mainWindow->_cwTxSendButton, &QPushButton::clicked, _mainWindow, &MainWindow::OnCwTxSendClicked);
    connect(_mainWindow->_cwTxStopButton, &QPushButton::clicked, _mainWindow, &MainWindow::OnCwTxStopClicked);
    connect(_mainWindow->_cwTxCqButton, &QPushButton::clicked, _mainWindow, &MainWindow::OnCwTxCqClicked);
    _mainWindow->UpdateCwTxStatusLabel();

    tabs->addTab(NarrowLeftAlignedPage(cwTab, 620, tabs), "CW");
}

namespace {
constexpr int kSstvPreviewWidth = 320;
constexpr int kSstvPreviewHeight = 256;
} // namespace

// The "Receiver" choice shared by the RTTY / PSK tab and the SSTV tab (2026-11-03, user: choose RX1 or RX2, and set the receiver up for the
// mode by itself). The two copies are kept in step; the choice is saved as textmodes/rx and textmodes/autoSetup.
QWidget* SettingsWindow::BuildTextRxChoice(QWidget* parent, int slot) {
    auto* box = new QGroupBox("Receiver", parent);
    auto* form = new QFormLayout(box);
    auto* combo = new QComboBox(box);
    combo->addItem("RX1", 0);
    combo->addItem("RX2 (leaves RX1 free for ordinary operating)", 1);
    combo->setCurrentIndex(QSettings().value("textmodes/rx", 0).toInt() == 1 ? 1 : 0);
    form->addRow("Listen to:", combo);
    auto* autoSetup = new QCheckBox("Set the receiver up for the mode", box);
    autoSetup->setChecked(QSettings().value("textmodes/autoSetup", true).toBool());
    form->addRow(autoSetup);
    auto* tune = new QPushButton("Tune to the usual calling frequency", box);
    form->addRow(tune);
    auto* hint = new QLabel("The decoders find the signal's tones themselves inside the filter, so there is no need to tune to the exact pitch.", box);
    hint->setWordWrap(true);
    form->addRow(hint);

    _mainWindow->_textRxCombos[slot] = combo;
    _mainWindow->_textAutoSetupChecks[slot] = autoSetup;
    if (slot == 0) {   // the saved choice, before anything uses it
        _mainWindow->_textUseRx2.store(combo->currentData().toInt() == 1);
        _mainWindow->_textAutoSetup = autoSetup->isChecked();
    }
    connect(combo, &QComboBox::currentIndexChanged, _mainWindow, [mw = _mainWindow, combo, slot](int) {
        QSettings().setValue("textmodes/rx", combo->currentData().toInt());
        if (QComboBox* other = mw->_textRxCombos[1 - slot]) {
            const QSignalBlocker blocker(other);
            other->setCurrentIndex(combo->currentIndex());
        }
        mw->SetTextModeReceiver(combo->currentData().toInt() == 1);
    });
    connect(autoSetup, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow, autoSetup, slot](bool on) {
        QSettings().setValue("textmodes/autoSetup", on);
        if (QCheckBox* other = mw->_textAutoSetupChecks[1 - slot]) {
            const QSignalBlocker blocker(other);
            other->setChecked(on);
        }
        mw->SetTextModeAutoSetup(on);
    });
    connect(tune, &QPushButton::clicked, _mainWindow, &MainWindow::TuneTextModeToCallingFrequency);
    return box;
}

// SSTV (2026-11-03): its own tab - receive pictures (shown here and saved as PNG) and send one. The Enable switch for sending is the same one
// the RTTY / PSK tab has (the two tick boxes are kept in step), so there is one master switch for all text-mode transmitting.
void SettingsWindow::BuildSstvTab(QTabWidget* tabs) {
    auto* tab = new QWidget(tabs);
    auto* form = new QFormLayout(tab);
    form->addRow(BuildTextRxChoice(tab, 1));
    // Band choice: SSTV is used on a few bands with set frequencies (2026-11-03, user: tune to the different bands and their default SSTV frequency).
    auto* bandGroup = new QGroupBox("Band", tab);
    auto* bandForm = new QFormLayout(bandGroup);
    auto* bandCombo = new QComboBox(bandGroup);
    bandCombo->addItem("80 m - 3.730 MHz (lower sideband)", 0);
    bandCombo->addItem("40 m - 7.043 MHz (lower sideband)", 1);
    bandCombo->addItem("20 m - 14.230 MHz (upper sideband)", 2);
    bandCombo->addItem("15 m - 21.340 MHz (upper sideband)", 3);
    bandCombo->addItem("10 m - 28.680 MHz (upper sideband)", 4);
    bandCombo->setCurrentIndex(std::clamp(QSettings().value("textmodes/sstvBand", 2).toInt(), 0, 4));
    connect(bandCombo, &QComboBox::currentIndexChanged, bandGroup, [bandCombo] { QSettings().setValue("textmodes/sstvBand", bandCombo->currentData().toInt()); });
    auto* regionCombo = new QComboBox(bandGroup);
    regionCombo->addItem("Europe and the rest of the world", 0);
    regionCombo->addItem("America (3.845 MHz on 80 m, 7.171 MHz on 40 m)", 1);
    regionCombo->setCurrentIndex(QSettings().value("textmodes/sstvRegion", 0).toInt() == 1 ? 1 : 0);
    bandForm->addRow("Region:", regionCombo);
    const auto refreshBandTexts = [bandCombo, regionCombo] {
        const bool america = regionCombo->currentData().toInt() == 1;
        for (int i = 0; i < bandCombo->count(); ++i) {
            const double mhz = hl2::textmodes::SstvBandKhz(i, america) / 1000.0;
            bandCombo->setItemText(i, QString("%1 - %2 MHz (%3)").arg(hl2::textmodes::SstvBandName(i)).arg(mhz, 0, 'f', 3).arg(hl2::textmodes::SstvBandIsLowerSideband(i) ? "lower sideband" : "upper sideband"));
        }
    };
    refreshBandTexts();
    connect(regionCombo, &QComboBox::currentIndexChanged, bandGroup, [regionCombo, refreshBandTexts] {
        QSettings().setValue("textmodes/sstvRegion", regionCombo->currentData().toInt());
        refreshBandTexts();
    });
    bandForm->addRow("Band:", bandCombo);
    auto* bandTune = new QPushButton("Tune the receiver to this band", bandGroup);
    connect(bandTune, &QPushButton::clicked, _mainWindow, [mw = _mainWindow, bandCombo] { mw->TuneSstvToBand(bandCombo->currentData().toInt()); });
    bandForm->addRow(bandTune);
    // Scan: step through the ticked bands (never remembered as on; never while transmitting; stays put while a picture arrives).
    auto* scanCheck = new QCheckBox("Scan the ticked bands", bandGroup);
    auto* dwellSpin = new QSpinBox(bandGroup);
    dwellSpin->setRange(5, 600);
    dwellSpin->setSuffix(" s");
    dwellSpin->setValue(std::clamp(QSettings().value("textmodes/sstvScanDwell", 20).toInt(), 5, 600));
    auto* bandRow = new QWidget(bandGroup);
    auto* bandRowLayout = new QHBoxLayout(bandRow);
    bandRowLayout->setContentsMargins(0, 0, 0, 0);
    const int savedMask = QSettings().value("textmodes/sstvScanMask", 0x1F).toInt();
    auto* bandChecks = new std::array<QCheckBox*, 5>();   // owned by the group below
    const char* const bandNames[5] = {"80 m", "40 m", "20 m", "15 m", "10 m"};
    for (int i = 0; i < 5; ++i) {
        (*bandChecks)[static_cast<size_t>(i)] = new QCheckBox(bandNames[i], bandRow);
        (*bandChecks)[static_cast<size_t>(i)]->setChecked((savedMask >> i) & 1);
        bandRowLayout->addWidget((*bandChecks)[static_cast<size_t>(i)]);
    }
    bandRowLayout->addStretch(1);
    QObject::connect(bandGroup, &QObject::destroyed, [bandChecks] { delete bandChecks; });
    bandForm->addRow("Bands to scan:", bandRow);
    bandForm->addRow("Stay on each for:", dwellSpin);
    bandForm->addRow(scanCheck);
    const auto applyScan = [mw = _mainWindow, scanCheck, dwellSpin, bandChecks] {
        int mask = 0;
        for (int i = 0; i < 5; ++i) if ((*bandChecks)[static_cast<size_t>(i)]->isChecked()) mask |= 1 << i;
        QSettings().setValue("textmodes/sstvScanMask", mask);
        QSettings().setValue("textmodes/sstvScanDwell", dwellSpin->value());
        mw->SetSstvScan(scanCheck->isChecked(), dwellSpin->value(), mask);
    };
    connect(scanCheck, &QCheckBox::toggled, bandGroup, applyScan);
    connect(dwellSpin, &QSpinBox::valueChanged, bandGroup, applyScan);
    for (int i = 0; i < 5; ++i) connect((*bandChecks)[static_cast<size_t>(i)], &QCheckBox::toggled, bandGroup, applyScan);
    form->addRow(bandGroup);


    // SSTV receive (2026-11-03): reads RX1's audio; the picture builds up line by line below and every finished one is saved as a PNG in
    // Documents\Transmission One SDR recordings\SSTV. Independent of the Mode box above.
    auto* sstvRxGroup = new QGroupBox("SSTV receive (Martin, Scottie, Robot 36 / 72, PD50 to PD290)", tab);
    auto* sstvRxForm = new QFormLayout(sstvRxGroup);
    auto* sstvRxCheck = new QCheckBox(sstvRxGroup);
    sstvRxCheck->setChecked(QSettings().value("textmodes/sstvRx", false).toBool());
    sstvRxForm->addRow("Receive SSTV:", sstvRxCheck);
    auto* sstvStatus = new QLabel("Off", sstvRxGroup);
    sstvStatus->setWordWrap(true);
    sstvRxForm->addRow("Status:", sstvStatus);
    auto* sstvView = new QLabel(sstvRxGroup);
    sstvView->setFixedSize(kSstvPreviewWidth, kSstvPreviewHeight);
    sstvView->setAlignment(Qt::AlignCenter);
    sstvView->setStyleSheet("background: black; color: #888;");
    sstvView->setText("No picture yet");
    sstvRxForm->addRow(sstvView);
    auto* sstvSaveRow = new QWidget(sstvRxGroup);
    auto* sstvSaveLayout = new QHBoxLayout(sstvSaveRow);
    sstvSaveLayout->setContentsMargins(0, 0, 0, 0);
    auto* sstvSave = new QPushButton("Save picture as...", sstvSaveRow);
    auto* sstvOpenFolder = new QPushButton("Open the saved pictures folder", sstvSaveRow);
    sstvSaveLayout->addWidget(sstvSave);
    sstvSaveLayout->addWidget(sstvOpenFolder);
    sstvSaveLayout->addStretch(1);
    sstvRxForm->addRow(sstvSaveRow);
    form->addRow(sstvRxGroup);

    const auto sstvDir = [] { return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/Transmission One SDR recordings/SSTV"; };
    auto sstvImage = std::make_shared<QImage>();   // the picture on show
    auto sstvLastKey = std::make_shared<long long>(-1);
    auto sstvSavedCount = std::make_shared<int>(0);
    connect(sstvRxCheck, &QCheckBox::toggled, tab, [this, sstvView, sstvImage, sstvLastKey, sstvSavedCount](bool on) {
        QSettings().setValue("textmodes/sstvRx", on);
        _mainWindow->ApplySstvReceive(on);
        *sstvSavedCount = 0;
        *sstvLastKey = -1;
        if (!on) {
            *sstvImage = QImage();
            sstvView->setPixmap(QPixmap());
            sstvView->setText("No picture yet");
        }
    });
    _mainWindow->ApplySstvReceive(sstvRxCheck->isChecked());
    connect(sstvSave, &QPushButton::clicked, tab, [this, sstvImage, sstvDir] {
        if (sstvImage->isNull()) return;
        const QString file = QFileDialog::getSaveFileName(this, "Save the picture", sstvDir() + "/picture.png", "PNG picture (*.png)");
        if (!file.isEmpty()) sstvImage->save(file);
    });
    connect(sstvOpenFolder, &QPushButton::clicked, tab, [sstvDir] {
        QDir().mkpath(sstvDir());
        QDesktopServices::openUrl(QUrl::fromLocalFile(sstvDir()));
    });
    auto* sstvTimer = new QTimer(tab);
    sstvTimer->setInterval(400);
    connect(sstvTimer, &QTimer::timeout, tab, [this, sstvRxCheck, sstvStatus, sstvView, sstvImage, sstvLastKey, sstvSavedCount, sstvDir] {
        if (!sstvRxCheck->isChecked()) {
            sstvStatus->setText("Off");
            return;
        }
        const auto s = _mainWindow->SstvSnapshot();
        const QString name = s.haveImage ? QString::fromLatin1(hl2::textmodes::SstvModeName(s.mode)) : QString();
        if (s.receiving) sstvStatus->setText(QString("Receiving %1: line %2 of %3").arg(name).arg(s.linesDone).arg(s.height));
        else if (s.haveImage) sstvStatus->setText(QString("Last picture: %1, %2 of %3 lines").arg(name).arg(s.linesDone).arg(s.height));
        else sstvStatus->setText("Listening - no picture header heard yet");
        const long long key = s.linesDone + 1000LL * s.picturesStarted;
        // The picture buffer must really hold width x height pixels, or QImage would read past it.
        const bool bufferFits = s.width > 0 && s.height > 0 &&
                                s.rgb.size() >= static_cast<size_t>(s.width) * static_cast<size_t>(s.height) * 3;
        if (s.haveImage && bufferFits && key != *sstvLastKey) {
            *sstvLastKey = key;
            const QImage view(s.rgb.data(), s.width, s.height, s.width * 3, QImage::Format_RGB888);
            *sstvImage = view.copy();
            sstvView->setPixmap(QPixmap::fromImage(sstvImage->scaled(kSstvPreviewWidth, kSstvPreviewHeight, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
        }
        if (s.picturesFinished < *sstvSavedCount) *sstvSavedCount = s.picturesFinished;
        if (s.picturesFinished > *sstvSavedCount && !sstvImage->isNull()) {
            *sstvSavedCount = s.picturesFinished;
            QDir().mkpath(sstvDir());
            const QString file = QString("%1/sstv %2 %3.png").arg(sstvDir(), QDateTime::currentDateTime().toString("yyyy-MM-dd HHmmss"), name);
            if (sstvImage->save(file)) _mainWindow->statusBar()->showMessage("SSTV picture saved: " + file, 8000);
        }
    });
    sstvTimer->start();


    auto* txGroup = new QGroupBox("Send a picture", tab);
    auto* txForm = new QFormLayout(txGroup);
    auto* txWarning = new QLabel(
        "This keys your transmitter for 1 to 5 minutes. Try it into a dummy load first, set the transmit mode to USB or DIGU, and set TX Power low. "
        "Stay with the radio while it sends; Stop ends it at once. Nothing is sent until you tick Enable and press Send picture.", txGroup);
    txWarning->setWordWrap(true);
    txForm->addRow(txWarning);
    auto* sstvEnable = new QCheckBox(txGroup);
    txForm->addRow("Enable transmit:", sstvEnable);
    connect(sstvEnable, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow](bool on) {
        if (mw->_textModeTxEnableCheck && mw->_textModeTxEnableCheck->isChecked() != on) mw->_textModeTxEnableCheck->setChecked(on);
    });
    connect(_mainWindow->_textModeTxEnableCheck, &QCheckBox::toggled, sstvEnable, [sstvEnable](bool on) {
        const QSignalBlocker blocker(sstvEnable);
        sstvEnable->setChecked(on);
    });
    sstvEnable->setChecked(_mainWindow->_textModeTxEnableCheck->isChecked());

    // SSTV picture (Martin M1 about 115 s, Martin M2 about 59 s; transmit only). Uses the same Enable switch.
    auto* sstvMode = new QComboBox(txGroup);
    sstvMode->addItem("Martin M1 (115 s, best quality)", 0);
    sstvMode->addItem("Martin M2 (59 s)", 1);
    sstvMode->addItem("Scottie S1 (110 s)", 2);
    sstvMode->addItem("Scottie S2 (72 s)", 3);
    sstvMode->addItem("Robot 36 colour (37 s, quickest)", 4);
    sstvMode->addItem("Robot 72 colour (73 s)", 5);
    sstvMode->addItem("PD50 (50 s)", 6);
    sstvMode->addItem("PD90 (91 s)", 7);
    sstvMode->addItem("PD120 (127 s, 640 x 496)", 8);
    sstvMode->addItem("PD160 (162 s, 512 x 400)", 9);
    sstvMode->addItem("PD180 (188 s, 640 x 496)", 10);
    sstvMode->addItem("PD240 (249 s, 640 x 496)", 11);
    sstvMode->addItem("PD290 (290 s, 800 x 616)", 12);
    sstvMode->setCurrentIndex(std::max(0, sstvMode->findData(QSettings().value("textmodes/sstvMode", 0).toInt())));
    connect(sstvMode, &QComboBox::currentIndexChanged, txGroup, [sstvMode] { QSettings().setValue("textmodes/sstvMode", sstvMode->currentData().toInt()); });
    txForm->addRow("SSTV mode:", sstvMode);
    auto* sstvPath = new QLabel(QFileInfo(QSettings().value("textmodes/sstvImage").toString()).fileName(), txGroup);
    auto* sstvChoose = new QPushButton("Choose picture...", txGroup);
    auto* sstvSend = new QPushButton("Send picture", txGroup);
    auto* sstvRow = new QWidget(txGroup);
    auto* sstvRowLayout = new QHBoxLayout(sstvRow);
    sstvRowLayout->setContentsMargins(0, 0, 0, 0);
    sstvRowLayout->addWidget(sstvChoose);
    sstvRowLayout->addWidget(sstvSend);
    sstvRowLayout->addWidget(sstvPath, 1);
    txForm->addRow("SSTV picture:", sstvRow);
    connect(sstvChoose, &QPushButton::clicked, txGroup, [this, sstvPath] {
        const QString file = QFileDialog::getOpenFileName(this, "Choose a picture to send", QString(), "Pictures (*.png *.jpg *.jpeg *.bmp *.gif)");
        if (file.isEmpty()) return;
        QSettings().setValue("textmodes/sstvImage", file);
        sstvPath->setText(QFileInfo(file).fileName());
    });
    connect(sstvSend, &QPushButton::clicked, _mainWindow, &MainWindow::OnSstvSendClicked);
    sstvSend->setEnabled(false);
    connect(_mainWindow->_textModeTxEnableCheck, &QCheckBox::toggled, sstvSend, &QPushButton::setEnabled);

    auto* stopButton = new QPushButton("Stop", txGroup);
    connect(stopButton, &QPushButton::clicked, _mainWindow, &MainWindow::OnJttyTxStopClicked);
    txForm->addRow(stopButton);
    auto* txStatus = new QLabel(txGroup);
    txForm->addRow(txStatus);
    auto* statusTimer = new QTimer(txGroup);
    statusTimer->setInterval(500);
    connect(statusTimer, &QTimer::timeout, txGroup, [this, txStatus] {
        if (_mainWindow->_textModeTxStatusLabel) txStatus->setText(_mainWindow->_textModeTxStatusLabel->text());
    });
    statusTimer->start();
    form->addRow(txGroup);

    tabs->addTab(NarrowLeftAlignedPage(tab, 620, tabs), "SSTV");
}

// RTTY and PSK (PSK31 to PSK500, QPSK31) (2026-11-02, user: more digital modes). Decoders list lines in the Digital Decodes window; SSTV pictures
// show in this tab; transmit is at the bottom.
void SettingsWindow::BuildTextModesTab(QTabWidget* tabs) {
    using hl2::gui::TextModeConfig;
    auto* tab = new QWidget(tabs);
    auto* form = new QFormLayout(tab);

    auto* modeCombo = new QComboBox(tab);
    modeCombo->addItem("Off", 0);
    modeCombo->addItem("RTTY (45.45 baud and others)", 1);
    modeCombo->addItem("PSK31", 2);
    modeCombo->addItem("PSK63 (twice as fast)", 3);
    modeCombo->addItem("PSK125", 4);
    modeCombo->addItem("PSK250", 5);
    modeCombo->addItem("PSK500 (very wide: about 1 kHz)", 6);
    modeCombo->addItem("QPSK31 (error correcting)", 7);
    form->addRow("Mode (decode and transmit):", modeCombo);
    form->addRow(BuildTextRxChoice(tab, 0));

    auto* rttyGroup = new QGroupBox("RTTY", tab);
    auto* rttyForm = new QFormLayout(rttyGroup);
    auto* markSpin = new QSpinBox(rttyGroup);
    markSpin->setRange(300, 3000);
    markSpin->setSuffix(" Hz");
    auto* shiftCombo = new QComboBox(rttyGroup);
    for (int shift : {170, 200, 425, 850}) shiftCombo->addItem(QString("%1 Hz").arg(shift), shift);
    auto* baudCombo = new QComboBox(rttyGroup);
    baudCombo->addItem("45.45 baud (amateur)", 4545);
    baudCombo->addItem("50 baud", 5000);
    baudCombo->addItem("75 baud", 7500);
    auto* reverseCheck = new QCheckBox(rttyGroup);
    auto* rttyAuto = new QCheckBox(rttyGroup);
    rttyForm->addRow("Mark tone:", markSpin);
    rttyForm->addRow("Shift:", shiftCombo);
    rttyForm->addRow("Speed:", baudCombo);
    rttyForm->addRow("Reverse (swap mark and space):", reverseCheck);
    rttyForm->addRow("Find tones by itself:", rttyAuto);
    form->addRow(rttyGroup);

    auto* pskGroup = new QGroupBox("PSK31 / PSK63", tab);
    auto* pskForm = new QFormLayout(pskGroup);
    auto* carrierSpin = new QSpinBox(pskGroup);
    carrierSpin->setRange(300, 3000);
    carrierSpin->setSuffix(" Hz");
    auto* pskAuto = new QCheckBox(pskGroup);
    pskForm->addRow("Carrier:", carrierSpin);
    pskForm->addRow("Find the signal by itself:", pskAuto);
    form->addRow(pskGroup);

    auto* status = new QLabel("Off", tab);
    status->setWordWrap(true);
    form->addRow("Status:", status);
    auto* hint = new QLabel(
        "Tune the signal in USB (or DIGU) so its audio sits between 300 and 3000 Hz. Each line of text is listed in the Digital Decodes "
        "window (View > Digital Modes > Digital Decodes). RTTY and PSK31 are read well when clean and steady; weak or fading signals will contain "
        "mistakes. Transmit is below and uses the mode and tones set above.");
    hint->setWordWrap(true);
    form->addRow(hint);

    // Transmit (2026-11-03): the same safeguards as JTTY - Enable is off at every launch, never remembered, and switches itself off
    // after 20 minutes; Send keys the radio and plays the text as audio in place of the microphone.
    auto* txGroup = new QGroupBox("Transmit", tab);
    auto* txForm = new QFormLayout(txGroup);
    auto* txWarning = new QLabel(
        "This keys your transmitter. Try it into a dummy load first, set the transmit mode to USB or DIGU, and set TX Power low. Stay with the "
        "radio while it sends. The tones are the mark tone and shift (RTTY) or carrier (PSK31) set above. Nothing is sent until you tick "
        "Enable and press Send.",
        txGroup);
    txWarning->setWordWrap(true);
    txForm->addRow(txWarning);
    _mainWindow->_textModeTxEnableCheck = new QCheckBox(txGroup);
    txForm->addRow("Enable transmit:", _mainWindow->_textModeTxEnableCheck);
    _mainWindow->_textModeTxMessageEdit = new QLineEdit(txGroup);
    _mainWindow->_textModeTxMessageEdit->setMaxLength(200);
    _mainWindow->_textModeTxMessageEdit->setPlaceholderText("Text to send");
    txForm->addRow("Text:", _mainWindow->_textModeTxMessageEdit);
    auto* txButtons = new QWidget(txGroup);
    auto* txButtonsLayout = new QHBoxLayout(txButtons);
    txButtonsLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_textModeTxSendButton = new QPushButton("Send", txButtons);
    _mainWindow->_textModeTxStopButton = new QPushButton("Stop", txButtons);
    _mainWindow->_textModeTxSendButton->setEnabled(false);
    txButtonsLayout->addWidget(_mainWindow->_textModeTxSendButton);
    txButtonsLayout->addWidget(_mainWindow->_textModeTxStopButton);
    txButtonsLayout->addStretch(1);
    txForm->addRow(txButtons);

    // Live typing (RTTY, PSK31, PSK63): Start keys the radio and sends idle; whatever is typed in the box goes out as it is typed; End sends
    // the end of the transmission and unkeys. Same Enable switch; limited to 10 minutes.
    auto* liveRow = new QWidget(txGroup);
    auto* liveRowLayout = new QHBoxLayout(liveRow);
    liveRowLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_liveStartButton = new QPushButton("Start live typing", liveRow);
    _mainWindow->_liveEndButton = new QPushButton("End transmission", liveRow);
    _mainWindow->_liveStartButton->setEnabled(false);
    _mainWindow->_liveEndButton->setEnabled(false);
    liveRowLayout->addWidget(_mainWindow->_liveStartButton);
    liveRowLayout->addWidget(_mainWindow->_liveEndButton);
    liveRowLayout->addStretch(1);
    txForm->addRow("Live typing:", liveRow);
    _mainWindow->_liveTxEdit = new QPlainTextEdit(txGroup);
    _mainWindow->_liveTxEdit->setReadOnly(true);
    _mainWindow->_liveTxEdit->setFixedHeight(90);
    _mainWindow->_liveTxEdit->setPlaceholderText("Press Start live typing, then type here");
    txForm->addRow(_mainWindow->_liveTxEdit);
    connect(_mainWindow->_liveStartButton, &QPushButton::clicked, _mainWindow, &MainWindow::OnLiveStartClicked);
    connect(_mainWindow->_liveEndButton, &QPushButton::clicked, _mainWindow, &MainWindow::OnLiveEndClicked);
    connect(_mainWindow->_liveTxEdit, &QPlainTextEdit::textChanged, _mainWindow, &MainWindow::OnLiveTextChanged);

    // Macros (Alt+F1 to Alt+F6 work from anywhere in the program): ready-made texts with <MYCALL> <THEIRCALL> <RST> <MYNAME> <MYQTH> filled in. A macro button types into the live box while a
    // live transmission runs; otherwise it fills the Text box above ready for Send.
    auto* macroGroup = new QGroupBox("Macros", txGroup);
    auto* macroForm = new QFormLayout(macroGroup);
    const auto makeField = [macroGroup](const QString& key, const QString& placeholder, const QString& fallback) {
        auto* edit = new QLineEdit(macroGroup);
        edit->setPlaceholderText(placeholder);
        if (!key.isEmpty()) {
            edit->setText(QSettings().value(key, fallback).toString());
            QObject::connect(edit, &QLineEdit::editingFinished, edit, [edit, key] { QSettings().setValue(key, edit->text()); });
        }
        return edit;
    };
    _mainWindow->_macroTheirCallEdit = makeField(QString(), "other station", QString());
    _mainWindow->_macroRstEdit = makeField("textmodes/macroRst", "599", "599");
    _mainWindow->_macroNameEdit = makeField("textmodes/macroName", "your name", QString());
    _mainWindow->_macroQthEdit = makeField("textmodes/macroQth", "your location", QString());
    macroForm->addRow("Their call <THEIRCALL>:", _mainWindow->_macroTheirCallEdit);
    macroForm->addRow("Report sent <RST>:", _mainWindow->_macroRstEdit);
    macroForm->addRow("Your name <MYNAME>:", _mainWindow->_macroNameEdit);
    macroForm->addRow("Your location <MYQTH>:", _mainWindow->_macroQthEdit);
    for (int i = 0; i < 6; ++i) {
        const QString base = QString("textmodes/macro%1").arg(i + 1);
        auto* label = new QLineEdit(QSettings().value(base + "/label", hl2::textmodes::DefaultMacroLabel(i)).toString(), macroGroup);
        label->setMaximumWidth(90);
        auto* text = new QLineEdit(QSettings().value(base + "/text", hl2::textmodes::DefaultMacroText(i)).toString(), macroGroup);
        auto* use = new QPushButton(QString("Use  (Alt+F%1)").arg(i + 1), macroGroup);
        connect(label, &QLineEdit::editingFinished, label, [label, base] { QSettings().setValue(base + "/label", label->text()); });
        connect(text, &QLineEdit::editingFinished, text, [text, base] { QSettings().setValue(base + "/text", text->text()); });
        connect(use, &QPushButton::clicked, _mainWindow, [mw = _mainWindow, text] { mw->OnMacroClicked(text->text()); });
        auto* row = new QWidget(macroGroup);
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->addWidget(label);
        rowLayout->addWidget(text, 1);
        rowLayout->addWidget(use);
        macroForm->addRow(row);
    }
    txForm->addRow(macroGroup);

    _mainWindow->_textModeTxStatusLabel = new QLabel(txGroup);
    txForm->addRow(_mainWindow->_textModeTxStatusLabel);
    form->addRow(txGroup);
    connect(_mainWindow->_textModeTxEnableCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnTextModeTxEnableToggled);
    connect(_mainWindow->_textModeTxSendButton, &QPushButton::clicked, _mainWindow, &MainWindow::OnTextModeTxSendClicked);
    connect(_mainWindow->_textModeTxStopButton, &QPushButton::clicked, _mainWindow, &MainWindow::OnJttyTxStopClicked);
    _mainWindow->UpdateTextModeTxStatusLabel();

    QSettings settings;
    modeCombo->setCurrentIndex(std::max(0, modeCombo->findData(settings.value("textmodes/mode", 0).toInt())));
    markSpin->setValue(settings.value("textmodes/rttyMarkHz", 2125).toInt());
    shiftCombo->setCurrentIndex(std::max(0, shiftCombo->findData(settings.value("textmodes/rttyShiftHz", 170).toInt())));
    baudCombo->setCurrentIndex(std::max(0, baudCombo->findData(settings.value("textmodes/rttyBaud100", 4545).toInt())));
    reverseCheck->setChecked(settings.value("textmodes/rttyReverse", false).toBool());
    rttyAuto->setChecked(settings.value("textmodes/rttyAuto", true).toBool());
    carrierSpin->setValue(settings.value("textmodes/pskCarrierHz", 1000).toInt());
    pskAuto->setChecked(settings.value("textmodes/pskAuto", true).toBool());

    auto apply = [this, modeCombo, markSpin, shiftCombo, baudCombo, reverseCheck, rttyAuto, carrierSpin, pskAuto, rttyGroup, pskGroup]() {
        QSettings s;
        s.setValue("textmodes/mode", modeCombo->currentData().toInt());
        s.setValue("textmodes/rttyMarkHz", markSpin->value());
        s.setValue("textmodes/rttyShiftHz", shiftCombo->currentData().toInt());
        s.setValue("textmodes/rttyBaud100", baudCombo->currentData().toInt());
        s.setValue("textmodes/rttyReverse", reverseCheck->isChecked());
        s.setValue("textmodes/rttyAuto", rttyAuto->isChecked());
        s.setValue("textmodes/pskCarrierHz", carrierSpin->value());
        s.setValue("textmodes/pskAuto", pskAuto->isChecked());
        const int mode = modeCombo->currentData().toInt();
        rttyGroup->setEnabled(mode == 1);
        pskGroup->setEnabled(mode >= 2);
        TextModeConfig config;
        config.mode = mode == 1 ? TextModeConfig::Mode::Rtty : (mode >= 2 ? TextModeConfig::Mode::Psk31 : TextModeConfig::Mode::Off);
        hl2::textmodes::PskVariant psk{};
        if (hl2::textmodes::PskVariantOf(mode, psk)) {
            config.pskBaud = psk.baud;
            config.pskQpsk = psk.qpsk;
            config.pskName = psk.name;
        }
        config.rttyMarkHz = markSpin->value();
        config.rttyShiftHz = shiftCombo->currentData().toInt();
        config.rttyBaud = baudCombo->currentData().toInt() / 100.0;
        config.rttyReverse = reverseCheck->isChecked();
        config.rttyAuto = rttyAuto->isChecked();
        config.pskCarrierHz = carrierSpin->value();
        config.pskAuto = pskAuto->isChecked();
        _mainWindow->ApplyTextModeSettings(config);
    };
    connect(modeCombo, &QComboBox::currentIndexChanged, tab, apply);
    connect(markSpin, &QSpinBox::valueChanged, tab, apply);
    connect(shiftCombo, &QComboBox::currentIndexChanged, tab, apply);
    connect(baudCombo, &QComboBox::currentIndexChanged, tab, apply);
    connect(reverseCheck, &QCheckBox::toggled, tab, apply);
    connect(rttyAuto, &QCheckBox::toggled, tab, apply);
    connect(carrierSpin, &QSpinBox::valueChanged, tab, apply);
    connect(pskAuto, &QCheckBox::toggled, tab, apply);
    apply();

    auto* timer = new QTimer(tab);
    timer->setInterval(500);
    connect(timer, &QTimer::timeout, tab, [this, status] { status->setText(_mainWindow->TextModeStatusText()); });
    timer->start();

    tabs->addTab(NarrowLeftAlignedPage(tab, 620, tabs), "RTTY / PSK");
}

// JTTY (2026-10-08, user: "see if we can run this jtty with native code for our app") - the RTTY-style keyboard-to-keyboard mode from
// WSJT-X 3.2. Receive only for now: decodes appear in the Digital Decodes window. Our own implementation of the protocol the WSJT
// Development Group published with 3.2.0-rc1 (see CREDITS.md); the mode is still a release candidate and may change.
void SettingsWindow::BuildJttyTab(QTabWidget* tabs) {
    auto* jttyTab = new QWidget(tabs);
    auto* jttyForm = new QFormLayout(jttyTab);

    _mainWindow->_jttyEnabledCheck = new QCheckBox(jttyTab);
    jttyForm->addRow("Enable JTTY decode:", _mainWindow->_jttyEnabledCheck);
    connect(_mainWindow->_jttyEnabledCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnJttyEnabledToggled);
    PersistCheck(_mainWindow->_jttyEnabledCheck, "jtty/enabled");

    _mainWindow->_jttyUseRx2Check = new QCheckBox(jttyTab);
    jttyForm->addRow("Use RX2 (leave RX1 free):", _mainWindow->_jttyUseRx2Check);
    connect(_mainWindow->_jttyUseRx2Check, &QCheckBox::toggled, _mainWindow, &MainWindow::OnJttyUseRx2Toggled);
    PersistCheck(_mainWindow->_jttyUseRx2Check, "jtty/useRx2");

    auto* jttyHint = new QLabel(
        "JTTY is the RTTY-style keyboard-to-keyboard mode added to WSJT-X 3.2 (about 127 Hz wide, 31.25 baud, no fixed time slots, no "
        "clock synchronisation needed). The suggested meeting place is 14.090 MHz USB. Decoded messages are listed in the Digital Decodes "
        "window (View > Digital Modes > Digital Decodes). The decoder is a first-generation one: it does not yet match WSJT-X's "
        "weak-signal performance. The mode is still a release candidate, so its details may change.");
    jttyHint->setWordWrap(true);
    jttyForm->addRow(jttyHint);

    // Transmit (2026-10-08). Typing a message and pressing Send keys the radio and plays the message - the same way FT8/FT4/WSPR transmit
    // does. The Enable switch is off at every launch and is never remembered; it switches itself off after 20 minutes.
    auto* txGroup = new QGroupBox("Transmit", jttyTab);
    auto* txForm = new QFormLayout(txGroup);
    auto* txWarning = new QLabel(
        "This keys your transmitter. Try it into a dummy load first, set the mode to USB or DIGU, and set TX Power low. Stay with the radio "
        "while it sends. Nothing is sent until you tick Enable and press Send.");
    txWarning->setWordWrap(true);
    txForm->addRow(txWarning);

    _mainWindow->_jttyTxEnableCheck = new QCheckBox(txGroup);
    txForm->addRow("Enable JTTY transmit:", _mainWindow->_jttyTxEnableCheck);

    _mainWindow->_jttyTxMessageEdit = new QLineEdit(txGroup);
    _mainWindow->_jttyTxMessageEdit->setMaxLength(80);
    _mainWindow->_jttyTxMessageEdit->setPlaceholderText("Message (up to 80 characters)");
    txForm->addRow("Message:", _mainWindow->_jttyTxMessageEdit);

    _mainWindow->_jttyTxToneSpin = new QSpinBox(txGroup);
    _mainWindow->_jttyTxToneSpin->setRange(300, 2800);
    _mainWindow->_jttyTxToneSpin->setValue(1500);
    _mainWindow->_jttyTxToneSpin->setSuffix(" Hz");
    PersistSpin(_mainWindow->_jttyTxToneSpin, "jtty/txToneHz");
    txForm->addRow("Audio frequency:", _mainWindow->_jttyTxToneSpin);

    auto* txButtons = new QWidget(txGroup);
    auto* txButtonsLayout = new QHBoxLayout(txButtons);
    txButtonsLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_jttyTxCqButton = new QPushButton("CQ", txButtons);
    _mainWindow->_jttyTxSendButton = new QPushButton("Send", txButtons);
    _mainWindow->_jttyTxStopButton = new QPushButton("Stop", txButtons);
    _mainWindow->_jttyTxCqButton->setEnabled(false);
    _mainWindow->_jttyTxSendButton->setEnabled(false);
    txButtonsLayout->addWidget(_mainWindow->_jttyTxCqButton);
    txButtonsLayout->addWidget(_mainWindow->_jttyTxSendButton);
    txButtonsLayout->addWidget(_mainWindow->_jttyTxStopButton);
    txButtonsLayout->addStretch(1);
    txForm->addRow(txButtons);

    _mainWindow->_jttyTxStatusLabel = new QLabel(txGroup);
    txForm->addRow(_mainWindow->_jttyTxStatusLabel);
    jttyForm->addRow(txGroup);

    connect(_mainWindow->_jttyTxEnableCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnJttyTxEnableToggled);
    connect(_mainWindow->_jttyTxSendButton, &QPushButton::clicked, _mainWindow, &MainWindow::OnJttyTxSendClicked);
    connect(_mainWindow->_jttyTxStopButton, &QPushButton::clicked, _mainWindow, &MainWindow::OnJttyTxStopClicked);
    connect(_mainWindow->_jttyTxCqButton, &QPushButton::clicked, _mainWindow, &MainWindow::OnJttyTxCqClicked);
    connect(_mainWindow->_jttyTxMessageEdit, &QLineEdit::textChanged, _mainWindow, [mw = _mainWindow] { mw->UpdateJttyTxStatusLabel(); });
    _mainWindow->UpdateJttyTxStatusLabel();

    tabs->addTab(NarrowLeftAlignedPage(jttyTab, 620, tabs), "JTTY");
}

void SettingsWindow::BuildWsprTab(QTabWidget* tabs) {
    // WSPR (2026-10-02) - compose/preview + RX (2026-10-02, second pass).
    // Same "Enable decode" checkbox + decode list shape as BuildFt8Tab/
    // BuildFt4Tab above. No keying still, same TX scoping decision as
    // FT8/FT4. Only one message shape exists (callsign + grid + power),
    // so the preview updates live as the fields change instead of needing
    // a row of compose-macro buttons the way FT8/FT4 do.
    auto* wsprTab = new QWidget(tabs);
    auto* wsprForm = new QFormLayout(wsprTab);

    // "Tune to WSPR", 2026-10-02 - see OnWsprTuneClicked's own remarks
    // (main_window.cpp) for the exact retune/mode/enable sequence this
    // button runs.
    auto* tuneRow = new QWidget(wsprTab);
    auto* tuneLayout = new QHBoxLayout(tuneRow);
    tuneLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_wsprBandCombo = new QComboBox(tuneRow);
    struct WsprBand { const char* label; uint32_t dialHz; };
    const WsprBand wsprBands[] = {
        {"160m - 1.836600 MHz", 1'836'600},  {"80m - 3.568600 MHz", 3'568'600},
        {"40m - 7.038600 MHz", 7'038'600},   {"30m - 10.138700 MHz", 10'138'700},
        {"20m - 14.095600 MHz", 14'095'600}, {"17m - 18.104600 MHz", 18'104'600},
        {"15m - 21.094600 MHz", 21'094'600}, {"12m - 24.924600 MHz", 24'924'600},
        {"10m - 28.124600 MHz", 28'124'600},
    };
    for (const auto& b : wsprBands) _mainWindow->_wsprBandCombo->addItem(b.label, b.dialHz);
    _mainWindow->_wsprBandCombo->setCurrentIndex(4); // 20m - usually the most active band
    tuneLayout->addWidget(_mainWindow->_wsprBandCombo, 1);
    _mainWindow->_wsprTuneButton = new QPushButton("Tune to WSPR", tuneRow);
    connect(_mainWindow->_wsprTuneButton, &QPushButton::clicked, _mainWindow, &MainWindow::OnWsprTuneClicked);
    tuneLayout->addWidget(_mainWindow->_wsprTuneButton);
    wsprForm->addRow("Band:", tuneRow);

    // Mode (2026-10-09): WSPR-2 is the usual 2-minute mode; WSPR-15 sends the same message 8 times slower, in a 15-minute slot, for
    // weak-signal paths (LF/MF and long distances). Both ends must use the same one.
    _mainWindow->_wsprModeCombo = new QComboBox(wsprTab);
    _mainWindow->_wsprModeCombo->addItem("WSPR-2 (2-minute slots)", 2);
    _mainWindow->_wsprModeCombo->addItem("WSPR-15 (15-minute slots)", 15);
    wsprForm->addRow("Mode:", _mainWindow->_wsprModeCombo);
    connect(_mainWindow->_wsprModeCombo, &QComboBox::currentIndexChanged, _mainWindow, [mw = _mainWindow](int) { mw->OnWsprModeChanged(); });
    PersistComboData(_mainWindow->_wsprModeCombo, "wspr/mode");

    _mainWindow->_wsprDeepDecodeCheck = new QCheckBox(wsprTab);
    wsprForm->addRow("Deep decode (very weak signals):", _mainWindow->_wsprDeepDecodeCheck);
    connect(_mainWindow->_wsprDeepDecodeCheck, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow](bool) { mw->ApplyWsprRxSettings(); });
    PersistCheck(_mainWindow->_wsprDeepDecodeCheck, "wspr/deepDecode");

    _mainWindow->_wsprDeepDepthSpin = new QSpinBox(wsprTab);
    _mainWindow->_wsprDeepDepthSpin->setRange(0, 5);
    _mainWindow->_wsprDeepDepthSpin->setValue(3);
    connect(_mainWindow->_wsprDeepDepthSpin, &QSpinBox::valueChanged, _mainWindow, [mw = _mainWindow](int) { mw->ApplyWsprRxSettings(); });
    PersistSpin(_mainWindow->_wsprDeepDepthSpin, "wspr/deepDepth");
    wsprForm->addRow("Deep decode depth:", _mainWindow->_wsprDeepDepthSpin);

    // Band hopping (2026-10-09): WSPR spots are far more useful across several bands, so step the radio through the ticked ones on its
    // own. The retune is the normal one - exactly what typing a frequency does - so the filter board, OC outputs and amplifier band
    // follow as they always do; nothing about antennas or filters is done separately here.
    _mainWindow->_wsprHopCheck = new QCheckBox("Hop between the bands ticked below", wsprTab);
    _mainWindow->_wsprHopCheck->setChecked(false);   // never saved as on: the radio should not start moving by itself
    wsprForm->addRow(_mainWindow->_wsprHopCheck);

    _mainWindow->_wsprHopBandList = new QListWidget(wsprTab);
    _mainWindow->_wsprHopBandList->setMaximumHeight(150);
    {
        const QStringList saved = QSettings().value("wspr/hopBands", QStringList()).toStringList();
        const bool haveSaved = QSettings().contains("wspr/hopBands");
        int index = 0;
        for (const auto& b : wsprBands) {
            auto* item = new QListWidgetItem(b.label, _mainWindow->_wsprHopBandList);
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            item->setData(Qt::UserRole, b.dialHz);
            const bool defaultOn = index >= 2 && index <= 5;   // 40m, 30m, 20m, 17m
            item->setCheckState((haveSaved ? saved.contains(QString::number(b.dialHz)) : defaultOn) ? Qt::Checked : Qt::Unchecked);
            ++index;
        }
        connect(_mainWindow->_wsprHopBandList, &QListWidget::itemChanged, _mainWindow->_wsprHopBandList, [list = _mainWindow->_wsprHopBandList](QListWidgetItem*) {
            QStringList on;
            for (int i = 0; i < list->count(); ++i) {
                if (list->item(i)->checkState() == Qt::Checked) on << QString::number(list->item(i)->data(Qt::UserRole).toUInt());
            }
            QSettings().setValue("wspr/hopBands", on);
        });
    }
    wsprForm->addRow("Hop bands:", _mainWindow->_wsprHopBandList);

    _mainWindow->_wsprHopSlotsSpin = new QSpinBox(wsprTab);
    _mainWindow->_wsprHopSlotsSpin->setRange(1, 20);
    _mainWindow->_wsprHopSlotsSpin->setValue(2);
    _mainWindow->_wsprHopSlotsSpin->setSuffix(" slot(s)");
    wsprForm->addRow("Stay on each band for:", _mainWindow->_wsprHopSlotsSpin);
    PersistSpin(_mainWindow->_wsprHopSlotsSpin, "wspr/hopSlots");

    _mainWindow->_wsprHopTxCheck = new QCheckBox("Also transmit while hopping", wsprTab);
    _mainWindow->_wsprHopTxCheck->setChecked(false);   // not saved: transmitting on several bands is a deliberate choice each time
    wsprForm->addRow(_mainWindow->_wsprHopTxCheck);
    connect(_mainWindow->_wsprHopTxCheck, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow](bool) { mw->UpdateWsprTxStatusLabel(); });
    connect(_mainWindow->_wsprHopCheck, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow](bool on) {
        mw->_wsprHopSlotsOnBand = 1000;   // the first hop happens at the end of the current slot rather than after a full count
        if (!on && mw->_wsprHopStatusLabel) mw->_wsprHopStatusLabel->setText("Band hopping is off.");
        mw->UpdateWsprTxStatusLabel();
    });

    _mainWindow->_wsprHopStatusLabel = new QLabel("Band hopping is off.", wsprTab);
    wsprForm->addRow(_mainWindow->_wsprHopStatusLabel);

    _mainWindow->_wsprUseRx2Check = new QCheckBox(wsprTab);
    wsprForm->addRow("Use RX2 (leave RX1 free):", _mainWindow->_wsprUseRx2Check);
    connect(_mainWindow->_wsprUseRx2Check, &QCheckBox::toggled, _mainWindow, &MainWindow::OnWsprUseRx2Toggled);
    PersistCheck(_mainWindow->_wsprUseRx2Check, "wspr/useRx2");

    _mainWindow->_wsprEnabledCheck = new QCheckBox(wsprTab);
    wsprForm->addRow("Enable WSPR decode:", _mainWindow->_wsprEnabledCheck);
    connect(_mainWindow->_wsprEnabledCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnWsprEnabledToggled);
    PersistCheck(_mainWindow->_wsprEnabledCheck, "wspr/enabled");

    // WSPRnet.org upload (2026-10-02, user: "upload your decoded WSPR/FT8
    // spots to the real worldwide propagation-reporting network") -
    // opt-in, default OFF. Uses My Call/My Grid above as the reporting
    // station's own identity (the "rcall"/"rgrid" fields) - see
    // wsprnet_uploader.hpp's own remarks for the exact field mapping,
    // verified against WSJT-X's own real wsprnet.cpp source.
    _mainWindow->_wsprUploadCheck = new QCheckBox(wsprTab);
    wsprForm->addRow("Upload spots to WSPRnet.org:", _mainWindow->_wsprUploadCheck);
    PersistCheck(_mainWindow->_wsprUploadCheck, "wspr/uploadEnabled");

    _mainWindow->_wsprDecodeList = new QListWidget(wsprTab);
    _mainWindow->_wsprDecodeList->setMinimumHeight(220);
    wsprForm->addRow(_mainWindow->_wsprDecodeList);

    auto* wsprHint = new QLabel(
        "Built natively. Decodes every signal in each slot (2 minutes in WSPR-2, 15 in WSPR-15), finding weak ones under strong ones by taking each "
        "decoded signal out and searching again, in all three WSPR message formats (standard, compound call, hashed call with a 6-character "
        "locator). A compound call or 6-character locator is sent as two messages in turn, as WSPR requires.");
    wsprHint->setWordWrap(true);
    wsprHint->setMinimumHeight(wsprHint->heightForWidth(480) + 8);
    wsprForm->addRow(wsprHint);

    _mainWindow->_wsprMyCallEdit = new QLineEdit(wsprTab);
    wsprForm->addRow("My Call:", _mainWindow->_wsprMyCallEdit);
    PersistLineEdit(_mainWindow->_wsprMyCallEdit, "wspr/myCall");
    connect(_mainWindow->_wsprMyCallEdit, &QLineEdit::textChanged, _mainWindow, &MainWindow::OnWsprFieldsChanged);

    _mainWindow->_wsprMyGridEdit = new QLineEdit(wsprTab);
    wsprForm->addRow("My Grid:", _mainWindow->_wsprMyGridEdit);
    PersistLineEdit(_mainWindow->_wsprMyGridEdit, "wspr/myGrid");
    connect(_mainWindow->_wsprMyGridEdit, &QLineEdit::textChanged, _mainWindow, &MainWindow::OnWsprFieldsChanged);

    _mainWindow->_wsprPowerCombo = new QComboBox(wsprTab);
    // The protocol itself encodes any 0-60 dBm value (see wspr_message.hpp's
    // own remarks), but WSJT-X's own UI only offers values ending in 0, 3,
    // or 7 - the convention real WSPR traffic actually uses - so this combo
    // matches that rather than exposing the full raw range.
    for (int dbm : {0, 3, 7, 10, 13, 17, 20, 23, 27, 30, 33, 37, 40, 43, 47, 50, 53, 57, 60}) {
        _mainWindow->_wsprPowerCombo->addItem(QString("%1 dBm").arg(dbm), dbm);
    }
    _mainWindow->_wsprPowerCombo->setCurrentIndex(11); // 37 dBm (~5W) - WSJT-X's own default
    wsprForm->addRow("Power:", _mainWindow->_wsprPowerCombo);
    PersistComboData(_mainWindow->_wsprPowerCombo, "wspr/powerDbm");
    connect(_mainWindow->_wsprPowerCombo, &QComboBox::currentIndexChanged, _mainWindow, &MainWindow::OnWsprFieldsChanged);

    _mainWindow->_wsprComposedPreview = new QLabel("(nothing composed yet)", wsprTab);
    WholeText::Keep(_mainWindow->_wsprComposedPreview);
    wsprForm->addRow("Message:", _mainWindow->_wsprComposedPreview);

    _mainWindow->_wsprExportButton = new QPushButton("Export preview WAV...", wsprTab);
    _mainWindow->_wsprExportButton->setEnabled(false);
    connect(_mainWindow->_wsprExportButton, &QPushButton::clicked, _mainWindow, &MainWindow::OnWsprExportPreviewClicked);
    wsprForm->addRow(_mainWindow->_wsprExportButton);

    // Auto TX (2026-10-03, user: "now do the tx chain for wspr") - WSPR is
    // a one-way beacon, not a QSO like FT8/FT4, so there's no sequencer:
    // once armed, it just transmits the message above on a duty-cycle
    // schedule (the same "% Tx" convention WSJT-X's own WSPR control
    // uses - each eligible 2-minute slot is an independent coin-flip, not
    // an alternating parity). Same master-safety-switch pattern as FT8/
    // FT4's own Enable TX checkbox - see its own remarks for why no
    // PersistCheck call here is deliberate.
    _mainWindow->_wsprTxEnableCheck = new QCheckBox("Enable WSPR TX (arms the auto-beacon)", wsprTab);
    _mainWindow->_wsprTxEnableCheck->setChecked(false); // never persisted, never defaulted on
    connect(_mainWindow->_wsprTxEnableCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnWsprTxEnableToggled);
    wsprForm->addRow(_mainWindow->_wsprTxEnableCheck);

    _mainWindow->_wsprTxDutyCycleSpin = new QSpinBox(wsprTab);
    _mainWindow->_wsprTxDutyCycleSpin->setRange(1, 100);
    _mainWindow->_wsprTxDutyCycleSpin->setValue(20);
    _mainWindow->_wsprTxDutyCycleSpin->setSuffix("%");
    wsprForm->addRow("TX duty cycle:", _mainWindow->_wsprTxDutyCycleSpin);
    PersistSpin(_mainWindow->_wsprTxDutyCycleSpin, "wspr/txDutyCyclePercent");

    // Where in the 200 Hz WSPR band the signal sits (2026-10-08). 1500 Hz is the middle of the band and the usual choice.
    _mainWindow->_wsprTxFreqSpin = new QSpinBox(wsprTab);
    _mainWindow->_wsprTxFreqSpin->setRange(1400, 1600);
    _mainWindow->_wsprTxFreqSpin->setValue(1500);
    _mainWindow->_wsprTxFreqSpin->setSuffix(" Hz");
    wsprForm->addRow("TX audio frequency:", _mainWindow->_wsprTxFreqSpin);
    PersistSpin(_mainWindow->_wsprTxFreqSpin, "wspr/txFreqHz");

    // Clock check (2026-10-08): WSPR works to the second, so say how far the PC clock is from the correct time. One internet time request,
    // only when this button is pressed; the clock is never changed.
    auto* clockRow = new QWidget(wsprTab);
    auto* clockLayout = new QHBoxLayout(clockRow);
    clockLayout->setContentsMargins(0, 0, 0, 0);
    auto* clockButton = new QPushButton("Check PC clock", clockRow);
    auto* clockLabel = new QLabel(clockRow);
    clockLabel->setWordWrap(true);
    clockLayout->addWidget(clockButton);
    clockLayout->addWidget(clockLabel, 1);
    wsprForm->addRow("PC clock:", clockRow);
    connect(clockButton, &QPushButton::clicked, this, [this, clockLabel = QPointer<QLabel>(clockLabel)] {
        if (clockLabel) clockLabel->setText("Checking...");
        hl2::gui::CheckClockAgainstNtp(this, [clockLabel](const hl2::gui::ClockCheckResult& result) {
            if (clockLabel) clockLabel->setText(hl2::gui::DescribeClockCheck(result));
        });
    });

    auto* wsprTxRow = new QWidget(wsprTab);
    auto* wsprTxLayout = new QHBoxLayout(wsprTxRow);
    wsprTxLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_wsprStartAutoTxButton = new QPushButton("Start Auto TX", wsprTxRow);
    _mainWindow->_wsprStartAutoTxButton->setEnabled(false);
    connect(_mainWindow->_wsprStartAutoTxButton, &QPushButton::clicked, _mainWindow, &MainWindow::OnWsprStartAutoTxClicked);
    wsprTxLayout->addWidget(_mainWindow->_wsprStartAutoTxButton);
    _mainWindow->_wsprStopAutoTxButton = new QPushButton("Stop", wsprTxRow);
    connect(_mainWindow->_wsprStopAutoTxButton, &QPushButton::clicked, _mainWindow, &MainWindow::OnWsprStopAutoTxClicked);
    wsprTxLayout->addWidget(_mainWindow->_wsprStopAutoTxButton);
    wsprForm->addRow(wsprTxRow);

    _mainWindow->_wsprTxStatusLabel = new QLabel("Auto TX: Idle", wsprTab);
    wsprForm->addRow(_mainWindow->_wsprTxStatusLabel);

    // PersistLineEdit/PersistComboData's own restore fires their change
    // signals synchronously, but connect() for OnWsprFieldsChanged happens
    // AFTER each one above - so the initial preview needs one explicit
    // call here instead (same reasoning as several other tabs' own
    // "seed the derived state once after every control exists" step).
    _mainWindow->OnWsprFieldsChanged();

    tabs->addTab(NarrowLeftAlignedPage(wsprTab, 620, tabs), "WSPR");
}

void SettingsWindow::BuildVoiceKeyerTab(QTabWidget* tabs) {
    // Voice Keyer (2026-10-02, user: "add a voice keyer") - record a
    // handful of short voice clips ahead of time, play one back later at
    // a button press. Playback keys the real PTT and replaces the
    // microphone for the length of the clip, exactly like the existing
    // translated-transmit/remote-TX features (MainWindow::
    // OnVoiceKeyerPlayClicked's own remarks) - it genuinely transmits,
    // the same as the operator pressing PTT and talking.
    auto* vkTab = new QWidget(tabs);
    auto* vkPageLayout = new QVBoxLayout(vkTab);
    // Everything sits in one group box so it can float: the Float button (AddFloatToggle, as on the equalisers) moves the box into its own
    // window, and View > Voice Keyer opens it that way directly (2026-10-16, user: "voice keyer needs to be a floating window").
    auto* vkGroup = new QGroupBox("Voice Keyer", vkTab); // the title is only the floating window's caption; cleared below
    auto* vkLayout = new QVBoxLayout(vkGroup);
    vkPageLayout->addWidget(vkGroup, 1);

    auto* vkHint = new QLabel(
        "Record a clip (up to 30 s; click Stop to finish sooner), Listen to hear it as transmitted (speakers only), then Play to transmit it. Recording and playing need the radio connected.",
        vkGroup);
    vkHint->setWordWrap(true);
    vkLayout->addWidget(vkHint);

    // The clips are listed like the DX Spots table (user, 2026-10-18): one clip per line under column headings (name, Record, Listen,
    // Play, status, Delete), scroll bars when it does not fit. Up to kVoiceKeyerSlotCount lines are built; only the first
    // MainWindow::_voiceKeyerSlotCount are shown (the others are hidden rows), and Add / Delete change that.
    auto* table = new QTableWidget(MainWindow::kVoiceKeyerSlotCount, 9, vkGroup);
    table->setHorizontalHeaderLabels({"Clip name", "Record", "Listen", "Play", "Then tune to", "Mode", "Then say", "Status", "Delete"});
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionMode(QAbstractItemView::NoSelection);
    table->verticalHeader()->setVisible(false);
    table->verticalHeader()->setDefaultSectionSize(34);
    table->horizontalHeader()->setStretchLastSection(false);
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int column = 1; column < 9; ++column) table->horizontalHeader()->setSectionResizeMode(column, QHeaderView::ResizeToContents);
    _mainWindow->_voiceKeyerTable = table;
    for (int slot = 0; slot < MainWindow::kVoiceKeyerSlotCount; ++slot) {
        auto* nameEdit = new QLineEdit(table);
        nameEdit->setAccessibleName("Voice keyer clip name");   // picks its tooltip
        nameEdit->setPlaceholderText(QString("Clip %1").arg(slot + 1));
        _mainWindow->_voiceKeyerNameEdits[static_cast<size_t>(slot)] = nameEdit;
        PersistLineEdit(nameEdit, QString("voiceKeyer/slot%1/name").arg(slot));
        connect(nameEdit, &QLineEdit::textChanged, _mainWindow, [mw = _mainWindow, slot](const QString& text) {
            mw->_voiceKeyerSlots[static_cast<size_t>(slot)].name = text;
        });
        table->setCellWidget(slot, 0, nameEdit);

        auto* recordButton = new QPushButton("Record", table);
        connect(recordButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow, slot] { mw->OnVoiceKeyerRecordClicked(slot); });
        _mainWindow->_voiceKeyerRecordButtons[static_cast<size_t>(slot)] = recordButton;
        table->setCellWidget(slot, 1, recordButton);

        auto* listenButton = new QPushButton("Listen", table);
        listenButton->setEnabled(false);
        connect(listenButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow, slot] { mw->OnVoiceKeyerListenClicked(slot); });
        _mainWindow->_voiceKeyerListenButtons[static_cast<size_t>(slot)] = listenButton;
        table->setCellWidget(slot, 2, listenButton);

        auto* playButton = new QPushButton("Play", table);
        playButton->setEnabled(false); // enabled once LoadVoiceKeyerSlots finds a saved clip, or a recording finishes
        connect(playButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow, slot] { mw->VoiceKeyerPlayRequested(slot); });
        _mainWindow->_voiceKeyerPlayButtons[static_cast<size_t>(slot)] = playButton;
        table->setCellWidget(slot, 3, playButton);

        auto* tuneSpin = new QDoubleSpinBox(table);
        tuneSpin->setRange(0.0, 62.0);
        tuneSpin->setDecimals(6);
        tuneSpin->setSingleStep(0.001);
        tuneSpin->setSuffix(" MHz");
        tuneSpin->setSpecialValueText("Stay");
        tuneSpin->setValue(0.0);
        PersistDoubleSpin(tuneSpin, QString("voiceKeyer/slot%1/tuneMhz").arg(slot));
        _mainWindow->_voiceKeyerTuneSpins[static_cast<size_t>(slot)] = tuneSpin;
        table->setCellWidget(slot, 4, tuneSpin);

        auto* modeCombo = new QComboBox(table);
        modeCombo->setAccessibleName("Voice keyer tune mode");   // picks its tooltip
        modeCombo->addItem("Keep mode", -1);
        for (auto [name, mode] : {std::pair{"LSB", RxMode::Lsb}, std::pair{"USB", RxMode::Usb}, std::pair{"AM", RxMode::Am},
                                  std::pair{"FM", RxMode::Fm}, std::pair{"CW-L", RxMode::CwL}, std::pair{"CW-U", RxMode::CwU},
                                  std::pair{"DIGU", RxMode::DigU}, std::pair{"DIGL", RxMode::DigL}, std::pair{"SAM", RxMode::Sam}, std::pair{"DSB", RxMode::Dsb}}) {
            modeCombo->addItem(name, static_cast<int>(mode));
        }
        PersistComboData(modeCombo, QString("voiceKeyer/slot%1/tuneMode").arg(slot));
        _mainWindow->_voiceKeyerModeCombos[static_cast<size_t>(slot)] = modeCombo;
        table->setCellWidget(slot, 5, modeCombo);

        // The second message: sent after the first one has played and the "Then tune to" step has moved the radio.
        auto* secondBox = new QWidget(table);
        auto* secondLayout = new QHBoxLayout(secondBox);
        secondLayout->setContentsMargins(2, 0, 2, 0);
        auto* record2Button = new QPushButton("Record", secondBox);
        connect(record2Button, &QPushButton::clicked, _mainWindow, [mw = _mainWindow, slot] { mw->OnVoiceKeyerRecordClicked(slot, true); });
        auto* listen2Button = new QPushButton("Listen", secondBox);
        listen2Button->setEnabled(false);
        connect(listen2Button, &QPushButton::clicked, _mainWindow, [mw = _mainWindow, slot] { mw->OnVoiceKeyerListenClicked(slot, true); });
        auto* status2Label = new QLabel("None", secondBox);
        status2Label->setMinimumWidth(48);
        secondLayout->addWidget(record2Button);
        secondLayout->addWidget(listen2Button);
        secondLayout->addWidget(status2Label);
        auto* delaySpin = new QSpinBox(secondBox);
        delaySpin->setAccessibleName("Voice keyer second message delay");   // picks its tooltip
        delaySpin->setRange(0, 120);
        delaySpin->setValue(5);
        delaySpin->setSuffix(" s");
        PersistSpin(delaySpin, QString("voiceKeyer/slot%1/secondDelaySecs").arg(slot));
        secondLayout->addWidget(delaySpin);
        _mainWindow->_voiceKeyerSecondDelaySpins[static_cast<size_t>(slot)] = delaySpin;
        _mainWindow->_voiceKeyerRecord2Buttons[static_cast<size_t>(slot)] = record2Button;
        _mainWindow->_voiceKeyerListen2Buttons[static_cast<size_t>(slot)] = listen2Button;
        _mainWindow->_voiceKeyerStatus2Labels[static_cast<size_t>(slot)] = status2Label;
        table->setCellWidget(slot, 6, secondBox);

        auto* statusLabel = new QLabel("No clip", table);
        statusLabel->setMinimumWidth(110);
        statusLabel->setContentsMargins(6, 0, 6, 0);
        _mainWindow->_voiceKeyerStatusLabels[static_cast<size_t>(slot)] = statusLabel;
        table->setCellWidget(slot, 7, statusLabel);

        auto* deleteButton = new QPushButton("Delete", table);
        connect(deleteButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow, slot] { mw->DeleteVoiceKeyerSlot(slot); });
        _mainWindow->_voiceKeyerDeleteButtons[static_cast<size_t>(slot)] = deleteButton;
        table->setCellWidget(slot, 8, deleteButton);
    }
    vkLayout->addWidget(table, 1);
    auto* addButton = new QPushButton("+ Add clip", vkGroup);
    connect(addButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow] { mw->AddVoiceKeyerSlot(); });
    _mainWindow->_voiceKeyerAddButton = addButton;
    auto* addRow = new QHBoxLayout();
    addRow->addWidget(addButton);
    addRow->addStretch(1);
    {
        auto* repeatCheck = new QCheckBox("Repeat (CQ calling): play the clip again every", vkGroup);
        auto* secsSpin = new QSpinBox(vkGroup);
        secsSpin->setAccessibleName("Voice keyer repeat interval");   // picks its tooltip
        secsSpin->setRange(5, 600);
        secsSpin->setValue(20);
        secsSpin->setSuffix(" s");
        auto* maxSpin = new QSpinBox(vkGroup);
        maxSpin->setAccessibleName("Voice keyer repeat limit");   // picks its tooltip
        maxSpin->setRange(1, 100);
        maxSpin->setValue(5);
        maxSpin->setPrefix("up to ");
        maxSpin->setSuffix(" times");
        _mainWindow->_voiceKeyerRepeatCheck = repeatCheck;
        _mainWindow->_voiceKeyerRepeatSecs = secsSpin;
        _mainWindow->_voiceKeyerRepeatMax = maxSpin;
        connect(repeatCheck, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow](bool on) { if (!on) mw->CancelVoiceKeyerRepeat("Voice Keyer repeat stopped."); });
        addRow->addWidget(repeatCheck);
        addRow->addWidget(secsSpin);
        addRow->addWidget(maxSpin);
        auto* busySpin = new QSpinBox(vkGroup);
        busySpin->setAccessibleName("Voice keyer busy level");   // picks its tooltip
        busySpin->setRange(-140, -20);
        busySpin->setValue(QSettings().value("voiceKeyer/busyDbm", -85).toInt());
        busySpin->setPrefix("busy above ");
        busySpin->setSuffix(" dBm");
        connect(busySpin, &QSpinBox::valueChanged, _mainWindow, [mw = _mainWindow](int v) { QSettings().setValue("voiceKeyer/busyDbm", v); mw->_voiceKeyerBusyDbm = v; });
        addRow->addWidget(busySpin);
    }
    vkLayout->addLayout(addRow);
    _voiceKeyerFloatButton = AddFloatToggle(this, vkGroup, vkPageLayout, 1, "voiceKeyerFloatWindow/geometry");
    // Right-click on the Voice Keyer: only things that cannot record or transmit (clips, Play and Repeat are worked in the panel itself).
    WindowOptionsSpec vkMenu;
    vkMenu.closable = false;   // "Put back into Settings" below is how its own window is closed
    vkMenu.extra = [this, add = QPointer<QPushButton>(addButton)](QMenu& menu) {
        QAction* addClip = menu.addAction("Add a clip");
        addClip->setEnabled(add && add->isEnabled());
        connect(addClip, &QAction::triggered, add.data(), [add] { if (add) add->click(); });
        QPushButton* floatButton = _voiceKeyerFloatButton;
        if (!floatButton) return;
        const bool floating = floatButton->isChecked();
        QAction* move = menu.addAction(floating ? "Put back into Settings" : "Show in its own window");
        // Later: this moves the very panel the menu was opened on.
        connect(move, &QAction::triggered, floatButton, [floatButton, floating] {
            QTimer::singleShot(0, floatButton, [floatButton, floating] { floatButton->setChecked(!floating); });
        });
    };
    EnableWindowOptionsMenu(vkGroup, vkMenu);
    OfferHudInOptionsMenu(vkGroup, "voicekeyer");   // the HUD keeps its own Arm safeguard before a clip can be sent
    if (!QSettings().contains("voiceKeyerFloatWindow/geometry")) { // first time: a tall, narrow list rather than the equaliser-sized default
        if (auto* floatWindow = qobject_cast<QWidget*>(_voiceKeyerFloatButton->property("floatWindow").value<QObject*>())) floatWindow->resize(760, 420);
    }
    // Its own window opens wide enough for every column of the clip list, as far as the screen allows.
    const auto widenForColumns = [button = _voiceKeyerFloatButton, table] {
        auto* floatWindow = qobject_cast<QWidget*>(button->property("floatWindow").value<QObject*>());
        if (!button->isChecked() || !floatWindow || !floatWindow->screen()) return;
        const int wanted = std::min(table->horizontalHeader()->length() + 40, floatWindow->screen()->availableGeometry().width());
        if (floatWindow->width() >= wanted) return;
        floatWindow->resize(wanted, floatWindow->height());
        hl2::gui::KeepOnAScreen(floatWindow);
    };
    connect(_voiceKeyerFloatButton, &QPushButton::toggled, table, [table, widenForColumns](bool) { QTimer::singleShot(0, table, widenForColumns); });
    QTimer::singleShot(0, table, widenForColumns);
    vkGroup->setTitle(QString()); // no heading on the box itself; the tab and the floating window's caption already say what it is
    // A thin border (user, 2026-10-16: "the depth of the border can be reduced"): no caption gap at the top, little padding inside.
    vkGroup->setStyleSheet(kThinGroupBoxStyle);
    vkLayout->setContentsMargins(4, 4, 4, 4);

    tabs->addTab(NarrowLeftAlignedPage(vkTab, 1240, tabs), "Voice Keyer");
}

void SettingsWindow::BuildHl2OptionsTab(QTabWidget* tabs) {
    auto* hl2Tab = new QWidget(tabs);
    auto* hl2OuterLayout = new QVBoxLayout(hl2Tab);

    // --- General ---
    auto* generalGroup = new QGroupBox("General", hl2Tab);
    auto* hl2Form = new QFormLayout(generalGroup);

    // HL2 I/O Board present, 2026-09-03 (user: "we used to have a settings
    // tab that showed the hermes lite 2 interface card where did that go" -
    // turned out this never existed in this app at all, prompted by a
    // reference implementation's H/W Select screenshot showing its own "HL2 I/O Board"
    // checkbox). Real external-hardware-optional gap this project's own
    // standing rule already flagged (see
    // a project note - "needs a 'Show
    // panel' checkbox"): the OC Control tab (J6 pin grid) only means
    // anything if the physical I/O expansion board is actually installed -
    // a user without one gets a tab full of checkboxes that do nothing.
    // Default ON (opt-out, not opt-in) so existing users who already rely
    // on OC Control don't lose it silently on upgrade - wired further
    // down this same function, right after the OC Control section is
    // built, to setVisible() that section's own QGroupBox directly (was
    // a separate top-level tab visibility gate wired in BuildUi() before
    // 2026-09-11 - see that section's own remarks for why it moved here).
    _mainWindow->_hl2IoBoardEnabledCheck = new QCheckBox("HL2 I/O Board installed (shows the OC Control section below)", generalGroup);
    _mainWindow->_hl2IoBoardEnabledCheck->setChecked(true);
    _mainWindow->_hl2IoBoardEnabledCheck->setAccessibleName("HL2 I/O Board installed");
    PersistCheck(_mainWindow->_hl2IoBoardEnabledCheck, "hl2/ioBoardEnabled");
    hl2Form->addRow("", _mainWindow->_hl2IoBoardEnabledCheck);

    // Band plan region selector, 2026-09-28 (user: "add band markers to
    // the rulers i need coloured bars to show ssb, data etc", then "IARU
    // Regions can we add those so the user can select the band plan for
    // their country but also keep an option to use extended mode with no
    // limits", then "put the IARU region selector in with the settings for
    // the hl2 options" - moved here from the GUI tab's own Colors group,
    // this same session) - shared qApp property "BandPlanRegion" (int,
    // hl2::gui::BandPlanRegion), read by all three ruler implementations
    // (SpectrumWidget::PaintBandSegments, OpenGLSpectrumRenderer::
    // PaintBandSegments, QRhiSpectrumRenderer::PaintBandSegments).
    // "Extended (No Limits)" shows the same reference segments as Region 1
    // (2026-10-02, reversing this combo's own original "off state, draws
    // nothing" behavior - see BandPlanSegmentsForRegion's own remarks,
    // radio_constants.cpp) rather than a separate enabled boolean.
    // Defaults to IARU Region 1 (index 0)
    // - this app's own real reference user is UK/RSGB (see
    // kBandPlanSegmentsIaru1's own remarks, radio_constants.hpp), not a
    // neutral/arbitrary default.
    auto* bandPlanCombo = new QComboBox(generalGroup);
    for (auto region : {hl2::gui::BandPlanRegion::Iaru1, hl2::gui::BandPlanRegion::Iaru2,
                         hl2::gui::BandPlanRegion::Iaru3, hl2::gui::BandPlanRegion::Extended}) {
        bandPlanCombo->addItem(hl2::gui::BandPlanRegionLabel(region), static_cast<int>(region));
    }
    auto refreshSpectraForBandPlan = [mw = _mainWindow]() {
        if (mw->_spectrumWidget) mw->_spectrumWidget->update();
        if (mw->_spectrumWidget2) mw->_spectrumWidget2->update();
        if (mw->_openglSpectrumWidget) mw->_openglSpectrumWidget->update();
        if (mw->_openglSpectrumWidget2) mw->_openglSpectrumWidget2->update();
        if (mw->_qrhiSpectrumWidget) mw->_qrhiSpectrumWidget->update();
        if (mw->_qrhiSpectrumWidget2) mw->_qrhiSpectrumWidget2->update();
    };
    qApp->setProperty("BandPlanRegion", bandPlanCombo->currentData().toInt()); // seed before PersistComboData's own restore, matching this file's usual construction order
    connect(bandPlanCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), _mainWindow, [bandPlanCombo, refreshSpectraForBandPlan](int) {
        qApp->setProperty("BandPlanRegion", bandPlanCombo->currentData().toInt());
        refreshSpectraForBandPlan();
    });
    PersistComboData(bandPlanCombo, "gui/bandPlanRegion");
    qApp->setProperty("BandPlanRegion", bandPlanCombo->currentData().toInt()); // re-seed AFTER PersistComboData's own restore, so a persisted non-default region actually takes effect on this launch
    _mainWindow->_bandPlanCombo = bandPlanCombo;
    hl2Form->addRow("Band Plan:", bandPlanCombo);

    // Network adapter (2026-10-13, PCs with several network adapters - Ethernet, Wi-Fi, VPN, virtual machine adapters): which of this PC's
    // network cards the radio is plugged into. "Automatic" searches all of them (the normal choice); picking one makes connecting search only
    // that card, which is faster and avoids a wrong match on a PC with many. Saved by the Windows adapter id (key network/adapterId, deliberately
    // outside hl2/ and oc/ so it never travels in the installer defaults - it belongs to this one PC).
    {
        auto* adapterRow = new QWidget(generalGroup);
        auto* adapterLayout = new QHBoxLayout(adapterRow);
        adapterLayout->setContentsMargins(0, 0, 0, 0);
        auto* adapterCombo = new QComboBox(adapterRow);
        adapterCombo->setMinimumContentsLength(34);
        adapterCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        auto* adapterRefresh = new QPushButton("Refresh", adapterRow);
        auto* adapterNote = new QLabel(generalGroup);
        adapterNote->setStyleSheet("color: gray;");
        adapterNote->setWordWrap(true);
        auto fillAdapters = [adapterCombo, adapterNote]() {
            QSignalBlocker block(adapterCombo);
            const QString saved = QSettings().value("network/adapterId").toString();
            adapterCombo->clear();
            adapterCombo->addItem("Automatic (recommended)", QString());
            bool savedPresent = saved.isEmpty();
            for (const auto& a : hl2::protocol::MetisDiscovery::ListAdapters()) {
                const QString id = QString::fromStdString(a.Id);
                adapterCombo->addItem(QString::fromStdString(a.Summary()) + (a.IsWireless ? "  [Wi-Fi]" : ""), id);
                if (id == saved) savedPresent = true;
            }
            if (!savedPresent) adapterCombo->addItem("Saved network card (not connected right now)", saved);
            const int idx = adapterCombo->findData(saved);
            adapterCombo->setCurrentIndex(idx >= 0 ? idx : 0);
            adapterNote->setText(hl2::protocol::MetisDiscovery::ListAdapters().size() > 1
                ? "This PC has several network cards. If the radio is not found, choose the one it is plugged into."
                : QString());
        };
        fillAdapters();
        connect(adapterCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), adapterCombo, [adapterCombo](int) {
            QSettings().setValue("network/adapterId", adapterCombo->currentData().toString());
        });
        connect(adapterRefresh, &QPushButton::clicked, adapterCombo, fillAdapters);
        adapterLayout->addWidget(adapterCombo, 1);
        adapterLayout->addWidget(adapterRefresh);
        hl2Form->addRow("Network adapter:", adapterRow);
        hl2Form->addRow(QString(), adapterNote);
    }

    // Radio type (2026-10-22): the default is the Hermes Lite 2 and nothing changes for it. "Protocol 2" connects to an Apache Labs ANAN
    // (Orion MkII / 7000 / 8000, Saturn / G2, G2-1K, G2E ...), a Brick or a TRX Duo. Keys radio/type (0 = HL2, 1 = Protocol 2, 3 = Brick 2),
    // radio/p2DspClockHz, radio/p2RateKsps, radio/p2RxAntenna, radio/p2TxTesting and radio/p2TxDriveLimit; all apply the next time you Connect.
    {
        auto* typeRow = new QWidget(generalGroup);
        auto* typeLayout = new QVBoxLayout(typeRow);
        typeLayout->setContentsMargins(0, 0, 0, 0);
        auto* typeCombo = new QComboBox(typeRow);
        typeCombo->addItem("Hermes Lite 2", 0);
        typeCombo->addItem("ANAN / Brick 3 / TRX Duo (Protocol 2)", 1);
        typeCombo->addItem("ANAN (Protocol 1, receive only)", 2);
        typeCombo->addItem("Brick 2 SDR (Protocol 2, TESTING)", 3);
        typeCombo->addItem("RX-888 Mk II (USB, receive only, TESTING)", 4);
        typeCombo->addItem("RTL-SDR dongle (USB, receive only, TESTING)", 5);
        typeCombo->addItem("SDRplay RSP1A / RSP2 (USB, receive only, TESTING)", 6);
        // A receiver whose helper was not installed cannot be picked; its settings below are greyed out too.
        if (auto* items = qobject_cast<QStandardItemModel*>(typeCombo->model())) {
            for (int i = 0; i < items->rowCount(); ++i) {
                if (ReceiverInstalled(typeCombo->itemData(i).toInt())) continue;
                items->item(i)->setEnabled(false);
                items->item(i)->setForeground(QColor(110, 110, 110));   // the app's style draws a disabled entry like the others
                typeCombo->setItemText(i, typeCombo->itemText(i) + " - not installed");
            }
        }
        typeCombo->setToolTip("Which radio Connect looks for. Applies when you next connect. SDRplay also needs \"SDRplay support\" ticked in the installer "
                              "and SDRplay's Hardware API from sdrplay.com.");
        auto* clockCombo = new QComboBox(typeRow);
        clockCombo->addItem("122.88 MHz clock (ANAN)", 122'880'000.0);
        clockCombo->addItem("125 MHz clock (TRX Duo 125M)", 125'000'000.0);
        auto* rateCombo = new QComboBox(typeRow);
        rateCombo->addItem("192 ksps", 192);
        rateCombo->addItem("96 ksps", 96);
        rateCombo->addItem("48 ksps", 48);
        auto* antennaCombo = new QComboBox(typeRow);   // 2026-12-01: which ANAN aerial socket is listened to (Protocol 2)
        antennaCombo->addItem("ANT 1", 1);
        antennaCombo->addItem("ANT 2", 2);
        antennaCombo->addItem("ANT 3", 3);
        const QSettings radioSettings;
        antennaCombo->setCurrentIndex(std::max(0, antennaCombo->findData(radioSettings.value("radio/p2RxAntenna", 1).toInt())));
        connect(antennaCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), antennaCombo, [antennaCombo](int) {
            QSettings().setValue("radio/p2RxAntenna", antennaCombo->currentData().toInt());
        });
        typeCombo->setCurrentIndex(std::max(0, typeCombo->findData(radioSettings.value("radio/type", 0).toInt())));
        clockCombo->setCurrentIndex(std::max(0, clockCombo->findData(radioSettings.value("radio/p2DspClockHz", 122'880'000.0).toDouble())));
        rateCombo->setCurrentIndex(std::max(0, rateCombo->findData(radioSettings.value("radio/p2RateKsps", 192).toInt())));
        connect(rateCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), rateCombo, [rateCombo](int) {
            QSettings().setValue("radio/p2RateKsps", rateCombo->currentData().toInt());
        });
        // Transmit on a Protocol 2 radio (2026-12-03): TESTING, off until the operator ticks it.
        auto* txRow = new QWidget(generalGroup);
        auto* txLayout = new QHBoxLayout(txRow);
        txLayout->setContentsMargins(0, 0, 0, 0);
        auto* txCheck = new QCheckBox("Allow transmit (TESTING - dummy load first)", txRow);
        txCheck->setToolTip("TESTING: lets PTT, TUNE and 2-Tone put a Protocol 2 radio on the air. Test into a dummy load first. Applies when you next connect.");
        auto* txLimitSpin = new QSpinBox(txRow);
        txLimitSpin->setRange(1, 100);
        txLimitSpin->setPrefix("Drive limit ");
        txLimitSpin->setSuffix(" %");
        txCheck->setChecked(radioSettings.value("radio/p2TxTesting", false).toBool());
        txLimitSpin->setValue(radioSettings.value("radio/p2TxDriveLimit", 10).toInt());
        txLayout->addWidget(txCheck);
        txLayout->addWidget(txLimitSpin);
        txLayout->addStretch();
        connect(txCheck, &QCheckBox::toggled, txCheck, [](bool on) { QSettings().setValue("radio/p2TxTesting", on); });
        connect(txLimitSpin, &QSpinBox::valueChanged, txLimitSpin, [](int v) { QSettings().setValue("radio/p2TxDriveLimit", v); });
        const auto enableForType = [typeCombo, clockCombo, rateCombo, antennaCombo, txCheck, txLimitSpin] {
            const int type = typeCombo->currentData().toInt();
            clockCombo->setEnabled(type == 1);
            rateCombo->setEnabled(type == 1 || type == 3);
            antennaCombo->setEnabled(type == 1);
            txCheck->setEnabled(type == 1 || type == 3);
            txLimitSpin->setEnabled(type == 1 || type == 3);
        };
        enableForType();
        typeCombo->setToolTip("The kind of radio to use. Picking another one while connected disconnects and connects to it. "
                              "It cannot be changed while transmitting.");
        // A short wait first, so stepping through the list with the arrow keys or mouse wheel reconnects once, not at every step.
        auto* reconnectTimer = new QTimer(typeCombo);
        reconnectTimer->setSingleShot(true);
        reconnectTimer->setInterval(800);
        connect(reconnectTimer, &QTimer::timeout, typeCombo, [this] { _mainWindow->ReconnectAfterRadioChange(); });
        connect(typeCombo, &QComboBox::activated, reconnectTimer, qOverload<>(&QTimer::start));
        connect(typeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), typeCombo, [this, typeCombo, enableForType](int) {
            if (_mainWindow->AnyTransmitActive()) {   // keep the radio that is on the air
                const QSignalBlocker block(typeCombo);
                typeCombo->setCurrentIndex(std::max(0, typeCombo->findData(QSettings().value("radio/type", 0).toInt())));
                _mainWindow->_statusLabel->setText("Stop transmitting before changing the radio type");
                return;
            }
            QSettings().setValue("radio/type", typeCombo->currentData().toInt());
            enableForType();
            _mainWindow->ApplyReceiverOnlyUi();
            _mainWindow->ApplySdrPlayViews();
        });
        connect(clockCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), clockCombo, [clockCombo](int) {
            QSettings().setValue("radio/p2DspClockHz", clockCombo->currentData().toDouble());
        });
        typeLayout->addWidget(typeCombo);
        auto* typeExtras = new QHBoxLayout();
        for (QComboBox* combo : {clockCombo, rateCombo, antennaCombo}) typeExtras->addWidget(combo);
        typeExtras->addStretch();
        typeLayout->addLayout(typeExtras);
        hl2Form->addRow("Radio type:", typeRow);
        hl2Form->addRow("Protocol 2 transmit:", txRow);
        ShowAsParamRows({{txLimitSpin, "P2 drive limit", " %", ParamKind::Gain}});

        // RX-888 (2026-12-22): the firmware file it is sent after plugging in, and its gain amplifier setting.
        auto* rxRow = new QWidget(generalGroup);
        auto* rxLines = new QVBoxLayout(rxRow);
        rxLines->setContentsMargins(0, 0, 0, 0);
        auto* rxLayout = new QHBoxLayout();
        auto* rxSecond = new QHBoxLayout();
        rxLines->addLayout(rxLayout);
        rxLines->addLayout(rxSecond);
        auto* firmwareEdit = new QLineEdit(radioSettings.value("radio/rx888Firmware").toString(), rxRow);
        firmwareEdit->setReadOnly(true);
        firmwareEdit->setPlaceholderText("SDDC_FX3.img not chosen");
        firmwareEdit->setToolTip("RX-888 only: the firmware file SDDC_FX3.img, sent to the receiver each time it has been unplugged. Needs \"RX-888 support\" ticked in the installer.");
        auto* firmwareButton = new QPushButton("Choose...", rxRow);
        firmwareButton->setToolTip("Choose the RX-888 firmware file SDDC_FX3.img.");
        auto* vgaSpin = new QSpinBox(rxRow);
        vgaSpin->setRange(0, 255);
        vgaSpin->setPrefix("Amplifier ");
        vgaSpin->setValue(radioSettings.value("radio/rx888Vga", 146).toInt());
        vgaSpin->setToolTip("RX-888 only: the gain amplifier setting (0-255). Above 127 is its high gain range. Applies when you next connect.");
        rxLayout->addWidget(firmwareEdit, 1);
        rxLayout->addWidget(firmwareButton);
        rxSecond->addWidget(vgaSpin);
        rxSecond->addStretch();
        connect(firmwareButton, &QPushButton::clicked, firmwareButton, [firmwareButton, firmwareEdit] {
            const QString file = QFileDialog::getOpenFileName(firmwareButton->window(), "RX-888 firmware", firmwareEdit->text(), "Firmware (*.img)");
            if (file.isEmpty()) return;
            firmwareEdit->setText(file);
            QSettings().setValue("radio/rx888Firmware", file);
        });
        connect(vgaSpin, &QSpinBox::valueChanged, vgaSpin, [](int v) { QSettings().setValue("radio/rx888Vga", v); });
        hl2Form->addRow("RX-888 (beta, untested):", rxRow);

        // RTL-SDR (2026-12-22): its library, tuner gain, frequency correction and antenna power.
        auto* rtlRow = new QWidget(generalGroup);
        auto* rtlLines = new QVBoxLayout(rtlRow);
        rtlLines->setContentsMargins(0, 0, 0, 0);
        auto* rtlLayout = new QHBoxLayout();
        auto* rtlSecond = new QHBoxLayout();
        rtlLines->addLayout(rtlLayout);
        rtlLines->addLayout(rtlSecond);
        auto* libraryEdit = new QLineEdit(radioSettings.value("radio/rtlLibrary").toString(), rtlRow);
        libraryEdit->setReadOnly(true);
        libraryEdit->setPlaceholderText("rtlsdr.dll in the rtlsdr folder");
        libraryEdit->setToolTip("RTL-SDR only: the library rtlsdr.dll (the RTL-SDR Blog 64-bit one). Needs \"RTL-SDR support\" ticked in the installer. Applies when you next connect.");
        auto* libraryButton = new QPushButton("Choose...", rtlRow);
        libraryButton->setToolTip("Choose the RTL-SDR library rtlsdr.dll. Only choose a file from a source you trust: it is a program.");
        auto* gainSpin = new QSpinBox(rtlRow);
        gainSpin->setRange(0, 50);
        gainSpin->setPrefix("Gain ");
        gainSpin->setSuffix(" dB");
        gainSpin->setValue(radioSettings.value("radio/rtlGainDb", 30).toInt());
        gainSpin->setToolTip("RTL-SDR only: tuner gain with the gain control fully up; lower it if the overload warning shows. Applies when you next connect.");
        auto* ppmSpin = new QSpinBox(rtlRow);
        ppmSpin->setRange(-200, 200);
        ppmSpin->setSuffix(" ppm");
        ppmSpin->setValue(radioSettings.value("radio/rtlPpm", 0).toInt());
        ppmSpin->setToolTip("RTL-SDR only: frequency correction, if stations appear slightly off frequency. Applies when you next connect.");
        auto* biasCheck = new QCheckBox("Bias tee (power)", rtlRow);
        biasCheck->setChecked(radioSettings.value("radio/rtlBiasTee", false).toBool());
        biasCheck->setToolTip("RTL-SDR only: puts power on the antenna socket for an active antenna or amplifier. Leave OFF unless yours needs it: "
                              "it can damage equipment that does not expect power. Applies when you next connect.");
        rtlLayout->addWidget(libraryEdit, 1);
        rtlLayout->addWidget(libraryButton);
        rtlSecond->addWidget(gainSpin);
        rtlSecond->addWidget(ppmSpin);
        rtlSecond->addWidget(biasCheck);
        rtlSecond->addStretch();
        connect(libraryButton, &QPushButton::clicked, libraryButton, [libraryButton, libraryEdit] {
            const QString file = QFileDialog::getOpenFileName(libraryButton->window(), "RTL-SDR library", libraryEdit->text(), "Library (rtlsdr.dll *.dll)");
            if (file.isEmpty()) return;
            libraryEdit->setText(file);
            QSettings().setValue("radio/rtlLibrary", file);
        });
        connect(gainSpin, &QSpinBox::valueChanged, gainSpin, [](int v) { QSettings().setValue("radio/rtlGainDb", v); });
        connect(ppmSpin, &QSpinBox::valueChanged, ppmSpin, [](int v) { QSettings().setValue("radio/rtlPpm", v); });
        connect(biasCheck, &QCheckBox::toggled, biasCheck, [](bool on) { QSettings().setValue("radio/rtlBiasTee", on); });
        hl2Form->addRow("RTL-SDR:", rtlRow);

        // SDRplay (2026-12-22): gain, the RSP2's antenna socket, frequency correction and antenna power.
        auto* playRow = new QWidget(generalGroup);
        auto* playLines = new QVBoxLayout(playRow);
        playLines->setContentsMargins(0, 0, 0, 0);
        auto* playLayout = new QHBoxLayout();
        auto* playSecond = new QHBoxLayout();
        playLines->addLayout(playLayout);
        playLines->addLayout(playSecond);
        auto* playThird = new QHBoxLayout();   // one line could not hold all the boxes without cutting their names short
        playLines->addLayout(playThird);
        const auto playSpin = [&radioSettings, playRow, playLayout](const char* key, int low, int high, int standard, const char* prefix,
                                                                    const char* suffix, const char* tip) {
            auto* spin = new QSpinBox(playRow);
            spin->setRange(low, high);
            spin->setPrefix(prefix);
            spin->setSuffix(suffix);
            spin->setValue(radioSettings.value(key, standard).toInt());
            spin->setToolTip(tip);
            connect(spin, &QSpinBox::valueChanged, spin, [key](int v) { QSettings().setValue(key, v); });
            playLayout->addWidget(spin);
        };
        playSpin("radio/sdrplayGainReduction", 20, 59, 40, "Reduce gain ", " dB",
                 "SDRplay only: IF gain reduction with the gain control fully up. Raise it if the overload warning shows. Applies when you next connect.");
        playSpin("radio/sdrplayLnaState", 0, 9, 3, "LNA ", "",
                 "SDRplay only: the front-end amplifier step. 0 is the most sensitive; higher numbers cope better with strong signals. Applies when you next connect.");
        playSpin("radio/sdrplayPpm", -200, 200, 0, "", " ppm",
                 "SDRplay only: frequency correction, if stations appear slightly off frequency. Applies when you next connect.");
        auto* playAntenna = new QComboBox(playRow);
        playAntenna->addItem("Antenna A", 0);
        playAntenna->addItem("Antenna B", 1);
        playAntenna->addItem("Hi-Z", 2);
        playAntenna->setCurrentIndex(std::max(0, playAntenna->findData(radioSettings.value("radio/sdrplayAntenna", 0).toInt())));
        playAntenna->setToolTip("RSP2 only: which antenna socket to listen on. Applies when you next connect.");
        connect(playAntenna, QOverload<int>::of(&QComboBox::currentIndexChanged), playAntenna, [playAntenna](int) {
            QSettings().setValue("radio/sdrplayAntenna", playAntenna->currentData().toInt());
        });
        auto* playBias = new QCheckBox("Bias tee (power)", playRow);
        playBias->setChecked(radioSettings.value("radio/sdrplayBiasTee", false).toBool());
        playBias->setToolTip("SDRplay only: puts power on the antenna socket for an active antenna or amplifier. Leave OFF unless yours needs it: "
                             "it can damage equipment that does not expect power. Applies when you next connect.");
        connect(playBias, &QCheckBox::toggled, playBias, [](bool on) { QSettings().setValue("radio/sdrplayBiasTee", on); });
        playLayout->addStretch();
        playSecond->addWidget(playAntenna);
        playSecond->addWidget(playBias);
        const auto playFilter = [&radioSettings, playRow, playThird](const char* key, const QString& text, const QString& tip) {
            auto* box = new QCheckBox(text, playRow);
            box->setChecked(radioSettings.value(key, false).toBool());
            box->setToolTip(tip);
            connect(box, &QCheckBox::toggled, box, [key](bool on) { QSettings().setValue(key, on); });
            playThird->addWidget(box);
        };
        {
            auto* stereo = new QCheckBox("FM stereo", playRow);
            stereo->setChecked(radioSettings.value("radio/fmStereo", true).toBool());
            stereo->setToolTip("SDRplay only: plays broadcast FM in stereo when the station sends it. Untick for less hiss on a weak station. "
                               "Noise reduction and slices play in mono.");
            connect(stereo, &QCheckBox::toggled, stereo, [](bool on) { QSettings().setValue("radio/fmStereo", on); });
            playThird->addWidget(stereo);
        }
        playFilter("radio/sdrplayFmNotch", "FM filter",
                   "SDRplay only (not the RSP1): cuts strong FM broadcast stations that can swamp other reception. It stays off while you "
                   "listen to FM. Applies when you next connect.");
        playFilter("radio/sdrplayDabNotch", "DAB filter",
                   "SDRplay RSP1A and RSP1B only: cuts strong DAB signals that can swamp other reception. It stays off while you listen to "
                   "DAB. Applies when you next connect.");
        playSecond->addStretch();
        playThird->addStretch();
        hl2Form->addRow("SDRplay:", playRow);
        rxRow->setEnabled(ReceiverInstalled(kRadioTypeRx888));
        rtlRow->setEnabled(ReceiverInstalled(kRadioTypeRtlSdr));
        playRow->setEnabled(ReceiverInstalled(kRadioTypeSdrPlay));
        for (QWidget* row : {rxRow, rtlRow, playRow}) {
            for (QSpinBox* spin : row->findChildren<QSpinBox*>()) {
                const QString longest = spin->prefix() + QString::number(spin->minimum() < 0 ? spin->minimum() : spin->maximum()) + spin->suffix();
                spin->setMinimumWidth(spin->fontMetrics().horizontalAdvance(longest) + 56);   // 56: the arrows and the frame
            }
        }
        for (QComboBox* combo : {typeCombo, clockCombo, rateCombo, antennaCombo, playRow->findChild<QComboBox*>()}) combo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    }

    // TX Latency / PTT Hang - real HL2 gateware register 0x17, see
    // MainWindow::_hl2TxLatencySpin's own header remarks (main_window.hpp)
    // for the full "backend existed, no UI" story.
    auto* latencyRow = new QWidget(generalGroup);
    auto* latencyLayout = new QHBoxLayout(latencyRow);
    latencyLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_hl2TxLatencySpin = new QSpinBox(generalGroup);
    _mainWindow->_hl2TxLatencySpin->setRange(0, 70);
    _mainWindow->_hl2TxLatencySpin->setSuffix(" ms TX latency");
    _mainWindow->_hl2TxLatencySpin->setValue(20); // a known-good reference implementation's own real HL2 default
    _mainWindow->_hl2TxLatencySpin->setEnabled(false);
    connect(_mainWindow->_hl2TxLatencySpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnHl2OptionsSettingsChanged);
    PersistSpin(_mainWindow->_hl2TxLatencySpin, "hl2/txLatencyMs");
    latencyLayout->addWidget(_mainWindow->_hl2TxLatencySpin);
    _mainWindow->_hl2PttHangSpin = new QSpinBox(generalGroup);
    _mainWindow->_hl2PttHangSpin->setRange(0, 30);
    _mainWindow->_hl2PttHangSpin->setSuffix(" ms PTT hang");
    _mainWindow->_hl2PttHangSpin->setValue(12); // a known-good reference implementation's own real HL2 default
    _mainWindow->_hl2PttHangSpin->setEnabled(false);
    connect(_mainWindow->_hl2PttHangSpin, &QSpinBox::valueChanged, _mainWindow, &MainWindow::OnHl2OptionsSettingsChanged);
    PersistSpin(_mainWindow->_hl2PttHangSpin, "hl2/pttHangMs");
    latencyLayout->addWidget(_mainWindow->_hl2PttHangSpin);
    hl2Form->addRow("TX Latency/PTT Hang:", latencyRow);

    // RF Delay - a known-good reference implementation's own real SOFTWARE key-up sequencing delay
    // (console.cs's real `rf_delay` field), NOT the register-0x17 pair
    // just above - see MainWindow::_hl2RfDelaySpin's own header remarks
    // for the full real source-confirmed sequencing story.
    _mainWindow->_hl2RfDelaySpin = new QSpinBox(generalGroup);
    _mainWindow->_hl2RfDelaySpin->setRange(0, 200);
    _mainWindow->_hl2RfDelaySpin->setSuffix(" ms");
    _mainWindow->_hl2RfDelaySpin->setValue(10); // real live reference value (udRFDelay), not a known-good reference implementation's own 30ms compiled default
    _mainWindow->_hl2RfDelaySpin->setEnabled(false);
    PersistSpin(_mainWindow->_hl2RfDelaySpin, "hl2/rfDelayMs");
    hl2Form->addRow("RF Delay (key-up settle time):", _mainWindow->_hl2RfDelaySpin);

    // PTT Out Delay - a known-good reference implementation's own real SOFTWARE key-DOWN (RX-return)
    // settle delay (console.cs's real `ptt_out_delay` field), the
    // key-down-side counterpart to RF Delay just above - see
    // MainWindow::_hl2PttOutDelaySpin's own header remarks for the full
    // real source-confirmed sequencing story.
    _mainWindow->_hl2PttOutDelaySpin = new QSpinBox(generalGroup);
    _mainWindow->_hl2PttOutDelaySpin->setRange(0, 200);
    _mainWindow->_hl2PttOutDelaySpin->setSuffix(" ms");
    _mainWindow->_hl2PttOutDelaySpin->setValue(20); // real reference compiled default (ptt_out_delay) - no live DB override exists for this one
    _mainWindow->_hl2PttOutDelaySpin->setEnabled(false);
    PersistSpin(_mainWindow->_hl2PttOutDelaySpin, "hl2/pttOutDelayMs");
    hl2Form->addRow("PTT Out Delay (key-down settle time):", _mainWindow->_hl2PttOutDelaySpin);

    // MOX Delay - see MainWindow::_hl2MoxDelaySpin's own header remarks
    // (main_window.hpp) for the full real reference mox_delay sourcing/why
    // this was added 2026-08-27 (release-burst investigation).
    _mainWindow->_hl2MoxDelaySpin = new QSpinBox(generalGroup);
    _mainWindow->_hl2MoxDelaySpin->setRange(0, 200);
    _mainWindow->_hl2MoxDelaySpin->setSuffix(" ms");
    _mainWindow->_hl2MoxDelaySpin->setValue(10); // real reference compiled default (mox_delay) - no live DB override found
    PersistSpin(_mainWindow->_hl2MoxDelaySpin, "hl2/moxDelayMs");
    hl2Form->addRow("MOX Delay (fade-to-unkey settle time):", _mainWindow->_hl2MoxDelaySpin);

    // Reset On Disconnect - register 0x3a.
    _mainWindow->_hl2ResetOnDisconnectCheck = new QCheckBox("Reset On Disconnect", generalGroup);
    _mainWindow->_hl2ResetOnDisconnectCheck->setEnabled(false);
    connect(_mainWindow->_hl2ResetOnDisconnectCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnHl2OptionsSettingsChanged);
    PersistCheck(_mainWindow->_hl2ResetOnDisconnectCheck, "hl2/resetOnDisconnect");
    hl2Form->addRow("", _mainWindow->_hl2ResetOnDisconnectCheck);

    // Band Volts / Disable PS Sync - already-implemented parameters of the
    // existing SetGeneralConfig call (register 0x00), previously always
    // called with both defaulted off - see main_window.hpp's own remarks
    // for the real Band-Volts-vs-live-reference-config mismatch this closes.
    auto* generalRow = new QWidget(generalGroup);
    auto* generalLayout = new QHBoxLayout(generalRow);
    generalLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_hl2BandVoltsCheck = new QCheckBox("Band Volts", generalGroup);
    _mainWindow->_hl2BandVoltsCheck->setEnabled(false);
    connect(_mainWindow->_hl2BandVoltsCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnHl2OptionsSettingsChanged);
    PersistCheck(_mainWindow->_hl2BandVoltsCheck, "hl2/bandVolts");
    generalLayout->addWidget(_mainWindow->_hl2BandVoltsCheck);
    _mainWindow->_hl2DisablePsSyncCheck = new QCheckBox("Disable PS Sync", generalGroup);
    _mainWindow->_hl2DisablePsSyncCheck->setEnabled(false);
    connect(_mainWindow->_hl2DisablePsSyncCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnHl2OptionsSettingsChanged);
    PersistCheck(_mainWindow->_hl2DisablePsSyncCheck, "hl2/disablePsSync");
    generalLayout->addWidget(_mainWindow->_hl2DisablePsSyncCheck);
    hl2Form->addRow("", generalRow);

    // Max RX Frequency - see MainWindow::_hl2MaxRxFreqSpin's own header
    // remarks (main_window.hpp) for the full reference-screenshot-driven
    // story. App-side clamp only (no HL2 register) - pushed to
    // RadioSession via OnHl2OptionsSettingsChanged, same as every other
    // control in this tab.
    _mainWindow->_hl2MaxRxFreqSpin = new QDoubleSpinBox(generalGroup);
    _mainWindow->_hl2MaxRxFreqSpin->setRange(1.0, 1000.0);
    _mainWindow->_hl2MaxRxFreqSpin->setDecimals(2);
    _mainWindow->_hl2MaxRxFreqSpin->setSuffix(" MHz");
    _mainWindow->_hl2MaxRxFreqSpin->setValue(38.40); // real stock HL2 receive ceiling, matches a known-good reference implementation's own default
    _mainWindow->_hl2MaxRxFreqSpin->setAccessibleName("Max RX Frequency");
    connect(
        _mainWindow->_hl2MaxRxFreqSpin, &QDoubleSpinBox::valueChanged, _mainWindow,
        &MainWindow::OnHl2OptionsSettingsChanged);
    PersistDoubleSpin(_mainWindow->_hl2MaxRxFreqSpin, "hl2/maxRxFreqMhz");
    hl2Form->addRow("Max RX Freq:", _mainWindow->_hl2MaxRxFreqSpin);

    // "Which radio is this" picker, 2026-09-22 - see _radioModelOverrideCombo's own header remarks (main_window.hpp)
    // for the full mechanism. Matches a known-good reference implementation's own H/W Select: discovery alone cannot always tell every supported
    // radio apart, so this lets the operator confirm which one is actually connected. -1 ("Auto-detect") is always
    // first and always the default - the only correct choice for this app's own real radio, HL2.
    _mainWindow->_radioModelOverrideCombo = new QComboBox(generalGroup);
    _mainWindow->_radioModelOverrideCombo->addItem("Auto-detect (recommended)", -1);
    for (const hl2::protocol::RadioCapabilities* model : hl2::protocol::KnownModels()) {
        _mainWindow->_radioModelOverrideCombo->addItem(
            QString::fromUtf8(model->displayName.data(), static_cast<int>(model->displayName.size())),
            static_cast<int>(model->boardId));
    }
    for (const auto& extra : hl2::protocol::ExtraPickerModels()) {
        _mainWindow->_radioModelOverrideCombo->addItem(
            QString::fromUtf8(extra.capabilities->displayName.data(), static_cast<int>(extra.capabilities->displayName.size())), extra.code);
    }
    PersistComboData(_mainWindow->_radioModelOverrideCombo, "hl2/radioModelOverrideBoardId");
    hl2Form->addRow("Radio model:", _mainWindow->_radioModelOverrideCombo);
    auto* radioModelHint = new QLabel(
        "Only matters for a radio other than a genuine Hermes Lite 2 - leave on Auto-detect for this app's normal "
        "use.",
        generalGroup);
    radioModelHint->setWordWrap(true);
    hl2Form->addRow(radioModelHint);

    // IO Board output pins - moved to the real, dedicated OC Control tab
    // (BuildOcControlTab, band/RX-TX/PA-gate/TX-action aware, matching
    // a known-good reference implementation's own real mechanism) as of 2026-08-17 - see that method's
    // own header remarks. This tab no longer touches the openCollectorOutputs
    // field of SetGeneralConfig at all.

    // Full Duplex - register 0x00 bit 2, see MainWindow::
    // _hl2FullDuplexCheck's own header remarks (main_window.hpp).
    _mainWindow->_hl2FullDuplexCheck = new QCheckBox("Enable Full Duplex", generalGroup);
    _mainWindow->_hl2FullDuplexCheck->setEnabled(false);
    connect(_mainWindow->_hl2FullDuplexCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnHl2OptionsSettingsChanged);
    PersistCheck(_mainWindow->_hl2FullDuplexCheck, "hl2/fullDuplex");
    hl2Form->addRow("", _mainWindow->_hl2FullDuplexCheck);

    // Guard RX on TX, MOVED here 2026-09-17 (user: "the guard rx on tx can
    // be moved to settings / hl2 options page") - previously lived on RX1's
    // own "Receive (RX1)" panel, next to Step Atten (ReceiverPanel::
    // AddStepAttenRow, main_window.cpp's own Step Attenuator construction
    // block). A real relocation, not just a layout move: SettingsWindow is
    // constructed eagerly, early in MainWindow::BuildUi (see MainWindow's
    // own constructor remarks) - well before Step Atten's old construction
    // site ran, so simply adding the already-built widget here would have
    // read a still-null pointer. Constructed fresh here instead, same
    // pattern as every other checkbox in this group - same real mechanism
    // (GuardRxOnTxStart/Stop, main_window.cpp) and same "rx/guardRxOnTx"
    // settings key, so existing installs keep whatever they'd set. Our own
    // simpler take on a known-good reference implementation's "ATT-on-TX" RX-ADC-protection idea: no
    // separate value spinbox, just floors RX gain for the TX duration and
    // restores it after - off by default, not yet verified on real hardware.
    _mainWindow->_rxGuardOnTxCheck = new QCheckBox("Guard RX on TX", generalGroup);
    _mainWindow->_rxGuardOnTxCheck->setChecked(false);
    _mainWindow->_rxGuardOnTxCheck->setEnabled(false);
    PersistCheck(_mainWindow->_rxGuardOnTxCheck, "rx/guardRxOnTx");
    hl2Form->addRow("", _mainWindow->_rxGuardOnTxCheck);

    hl2OuterLayout->addWidget(generalGroup);

    // PA Control ("Enable PA") - lives in the "PA Settings" section just
    // below (MOVED there from here 2026-09-10, then that whole section
    // folded into THIS tab 2026-09-11 - see BuildPaSettingsTab's own
    // remarks for the real reasoning on why "Amplifier"/PA settings were
    // split 3 ways across External Devices/here/HL2 Options originally).
    // _mainWindow->_hl2PaEnabledCheck is still constructed unconditionally
    // during BuildUi() (just from BuildPaSettingsTab, called a few lines
    // below) - real TX call sites (main_window.cpp's own StartTx callers)
    // dereference this pointer WITHOUT a null guard, so it must never be
    // skipped; confirmed still built exactly once, before any real
    // PTT/TUNE/TwoTone action is possible, same as before this move.
    hl2OuterLayout->addWidget(BuildPaSettingsTab(hl2Tab));

    // Generic I2C control panel, 2026-08-16 - real registers 0x3c (I2C
    // bus 1)/0x3d (I2C bus 2), confirmed against the official
    // Hermes-Lite2 wiki's own I2C Control documentation. See
    // MainWindow::_i2cBusCombo's own header remarks (main_window.hpp) for
    // the full real device-address table. Manual/raw - lets the user
    // experiment with the clock generator (bus1/0xd4) or anything else on
    // the bus. Not gated on connection state in the SAME way as the
    // controls above (Read/Write only make sense to click once actually
    // connected, but the fields themselves are harmless to edit anytime) -
    // OnI2CReadClicked/OnI2CWriteClicked each check _session internally.
    auto* i2cGroup = new QGroupBox("I2C Control", hl2Tab);
    auto* i2cForm = new QFormLayout(i2cGroup);
    _mainWindow->_i2cBusCombo = new QComboBox(hl2Tab);
    _mainWindow->_i2cBusCombo->addItem("I2C 1 (bus 1)", 1);
    _mainWindow->_i2cBusCombo->addItem("I2C 2 (bus 2)", 2);
    _mainWindow->_i2cBusCombo->setCurrentIndex(1); // bus 2 - N2ADR/IO Board/POT all live here
    i2cForm->addRow("Bus:", _mainWindow->_i2cBusCombo);
    _mainWindow->_i2cAddressSpin = new QSpinBox(hl2Tab);
    _mainWindow->_i2cAddressSpin->setRange(0, 0x7F);
    _mainWindow->_i2cAddressSpin->setDisplayIntegerBase(16);
    _mainWindow->_i2cAddressSpin->setPrefix("0x");
    _mainWindow->_i2cAddressSpin->setValue(0x20); // N2ADR filter selection switch, bus 2
    i2cForm->addRow("Device Address:", _mainWindow->_i2cAddressSpin);
    _mainWindow->_i2cControlByteSpin = new QSpinBox(hl2Tab);
    _mainWindow->_i2cControlByteSpin->setRange(0, 0xFF);
    _mainWindow->_i2cControlByteSpin->setDisplayIntegerBase(16);
    _mainWindow->_i2cControlByteSpin->setPrefix("0x");
    i2cForm->addRow("Control/Register:", _mainWindow->_i2cControlByteSpin);
    _mainWindow->_i2cDataByteSpin = new QSpinBox(hl2Tab);
    _mainWindow->_i2cDataByteSpin->setRange(0, 0xFF);
    _mainWindow->_i2cDataByteSpin->setDisplayIntegerBase(16);
    _mainWindow->_i2cDataByteSpin->setPrefix("0x");
    i2cForm->addRow("Write Data:", _mainWindow->_i2cDataByteSpin);
    auto* i2cButtonRow = new QWidget(hl2Tab);
    auto* i2cButtonLayout = new QHBoxLayout(i2cButtonRow);
    i2cButtonLayout->setContentsMargins(0, 0, 0, 0);
    auto* i2cReadButton = new QPushButton("Read", hl2Tab);
    connect(i2cReadButton, &QPushButton::clicked, _mainWindow, &MainWindow::OnI2CReadClicked);
    i2cButtonLayout->addWidget(i2cReadButton);
    auto* i2cWriteButton = new QPushButton("Write", hl2Tab);
    connect(i2cWriteButton, &QPushButton::clicked, _mainWindow, &MainWindow::OnI2CWriteClicked);
    i2cButtonLayout->addWidget(i2cWriteButton);
    i2cForm->addRow("", i2cButtonRow);
    _mainWindow->_i2cResponseLabel = new QLabel("Response: (none yet)", hl2Tab);
    i2cForm->addRow(_mainWindow->_i2cResponseLabel);
    auto* i2cHint = new QLabel(
        "Real device addresses (Hermes-Lite2 wiki): bus1/0xd4 = clock generator, bus2/0x20 = N2ADR "
        "filter board, bus2/0x1d = generic IO Board, bus2/0x2c = digital POT. Response bytes are raw "
        "and not independently verified - interpret with care.",
        hl2Tab);
    i2cHint->setWordWrap(true);
    i2cForm->addRow(i2cHint);
    hl2OuterLayout->addWidget(i2cGroup);

    // N2ADR filter board automatic band switching - real bit mapping
    // read directly from the board's own schematic, see MainWindow::
    // _n2adrFilterEnabledCheck's own header remarks (main_window.hpp) for
    // the full real chip/register story. OFF by default - opt-in, per
    // this project's own "external hardware must be optional" rule.
    auto* n2adrGroup = new QGroupBox("N2ADR Filter Board", hl2Tab);
    auto* n2adrForm = new QFormLayout(n2adrGroup);
    _mainWindow->_n2adrFilterEnabledCheck = new QCheckBox("Enable N2ADR Filter Board (auto-switch via I2C)", hl2Tab);
    // On by default, 2026-09-19 (user request for the installer's defaults).
    // PersistCheck only uses this as the first-run fallback - a saved
    // on/off choice from an earlier install always wins.
    _mainWindow->_n2adrFilterEnabledCheck->setChecked(true);
    connect(_mainWindow->_n2adrFilterEnabledCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnN2adrFilterSettingsChanged);
    PersistCheck(_mainWindow->_n2adrFilterEnabledCheck, "hl2/n2adrFilterEnabled");
    n2adrForm->addRow("", _mainWindow->_n2adrFilterEnabledCheck);
    // Checked = GPIO bit 6 set = HPF IN LINE for receive. Matches a known-good reference implementation's own
    // N2ADR preset (verified against its source and the user's live database,
    // 2026-09-19): on for receive from 120m up, never on 160m, never while
    // transmitting - those last two are automatic regardless of this box, see
    // ComputeN2adrGpioValue. On by default (the reference implementation's own standard).
    _mainWindow->_n2adrRxHpfCheck = new QCheckBox("3MHz HPF (RX) active (never on 160m, never during TX)", hl2Tab);
    _mainWindow->_n2adrRxHpfCheck->setChecked(true);
    connect(_mainWindow->_n2adrRxHpfCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnN2adrFilterSettingsChanged);
    PersistCheck(_mainWindow->_n2adrRxHpfCheck, "hl2/n2adrRxHpfActive");
    n2adrForm->addRow("", _mainWindow->_n2adrRxHpfCheck);

    // "Lock to standard" toggle, 2026-09-19 (user: "add a toggle to lock those
    // settings as standard on all new builds"). While locked, the two boxes
    // above are forced to the standard configuration (filter board ON, Rx HPF
    // ON - the LPF selection per band and the "HPF never on 160m / never during
    // TX" rules are code-defined, not settings) at every launch, overriding any
    // older saved values, and any attempt to change them is reverted. ON by
    // default; untick to edit the boxes freely. Only the two boxes are locked,
    // not the band table itself, which is fixed in code either way.
    auto* n2adrLockCheck = new QCheckBox("Lock N2ADR settings to the standard configuration", hl2Tab);
    n2adrLockCheck->setChecked(true);
    n2adrForm->addRow("", n2adrLockCheck);
    auto applyN2adrLock = [this, n2adrLockCheck] {
        if (!n2adrLockCheck->isChecked()) return;
        // Setting a differing value re-fires toggled once; the second pass sees
        // the standard value and does nothing, so this can't loop.
        if (!_mainWindow->_n2adrFilterEnabledCheck->isChecked()) _mainWindow->_n2adrFilterEnabledCheck->setChecked(true);
        if (!_mainWindow->_n2adrRxHpfCheck->isChecked()) _mainWindow->_n2adrRxHpfCheck->setChecked(true);
        // Re-lock the HF/SWL OC pin grids too (re-ticking the box after editing them used to leave them non-standard
        // until the next launch). Grids built later pick the standard up at build time, so this only matters live.
        for (QCheckBox* pin : findChildren<QCheckBox*>()) {
            const QVariant std = pin->property("ocStandardValue");
            if (std.isValid() && pin->isChecked() != std.toBool()) pin->setChecked(std.toBool());
        }
    };
    connect(n2adrLockCheck, &QCheckBox::toggled, this, applyN2adrLock);
    connect(_mainWindow->_n2adrFilterEnabledCheck, &QCheckBox::toggled, this, applyN2adrLock);
    connect(_mainWindow->_n2adrRxHpfCheck, &QCheckBox::toggled, this, applyN2adrLock);
    PersistCheck(n2adrLockCheck, "hl2/n2adrSettingsLocked");
    applyN2adrLock(); // enforce immediately over whatever the saved values restored to
    auto* n2adrHint = new QLabel(
        "Automatically selects the correct LPF band via I2C (bus 2, address 0x20) as you retune TX. "
        "Bit mapping from the board's own schematic (MCP23008 GPIO expander -> ULN2003 -> relays); "
        "160m through 10m plus 11m CB (which shares the 12/10m filter) are covered, 6m and above "
        "bypass. On by default - turn this off if you don't have this companion board wired up.",
        hl2Tab);
    n2adrHint->setWordWrap(true);
    n2adrForm->addRow(n2adrHint);
    hl2OuterLayout->addWidget(n2adrGroup);

    // OC Control - folded in from its own former standalone tab,
    // 2026-09-11 (user: "place the pa settings and oc control tabs in
    // hl2 options tab"). Gated on "HL2 I/O Board installed" (the
    // checkbox built at the top of this same function's own General
    // group) exactly as before - just a direct setVisible() on the
    // returned group now instead of the old fragile `tabs->count() - 1`
    // top-level-tab-index gate (BuildUi's own former remarks) that
    // required OC Control to always be the LAST BuildXxxTab call in the
    // whole dialog. That ordering constraint is gone now that this isn't
    // a top-level tab any more.
    auto* ocControlGroup = BuildOcControlTab(hl2Tab);
    hl2OuterLayout->addWidget(ocControlGroup);
    ocControlGroup->setVisible(_mainWindow->_hl2IoBoardEnabledCheck->isChecked());
    connect(_mainWindow->_hl2IoBoardEnabledCheck, &QCheckBox::toggled, ocControlGroup, &QGroupBox::setVisible);

    auto* hl2Hint = new QLabel(
        "Ext 10MHz (CL1 Input), Enable CL2 + frequency, and Swap Audio Channels are NOT yet "
        "implemented here - no verified register/bit reference exists in this project for those. "
        "Ask if you have a source for the real byte layout.",
        hl2Tab);
    hl2Hint->setWordWrap(true);
    hl2OuterLayout->addWidget(hl2Hint);

    // Scrollable, 2026-09-03 - same real QScrollArea fix as BuildRxTab/
    // BuildGuiTab/BuildTxTab's own remarks: the second-longest tab in the
    // dialog (TX Latency through the N2ADR OC group) doesn't fit a normal
    // screen in one column either.
    auto* hl2Scroll = new QScrollArea(tabs);
    hl2Tab->setMaximumWidth(760);
    hl2Scroll->setWidget(hl2Tab);
    hl2Scroll->setWidgetResizable(true);
    tabs->addTab(hl2Scroll, "Radio Options"); // renamed from "HL2 Options", 2026-09-28 (user request)
}

// OC Control, 2026-08-17 (user: "build the oc control panel the same as
// what is in thetis, it will need to go into settings") - real mechanism
// ported directly from a known-good reference implementation's own Penny.cs/setup.cs,
// read directly via a dedicated investigation rather than
// guessed - see MainWindow::UpdateOcExtCtrl's own remarks (main_window.hpp/
// .cpp) for the full real formula and the two deliberate simplifications
// (no Split-Pins, no RX2 band-span case) and VHF-tab-dropped scope
// decision (explicit user choice - HL2 has no VHF bands to switch filters
// for).
QWidget* SettingsWindow::BuildOcBandGrid(
    QWidget* parent, std::span<const Band> bands, std::span<uint8_t> rxMasks, std::span<uint8_t> txMasks,
    const QString& settingsPrefix) {
    // The real per-band RX/TX pin grid (a known-good reference implementation's own grpPennyExtCtrl/
    // grpPennyExtCtrlVHF/grpExtCtrlSWL - bare checkboxes, band+pin identity
    // conveyed by grid position, matching the real UI exactly). Shared
    // between the main A-table (BuildOcGroupTab) and the Split-Pins VFO-B
    // table (BuildOcControlTab) - identical structure, different backing
    // arrays/settings keys.
    auto* gridWidget = new QWidget(parent);
    auto* grid = new QGridLayout(gridWidget);
    grid->setHorizontalSpacing(2);
    // The band names keep their own width: the two rows of pins used to squeeze them until "160m" lost its last letter.
    auto* bandHeader = new QLabel("Band", gridWidget);
    bandHeader->setMinimumWidth(52);   // "11m CB", the widest
    grid->addWidget(bandHeader, 0, 0, 2, 1, Qt::AlignBottom);
    auto* rxHeader = new QLabel("J6 Receive Pins", gridWidget);
    grid->addWidget(rxHeader, 0, 1, 1, kOcPinCount, Qt::AlignHCenter);
    auto* txHeader = new QLabel("J6 Transmit Pins", gridWidget);
    grid->addWidget(txHeader, 0, 1 + kOcPinCount + 1, 1, kOcPinCount, Qt::AlignHCenter);
    for (int pin = 0; pin < kOcPinCount; pin++) {
        grid->addWidget(new QLabel(QString::number(pin + 1), gridWidget), 1, 1 + pin, Qt::AlignHCenter);
        grid->addWidget(new QLabel(QString::number(pin + 1), gridWidget), 1, 1 + kOcPinCount + 1 + pin, Qt::AlignHCenter);
    }

    // Seed-then-connect pattern: PersistCheck restores the persisted
    // checked-state onto the widget immediately, then `apply` is called
    // once directly (not through the signal, which isn't connected yet)
    // to seed the in-memory mask array from that restored state; only
    // FUTURE user toggles go through the connected lambda, which also
    // triggers a live recompute. `mask`/`bit` are captured by VALUE
    // (span/int are cheap to copy and still alias the real long-lived
    // MainWindow member array - capturing the local `mask`/`bit`
    // PARAMETERS by reference would dangle once this function returns).
    // Standard-grid support, 2026-09-19 (user: the filters must be right by
    // default on a new install, with 11m CB set like 10m): the main HF and SWL
    // grids (not the Split-Pins B-table) start from, and - while the N2ADR
    // "lock to standard" box is ticked - are held at, the reference N2ADR preset
    // from StandardOcMask. PersistCheck falls back to the widget's own initial
    // state on first run, so seeding it before PersistCheck is the install
    // default; the lock then also overrides older saved values at launch.
    const bool ocStandardEligible = settingsPrefix == "oc/hf" || settingsPrefix == "oc/swl";
    const bool ocIsHfTable = settingsPrefix == "oc/hf";
    auto makeMaskCheckbox = [this, ocStandardEligible, ocIsHfTable](QWidget* checkParent, std::span<uint8_t> mask, size_t bandIdx, int pin, const QString& key, bool isTxPin) {
        auto* check = new QCheckBox(checkParent);
        check->setEnabled(false);
        const bool standardOn = ocStandardEligible &&
            (StandardOcMask(ocIsHfTable, bandIdx, isTxPin) & (1u << pin)) != 0;
        auto ocLocked = [] { return QSettings().value("hl2/n2adrSettingsLocked", true).toBool(); };
        if (ocStandardEligible) check->setChecked(standardOn);
        // Tagged so UpdateOcExtCtrl's "Allow Hot Switching" interlock can
        // find exactly the TX-column pin checkboxes (this grid builder is
        // shared for both RX and TX columns, and also for the Split-Pins
        // B-table - see MainWindow::_ocAllowHotSwitchingCheck's own header
        // remarks) without disabling the RX-column checkboxes too.
        if (isTxPin) check->setProperty("ocTxPin", true);
        // Standard value tagged on the box so ticking the N2ADR lock box can re-force the whole grid at once.
        if (ocStandardEligible) check->setProperty("ocStandardValue", standardOn);
        PersistCheck(check, key);
        if (ocStandardEligible && ocLocked()) check->setChecked(standardOn); // launch enforcement over older saved values
        auto apply = [mask, bandIdx, pin](bool checked) mutable {
            if (checked) mask[bandIdx] |= static_cast<uint8_t>(1 << pin);
            else mask[bandIdx] &= static_cast<uint8_t>(~(1 << pin));
        };
        apply(check->isChecked());
        connect(check, &QCheckBox::toggled, _mainWindow, [this, apply](bool checked) mutable {
            apply(checked);
            _mainWindow->UpdateOcExtCtrl();
        });
        if (ocStandardEligible) {
            // While locked, a manual change is reverted straight back to standard.
            connect(check, &QCheckBox::toggled, check, [check, standardOn, ocLocked](bool checked) {
                if (checked != standardOn && ocLocked()) check->setChecked(standardOn);
            });
        }
        return check;
    };

    for (size_t b = 0; b < bands.size(); b++) {
        const int row = 2 + static_cast<int>(b);
        auto* bandName = new QLabel(bands[b].Name, gridWidget);
        bandName->setMinimumWidth(52);   // "11m CB", the widest
        grid->addWidget(bandName, row, 0);
        for (int pin = 0; pin < kOcPinCount; pin++) {
            auto* rxCheck = makeMaskCheckbox(
                gridWidget, rxMasks, b, pin, QString("%1/rx/%2/%3").arg(settingsPrefix).arg(b).arg(pin), /*isTxPin=*/false);
            grid->addWidget(rxCheck, row, 1 + pin, Qt::AlignHCenter);
            auto* txCheck = makeMaskCheckbox(
                gridWidget, txMasks, b, pin, QString("%1/tx/%2/%3").arg(settingsPrefix).arg(b).arg(pin), /*isTxPin=*/true);
            grid->addWidget(txCheck, row, 1 + kOcPinCount + 1 + pin, Qt::AlignHCenter);
        }
    }
    return gridWidget;
}

OcLedStripWidget* SettingsWindow::BuildOcGroupTab(
    QTabWidget* ocTabs, const QString& tabTitle, std::span<const Band> bands, std::span<uint8_t> rxMasks,
    std::span<uint8_t> txMasks, std::span<bool> paGateRx, std::span<bool> paGateTx, std::span<int> txActions,
    const QString& settingsPrefix, QWidget* extraWidget) {
    auto* groupTab = new QWidget(ocTabs);
    auto* mainLayout = new QHBoxLayout(groupTab);

    auto* gridColumn = new QVBoxLayout;
    gridColumn->addWidget(BuildOcBandGrid(groupTab, bands, rxMasks, txMasks, settingsPrefix));
    if (extraWidget) gridColumn->addWidget(extraWidget);
    gridColumn->addStretch();
    mainLayout->addLayout(gridColumn);

    // Right: per-pin (not per-band) "Ext PA Control" gate and "Transmit
    // Pin Action" - a known-good reference implementation's own real grpExtPAControlHF/SWL and
    // grpTransmitPinActionHF/SWL, same shared checkbox/combo-per-pin
    // pattern as above.
    auto* rightLayout = new QVBoxLayout;
    auto* paGroup = new QGroupBox("Ext PA Control (xPA)", groupTab);
    auto* paGrid = new QGridLayout(paGroup);
    paGrid->addWidget(new QLabel("Pin"), 0, 0);
    paGrid->addWidget(new QLabel("RX"), 0, 1, Qt::AlignHCenter);
    paGrid->addWidget(new QLabel("TX"), 0, 2, Qt::AlignHCenter);
    for (int pin = 0; pin < kOcPinCount; pin++) {
        paGrid->addWidget(new QLabel(QString("Pin %1").arg(pin + 1), paGroup), pin + 1, 0);
        auto* rxPaCheck = new QCheckBox(paGroup);
        rxPaCheck->setEnabled(false);
        PersistCheck(rxPaCheck, QString("%1/paGateRx/%2").arg(settingsPrefix).arg(pin));
        paGateRx[static_cast<size_t>(pin)] = rxPaCheck->isChecked();
        connect(rxPaCheck, &QCheckBox::toggled, _mainWindow, [this, paGateRx, pin](bool checked) mutable {
            paGateRx[static_cast<size_t>(pin)] = checked;
            _mainWindow->UpdateOcExtCtrl();
        });
        paGrid->addWidget(rxPaCheck, pin + 1, 1, Qt::AlignHCenter);
        auto* txPaCheck = new QCheckBox(paGroup);
        txPaCheck->setEnabled(false);
        PersistCheck(txPaCheck, QString("%1/paGateTx/%2").arg(settingsPrefix).arg(pin));
        paGateTx[static_cast<size_t>(pin)] = txPaCheck->isChecked();
        connect(txPaCheck, &QCheckBox::toggled, _mainWindow, [this, paGateTx, pin](bool checked) mutable {
            paGateTx[static_cast<size_t>(pin)] = checked;
            _mainWindow->UpdateOcExtCtrl();
        });
        paGrid->addWidget(txPaCheck, pin + 1, 2, Qt::AlignHCenter);
    }
    rightLayout->addWidget(paGroup);

    auto* actionGroup = new QGroupBox("Transmit Pin Action", groupTab);
    auto* actionForm = new QFormLayout(actionGroup);
    for (int pin = 0; pin < kOcPinCount; pin++) {
        auto* actionCombo = new QComboBox(actionGroup);
        actionCombo->setEnabled(false);
        // real reference TXPinActions enum order (enums.cs) - OcTxPinAction
        // (radio_constants.hpp) mirrors this exactly.
        actionCombo->addItem("Mox", static_cast<int>(OcTxPinAction::Mox));
        actionCombo->addItem("Tune", static_cast<int>(OcTxPinAction::Tune));
        actionCombo->addItem("2Tone", static_cast<int>(OcTxPinAction::TwoTone));
        actionCombo->addItem("Mox/Tune", static_cast<int>(OcTxPinAction::MoxTune));
        actionCombo->addItem("Mox/2Tone", static_cast<int>(OcTxPinAction::MoxTwoTone));
        actionCombo->addItem("Tune/2Tone", static_cast<int>(OcTxPinAction::TuneTwoTone));
        actionCombo->addItem("Mox/Tune/2Tone", static_cast<int>(OcTxPinAction::MoxTuneTwoTone));
        PersistComboData(actionCombo, QString("%1/txAction/%2").arg(settingsPrefix).arg(pin));
        txActions[static_cast<size_t>(pin)] = actionCombo->currentData().toInt();
        connect(actionCombo, &QComboBox::currentIndexChanged, _mainWindow, [this, actionCombo, txActions, pin](int) mutable {
            txActions[static_cast<size_t>(pin)] = actionCombo->currentData().toInt();
            _mainWindow->UpdateOcExtCtrl();
        });
        actionForm->addRow(QString("Pin %1:").arg(pin + 1), actionCombo);
    }
    rightLayout->addWidget(actionGroup);

    // "Hardware Pin State" - a known-good reference implementation's own real grpOCPinState/ucOCLedStrip,
    // a dumb painter widget driven entirely by MainWindow::UpdateOcExtCtrl
    // (not user-interactive) - see OcLedStripWidget's own header remarks.
    auto* ledGroup = new QGroupBox("Hardware Pin State", groupTab);
    auto* ledLayout = new QHBoxLayout(ledGroup);
    auto* ledStrip = new OcLedStripWidget(ledGroup);
    ledLayout->addWidget(ledStrip);
    ledLayout->addStretch();
    rightLayout->addWidget(ledGroup);
    rightLayout->addStretch();
    mainLayout->addLayout(rightLayout);

    ocTabs->addTab(groupTab, tabTitle);
    return ledStrip;
}

QGroupBox* SettingsWindow::BuildOcControlTab(QWidget* parent) {
    // Folded into the HL2 Options tab as one titled QGroupBox, 2026-09-11
    // (user: "place the pa settings and oc control tabs in hl2 options
    // tab") - was its own top-level tab before, gated on "HL2 I/O Board
    // installed" via a fragile `tabs->count() - 1` index (BuildUi's own
    // former remarks). `ocTab` itself IS the group now (was a bare
    // QWidget) - `_mainWindow->_ocControlTab` (QWidget*) still points at
    // it unchanged, so every existing OnConnected/Disconnect
    // findChildren<QCheckBox/QComboBox/QRadioButton*>() enable/disable
    // walk (main_window.cpp) keeps working with zero changes - those walk
    // descendants regardless of what this widget's own parent/container
    // is. The old index-based visibility gate is GONE - the caller
    // (BuildHl2OptionsTab) now just toggles this returned group's own
    // setVisible() directly against the SAME "HL2 I/O Board installed"
    // checkbox it already builds a few lines earlier in the same
    // function - simpler and no longer index-fragile.
    auto* ocTab = new QGroupBox("OC Control", parent);
    auto* ocLayout = new QVBoxLayout(ocTab);

    // Master enable - a known-good reference implementation's own real chkPennyExtCtrl ("Ext Control") -
    // forces every pin to 0 when unchecked (ExtCtrlEnable's own real
    // behavior, Penny.cs), regardless of what the band grid says.
    _mainWindow->_ocExtCtrlCheck = new QCheckBox("Ext Control", ocTab);
    _mainWindow->_ocExtCtrlCheck->setEnabled(false);
    PersistCheck(_mainWindow->_ocExtCtrlCheck, "oc/extCtrlEnabled");
    connect(_mainWindow->_ocExtCtrlCheck, &QCheckBox::toggled, _mainWindow, [this](bool) { _mainWindow->UpdateOcExtCtrl(); });
    // Ext PA - a known-good reference implementation's own real chkExternalPA ("Ext PA") - a plain manual
    // toggle for "an external PA is currently keyed/active", the real
    // condition every per-pin PA-gate checkbox above tests against. NOT
    // the same thing as the "PA Settings" section's own "Enable PA" just
    // above in this same tab (moved from HL2 Options's own flat list to
    // its own PA Settings tab 2026-09-10, then that whole tab folded back
    // into this one as a section 2026-09-11 - that one gates this app's
    // own onboard TX dry-run, a materially different real concept - see
    // MainWindow::_ocExternalPaCheck's own header remarks).
    _mainWindow->_ocExternalPaCheck = new QCheckBox("Ext PA", ocTab);
    _mainWindow->_ocExternalPaCheck->setEnabled(false);
    PersistCheck(_mainWindow->_ocExternalPaCheck, "oc/externalPaEnabled");
    connect(_mainWindow->_ocExternalPaCheck, &QCheckBox::toggled, _mainWindow, [this](bool) { _mainWindow->UpdateOcExtCtrl(); });
    // Allow Hot Switching - real reference safety feature (setup.cs's own
    // chkAllowHotSwitching), see MainWindow::_ocAllowHotSwitchingCheck's
    // own header remarks (main_window.hpp) for the full story. Audit
    // finding 2026-08-29: this checkbox was declared but never actually
    // built here, so the interlock it's supposed to gate was permanently
    // a no-op - every TX-column pin checkbox stayed clickable while
    // transmitting regardless of this setting. Default unchecked (locked)
    // matches a known-good reference implementation's own real default - PersistCheck's own no-args-
    // default-false covers that without needing an explicit default here.
    _mainWindow->_ocAllowHotSwitchingCheck = new QCheckBox("Allow Hot Switching", ocTab);
    _mainWindow->_ocAllowHotSwitchingCheck->setEnabled(false);
    PersistCheck(_mainWindow->_ocAllowHotSwitchingCheck, "oc/allowHotSwitching");
    connect(_mainWindow->_ocAllowHotSwitchingCheck, &QCheckBox::toggled, _mainWindow, [this](bool) { _mainWindow->UpdateOcExtCtrl(); });
    auto* masterRow = new QWidget(ocTab);
    auto* masterLayout = new QHBoxLayout(masterRow);
    masterLayout->setContentsMargins(0, 0, 0, 0);
    masterLayout->addWidget(_mainWindow->_ocExtCtrlCheck);
    masterLayout->addWidget(_mainWindow->_ocExternalPaCheck);
    masterLayout->addWidget(_mainWindow->_ocAllowHotSwitchingCheck);
    masterLayout->addStretch();
    ocLayout->addWidget(masterRow);

    // Split-Pins (HF only), 2026-08-17 - real reference feature (setup.cs's
    // own chkSplitPins/radSplitPins3x4/radSplitPins4x3), see
    // MainWindow::_ocSplitPinsCheck's own header remarks (main_window.hpp)
    // for the real Penny.cs partition constants and how VFO-B's frequency
    // is reconciled against this app's own (Split-only) second-frequency
    // concept.
    auto* splitGroup = new QGroupBox("Split Pins", ocTab);
    auto* splitLayout = new QVBoxLayout(splitGroup);
    _mainWindow->_ocSplitPinsCheck = new QCheckBox("Enable", splitGroup);
    _mainWindow->_ocSplitPinsCheck->setEnabled(false);
    PersistCheck(_mainWindow->_ocSplitPinsCheck, "oc/hf/splitPinsEnabled");
    connect(_mainWindow->_ocSplitPinsCheck, &QCheckBox::toggled, _mainWindow, [this](bool) { _mainWindow->UpdateOcExtCtrl(); });
    splitLayout->addWidget(_mainWindow->_ocSplitPinsCheck);
    auto* splitModeRow = new QWidget(splitGroup);
    auto* splitModeLayout = new QHBoxLayout(splitModeRow);
    splitModeLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_ocSplit4x3Radio = new QRadioButton("4x3 (pins 1-4 = A, 5-7 = B)", splitModeRow);
    _mainWindow->_ocSplit3x4Radio = new QRadioButton("3x4 (pins 1-3 = A, 4-7 = B)", splitModeRow);
    _mainWindow->_ocSplit4x3Radio->setEnabled(false);
    _mainWindow->_ocSplit3x4Radio->setEnabled(false);
    auto* splitModeGroup = new QButtonGroup(splitModeRow);
    splitModeGroup->addButton(_mainWindow->_ocSplit4x3Radio);
    splitModeGroup->addButton(_mainWindow->_ocSplit3x4Radio);
    {
        QSettings settings;
        _mainWindow->_ocSplit4x3 = settings.value("oc/hf/split4x3", true).toBool();
    }
    _mainWindow->_ocSplit4x3Radio->setChecked(_mainWindow->_ocSplit4x3);
    _mainWindow->_ocSplit3x4Radio->setChecked(!_mainWindow->_ocSplit4x3);
    connect(_mainWindow->_ocSplit4x3Radio, &QRadioButton::toggled, _mainWindow, [this](bool checked) {
        if (!checked) return;
        _mainWindow->_ocSplit4x3 = true;
        QSettings().setValue("oc/hf/split4x3", true);
        _mainWindow->UpdateOcExtCtrl();
    });
    connect(_mainWindow->_ocSplit3x4Radio, &QRadioButton::toggled, _mainWindow, [this](bool checked) {
        if (!checked) return;
        _mainWindow->_ocSplit4x3 = false;
        QSettings().setValue("oc/hf/split4x3", false);
        _mainWindow->UpdateOcExtCtrl();
    });
    splitModeLayout->addWidget(_mainWindow->_ocSplit4x3Radio);
    splitModeLayout->addWidget(_mainWindow->_ocSplit3x4Radio);
    splitLayout->addWidget(splitModeRow);
    splitLayout->addWidget(new QLabel("VFO B Band Pins:", splitGroup));
    splitLayout->addWidget(BuildOcBandGrid(
        splitGroup, std::span<const Band>(kBands), std::span<uint8_t>(_mainWindow->_ocHfRxMaskB),
        std::span<uint8_t>(_mainWindow->_ocHfTxMaskB), "oc/hf/splitB"));

    auto* ocSubTabs = new QTabWidget(ocTab);
    _mainWindow->_ocHfLedStrip = BuildOcGroupTab(
        ocSubTabs, "HF", std::span<const Band>(kBands), std::span<uint8_t>(_mainWindow->_ocHfRxMask),
        std::span<uint8_t>(_mainWindow->_ocHfTxMask), std::span<bool>(_mainWindow->_ocHfPaGateRx),
        std::span<bool>(_mainWindow->_ocHfPaGateTx), std::span<int>(_mainWindow->_ocHfTxAction), "oc/hf", splitGroup);
    _mainWindow->_ocSwlLedStrip = BuildOcGroupTab(
        ocSubTabs, "SWL", std::span<const Band>(kSwlBands), std::span<uint8_t>(_mainWindow->_ocSwlRxMask),
        std::span<uint8_t>(_mainWindow->_ocSwlTxMask), std::span<bool>(_mainWindow->_ocSwlPaGateRx),
        std::span<bool>(_mainWindow->_ocSwlPaGateTx), std::span<int>(_mainWindow->_ocSwlTxAction), "oc/swl");
    ocLayout->addWidget(ocSubTabs);

    auto* ocHint = new QLabel(
        "Controls the HL2's 7 open-collector output pins (register 0x00, the J6 header) per band, "
        "for RX and TX independently - e.g. driving an external filter board's relays. Unchecked by "
        "default, matching a known-good reference implementation's own real factory defaults. VHF is not included (this radio has "
        "no VHF bands). This is a separate hardware path from the N2ADR filter board's own automatic "
        "switching (HL2 Options tab), which drives its own relays over I2C to a GPIO expander on the "
        "N2ADR board itself - the two do not share pins and can safely be used at the same time.",
        ocTab);
    ocHint->setWordWrap(true);
    ocLayout->addWidget(ocHint);

    _mainWindow->_ocControlTab = ocTab;
    return ocTab;
}

} // namespace hl2::gui

namespace hl2::gui {

// View > RX1 Graphic EQ: shows the RX1/RX2 equaliser in its own window without opening Settings.
void SettingsWindow::SetGpuSpectrum(bool on) {
    // The OpenGL boxes for RX1 and RX2 are found by their text, so this ticks exactly what the Display tab ticks (the handlers also refuse,
    // with an explanation, when this PC cannot do GPU drawing).
    for (QCheckBox* box : findChildren<QCheckBox*>()) {
        const QString text = box->text();
        if (text == "GPU-Accelerated Spectrum (OpenGL)" || text == "GPU-Accelerated Spectrum (RX2 - OpenGL)") box->setChecked(on);
    }
}

void SettingsWindow::ShowRxEqFloating() {
    if (!_rxEqFloatButton) return;
    if (!_rxEqFloatButton->isChecked()) _rxEqFloatButton->setChecked(true);
    if (auto* window = qobject_cast<QWidget*>(_rxEqFloatButton->property("floatWindow").value<QObject*>())) {
        window->show();
        window->raise();
        window->activateWindow();
    }
}

} // namespace hl2::gui

namespace hl2::gui {

// "Floating TX equaliser: Show only on TX". Applies only while the TX Graphic EQ is floating (its Float button is ticked) and the option is on:
// the window shows, in front and without taking the keyboard focus, when a transmission starts, and hides when it ends. It is hidden, not
// closed, so it stays "floating" and comes back next time. With the option off nothing is touched.
namespace {
// Shared by the floating TX and RX equalisers: while the equaliser is floating and its "Show only on ..." option is on, the window is shown
// (in front, without taking the keyboard focus) when `wanted` and hidden otherwise. With the option off the window is left alone, except that
// turning the option off gives back a window that was hidden.
void ApplyFloatOnlyWhen(QPushButton* floatButton, QCheckBox* option, bool wanted) {
    if (!floatButton || !option || !floatButton->isChecked() || MeterWindowsAway()) return;   // (away: console performance mode)
    auto* window = qobject_cast<QWidget*>(floatButton->property("floatWindow").value<QObject*>());
    if (!window) return;
    if (!option->isChecked()) {
        if (!window->isVisible()) window->show();
        return;
    }
    if (wanted) {
        window->setAttribute(Qt::WA_ShowWithoutActivating);
        if (!window->isVisible()) window->show();
        window->raise(); // reorders only (Qt's raise on Windows does not activate the window)
    } else if (window->isVisible()) {
        window->hide();
    }
}
} // namespace

void SettingsWindow::UpdateTxEqFloatVisibility() { ApplyFloatOnlyWhen(_txEqFloatButton, _txEqShowOnTxCheck, _txActive); }

// "Floating RX equaliser: Show only on RX": the mirror image - visible while NOT transmitting.
void SettingsWindow::UpdateRxEqFloatVisibility() { ApplyFloatOnlyWhen(_rxEqFloatButton, _rxEqShowOnRxCheck, !_txActive); }

// "Amplifier panel: Show only on TX": same behaviour as the floating TX equaliser. Only acts while the panel is switched on in Connections > Hardware.
void SettingsWindow::UpdateAmpFloatVisibility() {
    if (!_ampShowPanelCheck || !_ampShowOnTxCheck || !_ampShowPanelCheck->isChecked() || MeterWindowsAway()) return;
    AmplifierWindow* window = _mainWindow->_amplifierWindow.get();
    if (!window) return;
    if (!_ampShowOnTxCheck->isChecked()) {   // option off: give back a panel that was hidden
        if (!window->isVisible()) window->show();
        return;
    }
    if (_txActive) {
        window->setAttribute(Qt::WA_ShowWithoutActivating);
        if (!window->isVisible()) window->show();
        window->raise();   // reorders only; does not take the keyboard focus
    } else if (window->isVisible()) {
        window->hide();
    }
}

void SettingsWindow::SetTxActive(bool transmitting) {
    if (transmitting == _txActive) return;
    _txActive = transmitting;
    UpdateAmpFloatVisibility();
    UpdateTxEqFloatVisibility();
    UpdateRxEqFloatVisibility();
}

// View > Voice Keyer: the clip recorder/player in its own window (same Float mechanism as the equalisers).
void SettingsWindow::ShowVoiceKeyerFloating() {
    if (!_voiceKeyerFloatButton) return;
    if (!_voiceKeyerFloatButton->isChecked()) _voiceKeyerFloatButton->setChecked(true);
    if (auto* window = qobject_cast<QWidget*>(_voiceKeyerFloatButton->property("floatWindow").value<QObject*>())) {
        window->show();
        window->raise();
        window->activateWindow();
    }
}

namespace {
// Calls `onChange` when the watched widget is enabled or disabled (the TX Width dropdown is disabled until the radio connects).
class EnabledChangeFilter : public QObject {
public:
    EnabledChangeFilter(QObject* parent, std::function<void()> onChange) : QObject(parent), _onChange(std::move(onChange)) {}
    bool eventFilter(QObject*, QEvent* event) override {
        if (event->type() == QEvent::EnabledChange) _onChange();
        return false;
    }
private:
    std::function<void()> _onChange;
};
} // namespace

void SettingsWindow::ShowFloating(FloatPanel panel) {
    switch (panel) {
        case FloatPanel::RxEq: ShowRxEqFloating(); break;
        case FloatPanel::TxEq: ShowTxEqFloating(); break;
    }
}

namespace {
QWidget* FloatWindowOf(QPushButton* button) {
    return button ? qobject_cast<QWidget*>(button->property("floatWindow").value<QObject*>()) : nullptr;
}
} // namespace

bool SettingsWindow::IsFloatingShown(FloatPanel panel) const {
    QWidget* window = panel == FloatPanel::RxEq ? FloatWindowOf(_rxEqFloatButton)
                    : FloatWindowOf(_txEqFloatButton);
    return window && window->isVisible();
}

void SettingsWindow::CloseFloating(FloatPanel panel) {
    QWidget* window = panel == FloatPanel::RxEq ? FloatWindowOf(_rxEqFloatButton)
                    : FloatWindowOf(_txEqFloatButton);
    if (window) window->close();   // for an equaliser the close filter puts it back in the Settings page
}

// View > TX Graphic EQ: same as ShowRxEqFloating, for the transmit equaliser.
void SettingsWindow::ShowTxEqFloating() {
    if (!_txEqFloatButton) return;
    if (!_txEqFloatButton->isChecked()) _txEqFloatButton->setChecked(true);
    if (auto* window = qobject_cast<QWidget*>(_txEqFloatButton->property("floatWindow").value<QObject*>())) {
        window->show();
        window->raise();
        window->activateWindow();
    }
}

} // namespace hl2::gui

namespace hl2::gui {
void SettingsWindow::ReapplyFloatTheme() {
}
} // namespace hl2::gui
