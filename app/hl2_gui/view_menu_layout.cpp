#include "view_menu_layout.hpp"

#include <QAction>
#include <QMenu>
#include <QSet>
#include <QVariant>

namespace hl2::gui {

namespace {
constexpr char kGroupProperty[] = "viewMenuGroup";
}

const std::vector<ViewMenuEntry>& ViewMenuLayout() {
    static const std::vector<ViewMenuEntry> layout{
        {"Show RX2", {}}, {"Slices", {}}, {"Settings", {}}, {"VFO Favorites", {}}, {"Meters", {"RX Meters", "TX Meters", "Cross-needle Power and SWR", "CPU and Network Monitor"}}, {"Logbook", {}}, {"DX Spots", {}}, {"WebSDRs", {}}, {"Second Receiver", {}},
        {"PureSignal", {}}, {"-", {}},
        {"Audio and Voice", {"RX1 Graphic EQ", "TX Graphic EQ", "TX Audio Check", "Voice Keyer", "-", "Instant Replay", "Voice Control", "Audio Interface Panel", "-",
                             "Live Translation", "Live Captions"}},
        {"Digital Modes", {"Digital Decodes (FT8/FT4/WSPR)", "CW Skimmer", "FreeDV Reporter", "Yaesu / Icom Radio (CAT)", "DAB Radio (SDRplay)", "Digital Voice", "Weather Fax and NAVTEX (SDRplay)", "Aircraft Map (ADS-B, SDRplay)", "Ship Map (AIS, SDRplay)", "Aircraft Messages (ACARS, SDRplay)", "Wireless Sensors (433 MHz, SDRplay)", "APRS Map (144.800 MHz, SDRplay)", "Aircraft Messages (VDL2, SDRplay)", "Weather Balloons (400 MHz, SDRplay)"}},
        {"Spots and Propagation", {"Propagation Map", "PSK Reporter Map", "Where I'm Heard", "-", "Shortwave labels on the spectrum (EiBi)",
                                   "Shortwave Station List", "Beacon Monitor"}},
        {"Logs and Reminders", {"TX Log", "QSL Cards", "Reminders and Events", "World Clocks"}},
        {"Streaming and Camera", {"Go Live (stream to YouTube)", "OBS microphone (open only while transmitting)", "YouTube Chat", "Camera"}},
        {"-", {}}, {"Hide All HUDs", {}}, {"Undo HUD Change", {}}, {"Display Monitor Mode", {}}, {"Saved Layouts", {}}, {"Touch Console", {}}, {"Tuning Dial", {}},
        {"Loupedeck CT Layout", {}}};
    return layout;
}

void ArrangeViewMenu(QMenu* view) {
    const QList<QAction*> existing = view->actions();
    QSet<QAction*> placed;
    for (QAction* action : existing) view->removeAction(action);

    const auto place = [&](QMenu* menu, const QString& name) {
        for (QAction* action : existing) {
            if (!action->isSeparator() && !placed.contains(action) && action->text().remove('&') == name) {
                menu->addAction(action);
                placed.insert(action);
                return;
            }
        }
    };

    for (const ViewMenuEntry& entry : ViewMenuLayout()) {
        if (entry.items.isEmpty()) {
            if (entry.name == "-") view->addSeparator();
            else place(view, entry.name);
            continue;
        }
        QMenu* group = view->addMenu(entry.name);
        group->menuAction()->setProperty(kGroupProperty, true);
        for (const QString& name : entry.items) {
            if (name == "-") group->addSeparator();
            else place(group, name);
        }
        if (group->isEmpty()) group->menuAction()->setVisible(false);
    }

    bool addedDivider = false;
    for (QAction* action : existing) {
        if (placed.contains(action) || action->isSeparator()) continue;
        if (!addedDivider) { view->addSeparator(); addedDivider = true; }
        view->addAction(action);
    }
}

QList<QAction*> ViewMenuEntries(const QMenu* view) {
    QList<QAction*> entries;
    for (QAction* action : view->actions()) {
        if (action->isSeparator()) continue;
        if (action->property(kGroupProperty).toBool() && action->menu()) entries += ViewMenuEntries(action->menu());
        else entries += action;
    }
    return entries;
}

} // namespace hl2::gui
