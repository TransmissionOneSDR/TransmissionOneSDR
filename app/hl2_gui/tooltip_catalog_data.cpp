// Tooltip catalogue - see tooltip_catalog.hpp. This file only assembles the table; the entries live in the
// tooltip_data_*.cpp files next to it, one per area of the program.
#include <QHash>
#include <QRegularExpression>
#include <QString>

#include "tooltip_catalog.hpp"
#include "tooltip_catalog_entries.hpp"

namespace hl2::gui {

const QHash<QString, QString>& TooltipCatalogTable() {
    static const QHash<QString, QString> table = [] {
        QHash<QString, QString> t;
        t.reserve(1200);
        AddMainWindowTooltips(t);
        AddWindowTooltips(t);
        AddSettingsTxTooltips(t);
        AddSettingsRxTooltips(t);
        AddSettingsSystemTooltips(t);
        AddExtraTooltips(t);
        return t;
    }();
    return table;
}

QString NormalizeTooltipKey(const QString& text) {
    QString s = text;
    s.remove('&');
    s.remove(QChar(0x25BE));                      // the drop-down arrow on menu buttons
    s.remove(QChar(0x25B8));                      // the arrow in the title of a folded-away section
    s.remove(QRegularExpression(R"(\(\d+\))"));      // a live count such as "NR Group (1)"
    s = s.simplified();
    while (s.endsWith(':')) s.chop(1);
    return s.trimmed().toLower();
}

QString CatalogTooltipForKey(const QString& key) {
    const auto& table = TooltipCatalogTable();
    auto it = table.constFind(NormalizeTooltipKey(key));
    return it != table.constEnd() ? it.value() : QString();
}

} // namespace hl2::gui
