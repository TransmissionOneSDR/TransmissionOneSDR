#include "accessibility_auto_namer.hpp"

#include <QAbstractButton>
#include <QAbstractSlider>
#include <QAbstractSpinBox>
#include <QAccessible>
#include <QAccessibleWidget>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QEvent>
#include <QLineEdit>

#include "accessibility_names.hpp"
#include "hl2/translate/announcement.hpp"
#include "tooltip_catalog.hpp"
#include "vfo_display.hpp"

namespace hl2::gui {

namespace {

// The frequency readout is painted by hand, so the screen reader would find nothing to say: give it a name and a value.
class VfoAccessible final : public QAccessibleWidget {
public:
    explicit VfoAccessible(QWidget* widget) : QAccessibleWidget(widget, QAccessible::StaticText) {}
    QString text(QAccessible::Text t) const override {
        auto* vfo = qobject_cast<VfoDisplayWidget*>(widget());
        if (t == QAccessible::Name) {
            const QString name = widget()->accessibleName();
            return name.isEmpty() ? QString("Receiver frequency") : name;
        }
        if (t == QAccessible::Value && vfo) {
            return QString::fromStdString(hl2::translate::SpokenFrequency(vfo->FrequencyHz() / 1'000'000.0));
        }
        return QAccessibleWidget::text(t);
    }
};

QAccessibleInterface* Factory(const QString& className, QObject* object) {
    if (object && object->isWidgetType() && className == QLatin1String("hl2::gui::VfoDisplayWidget")) {
        return new VfoAccessible(static_cast<QWidget*>(object));
    }
    return nullptr;
}

QString KindOf(QWidget* w) {
    if (qobject_cast<QCheckBox*>(w)) return "Check box";
    if (qobject_cast<QAbstractButton*>(w)) return "Button";
    if (qobject_cast<QComboBox*>(w)) return "Selection list";
    if (qobject_cast<QAbstractSpinBox*>(w)) return "Number box";
    if (qobject_cast<QAbstractSlider*>(w)) return "Slider";
    if (qobject_cast<QLineEdit*>(w)) return "Text box";
    return {};
}

void NameWidget(QWidget* w) {
    if (!w || !w->accessibleName().isEmpty()) return;
    if (w->objectName().startsWith("qt_")) return;          // the insides of Qt's own compound controls
    const QString kind = KindOf(w);
    if (kind.isEmpty()) return;
    QAccessibleInterface* iface = QAccessible::queryAccessibleInterface(w);
    if (iface && !iface->text(QAccessible::Name).isEmpty()) return;   // Qt already found a name (button text, a label beside it...)
    w->setAccessibleName(SuggestAccessibleName(CatalogTooltipFor(w), w->toolTip(), w->objectName(), kind));
}

void NameEverything() {
    for (QWidget* w : QApplication::allWidgets()) NameWidget(w);
}

class Namer final : public QObject, public QAccessible::ActivationObserver {
public:
    explicit Namer(QObject* parent) : QObject(parent) { QAccessible::installActivationObserver(this); }
    ~Namer() override { QAccessible::removeActivationObserver(this); }
    void accessibilityActiveChanged(bool active) override {
        if (active) NameEverything();   // a screen reader has just connected: name what is already on screen
    }
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::Show && QAccessible::isActive() && watched->isWidgetType()) NameWidget(static_cast<QWidget*>(watched));
        return false;
    }
};

} // namespace

void InstallAccessibilitySupport(QApplication* app) {
    QAccessible::installFactory(&Factory);
    auto* namer = new Namer(app);
    app->installEventFilter(namer);
    if (QAccessible::isActive()) NameEverything();
}

} // namespace hl2::gui
