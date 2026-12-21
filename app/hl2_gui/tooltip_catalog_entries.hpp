#pragma once

#include <QHash>
#include <QString>

#include "tooltip_catalog.hpp"

namespace hl2::gui {

/// One catalogue line: the on-screen text (or "Group/Text", "tab/Title", "@ClassName") and its tooltip.
struct TooltipEntry {
    const char* key;
    const char* tip;
};

inline void AddTooltipEntries(QHash<QString, QString>& table, const TooltipEntry* entries, int count) {
    for (int i = 0; i < count; ++i) {
        table.insert(NormalizeTooltipKey(QString::fromUtf8(entries[i].key)), QString::fromUtf8(entries[i].tip));
    }
}

void AddMainWindowTooltips(QHash<QString, QString>& table);      // toolbar, RX1/RX2 controls, spectrum, notch bar
void AddWindowTooltips(QHash<QString, QString>& table);          // logbook, DX cluster, meters, wizards, etc.
void AddSettingsTxTooltips(QHash<QString, QString>& table);      // Settings: TX, FM, TX Processing, PureSignal
void AddSettingsRxTooltips(QHash<QString, QString>& table);      // Settings: GUI, RX, RX2, DSP
void AddSettingsSystemTooltips(QHash<QString, QString>& table);  // Settings: devices, TCI, CAT, audio, FreeDV, HL2
void AddExtraTooltips(QHash<QString, QString>& table);           // unlabelled controls, grids, remaining groups

} // namespace hl2::gui
