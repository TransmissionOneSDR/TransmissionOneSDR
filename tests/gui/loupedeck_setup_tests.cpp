// The installer's "set up a Loupedeck CT" choice (2026-11-30), run against the files the installer really ships.
#include <algorithm>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>
#include <catch2/catch_test_macros.hpp>

#include "../../app/hl2_gui/loupedeck_setup.hpp"
#include "hl2/midi/midi_mapping.hpp"

using namespace hl2::gui;

namespace {
// The MIDI mappings are saved in the program's default settings: send those to a throwaway folder, never the real ones.
struct ThrowawaySettings {
    QTemporaryDir folder;
    QSettings::Format oldFormat = QSettings::defaultFormat();
    QString oldOrganisation = QCoreApplication::organizationName();
    QString oldApplication = QCoreApplication::applicationName();
    ThrowawaySettings() {
        QCoreApplication::setOrganizationName("hl2-tests");
        QCoreApplication::setApplicationName("loupedeck-setup");
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder.path());
        QSettings::setDefaultFormat(QSettings::IniFormat);
    }
    ~ThrowawaySettings() {
        QSettings::setDefaultFormat(oldFormat);
        QCoreApplication::setOrganizationName(oldOrganisation);
        QCoreApplication::setApplicationName(oldApplication);
    }
};

const QString kAssets = QStringLiteral(HL2_LOUPEDECK_ASSETS);
// T1's ham bands, as its band list names them.
const QStringList kBandNames{"160m", "80m", "60m", "40m", "30m", "20m", "17m", "15m", "12m", "11m CB", "10m"};
}  // namespace

TEST_CASE("Without the Loupedeck software the CT set-up changes nothing", "[loupedecksetup]") {
    ThrowawaySettings throwaway;
    QSettings settings;
    const auto plan = PrepareLoupedeckSetup(kAssets, throwaway.folder.path() + "/not-installed", settings, kBandNames);
    CHECK_FALSE(plan.softwareFound);
    CHECK(settings.allKeys().isEmpty());
    CHECK(hl2::midi::MidiMappingStore::Load().empty());
    CHECK(LoupedeckSetupMessage(plan).contains("install the Loupedeck software"));
}

TEST_CASE("The CT set-up adds the shipped MIDI actions and the dial connection", "[loupedecksetup]") {
    ThrowawaySettings throwaway;
    QSettings settings;
    const auto plan = PrepareLoupedeckSetup(kAssets, throwaway.folder.path(), settings, kBandNames);
    REQUIRE(plan.softwareFound);
    CHECK_FALSE(plan.midiKept);
    CHECK(plan.midiAdded == 55);
    const auto mappings = hl2::midi::MidiMappingStore::Load();
    REQUIRE(mappings.size() == 55);
    for (const auto& mapping : mappings) CHECK(mapping.deviceName == "Loupedeck CT");
    const auto working = std::count_if(mappings.begin(), mappings.end(),
                                       [](const auto& m) { return m.command != hl2::midi::MidiCommandId::NotMapped; });
    for (const auto& m : mappings) {
        if (m.command == hl2::midi::MidiCommandId::NotMapped) WARN("No T1 action for the CT control: " << m.controlName.toStdString());
    }
    INFO("actions that do something in T1: " << working);
    CHECK(working >= 45);
    CHECK(std::any_of(mappings.begin(), mappings.end(), [](const auto& m) {
        return m.controlName == "MOX" && m.command == hl2::midi::MidiCommandId::PttToggle;
    }));
    CHECK(settings.value("midi/enabledDevices").toStringList() == QStringList{"Loupedeck CT"});
    CHECK(settings.value("tci/bindHostPort").toString() == "127.0.0.1:50001");   // this PC only
    CHECK(settings.value("tci/startOnLaunch").toBool());
    CHECK(settings.value("tci/allowLocalDial").toBool());
    CHECK(plan.pluginPackage.endsWith("T1Dial.lplug4"));
    CHECK(plan.profilePackage.endsWith("t1-ct-profile.lp5"));
    CHECK(plan.problems.isEmpty());
    CHECK(LoupedeckSetupMessage(plan).contains("55 button and knob actions"));
    CHECK(LoupedeckSetupMessage(plan).contains("dummy load"));
}

TEST_CASE("The CT set-up never replaces what is already there", "[loupedecksetup]") {
    ThrowawaySettings throwaway;
    QSettings settings;
    hl2::midi::MidiMapping mine;
    mine.deviceName = "Loupedeck CT 2";   // the same controller under the number Windows gave it
    mine.controlName = "mine";
    hl2::midi::MidiMappingStore::Save({mine});
    settings.setValue("midi/enabledDevices", QStringList{"Other box", "Loupedeck CT 2"});
    settings.setValue("tci/bindHostPort", "0.0.0.0:40001");
    QDir().mkpath(throwaway.folder.path() + "/Plugins");
    QFile link(throwaway.folder.path() + "/Plugins/T1DialPlugin.link");
    REQUIRE(link.open(QIODevice::WriteOnly));
    link.close();
    const auto plan = PrepareLoupedeckSetup(kAssets, throwaway.folder.path(), settings, kBandNames);
    CHECK(plan.midiKept);
    CHECK(plan.midiAdded == 0);
    const auto mappings = hl2::midi::MidiMappingStore::Load();
    REQUIRE(mappings.size() == 1);
    CHECK(mappings[0].controlName == "mine");
    CHECK(settings.value("midi/enabledDevices").toStringList() == QStringList{"Other box", "Loupedeck CT 2"});
    CHECK(settings.value("tci/bindHostPort").toString() == "0.0.0.0:40001");
    CHECK(plan.pluginPackage.isEmpty());
    REQUIRE(plan.problems.size() == 2);
    CHECK(plan.problems[0].contains("40001"));
    CHECK(plan.problems[1].contains("no access token"));   // open to the network and now starting by itself

    settings.setValue("tci/accessToken", "something");
    const auto again = PrepareLoupedeckSetup(kAssets, throwaway.folder.path(), settings, kBandNames);
    CHECK(again.problems.size() == 1);
    CHECK(hl2::midi::MidiMappingStore::Load().size() == 1);
}
