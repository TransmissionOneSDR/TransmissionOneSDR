#include "window_options_menu.hpp"

#include <algorithm>

#include <QAbstractItemView>
#include <QAction>
#include <QActionGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QEvent>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLayout>
#include <QMenu>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QTimer>
#include <QWidget>

namespace hl2::gui {
namespace {

constexpr const char* kKeepOut = "noOptionsMenu";
constexpr const char* kHudKey = "optionsMenuHudKey";
constexpr const char* kMenuOnly = "optionsMenuOnly";
constexpr int kMaxChoices = 40;     // a longer list (countries, fonts) is easier to use in the window itself
constexpr int kMaxOwnControls = 30;

std::function<void(const SettingsLink&)>& SettingsOpener() {
    static std::function<void(const SettingsLink&)> opener;
    return opener;
}

std::function<QString(QWidget*)>& TooltipSource() {
    static std::function<QString(QWidget*)> source;
    return source;
}

// The tooltip of the control a menu item works: its own, else the catalogue's, so each is written once.
QString ControlTip(QWidget* control) {
    if (!control->toolTip().isEmpty()) return control->toolTip();
    return TooltipSource() ? TooltipSource()(control) : QString();
}

WindowHudHooks& HudHooks() {
    static WindowHudHooks hooks;
    return hooks;
}

// "Change to a HUD" over either spectrum, for a window that has a HUD showing the same thing.
void AddHudChoices(QMenu& menu, QWidget* target) {
    const QString key = target->property(kHudKey).toString();
    if (key.isEmpty() || !HudHooks().change) return;
    menu.addSeparator();
    for (int rx = 1; rx <= 2; ++rx) {
        const bool there = !HudHooks().available || HudHooks().available(rx);
        QAction* action = menu.addAction(QStringLiteral("Change to a HUD over the RX%1 spectrum").arg(rx) +
                                         (there ? QString() : QStringLiteral(" (RX%1 is not on screen)").arg(rx)));
        action->setEnabled(there);
        SetMenuItemTooltip(menu, action, QStringLiteral("Shows the same thing as a see-through panel on the RX%1 spectrum, in place of this window.").arg(rx));
        // Later: changing may close or move the very window this menu was opened on.
        QObject::connect(action, &QAction::triggered, &menu, [p = QPointer<QWidget>(target), key, rx] {
            if (!p) return;
            QTimer::singleShot(0, p.data(), [p, key, rx] {
                if (p && HudHooks().change) HudHooks().change(p.data(), key, rx);
            });
        });
    }
}

// Menu text from a widget's text: no mnemonic marks, no trailing colon; "&" doubled again for the menu.
QString Clean(QString text) {
    static const QRegularExpression mnemonic(QStringLiteral("&(?!&)"));
    text.replace(QStringLiteral("&&"), QStringLiteral("\x01"));
    text.remove(mnemonic);
    text.replace(QChar(1), QLatin1Char('&'));
    text = text.simplified();
    while (text.endsWith(QLatin1Char(':'))) text.chop(1);
    return text;
}
QString MenuText(const QString& text) {
    QString escaped = text.size() > 70 ? text.left(67) + QStringLiteral("...") : text;
    return escaped.replace(QStringLiteral("&"), QStringLiteral("&&"));
}

// The title of the nearest titled group box between the control and the root, if any.
QString GroupTitle(const QWidget* control, const QWidget* root) {
    for (const QWidget* w = control->parentWidget(); w; w = w->parentWidget()) {
        if (const auto* box = qobject_cast<const QGroupBox*>(w); box && !box->title().isEmpty()) return Clean(box->title());
        if (w == root) break;
    }
    return {};
}

// The label just before `control` in the layout that holds it (a form row's label, or the label to its left / above).
QString LabelBefore(const QWidget* control, QLayout* layout) {
    if (!layout) return {};
    if (auto* form = qobject_cast<QFormLayout*>(layout)) {
        if (auto* label = qobject_cast<QLabel*>(form->labelForField(const_cast<QWidget*>(control)))) return Clean(label->text());
    }
    QString last;
    for (int i = 0; i < layout->count(); ++i) {
        QLayoutItem* item = layout->itemAt(i);
        if (item->widget() == control) return last;
        if (auto* label = qobject_cast<QLabel*>(item->widget())) last = Clean(label->text());
        else last.clear();
        if (item->layout()) {
            const QString inner = LabelBefore(control, item->layout());
            if (!inner.isEmpty()) return inner;
        }
    }
    return {};
}

QString ComboName(const QComboBox* combo, const QWidget* root) {
    if (const QWidget* parent = combo->parentWidget()) {
        for (const QLabel* label : parent->findChildren<QLabel*>(Qt::FindDirectChildrenOnly)) {
            if (label->buddy() == combo) return Clean(label->text());
        }
        const QString before = LabelBefore(combo, parent->layout());
        if (!before.isEmpty() && before.size() <= 50) return before;
    }
    // ("Selection list" is only the screen-reader fallback for a drop-down nothing else names: it says nothing in a menu.)
    if (!combo->accessibleName().isEmpty() && combo->accessibleName() != QLatin1String("Selection list")) return Clean(combo->accessibleName());
    const QString tip = combo->toolTip().section(QLatin1Char('.'), 0, 0);
    if (!tip.isEmpty() && tip.size() <= 50 && !tip.startsWith(QLatin1Char('<'))) return Clean(tip);
    const QString group = GroupTitle(combo, root);
    return group.isEmpty() ? QStringLiteral("Choice (now: %1)").arg(combo->currentText()) : group;
}

// Whether a control belongs to this root: not in another window, a table cell or a part marked to be left out.
bool Belongs(const QWidget* control, const QWidget* root, bool mustShow) {
    if (mustShow) {
        // A control moved into the menu is hidden on purpose: it is offered while the part of the window that held it is showing.
        const QWidget* shown = control->property(kMenuOnly).toBool() ? control->parentWidget() : control;
        if (shown && shown != root && !shown->isVisibleTo(root)) return false;
    }
    for (const QWidget* w = control; w; w = w->parentWidget()) {
        if (w->property(kKeepOut).toBool()) return false;
        if (w == root) return true;
        if (w->isWindow() || qobject_cast<const QAbstractItemView*>(w)) return false;
    }
    return false;
}

// Picks a line of a drop-down as the user would.
void Choose(const QPointer<QComboBox>& p, int i, const QString& text) {
    if (!p || !p->isEnabled() || i >= p->count() || p->itemText(i) != text) return;   // the list changed while the menu was open
    p->setCurrentIndex(i);
    emit p->activated(i);   // some windows act on the user's choice only
    if (p) emit p->textActivated(text);
}

// One action (tick box, tickable group) or submenu (drop-down) that works the control. Returns false when this kind is not offered.
bool AddControl(QMenu& menu, QWidget* control, QString name) {
    if (auto* check = qobject_cast<QCheckBox*>(control)) {
        if (name.isEmpty()) name = Clean(check->text());
        if (name.isEmpty()) name = Clean(check->accessibleName());
        if (name.isEmpty()) return false;
        QAction* action = menu.addAction(MenuText(name));
        action->setCheckable(true);
        action->setChecked(check->isChecked());
        action->setEnabled(check->isEnabled());
        SetMenuItemTooltip(menu, action, ControlTip(check));
        QObject::connect(action, &QAction::triggered, &menu, [p = QPointer<QCheckBox>(check)] {
            if (p && p->isEnabled()) p->click();   // exactly what a mouse click does
        });
        return true;
    }
    if (auto* box = qobject_cast<QGroupBox*>(control)) {
        if (!box->isCheckable() || box->title().isEmpty()) return false;
        QAction* action = menu.addAction(MenuText(name.isEmpty() ? Clean(box->title()) : name));
        action->setCheckable(true);
        action->setChecked(box->isChecked());
        action->setEnabled(box->isEnabled());
        SetMenuItemTooltip(menu, action, ControlTip(box));
        QObject::connect(action, &QAction::triggered, &menu, [p = QPointer<QGroupBox>(box)](bool on) {
            if (p && p->isEnabled()) p->setChecked(on);
        });
        return true;
    }
    if (auto* combo = qobject_cast<QComboBox*>(control)) {
        if (combo->isEditable() || combo->count() < 2 || combo->count() > kMaxChoices || name.isEmpty()) return false;
        QMenu* sub = menu.addMenu(MenuText(name));
        sub->setEnabled(combo->isEnabled());
        SetMenuItemTooltip(menu, sub->menuAction(), ControlTip(combo));
        auto* group = new QActionGroup(sub);
        for (int i = 0; i < combo->count(); ++i) {
            if (combo->itemText(i).isEmpty()) continue;   // separators
            QAction* action = sub->addAction(MenuText(combo->itemText(i)));
            action->setCheckable(true);
            action->setChecked(i == combo->currentIndex());
            group->addAction(action);
            QObject::connect(action, &QAction::triggered, sub, [p = QPointer<QComboBox>(combo), i, text = combo->itemText(i)] { Choose(p, i, text); });
        }
        return true;
    }
    if (auto* button = qobject_cast<QPushButton*>(control)) {
        if (name.isEmpty()) name = Clean(button->text());
        if (name.isEmpty()) return false;
        QAction* action = menu.addAction(MenuText(name));
        action->setCheckable(button->isCheckable());
        action->setChecked(button->isChecked());
        action->setEnabled(button->isEnabled());
        SetMenuItemTooltip(menu, action, ControlTip(button));
        QObject::connect(action, &QAction::triggered, &menu, [p = QPointer<QPushButton>(button)] {
            if (p && p->isEnabled()) p->click();
        });
        return true;
    }
    return false;
}

void AddOwnControls(QMenu& menu, QWidget* root, const WindowOptionsSpec& spec) {
    int added = 0;
    QString heading;
    // findChildren goes in creation order, which follows the window's layout closely.
    for (QWidget* control : root->findChildren<QWidget*>()) {
        if (added >= kMaxOwnControls) break;
        const auto* check = qobject_cast<QCheckBox*>(control);
        const auto* combo = qobject_cast<QComboBox*>(control);
        const auto* box = qobject_cast<QGroupBox*>(control);
        // Buttons stay in their window unless one was moved into the menu on purpose.
        const bool movedButton = qobject_cast<QPushButton*>(control) && control->property(kMenuOnly).toBool();
        if (!check && !combo && !(box && box->isCheckable()) && !movedButton) continue;
        if (!Belongs(control, root, true)) continue;
        if (!spec.onlyTexts.empty() &&
            !(check && std::find(spec.onlyTexts.begin(), spec.onlyTexts.end(), Clean(check->text())) != spec.onlyTexts.end()))
            continue;
        const QString group = GroupTitle(control, root);
        QString name = control->property("optionsMenuText").toString();   // a control may say what it is called in a menu
        if (!name.isEmpty()) {
        } else if (combo) {
            name = ComboName(combo, root);
        } else if (check) {
            name = Clean(check->text());
            // "Enable" on its own says nothing in a menu: say what it enables.
            if (!group.isEmpty() && (name == "Enable" || name == "On" || name == "Apply")) name = group + ": " + name;
        }
        const int before = menu.actions().size();
        if (!group.isEmpty() && group != heading && !(box && box->isCheckable())) menu.addSection(MenuText(group));
        if (AddControl(menu, control, name)) {
            ++added;
            heading = group;
        } else {
            while (menu.actions().size() > before) menu.removeAction(menu.actions().constLast());   // the heading with nothing under it
        }
    }
}

// The choices of a drop-down as ticked lines of the menu itself.
void AddShownChoices(QMenu& menu, const QString& heading, QComboBox* combo) {
    menu.addSection(MenuText(heading));
    auto* group = new QActionGroup(&menu);
    for (int i = 0; i < combo->count(); ++i) {
        if (combo->itemText(i).isEmpty()) continue;
        QAction* action = menu.addAction(MenuText(combo->itemText(i)));
        action->setCheckable(true);
        action->setChecked(i == combo->currentIndex());
        action->setEnabled(combo->isEnabled());
        group->addAction(action);
        QObject::connect(action, &QAction::triggered, &menu, [p = QPointer<QComboBox>(combo), i, text = combo->itemText(i)] { Choose(p, i, text); });
    }
}

class OptionsMenuFilter : public QObject {
public:
    OptionsMenuFilter(QWidget* target, WindowOptionsSpec spec) : QObject(target), _target(target), _spec(std::move(spec)) {}

    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched != _target || event->type() != QEvent::ContextMenu) return QObject::eventFilter(watched, event);
        // No parent: some of these windows are see-through or have style sheets that would carry over to the menu.
        auto* menu = new QMenu();
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->setStyleSheet(_target->window()->styleSheet());
        FillWindowOptionsMenu(*menu, _target, _spec);
        if (menu->isEmpty()) {
            delete menu;
            return QObject::eventFilter(watched, event);
        }
        menu->popup(static_cast<QContextMenuEvent*>(event)->globalPos());
        event->accept();
        return true;
    }

private:
    QWidget* _target;
    WindowOptionsSpec _spec;
};

} // namespace

void EnableWindowOptionsMenu(QWidget* target, WindowOptionsSpec spec) {
    if (target) target->installEventFilter(new OptionsMenuFilter(target, std::move(spec)));
}

void SetWindowOptionsSettingsOpener(std::function<void(const SettingsLink&)> open) { SettingsOpener() = std::move(open); }

void AddSettingsLinkAction(QMenu& menu, const SettingsLink& link) {
    if (!SettingsOpener()) return;
    QAction* action = menu.addAction(MenuText(link.label));
    SetMenuItemTooltip(menu, action, QStringLiteral("Opens Settings at %1.").arg(link.tabs.join(QStringLiteral(" > "))));
    QObject::connect(action, &QAction::triggered, &menu, [link] { if (SettingsOpener()) SettingsOpener()(link); });
}

void SetWindowOptionsTooltipSource(std::function<QString(QWidget*)> source) { TooltipSource() = std::move(source); }

void SetMenuItemTooltip(QMenu& menu, QAction* action, const QString& text) {
    if (!action || text.isEmpty()) return;
    action->setToolTip(text);
    menu.setToolTipsVisible(true);
}

void SetWindowOptionsHudHooks(WindowHudHooks hooks) { HudHooks() = std::move(hooks); }

void OfferHudInOptionsMenu(QWidget* target, const QString& key) {
    if (target) target->setProperty(kHudKey, key);
}

void KeepOutOfOptionsMenu(QWidget* widget) {
    if (widget) widget->setProperty(kKeepOut, true);
}

void MoveToOptionsMenu(QWidget* control) {
    if (!control) return;
    control->setProperty(kMenuOnly, true);
    control->hide();
}

void FillWindowOptionsMenu(QMenu& menu, QWidget* target, const WindowOptionsSpec& spec) {
    if (spec.extra) spec.extra(menu);
    for (const auto& [heading, lookup] : spec.shownChoices) {
        if (auto* combo = qobject_cast<QComboBox*>(lookup ? lookup() : nullptr)) AddShownChoices(menu, heading, combo);
    }
    if (spec.ownControls) AddOwnControls(menu, target, spec);
    if (!spec.settingsControls.empty()) {
        menu.addSeparator();
        for (const auto& [title, lookup] : spec.settingsControls) {
            QWidget* control = lookup ? lookup() : nullptr;
            if (control) AddControl(menu, control, title);
        }
    }
    AddHudChoices(menu, target);
    menu.addSeparator();
    for (const SettingsLink& link : spec.settingsLinks) AddSettingsLinkAction(menu, link);
    if (spec.closable) {
        QAction* close = menu.addAction("Close this window");
        SetMenuItemTooltip(menu, close, QStringLiteral("Closes this window. Your settings are kept."));
        QObject::connect(close, &QAction::triggered, &menu, [p = QPointer<QWidget>(target)] { if (p) p->window()->close(); });
    }
}

} // namespace hl2::gui
