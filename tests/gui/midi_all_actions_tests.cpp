// Every MIDI action, one by one (30 November 2026, the full MIDI check). Each is put on a button, knob or wheel, and real MIDI
// bytes are fed to the program's own MIDI receiver: what comes out must be that action, once, with the right value. What the main
// window then does with it cannot be run without the whole program, so its handler is checked in the source text.
#include <map>
#include <string>
#include <vector>

#include <QCoreApplication>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "../../app/hl2_gui/vfo_favorites.hpp"
#include "hl2/hardware/station_step.hpp"
#include "hl2/midi/midi_controller.hpp"

using namespace hl2::midi;

namespace {
// The receiver saves some of its own settings (wheel sensitivity): send them to a throwaway folder, never the real ones.
struct ThrowawayMidiSettings {
    QTemporaryDir folder;
    QSettings::Format oldFormat = QSettings::defaultFormat();
    QString oldOrganisation = QCoreApplication::organizationName();
    QString oldApplication = QCoreApplication::applicationName();
    ThrowawayMidiSettings() {
        QCoreApplication::setOrganizationName("hl2-tests");
        QCoreApplication::setApplicationName("midi-all-actions");
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder.path());
        QSettings::setDefaultFormat(QSettings::IniFormat);
    }
    ~ThrowawayMidiSettings() {
        QSettings::setDefaultFormat(oldFormat);
        QCoreApplication::setOrganizationName(oldOrganisation);
        QCoreApplication::setApplicationName(oldApplication);
    }
};

struct Seen {
    MidiCommandId command;
    int parameter;
    double value;
};

bool HandledInsideReceiver(MidiCommandId id) {
    return id == MidiCommandId::WheelStepsUp || id == MidiCommandId::WheelStepsDown || id == MidiCommandId::WheelStepsToggle ||
           id == MidiCommandId::WheelSwapVfo;
}

const QString kDevice = QStringLiteral("Loupedeck CT");

MidiMapping MappingFor(const MidiCommandInfo& info) {
    MidiMapping m;
    m.deviceName = kDevice;
    m.channel = 2;
    m.messageType = MidiMessageType::ControlChange;
    m.ccOrNote = 40;
    m.command = info.id;
    m.parameter = info.isParameterized ? 3 : 0;
    m.controlType = info.type;
    return m;
}

constexpr int kStatus = 0xB2;   // control change, channel 3
}  // namespace

TEST_CASE("Every MIDI action comes out of the receiver once, with the right value", "[midi][midiall]") {
    ThrowawayMidiSettings throwaway;
    int checked = 0;
    for (const MidiCommandInfo& info : AllMidiCommands()) {
        if (info.id == MidiCommandId::NotMapped) continue;
        INFO(info.category << ": " << info.displayName);
        MidiController controller;
        controller.SetWheelMessagesPerStep(1);
        std::vector<Seen> seen;
        QObject::connect(&controller, &MidiController::commandTriggered, &controller,
                         [&](MidiCommandId c, int p, double v) { seen.push_back({c, p, v}); });
        controller.SetMappings({MappingFor(info)});
        const int parameter = info.isParameterized ? 3 : 0;
        const bool internal = HandledInsideReceiver(info.id);

        // Learning (setting up in MIDI setup) must never do anything, whatever is pressed.
        controller.SetLearning(true);
        for (int value : {127, 0, 65, 63}) controller.ProcessMessage(kDevice, kStatus, 40, value);
        CHECK(seen.empty());
        controller.SetLearning(false);

        // The same number on another channel, another controller number or another device is not this control.
        controller.ProcessMessage(kDevice, 0xB3, 40, 127);
        controller.ProcessMessage(kDevice, kStatus, 41, 127);
        controller.ProcessMessage("Some other box", kStatus, 40, 127);
        CHECK(seen.empty());

        switch (info.type) {
        case MidiControlType::Button: {
            controller.ProcessMessage(kDevice, kStatus, 40, 127);
            controller.ProcessMessage(kDevice, kStatus, 40, 0);   // letting go does nothing
            if (internal) {
                CHECK(seen.empty());
            } else {
                REQUIRE(seen.size() == 1);
                CHECK(seen[0].command == info.id);
                CHECK(seen[0].parameter == parameter);
                CHECK(seen[0].value == Catch::Approx(1.0));
            }
            break;
        }
        case MidiControlType::AbsoluteKnob: {
            for (int value : {0, 127}) controller.ProcessMessage(kDevice, kStatus, 40, value);
            REQUIRE(seen.size() == 2);
            CHECK(seen[0].command == info.id);
            CHECK(seen[1].command == info.id);
            CHECK(seen[0].value == Catch::Approx(info.rangeMin));
            CHECK(seen[1].value == Catch::Approx(info.rangeMax));
            CHECK(info.rangeMax > info.rangeMin);
            break;
        }
        case MidiControlType::RelativeWheel: {
            controller.ProcessMessage(kDevice, kStatus, 40, 65);   // turned up
            controller.ProcessMessage(kDevice, kStatus, 40, 63);   // turned down
            controller.ProcessMessage(kDevice, kStatus, 40, 64);   // no movement
            controller.ProcessMessage(kDevice, kStatus, 40, 0);
            REQUIRE(seen.size() == 2);
            CHECK(seen[0].command == info.id);
            CHECK(seen[1].command == info.id);
            CHECK(seen[0].value > 0.0);
            CHECK(seen[1].value < 0.0);
            break;
        }
        }
        ++checked;
    }
    CHECK(checked == static_cast<int>(AllMidiCommands().size()) - 1);
}

TEST_CASE("The main window has a handler for every MIDI action, and its on/off actions respect greyed-out controls", "[midi][midiall]") {
    QFile file(QStringLiteral(HL2_LOUPEDECK_ASSETS) + "/../../app/hl2_gui/main_window.cpp");
    REQUIRE(file.open(QIODevice::ReadOnly));
    const QString source = QString::fromUtf8(file.readAll());
    const qsizetype start = source.indexOf("void MainWindow::OnMidiCommandTriggered(");
    REQUIRE(start > 0);
    qsizetype end = source.indexOf("\n}", start);
    REQUIRE(end > start);
    const QString handler = source.mid(start, end - start);
    CHECK(handler.count("case MidiCommandId::") == static_cast<qsizetype>(AllMidiCommands().size()));
    CHECK_FALSE(handler.contains("default:"));   // a new action must be given its own handler, not fall through
    // Setting a check box from code ignores that it is greyed out; the handler clicks the real control instead.
    CHECK_FALSE(handler.contains("Enabled(_"));
    CHECK_FALSE(handler.contains("TouchToggleVox"));
}

TEST_CASE("A favourite number from a MIDI button is only used when that favourite exists", "[midi][midiall][safety]") {
    STATIC_CHECK(hl2::gui::VfoFavorites::SlotCount == 18);
    CHECK(hl2::gui::VfoFavorites::IsSlot(0));
    CHECK(hl2::gui::VfoFavorites::IsSlot(17));
    CHECK_FALSE(hl2::gui::VfoFavorites::IsSlot(18));
    CHECK_FALSE(hl2::gui::VfoFavorites::IsSlot(99));
    CHECK_FALSE(hl2::gui::VfoFavorites::IsSlot(-1));
}

TEST_CASE("Going straight to an antenna never switches the selected one off or picks a different one", "[midi][midiall][antenna][safety]") {
    using hl2::hardware::DirectAntennaPort;
    const std::vector<bool> second{false, true, false, false};
    CHECK(DirectAntennaPort(second, 0) == 0);
    CHECK(DirectAntennaPort(second, 3) == 3);
    CHECK_FALSE(DirectAntennaPort(second, 1));    // already selected: sending it again would switch it off
    CHECK_FALSE(DirectAntennaPort(second, 4));    // no such port (it used to be sent as the last one)
    CHECK_FALSE(DirectAntennaPort(second, 99));
    CHECK_FALSE(DirectAntennaPort(second, -1));
    CHECK_FALSE(DirectAntennaPort({}, 0));
}
