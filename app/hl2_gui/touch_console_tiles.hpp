#pragma once

// The touch console's building blocks: a finger-sized tile and a titled panel.
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <QWidget>

namespace hl2::gui {

inline QPushButton* MakeTile(const QString& text, QWidget* parent, bool checkable = false) {
    auto* button = new QPushButton(text, parent);
    button->setCheckable(checkable);
    button->setAutoDefault(false);
    button->setFocusPolicy(Qt::NoFocus); // a finger never needs keyboard focus, and it would draw a focus ring on the tile
    button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    return button;
}

// A titled group. `body` receives the widget the group's tiles go into.
inline QWidget* MakePanel(const QString& caption, QWidget* parent, QWidget** body, QLabel** captionLabel = nullptr) {
    auto* panel = new QWidget(parent);
    auto* layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);
    if (!caption.isEmpty()) {
        auto* label = new QLabel(caption, panel);
        label->setObjectName("tcCaption");
        label->setProperty("heading", true);
        layout->addWidget(label);
        if (captionLabel) *captionLabel = label;
    }
    *body = new QWidget(panel);
    layout->addWidget(*body, 1);
    return panel;
}

} // namespace hl2::gui
