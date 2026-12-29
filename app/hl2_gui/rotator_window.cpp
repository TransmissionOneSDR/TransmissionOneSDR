#include "rotator_window.hpp"
#include "window_options_menu.hpp"

#include <cmath>

#include <QCheckBox>
#include <QCloseEvent>
#include <QFont>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>
#include <QWidget>

#include "auto_height_window.hpp"
#include "hl2/hardware/rotator_controller.hpp"
#include "hl2/logbook/geo_math.hpp"
#include "main_window.hpp"
#include "rotator_dial_widget.hpp"
#include "rotator_map_widget.hpp"
#include "rotator_pointing.hpp"
#include "theme.hpp"

namespace hl2::gui {

namespace {

constexpr int kPresetCount = 6;
struct DefaultPreset { const char* name; double lat; double lon; };
// Until saved over, a preset aims from wherever home is at one of these places.
constexpr DefaultPreset kDefaultPresets[kPresetCount] = {
    {"New York", 40.71, -74.01}, {"Sao Paulo", -23.55, -46.63}, {"Cape Town", -33.92, 18.42},
    {"Moscow", 55.76, 37.62},    {"Tokyo", 35.68, 139.69},      {"Sydney", -33.87, 151.21},
};

struct Preset { QString name; std::optional<int> degrees; };

Preset ReadPreset(int i) {
    const QString saved = QSettings().value(QString("rotator/preset%1").arg(i)).toString();
    const int bar = saved.lastIndexOf('|');
    if (bar > 0) {
        bool ok = false;
        const int degrees = saved.mid(bar + 1).toInt(&ok);
        if (ok && degrees >= 0 && degrees <= 359) return {saved.left(bar), degrees};
    }
    Preset preset{kDefaultPresets[i].name, std::nullopt};
    if (const auto home = RotatorHomeLocation())
        preset.degrees = static_cast<int>(std::lround(
                             hl2::logbook::InitialBearingDeg(home->first, home->second, kDefaultPresets[i].lat, kDefaultPresets[i].lon))) % 360;
    return preset;
}

void ShowPreset(QPushButton* button, int i) {
    const Preset preset = ReadPreset(i);
    button->setText(preset.degrees ? QString("%1  %2°").arg(preset.name).arg(*preset.degrees) : preset.name);
    button->setToolTip(preset.degrees ? QString("MOVES your antenna to %1°. Right-click to save your own direction here.").arg(*preset.degrees)
                                      : QString("Set your home location in Settings, or right-click to save your own direction here."));
}

int ParkDegrees() { return std::clamp(QSettings().value("rotator/parkDeg", 0).toInt(), 0, 359); }

} // namespace

RotatorWindow::RotatorWindow(MainWindow* mainWindow, QWidget* parent) : QMainWindow(parent), _mainWindow(mainWindow) {
    EnableWindowOptionsMenu(this, {true, {}, {}, true});   // right-click: this window's tick boxes and drop-downs
    OfferHudInOptionsMenu(this, "rotator");
    BuildUi();

    // Auto-height, 2026-09-28 - see auto_height_window.hpp's own remarks
    // (same fixed-ish-content convention as AmplifierWindow/TxMetersWindow).
    EnableAutoHeight(this, "rotatorWindow");

    // Immediate refresh, 2026-09-28 - same reasoning as AmplifierWindow's
    // own constructor: this window can be constructed AFTER the rotator
    // is already connected (opened the checkbox again after unchecking
    // it, or a saved state restored it while a connect was already in
    // flight), so pull the real current state once right away rather
    // than waiting for the next live signal that may never re-fire.
    if (auto* rotator = _mainWindow->Rotator()) {
        _mainWindow->OnRotatorConnectionChanged(rotator->IsConnected());
        _mainWindow->OnRotatorStatusUpdated();
    }
}

void RotatorWindow::closeEvent(QCloseEvent* event) {
    SaveAutoHeightGeometry(this, "rotatorWindow");
    event->ignore();
    hide();
}

void RotatorWindow::BuildUi() {
    setWindowTitle("Transmission One SDR Rotator");
    MarkAsPanel(this);   // floating panels follow RX1's accent colour (see theme.hpp)
    setStyleSheet(PanelStyleSheet());
    resize(420, 760);

    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);

    _mainWindow->_rotatorStatusLabel = new QLabel("Not connected", central);
    _mainWindow->_rotatorStatusLabel->setAlignment(Qt::AlignCenter);
    layout->addWidget(_mainWindow->_rotatorStatusLabel);

    // Display mode toggles, 2026-09-28 (user: "the option to enable
    // compass dial or numeric readout or both") - independently
    // togglable, both on by default; persisted so the operator's own
    // choice survives a restart.
    auto* displayRow = new QWidget(central);
    auto* displayLayout = new QHBoxLayout(displayRow);
    displayLayout->setContentsMargins(0, 0, 0, 0);
    displayLayout->addStretch();
    _mainWindow->_rotatorShowDialCheck = new QCheckBox("Compass Dial", displayRow);
    _mainWindow->_rotatorShowNumericCheck = new QCheckBox("Numeric Readout", displayRow);
    _mainWindow->_rotatorShowMapCheck = new QCheckBox("Map", displayRow);
    for (QCheckBox* box : {_mainWindow->_rotatorShowDialCheck, _mainWindow->_rotatorShowNumericCheck, _mainWindow->_rotatorShowMapCheck}) {
        box->setProperty("optionsMenuText", "Show " + box->text());
        MoveToOptionsMenu(box);
    }
    displayLayout->addWidget(new QLabel("Right-click for display options", displayRow));
    displayLayout->addStretch();
    layout->addWidget(displayRow);

    auto* views = new QTabWidget(central);
    _mainWindow->_rotatorDial = new RotatorDialWidget(views);
    _mainWindow->_rotatorDial->SetStyle(QSettings().value("rotator/dialStyle", 0).toInt());
    _mainWindow->_rotatorDial->SetStyleFromMenu(true);   // right click the dial to choose its look
    // Click to aim: a click on the dial turns the antenna to that bearing (while connected), the same as the rotator HUD's dial and as typing it in Target and pressing Go.
    _mainWindow->_rotatorDial->SetClickToAim(true);
    connect(_mainWindow->_rotatorDial, &RotatorDialWidget::AzimuthClicked, this, [mw = _mainWindow](int degrees) {
        if (!mw->Rotator() || !mw->Rotator()->IsConnected()) return;
        mw->_rotatorTargetSpin->setValue(degrees);   // keeps the Target box showing where it was sent
        mw->RotatorGoTo(degrees);
    });
    {
        auto* page = new QWidget(views);
        auto* pageLayout = new QVBoxLayout(page);
        pageLayout->addWidget(_mainWindow->_rotatorDial, 0, Qt::AlignHCenter);
        views->addTab(page, "Compass");
    }
    _mainWindow->_rotatorMap = new RotatorMapWidget(views);
    views->addTab(_mainWindow->_rotatorMap, "Street map");
    connect(_mainWindow->_rotatorMap, &RotatorMapWidget::AzimuthClicked, this, [mw = _mainWindow](int degrees) {
        if (!mw->Rotator() || !mw->Rotator()->IsConnected()) return;
        mw->_rotatorTargetSpin->setValue(degrees);
        mw->RotatorGoTo(degrees);
    });
    layout->addWidget(views);

    _mainWindow->_rotatorAzimuthLabel = new QLabel(QString::fromUtf8("—"), central);
    _mainWindow->_rotatorAzimuthLabel->setAlignment(Qt::AlignCenter);
    // Same big Consolas readout font as AmplifierWindow's own live-
    // frequency label, for visual consistency across this app's hardware
    // panels.
    _mainWindow->_rotatorAzimuthLabel->setFont(QFont("Consolas", 24, QFont::DemiBold));
    layout->addWidget(_mainWindow->_rotatorAzimuthLabel);

    QSettings displaySettings;
    bool showDial = displaySettings.value("rotator/showDial", true).toBool();
    bool showNumeric = displaySettings.value("rotator/showNumeric", true).toBool();
    _mainWindow->_rotatorShowDialCheck->setChecked(showDial);
    _mainWindow->_rotatorShowNumericCheck->setChecked(showNumeric);
    _mainWindow->_rotatorDial->setVisible(showDial);
    _mainWindow->_rotatorAzimuthLabel->setVisible(showNumeric);
    {
        const bool showMap = displaySettings.value("rotator/showMap", true).toBool();
        _mainWindow->_rotatorShowMapCheck->setChecked(showMap);
        _mainWindow->_rotatorDial->SetShowMap(showMap);
        connect(_mainWindow->_rotatorShowMapCheck, &QCheckBox::toggled, this, [mw = _mainWindow](bool checked) {
            mw->_rotatorDial->SetShowMap(checked);
            QSettings().setValue("rotator/showMap", checked);
        });
    }
    connect(_mainWindow->_rotatorShowDialCheck, &QCheckBox::toggled, this, [mw = _mainWindow](bool checked) {
        mw->_rotatorDial->setVisible(checked);
        QSettings().setValue("rotator/showDial", checked);
    });
    connect(_mainWindow->_rotatorShowNumericCheck, &QCheckBox::toggled, this, [mw = _mainWindow](bool checked) {
        mw->_rotatorAzimuthLabel->setVisible(checked);
        QSettings().setValue("rotator/showNumeric", checked);
    });

    // Point at a station: type a town, call sign or grid square, see the bearing, then choose which way round.
    auto* pointBox = new QGroupBox("Point at a station", central);
    auto* pointLayout = new QVBoxLayout(pointBox);
    auto* pointEdit = new QLineEdit(pointBox);
    pointEdit->setPlaceholderText("Town, call sign or grid square");
    pointEdit->setClearButtonEnabled(true);
    pointEdit->setToolTip("Type a town (Perth, or Perth, Australia), a call sign (VK3ABC), a prefix (JA) or a grid square (FN31) to see its direction. Nothing moves until you press a path button.");
    pointLayout->addWidget(pointEdit);
    auto* pointInfo = new QLabel(pointBox);
    pointInfo->setObjectName("captionLabel");
    pointInfo->setWordWrap(true);
    pointLayout->addWidget(pointInfo);
    auto* pathRow = new QHBoxLayout();
    auto* shortButton = new QPushButton("Short path", pointBox);
    auto* longButton = new QPushButton("Long path", pointBox);
    shortButton->setToolTip("MOVES your antenna to the direct bearing of the station.");
    longButton->setToolTip("MOVES your antenna the opposite way, round the far side of the world.");
    pathRow->addWidget(shortButton);
    pathRow->addWidget(longButton);
    pointLayout->addLayout(pathRow);
    layout->addWidget(pointBox);

    const auto target = [pointEdit]() -> std::optional<TypedTarget> {
        const QString band = QSettings().value("logbook/activeLog").toString() == "11m" ? "11M" : "";
        return FindTypedTarget(pointEdit->text(), band, ShippedPlaces(), RotatorHomeLocation());
    };
    const auto showTarget = [this, pointEdit, pointInfo, shortButton, longButton, target] {
        const auto found = target();
        const bool connected = _mainWindow->Rotator() && _mainWindow->Rotator()->IsConnected();
        shortButton->setEnabled(found && connected);
        longButton->setEnabled(found && connected);
        if (!found) {
            shortButton->setText("Short path");
            longButton->setText("Long path");
            pointInfo->setText(!RotatorHomeLocation() ? "Set your home location in Settings > Display first."
                               : pointEdit->text().trimmed().isEmpty() ? QString()
                                                                        : "Not a town, call sign or grid square I know.");
            return;
        }
        const int bearing = static_cast<int>(std::lround(found->distance.bearingDeg)) % 360;
        shortButton->setText(QString("Short path %1°").arg(bearing));
        longButton->setText(QString("Long path %1°").arg(LongPath(bearing)));
        // A town is named, so the right one of several can be checked before the antenna moves.
        pointInfo->setText((found->place.isEmpty() ? QString() : found->place + " - ") + ShortDistance(found->distance) +
                           (found->distance.approximate ? " to the middle of that country" : ""));
    };
    connect(pointEdit, &QLineEdit::textChanged, this, showTarget);
    if (auto* rotator = _mainWindow->Rotator())
        connect(rotator, &hl2::hardware::RotatorController::connectionStateChanged, this, showTarget);
    const auto turnTo = [this, target](bool longWay) {
        const auto found = target();
        if (!found || !_mainWindow->Rotator() || !_mainWindow->Rotator()->IsConnected()) return;
        const int bearing = static_cast<int>(std::lround(found->distance.bearingDeg)) % 360;
        const int heading = longWay ? LongPath(bearing) : bearing;
        _mainWindow->_rotatorTargetSpin->setValue(heading);
        _mainWindow->RotatorGoTo(heading);
    };
    connect(shortButton, &QPushButton::clicked, this, [turnTo] { turnTo(false); });
    connect(longButton, &QPushButton::clicked, this, [turnTo] { turnTo(true); });
    showTarget();

    // Presets: six saved directions.
    auto* presetBox = new QGroupBox("Presets", central);
    auto* presetGrid = new QGridLayout(presetBox);
    for (int i = 0; i < kPresetCount; ++i) {
        auto* button = new QPushButton(presetBox);
        button->setContextMenuPolicy(Qt::CustomContextMenu);
        ShowPreset(button, i);
        connect(button, &QPushButton::clicked, this, [mw = _mainWindow, i] {
            const Preset preset = ReadPreset(i);
            if (!preset.degrees || !mw->Rotator() || !mw->Rotator()->IsConnected()) return;
            mw->_rotatorTargetSpin->setValue(*preset.degrees);
            mw->RotatorGoTo(*preset.degrees);
        });
        connect(button, &QWidget::customContextMenuRequested, this, [this, button, i](const QPoint& at) {
            QMenu menu(this);
            const auto* rotator = _mainWindow->Rotator();
            const bool known = rotator && rotator->IsConnected() && rotator->Current().azimuthKnown;
            QAction* here = menu.addAction("Save the antenna's heading here...");
            here->setEnabled(known);
            QAction* typed = menu.addAction("Save the Target direction here...");
            QAction* reset = menu.addAction("Back to the original place");
            const QAction* chosen = menu.exec(button->mapToGlobal(at));
            if (!chosen) return;
            const QString key = QString("rotator/preset%1").arg(i);
            if (chosen == reset) {
                QSettings().remove(key);
            } else {
                const int degrees = chosen == typed ? _mainWindow->_rotatorTargetSpin->value() : rotator->Current().azimuthDeg;
                bool ok = false;
                const QString name = QInputDialog::getText(this, "Name the preset", QString("Name for %1°:").arg(degrees), QLineEdit::Normal,
                                                           ReadPreset(i).name, &ok).trimmed().remove('|').left(16);
                if (!ok || name.isEmpty()) return;
                QSettings().setValue(key, QString("%1|%2").arg(name).arg(degrees));
            }
            ShowPreset(button, i);
        });
        presetGrid->addWidget(button, i / 2, i % 2);
    }
    layout->addWidget(presetBox);

    auto* targetRow = new QWidget(central);
    auto* targetRowLayout = new QHBoxLayout(targetRow);
    targetRowLayout->setContentsMargins(0, 0, 0, 0);
    targetRowLayout->addWidget(new QLabel("Target:", targetRow));
    _mainWindow->_rotatorTargetSpin = new QSpinBox(targetRow);
    _mainWindow->_rotatorTargetSpin->setRange(0, 359);
    _mainWindow->_rotatorTargetSpin->setSuffix(QString::fromUtf8("°"));
    _mainWindow->_rotatorTargetSpin->setEnabled(false);
    targetRowLayout->addWidget(_mainWindow->_rotatorTargetSpin, 1);
    _mainWindow->_rotatorGoButton = new QPushButton("Go", targetRow);
    _mainWindow->_rotatorGoButton->setEnabled(false);
    connect(_mainWindow->_rotatorGoButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow] {
        if (!mw->Rotator()) return;
        mw->RotatorGoTo(mw->_rotatorTargetSpin->value());
    });
    targetRowLayout->addWidget(_mainWindow->_rotatorGoButton);
    _mainWindow->_rotatorParkButton = new QPushButton("Park", targetRow);
    _mainWindow->_rotatorParkButton->setEnabled(false);
    _mainWindow->_rotatorParkButton->setContextMenuPolicy(Qt::CustomContextMenu);
    _mainWindow->_rotatorParkButton->setToolTip(QString("MOVES your antenna to its resting direction (%1°). Right-click to change it.").arg(ParkDegrees()));
    connect(_mainWindow->_rotatorParkButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow] {
        if (mw->Rotator() && mw->Rotator()->IsConnected()) mw->RotatorGoTo(ParkDegrees());
    });
    connect(_mainWindow->_rotatorParkButton, &QWidget::customContextMenuRequested, this, [this](const QPoint& at) {
        QMenu menu(this);
        QAction* set = menu.addAction("Park at the Target direction");
        if (menu.exec(_mainWindow->_rotatorParkButton->mapToGlobal(at)) != set) return;
        QSettings().setValue("rotator/parkDeg", _mainWindow->_rotatorTargetSpin->value());
        _mainWindow->_rotatorParkButton->setToolTip(QString("MOVES your antenna to its resting direction (%1°). Right-click to change it.").arg(ParkDegrees()));
    });
    targetRowLayout->addWidget(_mainWindow->_rotatorParkButton);
    layout->addWidget(targetRow);

    // Jog buttons, 2026-09-28 - press-and-hold starts continuous rotation
    // (real GS-232B R/L commands), release sends the real stop command
    // (A) - same pressed/released press-and-hold convention this app's
    // dictate-note button already uses (LogbookWindow's own
    // _dictateButton), a familiar shape for "do this only while held."
    auto* jogRow = new QWidget(central);
    auto* jogLayout = new QHBoxLayout(jogRow);
    jogLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_rotatorCcwButton = new QPushButton(QString::fromUtf8("◀ CCW"), jogRow);
    _mainWindow->_rotatorCcwButton->setEnabled(false);
    connect(_mainWindow->_rotatorCcwButton, &QPushButton::pressed, _mainWindow, [mw = _mainWindow] { if (mw->Rotator()) mw->Rotator()->RotateCounterClockwise(true); });
    connect(_mainWindow->_rotatorCcwButton, &QPushButton::released, _mainWindow, [mw = _mainWindow] { if (mw->Rotator()) mw->Rotator()->RotateCounterClockwise(false); });
    jogLayout->addWidget(_mainWindow->_rotatorCcwButton);

    _mainWindow->_rotatorStopButton = new QPushButton("STOP", jogRow);
    _mainWindow->_rotatorStopButton->setProperty("accent", "amber");
    _mainWindow->_rotatorStopButton->setEnabled(false);
    connect(_mainWindow->_rotatorStopButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow] { if (mw->Rotator()) mw->Rotator()->Stop(); });
    jogLayout->addWidget(_mainWindow->_rotatorStopButton);

    _mainWindow->_rotatorCwButton = new QPushButton(QString::fromUtf8("CW ▶"), jogRow);
    _mainWindow->_rotatorCwButton->setEnabled(false);
    connect(_mainWindow->_rotatorCwButton, &QPushButton::pressed, _mainWindow, [mw = _mainWindow] { if (mw->Rotator()) mw->Rotator()->RotateClockwise(true); });
    connect(_mainWindow->_rotatorCwButton, &QPushButton::released, _mainWindow, [mw = _mainWindow] { if (mw->Rotator()) mw->Rotator()->RotateClockwise(false); });
    jogLayout->addWidget(_mainWindow->_rotatorCwButton);
    layout->addWidget(jogRow);

    layout->addStretch();
    setCentralWidget(central);
}

} // namespace hl2::gui
