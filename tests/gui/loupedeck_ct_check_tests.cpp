// An automatic check of a real Loupedeck CT set-up (2026-12-02). Does nothing unless both are given:
//   HL2_CT_PROFILE  the profile the Loupedeck software saved (ProfileInfo.json)
//   HL2_CT_MAP      the T1 MIDI map for it (.m2c)
// Every control in the profile that sends MIDI is "pressed" or "turned" into T1's own MIDI receiver with that map, and the
// action it works is listed. Nothing reaches a radio: only the receiver's signals are watched.
#include <cstdio>
#include <set>
#include <vector>

#include <QCoreApplication>
#include <QSettings>
#include <QStringList>
#include <QTemporaryDir>
#include <catch2/catch_test_macros.hpp>

#include "hl2/midi/midi_controller.hpp"
#include "hl2/midi/midi_import.hpp"
#include "hl2/midi/midi_mapping.hpp"
#include "hl2/midi/thetis_commands.hpp"
#include "loupedeck_layout.hpp"

using namespace hl2::midi;
using namespace hl2::gui;

namespace {
struct ThrowawayCheckSettings {   // the receiver saves some settings of its own: never in the real ones
    QTemporaryDir folder;
    QSettings::Format oldFormat = QSettings::defaultFormat();
    QString oldOrganisation = QCoreApplication::organizationName();
    QString oldApplication = QCoreApplication::applicationName();
    ThrowawayCheckSettings() {
        QCoreApplication::setOrganizationName("hl2-tests");
        QCoreApplication::setApplicationName("loupedeck-check");
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder.path());
        QSettings::setDefaultFormat(QSettings::IniFormat);
    }
    ~ThrowawayCheckSettings() {
        QSettings::setDefaultFormat(oldFormat);
        QCoreApplication::setOrganizationName(oldOrganisation);
        QCoreApplication::setApplicationName(oldApplication);
    }
};
}  // namespace

TEST_CASE("Mute, Quick Play and Quick Rec have actions, also in rows saved before they did", "[midi][midimute]") {
    ThrowawayCheckSettings throwaway;
    const std::vector<std::pair<int, MidiCommandId>> added{
        {15, MidiCommandId::RxMuteToggle}, {306, MidiCommandId::ReplayRecent}, {307, MidiCommandId::RecordToggle}};
    std::vector<MidiMapping> rows;
    for (const auto& [thetisId, command] : added) {
        const ThetisLink* link = FindThetisLink(thetisId);
        REQUIRE(link);
        CHECK(link->command == command);
        MidiMapping row;
        row.deviceName = "Loupedeck CT";
        row.ccOrNote = thetisId % 100;
        row.command = MidiCommandId::NotMapped;
        row.thetisId = thetisId;
        rows.push_back(row);
    }
    MidiMapping other = rows.front();   // a Thetis command there is still nothing for
    other.ccOrNote = 99;
    other.thetisId = 114;
    rows.push_back(other);
    MidiMappingStore::Save(rows);
    const auto loaded = MidiMappingStore::Load();
    REQUIRE(loaded.size() == 4);
    for (size_t i = 0; i < added.size(); ++i) CHECK(loaded[i].command == added[i].second);
    CHECK(loaded[3].command == MidiCommandId::NotMapped);
}

TEST_CASE("Every mapped control of the CT profile works an action in T1", "[loupedeckcheck]") {
    const QString profilePath = qEnvironmentVariable("HL2_CT_PROFILE");
    const QString mapPath = qEnvironmentVariable("HL2_CT_MAP");
    if (profilePath.isEmpty() || mapPath.isEmpty()) return;
    ThrowawayCheckSettings throwaway;

    const auto layout = LoadCtProfile(profilePath);
    REQUIRE(layout);
    const QString device = QStringLiteral("Loupedeck CT");
    const QStringList bands{"160m", "80m", "60m", "40m", "30m", "20m", "17m", "15m", "12m", "11m CB", "10m"};
    const auto imported = ImportThetisM2cFile(mapPath, device, bands);
    REQUIRE(imported.error.isEmpty());

    int controls = 0, worked = 0, failed = 0, other = 0;
    std::set<std::pair<int, int>> sent;
    const auto check = [&](const QString& where, const CtControl& control, bool turn) {
        if (!control.Assigned()) return;
        ++controls;
        if (control.midi.empty()) {   // page switches and the like
            ++other;
            std::printf("NOMIDI\t%s\t%s\t%s\n", qUtf8Printable(where), qUtf8Printable(control.name), qUtf8Printable(control.detail));
            return;
        }
        QStringList did;
        bool all = true;
        for (const CtMidi& message : control.midi) {
            const int status = (message.note ? 0x90 : 0xB0) | message.channel;
            sent.insert({status, message.number});
            QStringList actions;
            for (const auto& mapping : imported.mappings) {
                if (mapping.channel != message.channel || mapping.ccOrNote != message.number ||
                    (mapping.messageType == MidiMessageType::ControlChange) == message.note) {
                    continue;
                }
                MidiController controller;
                controller.SetWheelMessagesPerStep(1);
                int triggered = 0;
                QObject::connect(&controller, &MidiController::commandTriggered, &controller,
                                 [&](MidiCommandId, int, double) { ++triggered; });
                controller.SetMappings({mapping});
                const auto type = MappingControlType(mapping);
                const std::vector<int> values = type == MidiControlType::RelativeWheel  ? std::vector<int>{63, 65}
                                                : type == MidiControlType::AbsoluteKnob ? std::vector<int>{0, 127}
                                                                                        : std::vector<int>{127};
                for (int value : values) controller.ProcessMessage(device, status, message.number, value);
                const QString name = QString::fromUtf8(GetMidiCommandInfo(mapping.command).displayName);
                if (triggered > 0) {
                    actions << (mapping.parameter != 0 ? QStringLiteral("%1 [%2]").arg(name).arg(mapping.parameter) : name);
                    // A knob in the profile wants a knob action in T1, and a press a button.
                    if (turn && type == MidiControlType::Button) actions.last() += QStringLiteral(" (BUTTON action on a turn)");
                }
            }
            if (actions.isEmpty()) all = false;
            did << QStringLiteral("%1 %2 ch%3 -> %4").arg(message.note ? "note" : "CC").arg(message.number).arg(message.channel + 1)
                       .arg(actions.isEmpty() ? QStringLiteral("NOTHING") : actions.join(" + "));
        }
        all ? ++worked : ++failed;
        std::printf("%s\t%s\t%s\t%s\n", all ? "OK" : "FAIL", qUtf8Printable(where), qUtf8Printable(control.name), qUtf8Printable(did.join("; ")));
    };

    for (size_t p = 0; p < layout->touchPages.size(); ++p) {
        for (size_t i = 0; i < layout->touchPages[p].buttons.size(); ++i) {
            check(QStringLiteral("Touch page %1 (%2) button %3").arg(p + 1).arg(layout->touchPages[p].name).arg(i + 1),
                  layout->touchPages[p].buttons[i], false);
        }
    }
    for (size_t p = 0; p < layout->knobPages.size(); ++p) {
        for (size_t i = 0; i < layout->knobPages[p].knobs.size(); ++i) {
            const QString where = QStringLiteral("Knob page %1 knob %2").arg(p + 1).arg(i + 1);
            check(where + " turn", layout->knobPages[p].knobs[i].turn, true);
            check(where + " press", layout->knobPages[p].knobs[i].press, false);
        }
    }
    for (size_t i = 0; i < layout->roundButtons.size(); ++i) check(QStringLiteral("Round button %1").arg(i + 1), layout->roundButtons[i], false);
    for (size_t i = 0; i < layout->squareButtons.size(); ++i) check(QStringLiteral("Square button %1").arg(i + 1), layout->squareButtons[i], false);
    for (size_t p = 0; p < layout->wheelPages.size(); ++p) {
        const auto& page = layout->wheelPages[p];
        std::printf("DIAL\t%d\t%s\t%s\n", static_cast<int>(p + 1), qUtf8Printable(page.name), qUtf8Printable(page.screen));
        check(QStringLiteral("Dial page %1 turn").arg(p + 1), page.turn, true);
        check(QStringLiteral("Dial page %1 press").arg(p + 1), page.press, false);
    }

    int unused = 0;
    for (const auto& mapping : imported.mappings) {
        const int status = (mapping.messageType == MidiMessageType::ControlChange ? 0xB0 : 0x90) | mapping.channel;
        if (!sent.contains({status, mapping.ccOrNote})) {
            ++unused;
            std::printf("UNUSED\t%s\tch%d number %d\n", qUtf8Printable(mapping.controlName), mapping.channel + 1, mapping.ccOrNote);
        }
    }
    std::printf("TOTAL\tassigned %d\tworked %d\tfailed %d\tno MIDI %d\tmap rows %d\tmap rows nothing sends %d\n", controls, worked, failed, other,
                static_cast<int>(imported.mappings.size()), unused);
    CHECK(controls > 0);
}
