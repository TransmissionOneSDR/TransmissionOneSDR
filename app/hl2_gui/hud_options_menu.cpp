#include "hud_options_menu.hpp"

#include <algorithm>
#include <utility>
#include <vector>

#include <QAction>
#include <QActionGroup>
#include <QMenu>
#include <QSettings>
#include <QVariant>

#include "meter_widget.hpp"
#include "window_options_menu.hpp"

namespace hl2::gui {
namespace {

using Choices = std::vector<std::pair<QString, QVariant>>;

// Number choices with the current value added in its place when it is not one of the presets (it was set with a slider or spin box).
Choices NumberChoices(std::vector<int> values, int current, const QString& suffix) {
    if (std::find(values.begin(), values.end(), current) == values.end()) values.push_back(current);
    std::sort(values.begin(), values.end());
    Choices choices;
    for (const int v : values) choices.push_back({QString::number(v) + suffix, v});
    return choices;
}

} // namespace

void FillHudOptionsMenu(QMenu& menu, const QString& groupId, const CustomMeterGroupDisplay& display, const QStringList& meterStyles,
                        const HudOptionsMenuHooks& hooks, const HudOptionsMenuContent& content) {
    const bool hud = display.mode != 0;
    const auto changed = hooks.changed;
    const auto write = [groupId, changed](const char* key, const QVariant& value) {
        QSettings().setValue(QString("customMeters/%1/%2").arg(QString::fromLatin1(key), groupId), value);
        if (qstrcmp(key, "groupSize") == 0) QSettings().remove("customMeters/groupOwnScale/" + groupId);
        if (changed) changed();
    };

    // A submenu where exactly one choice is ticked.
    const auto pick = [&menu, write](const QString& title, const char* key, const Choices& choices, const QVariant& current) {
        QMenu* sub = menu.addMenu(title);
        sub->setObjectName(QString::fromLatin1(key));
        auto* group = new QActionGroup(sub);
        for (const auto& [text, value] : choices) {
            QAction* action = sub->addAction(text);
            action->setCheckable(true);
            action->setChecked(value == current);
            group->addAction(action);
            QObject::connect(action, &QAction::triggered, sub, [write, key, value] { write(key, value); });
        }
    };
    const auto tick = [&menu, write](const QString& text, const char* key, bool checked) {
        QAction* action = menu.addAction(text);
        action->setObjectName(QString::fromLatin1(key));
        action->setCheckable(true);
        action->setChecked(checked);
        QObject::connect(action, &QAction::triggered, &menu, [write, key](bool on) { write(key, on); });
    };

    if (!hud) {   // the change most wanted from a window, without going through "Show as"
        for (int rx = 1; rx <= 2; ++rx) {
            QAction* action = menu.addAction(QStringLiteral("Change to a HUD over the RX%1 spectrum").arg(rx));
            QObject::connect(action, &QAction::triggered, &menu, [write, rx] { write("groupMode", rx); });
        }
        menu.addSeparator();
    }

    pick("Show as", "groupMode",
         {{"Own window", 0}, {"HUD over RX1 spectrum", 1}, {"HUD over RX2 spectrum", 2}, {"Inside the RX Meters window", 3},
          {"Inside the TX Meters window", 4}},
         display.dock != 0 ? display.dock + 2 : display.mode);
    pick("Show when", "groupShowWhen", {{"Always", 0}, {"Only while transmitting", 1}, {"Only while receiving", 2}}, display.showWhen);
    menu.addSeparator();

    if (content.meterOptions) {
        Choices styles{{"App meter style", QString()}};
        for (const QString& s : meterStyles) styles.push_back({s, s});
        pick("Meter style", "groupStyle", styles, display.meterStyle);
    }
    if (hud) {   // dragged to size with the grip in its corner: the menu only puts it back
        QAction* reset = menu.addAction("Reset size");
        reset->setToolTip("<qt>Puts this HUD back to its usual size. To change its size, drag the grip in its bottom-right corner.</qt>");
        menu.setToolTipsVisible(true);
        QObject::connect(reset, &QAction::triggered, &menu, [h = hooks.resetSize] { if (h) h(); });
    } else {
        pick("Size", "groupSize", NumberChoices({75, 100, 125, 150, 200, 250, 300}, display.sizePercent, " %"), display.sizePercent);
    }
    if (content.textOptions) {
        QAction* font = menu.addAction("Choose font...");
        QObject::connect(font, &QAction::triggered, &menu, [h = hooks.chooseFont] { if (h) h(); });
    }
    menu.addSeparator();

    if (hud) {
        pick("Opacity", "groupOpacity", NumberChoices({20, 35, 50, 65, 75, 85, 100}, display.opacityPercent, " %"), display.opacityPercent);
        pick("Backing", "groupBacking", NumberChoices({0, 20, 35, 50, 65, 80}, display.backingPercent, " %"), display.backingPercent);
        tick("Lock position", "groupLockPosition", display.lockPosition);
        tick("Lock items", "groupLockItems", display.lockItems);
        tick("Free on desktop", "groupFreeDesktop", display.freeDesktop);
        tick("On top of all programs", "groupTopMost", display.onTopOfAll);
        // Once this is on, the mouse goes through the HUD, so this menu cannot be opened on it again: say where to switch it off.
        tick("Click through (turn off again in Settings)", "groupClickThrough", display.clickThrough);
        menu.addSeparator();
    }

    QAction* hide = menu.addAction("Hide this window");
    QObject::connect(hide, &QAction::triggered, &menu, [h = hooks.hideWindow] { if (h) h(); });
    for (const SettingsLink& link : content.links) AddSettingsLinkAction(menu, link);
    QAction* all = menu.addAction(hud ? "This HUD's settings..." : "This window's settings...");
    all->setToolTip(QStringLiteral("<qt>Opens Settings at Display &gt; Custom Meters, with this one chosen and its appearance shown.</qt>"));
    menu.setToolTipsVisible(true);
    QObject::connect(all, &QAction::triggered, &menu, [h = hooks.allOptions] { if (h) h(); });
}

void ApplyFreeDesktopDefault(QSettings& settings) {
    const QString done = QStringLiteral("customMeters/freeDesktopIsDefault");
    if (settings.value(done, false).toBool()) return;
    // Settings > Custom Meters saved "off" for any HUD whose settings were touched, whether or not this box ever was.
    settings.beginGroup(QStringLiteral("customMeters/groupFreeDesktop"));
    const QStringList keys = settings.childKeys();
    for (const QString& key : keys) {
        if (!settings.value(key).toBool()) settings.remove(key);
    }
    settings.endGroup();
    settings.setValue(done, true);
}

void InsertHudEqLookChoices(QMenu& menu, const QString& heading, const QStringList& lookNames, int look, bool gradient, bool animate,
                            const std::function<void(int, bool, bool)>& chosen, bool lowPower) {
    QAction* before = menu.actions().isEmpty() ? nullptr : menu.actions().constFirst();
    menu.insertSection(before, heading);
    auto* group = new QActionGroup(&menu);
    const auto add = [&menu, before](const QString& text, bool checked) {
        auto* action = new QAction(text, &menu);
        action->setCheckable(true);
        action->setChecked(checked);
        menu.insertAction(before, action);
        return action;
    };
    for (int i = 0; i < lookNames.size(); ++i) {
        QAction* action = add(lookNames[i], i == look);
        group->addAction(action);
        QObject::connect(action, &QAction::triggered, &menu, [chosen, i, gradient, animate] { chosen(i, gradient, animate); });
    }
    QAction* fills = add("Gradient fills", gradient);
    QObject::connect(fills, &QAction::triggered, &menu, [chosen, look, animate](bool on) { chosen(look, on, animate); });
    QAction* moving = add(lowPower ? "Animate (stopped: Low power mode is on)" : "Animate", animate && !lowPower);
    moving->setEnabled(!lowPower);
    QObject::connect(moving, &QAction::triggered, &menu, [chosen, look, gradient](bool on) { chosen(look, gradient, on); });
    menu.insertSection(before, "This HUD");
}

void InsertHudVoiceKeyerChoices(QMenu& menu, int columns, int armSecs, bool requireArm, const std::function<void(int, int)>& chosen,
                                const std::function<void()>& openWindow) {
    QAction* before = menu.actions().isEmpty() ? nullptr : menu.actions().constFirst();
    menu.insertSection(before, "Voice keyer");
    const auto choose = [&menu, before](const QString& title, const Choices& choices, int current, const std::function<void(int)>& picked) {
        auto* sub = new QMenu(title, &menu);
        menu.insertMenu(before, sub);
        auto* group = new QActionGroup(sub);
        for (const auto& [text, value] : choices) {
            QAction* action = sub->addAction(text);
            action->setCheckable(true);
            action->setChecked(value.toInt() == current);
            group->addAction(action);
            QObject::connect(action, &QAction::triggered, sub, [picked, v = value.toInt()] { picked(v); });
        }
    };
    choose("Button columns", NumberChoices({1, 2, 3, 4, 5, 6}, columns, QString()), columns, [chosen, armSecs](int v) { chosen(v, armSecs); });
    if (requireArm)
        choose("Arm stays on for", NumberChoices({5, 10, 15, 20, 30, 60}, armSecs, " s"), armSecs, [chosen, columns](int v) { chosen(columns, v); });
    auto* open = new QAction("Open the Voice Keyer window", &menu);
    menu.insertAction(before, open);
    QObject::connect(open, &QAction::triggered, &menu, [openWindow] { if (openWindow) openWindow(); });
    menu.insertSection(before, "This HUD");
}

void InsertHudAntennaChoices(QMenu& menu, int columns, bool showAuto, bool showWifi, const std::function<void(int, bool, bool)>& chosen,
                             const std::function<void()>& openWindow) {
    QAction* before = menu.actions().isEmpty() ? nullptr : menu.actions().constFirst();
    menu.insertSection(before, "Antenna switch");
    auto* sub = new QMenu("Port button columns", &menu);
    menu.insertMenu(before, sub);
    auto* group = new QActionGroup(sub);
    for (const auto& [text, value] : NumberChoices({1, 2, 3, 4, 6, 8}, columns, QString())) {
        QAction* action = sub->addAction(text);
        action->setCheckable(true);
        action->setChecked(value.toInt() == columns);
        group->addAction(action);
        QObject::connect(action, &QAction::triggered, sub, [chosen, v = value.toInt(), showAuto, showWifi] { chosen(v, showAuto, showWifi); });
    }
    const auto tick = [&menu, before](const QString& text, bool checked, const std::function<void(bool)>& picked) {
        auto* action = new QAction(text, &menu);
        action->setCheckable(true);
        action->setChecked(checked);
        menu.insertAction(before, action);
        QObject::connect(action, &QAction::triggered, &menu, [picked](bool on) { picked(on); });
    };
    tick("Show the Auto (band-follow) button", showAuto, [chosen, columns, showWifi](bool on) { chosen(columns, on, showWifi); });
    tick("Show the WiFi line", showWifi, [chosen, columns, showAuto](bool on) { chosen(columns, showAuto, on); });
    auto* open = new QAction("Open the Antenna Switch window", &menu);
    menu.insertAction(before, open);
    QObject::connect(open, &QAction::triggered, &menu, [openWindow] { if (openWindow) openWindow(); });
    menu.insertSection(before, "This HUD");
}

} // namespace hl2::gui
