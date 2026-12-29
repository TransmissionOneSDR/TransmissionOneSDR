#include "tooltip_catalog.hpp"

#include <QAbstractButton>
#include <QAbstractSlider>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QBoxLayout>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFile>
#include <QTextStream>
#include <QFormLayout>
#include <QGroupBox>
#include <QHash>
#include <QHelpEvent>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QObject>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTabWidget>
#include <QStringList>
#include <QTabBar>
#include <QTextEdit>
#include <QToolTip>

#include <atomic>
#include <cstdlib>

namespace hl2::gui {

// Defined in tooltip_catalog_data.cpp.
const QHash<QString, QString>& TooltipCatalogTable();

namespace {

std::atomic<bool> g_enabled{true};

QString ControlText(QWidget* w) {
    if (auto* button = qobject_cast<QAbstractButton*>(w)) return button->text();
    if (auto* group = qobject_cast<QGroupBox*>(w)) return group->title();
    if (auto* label = qobject_cast<QLabel*>(w)) return label->text();
    return {};
}

bool IsInputControl(QWidget* w) {
    return qobject_cast<QAbstractSpinBox*>(w) || qobject_cast<QComboBox*>(w) || qobject_cast<QAbstractSlider*>(w) ||
           qobject_cast<QLineEdit*>(w) || qobject_cast<QPlainTextEdit*>(w) || qobject_cast<QTextEdit*>(w);
}

// The label of the QFormLayout row that holds `field`, searching nested layouts.
QString FormRowLabel(QLayout* layout, QWidget* field) {
    if (!layout) return {};
    if (auto* form = qobject_cast<QFormLayout*>(layout)) {
        int row = -1;
        QFormLayout::ItemRole role{};
        form->getWidgetPosition(field, &row, &role);
        if (row >= 0 && role == QFormLayout::FieldRole) {
            if (QLayoutItem* item = form->itemAt(row, QFormLayout::LabelRole)) {
                if (auto* label = qobject_cast<QLabel*>(item->widget())) return label->text();
            }
        }
    }
    for (int i = 0; i < layout->count(); ++i) {
        QLayoutItem* item = layout->itemAt(i);
        if (!item) continue;
        if (QLayout* child = item->layout()) {
            const QString found = FormRowLabel(child, field);
            if (!found.isEmpty()) return found;
        }
    }
    return {};
}

// The text of the QLabel that sits immediately before `w` in a box layout ("TX Power: [spin]").
QString PrecedingLabel(QLayout* layout, QWidget* w) {
    auto* box = qobject_cast<QBoxLayout*>(layout);
    if (box) {
        const int index = box->indexOf(w);
        if (index > 0) {
            if (auto* label = qobject_cast<QLabel*>(box->itemAt(index - 1)->widget())) return label->text();
        }
    }
    if (!layout) return {};
    for (int i = 0; i < layout->count(); ++i) {
        if (QLayout* child = layout->itemAt(i) ? layout->itemAt(i)->layout() : nullptr) {
            const QString found = PrecedingLabel(child, w);
            if (!found.isEmpty()) return found;
        }
    }
    return {};
}

// Label text describing an input control: the form-row label, else the label just before it. The control may be
// wrapped in a small container widget (several spin boxes in one row), so ancestors are tried too.
QString LabelFor(QWidget* w) {
    int hops = 0;
    for (QWidget* a = w; a && hops < 5; a = a->parentWidget(), ++hops) {
        QWidget* parent = a->parentWidget();
        if (!parent) break;
        QString text = FormRowLabel(parent->layout(), a);
        if (text.isEmpty()) text = PrecedingLabel(parent->layout(), a);
        if (!NormalizeTooltipKey(text).isEmpty()) return text;
        if (qobject_cast<QGroupBox*>(parent)) { /* keep climbing: a row can sit directly in a group's layout */ }
    }
    return {};
}

// Scopes tried, in order, in front of a control's own text: the row label, every enclosing group box title
// (nearest first) and every enclosing class name ("@ClassName", nearest first).
QStringList ScopesFor(QWidget* w, const QString& rowLabel) {
    QStringList scopes;
    if (!NormalizeTooltipKey(rowLabel).isEmpty()) scopes << rowLabel;
    for (QWidget* p = w->parentWidget(); p; p = p->parentWidget()) {
        if (auto* group = qobject_cast<QGroupBox*>(p)) scopes << group->title();
    }
    // The page of an enclosing tab widget ("tab/FM"), nearest first - lets one label mean different things per tab.
    for (QWidget* p = w; p; p = p->parentWidget()) {
        auto* stack = qobject_cast<QStackedWidget*>(p->parentWidget());
        auto* tabs = stack ? qobject_cast<QTabWidget*>(stack->parentWidget()) : nullptr;
        if (tabs) {
            const int index = stack->indexOf(p);
            if (index >= 0) scopes << QString("tab/") + tabs->tabText(index);
        }
    }
    for (QWidget* p = w; p; p = p->parentWidget()) {
        QString name = QString::fromLatin1(p->metaObject()->className());
        name = name.mid(name.lastIndexOf(':') + 1); // drop the namespace
        scopes << QString("@") + name;
    }
    return scopes;
}

QString Find(const QStringList& scopes, const QString& text) {
    const QString key = NormalizeTooltipKey(text);
    if (key.isEmpty()) return {};
    const auto& table = TooltipCatalogTable();
    for (const QString& scope : scopes) {
        auto it = table.constFind(NormalizeTooltipKey(scope) + "/" + key);
        if (it != table.constEnd()) return it.value();
    }
    auto it = table.constFind(key);
    return it != table.constEnd() ? it.value() : QString();
}

// Catalogue key for a control that has no label or suffix of its own, by kind: scope it with a group, tab or window.
QString TypeKey(QWidget* w) {
    if (qobject_cast<QDoubleSpinBox*>(w)) return "[dspin]";
    if (qobject_cast<QAbstractSpinBox*>(w)) return "[spin]";
    if (qobject_cast<QComboBox*>(w)) return "[combo]";
    if (qobject_cast<QAbstractSlider*>(w)) return "[slider]";
    if (qobject_cast<QLineEdit*>(w)) return "[line]";
    if (qobject_cast<QPlainTextEdit*>(w) || qobject_cast<QTextEdit*>(w)) return "[text]";
    return {};
}

QString SpinSuffix(QWidget* w) {
    if (auto* spin = qobject_cast<QSpinBox*>(w)) return spin->suffix();
    if (auto* dspin = qobject_cast<QDoubleSpinBox*>(w)) return dspin->suffix();
    return {};
}

QString TabTooltip(QTabBar* bar, const QPoint& pos) {
    const int tab = bar->tabAt(pos);
    if (tab < 0) return {};
    return Find({}, "tab/" + bar->tabText(tab));
}

// Plain-text tooltips do not wrap on their own, so break long text at word boundaries (about 64 characters a line).
QString WrapTooltip(const QString& text) {
    constexpr int kWidth = 64;
    QString out;
    int lineLength = 0;
    for (const QString& word : text.split(' ', Qt::SkipEmptyParts)) {
        if (lineLength > 0 && lineLength + 1 + word.size() > kWidth) {
            out += QLatin1Char('\n');
            lineLength = 0;
        } else if (lineLength > 0) {
            out += ' ';
            ++lineLength;
        }
        out += word;
        lineLength += word.size();
    }
    return out;
}

class TooltipFilter : public QObject {
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() != QEvent::ToolTip) return false;
        auto* widget = qobject_cast<QWidget*>(watched);
        if (!widget) return false;
        auto* help = static_cast<QHelpEvent*>(event);

        QString text;
        if (auto* bar = qobject_cast<QTabBar*>(widget)) {
            if (bar->tabToolTip(bar->tabAt(help->pos())).isEmpty()) text = TabTooltip(bar, help->pos());
        } else if (widget->toolTip().isEmpty()) {
            // A widget may keep its tooltip to its upper part (the TX spectrum, whose mouse readout is below).
            const QVariant above = widget->property("tooltipAboveY");
            if (above.isValid() && help->pos().y() >= above.toInt()) return false;
            text = CatalogTooltipFor(widget);
        }
        if (text.isEmpty()) return false;
        if (!g_enabled.load()) return true; // switched off: swallow instead of falling through to a parent's tip
        QToolTip::showText(help->globalPos(), WrapTooltip(text), widget);
        return true;
    }
};

} // namespace

QString CatalogTooltipFor(QWidget* widget) {
    if (!widget) return {};
    // A spin box's or combo box's inner line edit / popup should describe the whole control.
    if (auto* parent = widget->parentWidget()) {
        if (qobject_cast<QAbstractSpinBox*>(parent) || qobject_cast<QComboBox*>(parent)) widget = parent;
    }

    const bool isInput = IsInputControl(widget);
    const bool isButton = qobject_cast<QAbstractButton*>(widget) != nullptr;
    const QString rowLabel = (isInput || isButton) ? LabelFor(widget) : QString();
    const QStringList scopes = ScopesFor(widget, rowLabel);

    QString tip;
    if (isInput) {
        // "Leveler: [x] [ 3 ms decay ] [ 5 top ]" - the spin box's own suffix says which one it is.
        const QString suffix = SpinSuffix(widget);
        if (!suffix.isEmpty()) tip = Find(scopes, suffix);
        if (tip.isEmpty()) tip = Find(scopes, rowLabel);
        if (tip.isEmpty() && !widget->accessibleName().isEmpty()) tip = Find(scopes, widget->accessibleName());
        if (tip.isEmpty()) {
            if (auto* line = qobject_cast<QLineEdit*>(widget)) tip = Find(scopes, line->placeholderText());
        }
        if (tip.isEmpty()) tip = Find(scopes, TypeKey(widget));
    } else {
        const QString text = ControlText(widget);
        if (!NormalizeTooltipKey(text).isEmpty()) {
            tip = Find(scopes, text);
        } else if (isButton) {
            // A check box with no text of its own switches the row it is in on or off.
            tip = Find(scopes, "[on]");
            if (tip.isEmpty()) tip = Find(scopes, rowLabel);
        }
    }
    if (tip.isEmpty()) {
        // One use of a class may need its own text (the "tooltipKey" property).
        const QString own = widget->property("tooltipKey").toString();
        QString cls = QString::fromLatin1(widget->metaObject()->className());
        tip = Find({}, own.isEmpty() ? QString("@") + cls.mid(cls.lastIndexOf(':') + 1) : own);
    }
    return tip;
}


QString WrappedCatalogTooltipFor(QWidget* widget) { return WrapTooltip(CatalogTooltipFor(widget)); }

int WriteTooltipAudit(const QString& outputPath) {
    QFile file(outputPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) return -1;
    QTextStream out(&file);
    // Beside the list of controls without a tooltip: what each of the others shows, to find a text on the wrong control.
    QFile shownFile(outputPath + ".shown.txt");
    if (!shownFile.open(QIODevice::WriteOnly | QIODevice::Text)) return -1;
    QTextStream shown(&shownFile);
    int listed = 0;
    for (QWidget* w : QApplication::allWidgets()) {
        const QString objectName = w->objectName();
        if (objectName.startsWith("qt_")) continue;
        const bool isButton = qobject_cast<QAbstractButton*>(w) != nullptr;
        const bool isGroup = qobject_cast<QGroupBox*>(w) != nullptr;
        const bool isInput = IsInputControl(w);
        if (!isButton && !isGroup && !isInput) continue;
        if (auto* parent = w->parentWidget()) {
            if (qobject_cast<QAbstractSpinBox*>(parent) || qobject_cast<QComboBox*>(parent)) continue; // inner parts
            if (qobject_cast<QTabBar*>(parent) || parent->inherits("QMenu") || parent->inherits("QComboBoxPrivateContainer")) continue;
        }
        if (!w->toolTip().isEmpty() || !CatalogTooltipFor(w).isEmpty()) {
            shown << QString::fromLatin1(w->window()->metaObject()->className()) << " | " << QString::fromLatin1(w->metaObject()->className())
                  << " | text=" << ControlText(w).simplified() << " | row=" << LabelFor(w).simplified() << " | suffix=" << SpinSuffix(w)
                  << " | access=" << w->accessibleName() << " | scopes=" << ScopesFor(w, LabelFor(w)).filter(QRegularExpression("^[^@]")).join(" > ")
                  << " | " << (w->toolTip().isEmpty() ? "catalogue: " + CatalogTooltipFor(w) : "own: " + w->toolTip().simplified()) << '\n';
            continue;
        }
        QString label = LabelFor(w);
        QString text = ControlText(w);
        const QString suffix = SpinSuffix(w);
        // What sits next to the control (so an unnamed spin box can be told apart): the closest label to its left on the same
        // line, else the closest one above it, and the nearest two ancestors with a name or title.
        QString nearLabel;
        {
            const QPoint here = w->mapTo(w->window(), QPoint(0, 0));
            int best = 1 << 30;
            for (QLabel* other : w->window()->findChildren<QLabel*>()) {
                if (!other->isVisible() || other->text().trimmed().isEmpty() || other->text().size() > 60) continue;
                const QPoint at = other->mapTo(w->window(), QPoint(0, 0));
                const int dy = std::abs((at.y() + other->height() / 2) - (here.y() + w->height() / 2));
                const int dx = here.x() - (at.x() + other->width());
                int score = -1;
                if (dy < 14 && dx >= -4 && dx < 400) score = dx;                                   // to the left, same line
                else if (here.y() - (at.y() + other->height()) >= -4 && here.y() - (at.y() + other->height()) < 40 &&
                         std::abs(at.x() - here.x()) < 120) score = 1000 + (here.y() - at.y());   // just above
                if (score >= 0 && score < best) { best = score; nearLabel = other->text().simplified(); }
            }
        }
        QString siblings;
        if (QWidget* parent = w->parentWidget()) {
            int n = 0;
            for (QLabel* other : parent->findChildren<QLabel*>(QString(), Qt::FindDirectChildrenOnly)) {
                if (n++ < 4 && !other->text().trimmed().isEmpty()) siblings += " [" + other->text().simplified().left(30) + "]";
            }
            for (QWidget* p = parent; p; p = p->parentWidget()) {
                siblings += " ^" + QString::fromLatin1(p->metaObject()->className()).mid(QString::fromLatin1(p->metaObject()->className()).lastIndexOf(':') + 1);
                if (!p->objectName().isEmpty()) siblings += "#" + p->objectName();
                if (siblings.size() > 260) break;
            }
        }
        QString ancestors;
        {
            int found = 0;
            for (QWidget* p = w->parentWidget(); p && found < 2; p = p->parentWidget()) {
                if (auto* group = qobject_cast<QGroupBox*>(p)) { ancestors += " <" + group->title() + ">"; ++found; }
                else if (!p->objectName().isEmpty() && !p->objectName().startsWith("qt_")) { ancestors += " <#" + p->objectName() + ">"; ++found; }
            }
        }
        // Hidden by the program itself (not merely on a tab that is not the current one): never on screen, so no tooltip is needed.
        bool kept = false;
        for (QWidget* p = w; p && !p->isWindow(); p = p->parentWidget()) {
            if (p->testAttribute(Qt::WA_WState_ExplicitShowHide) && p->testAttribute(Qt::WA_WState_Hidden) &&
                !qobject_cast<QStackedWidget*>(p->parentWidget())) {
                kept = true;
                break;
            }
        }
        QWidget* top = w->window();
        out << (kept ? "HIDDEN " : "") << QString::fromLatin1(top->metaObject()->className()) << " | " << QString::fromLatin1(w->metaObject()->className())
            << " | text=" << text << " | row=" << label << " | suffix=" << suffix << " | name=" << objectName
            << " | scopes=" << ScopesFor(w, label).filter(QRegularExpression("^[^@]")).join(" > ")
            << " | near=" << nearLabel << " | in=" << ancestors << " | sib=" << siblings << " | geom=" << w->x() << "," << w->y() << "\n";
        ++listed;
    }
    return listed;
}

void SetTooltipCatalogEnabled(bool enabled) { g_enabled.store(enabled); }

bool TooltipCatalogEnabled() { return g_enabled.load(); }

void InstallTooltipCatalog(QApplication* app) {
    if (!app) return;
    app->installEventFilter(new TooltipFilter(app));
}

} // namespace hl2::gui
