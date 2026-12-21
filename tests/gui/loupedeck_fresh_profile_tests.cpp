// The "T1 MIDI Fresh" Loupedeck CT profile and its T1 map (docs/loupedeck, made by make_fresh_profile.py). The map is loaded with
// the program's own importer, then given exactly what each control of the finished profile sends (listed in the .tsv, which the
// script reads back out of the profile): every control must work the one action it was made for.
#include <set>
#include <tuple>
#include <vector>

#include <QCoreApplication>
#include <QFile>
#include <QSettings>
#include <QStringList>
#include <QTemporaryDir>
#include <catch2/catch_test_macros.hpp>

#include "hl2/midi/midi_controller.hpp"
#include "hl2/midi/midi_import.hpp"

using namespace hl2::midi;

namespace {
struct ThrowawayFreshSettings {   // the receiver saves some settings of its own: never in the real ones
    QTemporaryDir folder;
    QSettings::Format oldFormat = QSettings::defaultFormat();
    QString oldOrganisation = QCoreApplication::organizationName();
    QString oldApplication = QCoreApplication::applicationName();
    ThrowawayFreshSettings() {
        QCoreApplication::setOrganizationName("hl2-tests");
        QCoreApplication::setApplicationName("loupedeck-fresh");
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder.path());
        QSettings::setDefaultFormat(QSettings::IniFormat);
    }
    ~ThrowawayFreshSettings() {
        QSettings::setDefaultFormat(oldFormat);
        QCoreApplication::setOrganizationName(oldOrganisation);
        QCoreApplication::setApplicationName(oldApplication);
    }
};
const QString kFolder = QStringLiteral(HL2_LOUPEDECK_ASSETS) + QStringLiteral("/../../docs/loupedeck/");
}  // namespace

TEST_CASE("Every control in the fresh Loupedeck profile works its own action through the imported map", "[midi][loupedeckfresh]") {
    ThrowawayFreshSettings throwaway;
    const QString device = QStringLiteral("Loupedeck CT");
    const QStringList bands{"160m", "80m", "60m", "40m", "30m", "20m", "17m", "15m", "12m", "11m CB", "10m"};
    const auto imported = ImportThetisM2cFile(kFolder + "T1-CT-fresh-midi.m2c", device, bands);
    REQUIRE(imported.error.isEmpty());
    const int actions = static_cast<int>(AllMidiCommands().size()) - 2;   // all but "Not set" and RX1 Mute, added after the profile was made
    REQUIRE(static_cast<int>(imported.mappings.size()) == actions);
    for (const auto& entry : imported.entries) {
        INFO(entry.sourceName.toStdString());
        CHECK(entry.mapped);
    }

    QFile list(kFolder + "T1-CT-fresh-messages.tsv");
    REQUIRE(list.open(QIODevice::ReadOnly | QIODevice::Text));
    std::set<std::pair<int, int>> numbersUsed;
    std::set<int> commandsSeen;
    int lines = 0;
    while (!list.atEnd()) {
        const QStringList f = QString::fromUtf8(list.readLine()).trimmed().split('\t');
        REQUIRE(f.size() == 8);
        const auto command = static_cast<MidiCommandId>(f[0].toInt());
        const int parameter = f[1].toInt();
        const QString kind = f[2];
        const int status = f[3].toInt();
        const int number = f[4].toInt();
        const int first = f[5].toInt();
        const int second = f[6].toInt();
        INFO(f[7].toStdString());
        CHECK(numbersUsed.insert({status, number}).second);   // no two controls send the same thing
        CHECK(number < 120);
        CHECK(commandsSeen.insert(f[0].toInt()).second);

        MidiController controller;
        controller.SetWheelMessagesPerStep(1);
        std::vector<std::tuple<MidiCommandId, int, double>> seen;
        QObject::connect(&controller, &MidiController::commandTriggered, &controller,
                         [&](MidiCommandId c, int p, double v) { seen.emplace_back(c, p, v); });
        controller.SetMappings(imported.mappings);
        const bool internal = command == MidiCommandId::WheelStepsUp || command == MidiCommandId::WheelStepsDown ||
                              command == MidiCommandId::WheelStepsToggle || command == MidiCommandId::WheelSwapVfo;
        const auto& info = GetMidiCommandInfo(command);
        if (kind == "Button") {
            CHECK(info.type == MidiControlType::Button);
            CHECK(first == 127);   // a 0 would make every second press do nothing
            CHECK(second == 127);
            for (int value : {first, second}) controller.ProcessMessage(device, status, number, value);
            if (internal) {
                CHECK(seen.empty());
            } else {
                REQUIRE(seen.size() == 2);
                for (const auto& [c, p, v] : seen) {
                    CHECK(c == command);
                    CHECK(p == parameter);
                }
            }
        } else if (kind == "RelativeWheel") {
            CHECK(info.type == MidiControlType::RelativeWheel);
            CHECK(first == 63);
            CHECK(second == 65);
            controller.ProcessMessage(device, status, number, first);    // turned left
            controller.ProcessMessage(device, status, number, second);   // turned right
            REQUIRE(seen.size() == 2);
            CHECK(std::get<0>(seen[0]) == command);
            CHECK(std::get<2>(seen[0]) < 0.0);
            CHECK(std::get<2>(seen[1]) > 0.0);
        } else {
            CHECK(info.type == MidiControlType::AbsoluteKnob);
            for (int value : {0, 127}) controller.ProcessMessage(device, status, number, value);
            REQUIRE(seen.size() == 2);
            CHECK(std::get<0>(seen[0]) == command);
            CHECK(std::get<2>(seen[1]) > std::get<2>(seen[0]));
        }
        ++lines;
    }
    CHECK(lines == actions);
}
