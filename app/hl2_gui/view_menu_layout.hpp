#pragma once

// The View menu's layout (2026-11-29, user: "tidy it"): everyday entries at the top, the rest in named submenus.

#include <vector>

#include <QList>
#include <QString>
#include <QStringList>

class QAction;
class QMenu;

namespace hl2::gui {

struct ViewMenuEntry {
    QString name;        // an entry's menu text, "-" for a divider, or a submenu's title when `items` is not empty
    QStringList items;   // the submenu's entries, "-" for a divider
};

/// The layout the View menu is arranged in.
const std::vector<ViewMenuEntry>& ViewMenuLayout();

/// Re-orders the entries already in `view` into ViewMenuLayout. Entries are found by their text; any not named there
/// (plugins) stay at the end, in the order they were in. The actions themselves, and so their shortcuts, are unchanged.
void ArrangeViewMenu(QMenu* view);

/// The entries of the View menu, looking inside the layout's own submenus but not inside any other (Instant Replay,
/// Voice Control: their entries do things rather than open windows). Dividers are left out.
QList<QAction*> ViewMenuEntries(const QMenu* view);

} // namespace hl2::gui
