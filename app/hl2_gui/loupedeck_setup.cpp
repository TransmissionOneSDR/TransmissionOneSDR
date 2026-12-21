#include "loupedeck_setup.hpp"

#include <algorithm>

#include <QDir>
#include <QFileInfo>

#include "hl2/midi/midi_engine.hpp"
#include "hl2/midi/midi_import.hpp"
#include "hl2/midi/midi_mapping.hpp"

namespace hl2::gui {

LoupedeckSetupPlan PrepareLoupedeckSetup(const QString& assets, const QString& logiFolder, QSettings& settings,
                                         const QStringList& bandNames) {
    LoupedeckSetupPlan plan;
    plan.softwareFound = QDir(logiFolder).exists();
    if (!plan.softwareFound) return plan;
    const QString device = QString::fromLatin1(kLoupedeckCtMidiDevice);

    // MIDI actions: only when the CT has none, so nothing the operator set up is ever replaced.
    auto mappings = hl2::midi::MidiMappingStore::Load();
    plan.midiKept = std::any_of(mappings.begin(), mappings.end(), [&](const hl2::midi::MidiMapping& m) {
        return hl2::midi::BaseDeviceName(m.deviceName) == hl2::midi::BaseDeviceName(device);
    });
    if (!plan.midiKept) {
        const auto imported = hl2::midi::ImportThetisM2cFile(assets + QStringLiteral("/t1-ct-midi.m2c"), device, bandNames);
        if (!imported.error.isEmpty() || imported.mappings.empty()) {
            plan.problems << QStringLiteral("The CT's MIDI actions could not be read, so none were added.");
        } else {
            mappings.insert(mappings.end(), imported.mappings.begin(), imported.mappings.end());
            hl2::midi::MidiMappingStore::Save(mappings);
            plan.midiAdded = static_cast<int>(imported.mappings.size());
        }
    }
    QStringList chosen = settings.value("midi/enabledDevices").toStringList();
    const bool already = std::any_of(chosen.begin(), chosen.end(), [&](const QString& name) {
        return hl2::midi::BaseDeviceName(name) == hl2::midi::BaseDeviceName(device);
    });
    if (!already) {
        chosen << device;
        settings.setValue("midi/enabledDevices", chosen);
    }

    // The dial screens connect over TCI. An address already chosen is kept; with none, only this PC can connect.
    const QString bind = settings.value("tci/bindHostPort").toString().trimmed();
    bool portGiven = false;
    const auto port = bind.section(':', 1, 1).trimmed().toUShort(&portGiven);
    if (!portGiven || port == 0) {
        settings.setValue("tci/bindHostPort", QStringLiteral("127.0.0.1:50001"));
    } else if (port != 50001) {
        plan.problems << QStringLiteral("T1's TCI server uses port %1. The dial screens expect 50001: change the port in Settings > "
                                        "Connections > Network, or the address in the dial's config.json.").arg(port);
    }
    settings.setValue("tci/startOnLaunch", true);
    settings.setValue("tci/allowLocalDial", true);
    // Starting by itself must not quietly leave an open server on the network.
    const QString address = settings.value("tci/bindHostPort").toString().section(':', 0, 0).trimmed();
    if (address != "127.0.0.1" && address != "localhost" && settings.value("tci/accessToken").toString().trimmed().isEmpty()) {
        plan.problems << QStringLiteral("WARNING: your TCI server address lets other devices connect, no access token is set, and the "
                                        "server now starts with the program. In Settings > Connections > Network, set a token, or change the address "
                                        "to 127.0.0.1:50001.");
    }

    // A plugin already installed, or linked to a folder being worked on, is left alone.
    const QString plugins = logiFolder + QStringLiteral("/Plugins");
    const bool installed = QFileInfo::exists(plugins + QStringLiteral("/T1DialPlugin.link")) || QDir(plugins + QStringLiteral("/T1Dial")).exists();
    const auto shipped = [&assets](const char* name) {
        const QString path = assets + '/' + QLatin1String(name);
        return QFileInfo::exists(path) ? path : QString();
    };
    if (!installed) plan.pluginPackage = shipped("T1Dial.lplug4");
    plan.profilePackage = shipped("t1-ct-profile.lp5");
    return plan;
}

QString LoupedeckSetupMessage(const LoupedeckSetupPlan& plan) {
    if (!plan.softwareFound) {
        return QStringLiteral("To set up your Loupedeck CT, first install the Loupedeck software from Logitech and run it once. Then close "
                              "Transmission One SDR and start it again: the setup carries on by itself. To stop this reminder, run the "
                              "Transmission One SDR installer again and answer No to the Loupedeck question.");
    }
    QStringList lines{QStringLiteral("Your Loupedeck CT is being set up.")};
    lines << (plan.midiKept ? QStringLiteral("• The CT's button and knob actions you already had in T1 were kept.")
                            : QStringLiteral("• %1 button and knob actions were added to T1.").arg(plan.midiAdded));
    lines << QStringLiteral("• T1's TCI server now starts with the program, for the dial screens.");
    if (!plan.pluginPackage.isEmpty() || !plan.profilePackage.isEmpty()) {
        lines << QStringLiteral("• When you press OK, the Loupedeck software installs the T1 dial screens and the CT profile. "
                                "Say yes if it asks, then choose the \"Thetis SDR\" profile.");
    }
    lines << plan.problems;
    lines << QStringLiteral("The E button is set to transmit: test it into a dummy load first.");
    return lines.join('\n');
}

} // namespace hl2::gui
