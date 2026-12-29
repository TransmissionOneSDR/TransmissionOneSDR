#include "settings_links.hpp"

#include <algorithm>
#include <optional>

#include <QGroupBox>
#include <QTabWidget>
#include <QWidget>

namespace hl2::gui {

SettingsLink SpectrumLookLink() { return {"Spectrum colour settings...", {"Display", "Appearance"}, "Colors && Gradients"}; }

SettingsLink Terrain3DLink(int rx) {
    const QString name = rx == 2 ? QStringLiteral("RX2") : QStringLiteral("RX1");
    return {name + " 3D waterfall settings...", {"Display", "Rendering and 3D"}, name + " 3D Terrain"};
}

SettingsLink ReceiverLink(int rx) {
    const bool two = rx == 2;
    return {two ? "RX2 receiver settings..." : "RX1 receiver settings...", {"Receive", two ? "RX2" : "RX"}, {}};
}

SettingsLink MeterLookLink() { return {"Meter style settings...", {"Display", "Appearance"}, "meterStyleCombo"}; }

namespace {

SettingsLink DeviceLink(const QString& label, const QString& section) { return {label, {"Connections", "Hardware"}, section}; }

std::optional<SettingsLink> LinkFor(const HudSettingsItem& item) {
    switch (item.kind) {   // the kinds are listed in custom_meter_source.hpp
        case 0:
            if (item.source.startsWith(QLatin1String("atr."))) return DeviceLink("ATR-1000 settings...", "ATR-1000");
            return MeterLookLink();
        case 3:
        case 4: return SettingsLink{"RX graphic EQ settings...", {"Receive", "RX1 / RX2 Graphic EQ"}, {}};
        case 5: return SettingsLink{"TX graphic EQ settings...", {"Transmit", "TX Processing"}, {}};
        case 6: return SettingsLink{"FT8 settings...", {"Digital Services", "FT8"}, {}};
        case 8: return SettingsLink{"Spoken spot settings...", {"Receive", "RX"}, "Spot Announcements"};
        case 11: return DeviceLink("Rotator settings...", "Rotator");
        case 12: return DeviceLink("Antenna switch settings...", "Antenna Switch");
        case 13: return DeviceLink("Amplifier settings...", "Amplifier");
        case 15:
        case 31: return SettingsLink{"Home location settings...", {"Display", "Location and Chat"}, "Home location (Best DX, maps, globe, weather)"};
        case 18: return SettingsLink{"Voice keyer settings...", {"Transmit", "Voice Keyer"}, {}};
        case 20: return SettingsLink{"SSTV settings...", {"Digital Services", "SSTV"}, {}};
        case 21: return SettingsLink{"PureSignal settings...", {"Transmit", "PureSignal"}, {}};
        case 30: return SettingsLink{"YouTube chat settings...", {"Display", "Location and Chat"}, "YouTube Chat"};
        default: return std::nullopt;
    }
}

} // namespace

std::vector<SettingsLink> HudSettingsLinks(const std::vector<HudSettingsItem>& items) {
    std::vector<SettingsLink> links;
    for (const HudSettingsItem& item : items) {
        const std::optional<SettingsLink> link = LinkFor(item);
        if (link && std::none_of(links.begin(), links.end(), [&](const SettingsLink& l) { return l.label == link->label; })) links.push_back(*link);
    }
    return links;
}

QWidget* SelectSettingsPage(QTabWidget* root, const SettingsLink& link) {
    QTabWidget* tabs = root;
    QWidget* page = nullptr;
    for (const QString& title : link.tabs) {
        if (page) tabs = page->findChild<QTabWidget*>();   // a page that holds a tab bar of its own
        if (!tabs) return nullptr;
        page = nullptr;
        for (int i = 0; i < tabs->count(); ++i) {
            if (tabs->tabText(i) != title) continue;
            tabs->setCurrentIndex(i);
            page = tabs->widget(i);
            break;
        }
        if (!page) return nullptr;
    }
    if (!page || link.section.isEmpty()) return page;
    for (QGroupBox* box : page->findChildren<QGroupBox*>()) {
        QString title = box->title();
        // A section that can be folded shows a small arrow before its title (open or folded).
        if (title.startsWith(QChar(0x25BE)) || title.startsWith(QChar(0x25B8))) title = title.mid(1).trimmed();
        if (title == link.section) return box;
    }
    if (QWidget* named = page->findChild<QWidget*>(link.section)) return named;
    return page;
}

} // namespace hl2::gui
