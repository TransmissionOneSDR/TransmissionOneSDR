#pragma once

#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QTimer>
#include <QWidgetAction>

namespace hl2::gui {

/// The RIT and IF Shift buttons at the end of a receiver's mode row. Each opens a small panel that drives the same controls as
/// Settings > Receive > RIT & IF Shift, so there is still only one value. A button is lit while its offset is doing something.
inline QWidget* MakeRxOffsetButtons(QWidget* parent, QCheckBox* ritCheck, QSlider* ritSlider, QSlider* shiftSlider) {
    auto* box = new QWidget(parent);
    auto* boxLayout = new QHBoxLayout(box);
    boxLayout->setContentsMargins(0, 0, 0, 0);
    boxLayout->setSpacing(3);

    // One button with its panel; "use" is the RIT on/off box, or null for IF Shift (always on).
    auto add = [box, boxLayout](const QString& name, const QString& objectName, QCheckBox* use, QSlider* source) {
        if (!source) return;
        auto* button = new QPushButton(name, box);
        button->setObjectName("modeQuickButton");
        button->setAccessibleName(objectName);
        button->setCheckable(true);
        auto* menu = new QMenu(button);
        auto* panel = new QWidget(menu);
        auto* row = new QHBoxLayout(panel);
        row->setContentsMargins(8, 6, 8, 6);
        QCheckBox* on = nullptr;
        if (use) {
            on = new QCheckBox("On", panel);
            on->setObjectName("offsetOn");
            on->setToolTip("Switches RIT on or off.");
            row->addWidget(on);
        }
        auto* slider = new QSlider(Qt::Horizontal, panel);
        slider->setObjectName("offsetSlider");
        slider->setRange(source->minimum(), source->maximum());
        slider->setSingleStep(10);
        slider->setPageStep(100);
        slider->setMinimumWidth(320);
        slider->setToolTip(use ? "How far what you hear is moved from the frequency shown. Your transmit frequency stays put."
                           : "How far the receive filter is moved up or down from its usual place.");
        row->addWidget(slider);
        auto* value = new QLabel(panel);
        value->setObjectName("offsetValue");
        value->setMinimumWidth(value->fontMetrics().horizontalAdvance("-9999 Hz") + 8);
        row->addWidget(value);
        auto* zero = new QPushButton("Zero", panel);
        zero->setObjectName("offsetZero");
        zero->setToolTip("Puts the offset back to zero.");
        zero->setAutoDefault(false);
        row->addWidget(zero);
        auto* action = new QWidgetAction(menu);
        action->setDefaultWidget(panel);
        menu->addAction(action);
        button->setMenu(menu);
        boxLayout->addWidget(button);

        auto sync = [button, use, source, on, slider, value, zero] {
            const bool available = use ? use->isEnabled() : source->isEnabled();
            const bool active = use ? use->isChecked() : source->value() != 0;
            button->setEnabled(available);
            button->setChecked(active);
            if (on) {
                const QSignalBlocker block(on);
                on->setChecked(use->isChecked());
            }
            const QSignalBlocker block(slider);
            slider->setValue(source->value());
            slider->setEnabled(!use || use->isChecked());
            zero->setEnabled(slider->isEnabled());
            value->setText(QString("%1%2 Hz").arg(source->value() > 0 ? "+" : "").arg(source->value()));
        };
        QObject::connect(slider, &QSlider::valueChanged, source, &QSlider::setValue);
        QObject::connect(zero, &QPushButton::clicked, source, [source] { source->setValue(0); });
        QObject::connect(source, &QSlider::valueChanged, button, sync);
        if (use) {
            // Sync afterwards as well: the program may refuse (RIT and Split exclude each other) without a second signal.
            QObject::connect(on, &QCheckBox::toggled, use, [use, sync](bool checked) {
                use->setChecked(checked);
                sync();
            });
            QObject::connect(use, &QCheckBox::toggled, button, sync);
        }
        // Clicking a checkable button flips it before its menu opens; put the real state back. The tick also follows connect / disconnect.
        QObject::connect(menu, &QMenu::aboutToShow, button, sync);
        QObject::connect(menu, &QMenu::aboutToHide, button, sync);
        auto* tick = new QTimer(button);
        QObject::connect(tick, &QTimer::timeout, button, sync);
        tick->start(1000);
        sync();
    };
    add("RIT", "RIT", ritCheck, ritCheck ? ritSlider : nullptr);
    add("IF Shift", "IF Shift", nullptr, shiftSlider);
    return box;
}

} // namespace hl2::gui
