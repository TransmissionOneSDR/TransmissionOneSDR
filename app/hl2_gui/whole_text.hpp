#pragma once

#include <QEvent>
#include <QLabel>

namespace hl2::gui {

// A wrapped note in a crowded page is given less height than its lines need, which slices the top and bottom lines. This makes the
// label ask for the height its text takes at the width it has been given.
class WholeText : public QObject {
public:
    static void Keep(QLabel* label) {
        label->setWordWrap(true);
        label->installEventFilter(new WholeText(label));
    }

protected:
    bool eventFilter(QObject* object, QEvent* event) override {
        if (event->type() == QEvent::Resize) {
            auto* label = static_cast<QLabel*>(object);
            label->setMinimumHeight(0);   // otherwise heightForWidth never gives less than the last answer
            const int wanted = label->heightForWidth(label->width());
            if (wanted > 0) label->setMinimumHeight(wanted);
        }
        return false;
    }

private:
    using QObject::QObject;
};

} // namespace hl2::gui
