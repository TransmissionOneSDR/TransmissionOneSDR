#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QSettings>
#include <QStringList>
#include <QTemporaryDir>

#include "hl2/midi/midi_controller.hpp"
#include "hl2/midi/midi_engine.hpp"
#include "hl2/midi/midi_import.hpp"
#include "hl2/midi/thetis_commands.hpp"

using namespace hl2::midi;

namespace {

// Sends the settings of one test to a temporary .ini file, so no test touches the real saved settings.
struct ScratchSettings {
    QTemporaryDir dir;
    QSettings::Format oldFormat = QSettings::defaultFormat();
    QString oldOrg = QCoreApplication::organizationName();
    QString oldApp = QCoreApplication::applicationName();
    ScratchSettings() {
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QCoreApplication::setOrganizationName("hl2-midi-tests");
        QCoreApplication::setApplicationName("hl2-midi-tests");
    }
    ~ScratchSettings() {
        QSettings::setDefaultFormat(oldFormat);
        QCoreApplication::setOrganizationName(oldOrg);
        QCoreApplication::setApplicationName(oldApp);
    }
};

MidiMapping Row(int number, MidiCommandId command, MidiMessageType type = MidiMessageType::ControlChange) {
    MidiMapping m;
    m.deviceName = "Test Deck 0";
    m.channel = 0;
    m.messageType = type;
    m.ccOrNote = number;
    m.command = command;
    m.controlType = GetMidiCommandInfo(command).type;
    return m;
}

struct Fired {
    MidiCommandId command;
    int parameter;
    double value;
};

} // namespace

TEST_CASE("MIDI messages are read, and a note let go reads as value 0", "[midi][engine]") {
    const auto on = DecodeMessage("Deck", 0x92, 10, 100);
    REQUIRE(on);
    CHECK(on->channel == 2);
    CHECK(on->type == MidiMessageType::NoteOn);
    CHECK(on->value == 100);
    const auto off = DecodeMessage("Deck", 0x82, 10, 64);
    REQUIRE(off);
    CHECK(off->type == MidiMessageType::NoteOn);
    CHECK(off->number == 10);
    CHECK(off->value == 0);
    CHECK_FALSE(DecodeMessage("Deck", 0xC0, 1, 0));
    CHECK_FALSE(DecodeMessage("Deck", 0xE0, 1, 2));
}

TEST_CASE("MIDI Channel Mode messages (controller numbers 120-127) never act as controls", "[midi][engine]") {
    CHECK(DecodeMessage("Deck", 0xB0, 119, 127));
    for (int number = 120; number <= 127; ++number) {
        INFO(number);
        for (int channel = 0; channel < 16; ++channel) CHECK_FALSE(DecodeMessage("Deck", 0xB0 | channel, number, 127));
        CHECK(DecodeMessage("Deck", 0x90, number, 127));   // notes with those numbers are ordinary notes
    }
}

TEST_CASE("MIDI adjustments for particular controllers", "[midi][engine]") {
    const auto slider = DecodeMessage("CMD PL-1 1", 0xE0, 0, 90);
    REQUIRE(slider);
    CHECK(slider->number == 73);
    CHECK(slider->value == 90);
    CHECK(DecodeMessage("CMD Micro 0", 0xB0, 0x10, 5)->number == 73);
    CHECK_FALSE(DecodeMessage("DJControl Starlight 0", 0x91, 0x08, 127));
    CHECK(DecodeMessage("DJ2GO2 Touch MIDI 0", 0xB0, 0x09, 27)->value == 100);
}

TEST_CASE("Both usual wheel styles give the same directions", "[midi][engine]") {
    CHECK(WheelDirection(1) == 1);
    CHECK(WheelDirection(65) == 1);
    CHECK(WheelDirection(127) == -1);
    CHECK(WheelDirection(63) == -1);
    CHECK(WheelDirection(0) == 0);
    CHECK(WheelDirection(64) == 0);
    CHECK(VfoWheelMultiplier("Loupedeck CT 0", 127) == 1);
    CHECK(VfoWheelMultiplier("CMD PL-1 0", 65) == 1);
    CHECK(VfoWheelMultiplier("CMD PL-1 0", 71) == 7);
}

TEST_CASE("Port numbers are left off a device name", "[midi][engine]") {
    CHECK(BaseDeviceName("Loupedeck CT 3") == "Loupedeck CT");
    CHECK(BaseDeviceName("CMD PL-1 0") == "CMD PL-1");
}

TEST_CASE("Controller light strings fill in their placeholders and refuse bad ones", "[midi][engine]") {
    MidiIncoming in;
    in.status = 0x93;
    in.channel = 3;
    in.number = 0x22;
    bool ok = false;
    const auto messages = ParseLightString("SSYYVV, 9X2701;B00A7F", in, 5, &ok);
    REQUIRE(ok);
    REQUIRE(messages.size() == 3);
    CHECK(messages[0].bytes == std::array<unsigned char, 3>{0x93, 0x22, 0x05});
    CHECK(messages[1].bytes == std::array<unsigned char, 3>{0x93, 0x27, 0x01});
    CHECK(messages[2].bytes == std::array<unsigned char, 3>{0xB0, 0x0A, 0x7F});
    CHECK(messages[0].Length() == 3);
    // Program Change and Channel Pressure are two-byte messages: the third pair of the group is not sent.
    const auto shortOnes = ParseLightString("C00500 D34000 E00040 800000", in, 0, &ok);
    REQUIRE(shortOnes.size() == 4);
    CHECK(shortOnes[0].Length() == 2);
    CHECK(shortOnes[1].Length() == 2);
    CHECK(shortOnes[2].Length() == 3);
    CHECK(shortOnes[3].Length() == 3);
    // System messages, out of range bytes and wrong lengths are all left out.
    CHECK(ParseLightString("F07E00 90FF01 9001 zzzzzz", in, 0, &ok).empty());
    CHECK_FALSE(ok);
}

TEST_CASE("A learned control's kind is guessed from what it sends", "[midi][engine]") {
    CHECK(GuessControlType(MidiMessageType::NoteOn, {127}) == MidiControlType::Button);
    CHECK(GuessControlType(MidiMessageType::ControlChange, {127, 0}) == MidiControlType::Button);
    CHECK(GuessControlType(MidiMessageType::ControlChange, {1, 1, 127, 127}) == MidiControlType::RelativeWheel);
    CHECK(GuessControlType(MidiMessageType::ControlChange, {65, 65, 63}) == MidiControlType::RelativeWheel);
    CHECK(GuessControlType(MidiMessageType::ControlChange, {40, 44, 51}) == MidiControlType::AbsoluteKnob);
}

TEST_CASE("The command table is in id order and the Thetis links are sound", "[midi][engine]") {
    const auto& commands = AllMidiCommands();
    for (size_t i = 0; i < commands.size(); i++) REQUIRE(static_cast<size_t>(commands[i].id) == i);
    CHECK(ThetisCommands().size() == 240);
    for (const ThetisLink& link : ThetisLinks()) {
        const ThetisCommand* thetis = FindThetisCommand(link.thetisId);
        REQUIRE(thetis);
        INFO(thetis->name);
        CHECK(GetMidiCommandInfo(link.command).type == thetis->type);
    }
}

TEST_CASE("Controller: a button fires on its press only, whatever the port number", "[midi][controller]") {
    ScratchSettings scratch;
    MidiController midi;
    midi.SetMappings({Row(5, MidiCommandId::Nb1Toggle, MidiMessageType::NoteOn)});
    std::vector<Fired> fired;
    QObject::connect(&midi, &MidiController::commandTriggered,
                     [&](MidiCommandId c, int p, double v) { fired.push_back({c, p, v}); });
    midi.ProcessMessage("Test Deck 4", 0x90, 5, 127);
    midi.ProcessMessage("Test Deck 4", 0x80, 5, 0);
    midi.ProcessMessage("Test Deck 4", 0x90, 5, 0);
    midi.ProcessMessage("Other Deck 0", 0x90, 5, 127); // another controller's button does nothing
    REQUIRE(fired.size() == 1);
    CHECK(fired[0].command == MidiCommandId::Nb1Toggle);
}

TEST_CASE("Controller: nothing fires while learning", "[midi][controller]") {
    ScratchSettings scratch;
    MidiController midi;
    midi.SetMappings({Row(5, MidiCommandId::PttToggle, MidiMessageType::NoteOn)});
    int fired = 0;
    int learned = 0;
    QObject::connect(&midi, &MidiController::commandTriggered, [&](MidiCommandId, int, double) { ++fired; });
    QObject::connect(&midi, &MidiController::messageLearned,
                     [&](const QString&, int, MidiMessageType, int, int) { ++learned; });
    midi.SetLearning(true);
    midi.ProcessMessage("Test Deck 0", 0x90, 5, 127);
    CHECK(fired == 0);
    CHECK(learned == 1);
    midi.SetLearning(false);
    midi.ProcessMessage("Test Deck 0", 0x90, 5, 127);
    CHECK(fired == 1);
}

TEST_CASE("Controller: knobs are scaled, wheels step, and a slower VFO wheel needs more messages", "[midi][controller]") {
    ScratchSettings scratch;
    MidiController midi;
    midi.SetMappings({Row(1, MidiCommandId::Rx1VolumeAdjust), Row(2, MidiCommandId::VfoTuneStep), Row(3, MidiCommandId::Rx1VolumeWheel),
                      Row(4, MidiCommandId::WheelStepsUp, MidiMessageType::NoteOn)});
    std::vector<Fired> fired;
    QObject::connect(&midi, &MidiController::commandTriggered,
                     [&](MidiCommandId c, int p, double v) { fired.push_back({c, p, v}); });
    midi.ProcessMessage("Test Deck 0", 0xB0, 1, 127);
    midi.ProcessMessage("Test Deck 0", 0xB0, 2, 127);
    midi.ProcessMessage("Test Deck 0", 0xB0, 3, 68);
    REQUIRE(fired.size() == 3);
    CHECK(fired[0].value == 100.0);
    CHECK(fired[1].value == -1.0);
    CHECK(fired[2].value == 4.0); // the volume wheel moves by the distance from 64

    fired.clear();
    midi.ProcessMessage("Test Deck 0", 0x90, 4, 127); // two messages for each step now
    CHECK(midi.WheelMessagesPerStep() == 2);
    midi.ProcessMessage("Test Deck 0", 0xB0, 2, 1);
    CHECK(fired.empty());
    midi.ProcessMessage("Test Deck 0", 0xB0, 2, 127); // turning back starts the count again
    CHECK(fired.empty());
    midi.ProcessMessage("Test Deck 0", 0xB0, 2, 127);
    REQUIRE(fired.size() == 1);
    CHECK(fired[0].value == -1.0);
}

TEST_CASE("Controller lights follow an on/off function", "[midi][controller]") {
    ScratchSettings scratch;
    MidiController midi;
    MidiMapping row = Row(7, MidiCommandId::Nb1Toggle, MidiMessageType::NoteOn);
    row.lightDown = "90YY01";
    row.lightUp = "90YY00";
    midi.SetMappings({row});
    bool on = false;
    midi.SetStateQuery([&](MidiCommandId, int) { return std::optional<bool>(on); });
    QObject::connect(&midi, &MidiController::commandTriggered, [&](MidiCommandId, int, double) { on = !on; });
    QList<QByteArray> sent;
    QObject::connect(&midi, &MidiController::lightSent, [&](const QString&, const QByteArray& bytes) { sent << bytes; });
    midi.ProcessMessage("Test Deck 0", 0x90, 7, 127);
    midi.ProcessMessage("Test Deck 0", 0x80, 7, 0); // letting go leaves the light as it is
    midi.ProcessMessage("Test Deck 0", 0x90, 7, 127);
    REQUIRE(sent.size() == 2);
    CHECK(sent[0] == QByteArray::fromHex("900701"));
    CHECK(sent[1] == QByteArray::fromHex("900700"));
}

TEST_CASE("An exported .m2c file imports back the same, including unavailable and app-only rows", "[midi][import]") {
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const QStringList bands{"160m", "80m", "40m", "20m"};
    std::vector<MidiMapping> rows{Row(1, MidiCommandId::PttToggle, MidiMessageType::NoteOn), Row(2, MidiCommandId::VfoTuneStep),
                                  Row(3, MidiCommandId::CfcToggle), Row(4, MidiCommandId::BandSelectDirect)};
    rows[0].controlName = "My <PTT> button";
    rows[0].lightDown = "90YY7F";
    rows[2].parameter = 0; // CFC has no Thetis number
    rows[3].parameter = 2; // 40m
    MidiMapping unavailable = Row(5, MidiCommandId::NotMapped);
    unavailable.thetisId = 57; // CW macro 1
    unavailable.controlType = MidiControlType::Button;
    rows.push_back(unavailable);

    const QString path = dir.filePath("out.m2c");
    REQUIRE(ExportThetisM2cFile(path, "Loupedeck CT 2", rows, bands));
    const MidiImportResult back = ImportThetisM2cFile(path, "Loupedeck CT 2", bands);
    REQUIRE(back.error.isEmpty());
    REQUIRE(back.mappings.size() == rows.size());
    for (size_t i = 0; i < rows.size(); i++) {
        INFO(i);
        CHECK(back.mappings[i].command == rows[i].command);
        CHECK(back.mappings[i].parameter == rows[i].parameter);
        CHECK(back.mappings[i].ccOrNote == rows[i].ccOrNote);
        CHECK(back.mappings[i].messageType == rows[i].messageType);
        CHECK(back.mappings[i].controlName == rows[i].controlName);
        CHECK(back.mappings[i].lightDown == rows[i].lightDown);
        CHECK(back.mappings[i].thetisId == rows[i].thetisId);
    }
}

TEST_CASE("Mappings and named sets are saved and read back", "[midi][store]") {
    ScratchSettings scratch;
    std::vector<MidiMapping> rows{Row(1, MidiCommandId::PttToggle)};
    rows[0].controlName = "Key";
    rows[0].lightUp = "900100";
    MidiMappingStore::Save(rows);
    const auto loaded = MidiMappingStore::Load();
    REQUIRE(loaded.size() == 1);
    CHECK(loaded[0].controlName == "Key");
    CHECK(loaded[0].lightUp == "900100");

    MidiSetStore::Save("Contest / SSB", rows);
    CHECK(MidiSetStore::Names() == QStringList{"Contest / SSB"});
    REQUIRE(MidiSetStore::Load("Contest / SSB").size() == 1);
    CHECK(MidiSetStore::Load("Contest / SSB")[0].deviceName.isEmpty());
    CHECK(MidiSetStore::Rename("Contest / SSB", "Home"));
    CHECK(MidiSetStore::Names() == QStringList{"Home"});
    MidiSetStore::Remove("Home");
    CHECK(MidiSetStore::Names().isEmpty());

    auto other = Row(2, MidiCommandId::TuneToggle);
    other.deviceName = "Other 1";
    const auto replaced = ReplaceDeviceMappings({rows[0], other}, "Test Deck 3", {});
    REQUIRE(replaced.size() == 1);
    CHECK(replaced[0].deviceName == "Other 1");
}
