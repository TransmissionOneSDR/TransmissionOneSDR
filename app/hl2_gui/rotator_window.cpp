#include "rotator_window.hpp"
#include "window_options_menu.hpp"

#include <QCheckBox>
#include <QCloseEvent>
#include <QFont>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QVBoxLayout>
#include <QWidget>

#include "auto_height_window.hpp"
#include "hl2/hardware/rotator_controller.hpp"
#include "main_window.hpp"
#include "rotator_dial_widget.hpp"
#include "theme.hpp"

namespace hl2::gui {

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
    resize(320, 460);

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

    _mainWindow->_rotatorDial = new RotatorDialWidget(central);
    _mainWindow->_rotatorDial->SetStyle(QSettings().value("rotator/dialStyle", 0).toInt());
    _mainWindow->_rotatorDial->SetStyleFromMenu(true);   // right click the dial to choose its look
    // Click to aim: a click on the dial turns the antenna to that bearing (while connected), the same as the rotator HUD's dial and as typing it in Target and pressing Go.
    _mainWindow->_rotatorDial->SetClickToAim(true);
    connect(_mainWindow->_rotatorDial, &RotatorDialWidget::AzimuthClicked, this, [mw = _mainWindow](int degrees) {
        if (!mw->Rotator() || !mw->Rotator()->IsConnected()) return;
        mw->_rotatorTargetSpin->setValue(degrees);   // keeps the Target box showing where it was sent
        mw->RotatorGoTo(degrees);
    });
    layout->addWidget(_mainWindow->_rotatorDial, 0, Qt::AlignHCenter);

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

    auto* targetForm = new QFormLayout();
    _mainWindow->_rotatorTargetSpin = new QSpinBox(central);
    _mainWindow->_rotatorTargetSpin->setRange(0, 359);
    _mainWindow->_rotatorTargetSpin->setSuffix(QString::fromUtf8("°"));
    _mainWindow->_rotatorTargetSpin->setEnabled(false);
    auto* targetRow = new QWidget(central);
    auto* targetRowLayout = new QHBoxLayout(targetRow);
    targetRowLayout->setContentsMargins(0, 0, 0, 0);
    targetRowLayout->addWidget(_mainWindow->_rotatorTargetSpin);
    _mainWindow->_rotatorGoButton = new QPushButton("Go", targetRow);
    _mainWindow->_rotatorGoButton->setEnabled(false);
    connect(_mainWindow->_rotatorGoButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow] {
        if (!mw->Rotator()) return;
        mw->RotatorGoTo(mw->_rotatorTargetSpin->value());
    });
    targetRowLayout->addWidget(_mainWindow->_rotatorGoButton);
    targetForm->addRow("Target:", targetRow);
    layout->addLayout(targetForm);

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
