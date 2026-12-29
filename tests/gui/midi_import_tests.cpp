#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QStringList>
#include <QTemporaryDir>

#include "hl2/midi/midi_import.hpp"
#include "hl2/wdsp/wdsp_channel.hpp"

using namespace hl2::midi;

namespace {
QString WriteFile(QTemporaryDir& dir, const QString& text) {
    const QString path = dir.filePath("mapping.m2c");
    QFile f(path);
    REQUIRE(f.open(QIODevice::WriteOnly | QIODevice::Text));
    f.write(text.toUtf8());
    return path;
}

QString NativeEntry(int controlId, const char* name, int catCmdId) {
    return QString("  <Loupedeck_x0020_CT>\n    <MidiControlId>%1</MidiControlId>\n    <MidiControlName>%2</MidiControlName>\n"
                   "    <MidiControlType>1</MidiControlType>\n    <CatCmdId>%3</CatCmdId>\n  </Loupedeck_x0020_CT>\n")
        .arg(controlId)
        .arg(name)
        .arg(catCmdId);
}

const char* kNativeHeader =
    "<?xml version=\"1.0\" standalone=\"yes\"?>\n<ExportMidi2Cat>\n"
    "  <xs:schema id=\"ExportMidi2Cat\" xmlns=\"\" xmlns:xs=\"http://www.w3.org/2001/XMLSchema\">\n"
    "    <xs:element name=\"Loupedeck_x0020_CT\"><xs:complexType><xs:sequence>\n"
    "      <xs:element name=\"MidiControlId\" type=\"xs:int\" />\n"
    "    </xs:sequence></xs:complexType></xs:element>\n"
    "  </xs:schema>\n";
} // namespace

TEST_CASE("Thetis native Midi2Cat export: control id is decoded to channel, CC number and command", "[midi][import]") {
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    // Thetis packs the id as (CC number << 16) | (channel << 8) | status.
    // 200382 = 0x030EBE: CC 3, channel 15 (status 0xBE), Thetis command 13 = MOX.
    // 65969 = 0x0101B1: CC 1, channel 2 (status 0xB1), command 212 = Mic Gain.
    // (7 << 16) | (3 << 8) | 0xB3 = CC 7, channel 4, command 81 = Band 40m.
    const int band40 = (7 << 16) | (3 << 8) | 0xB3;
    const QString text = QString(kNativeHeader) + NativeEntry(200382, "MOX", 13) + NativeEntry(65969, "MIC GAIN", 212) +
                         NativeEntry(band40, "BAND 40", 81) + NativeEntry((9 << 16) | 0xB5, "SOMETHING ELSE", 9999) + "</ExportMidi2Cat>\n";

    const MidiImportResult result = ImportThetisM2cFile(WriteFile(dir, text), "Loupedeck CT", {"160m", "80m", "40m", "20m"});
    REQUIRE(result.error.isEmpty());
    REQUIRE(result.entries.size() == 4);
    REQUIRE(result.mappings.size() == 3);

    CHECK(result.mappings[0].command == MidiCommandId::PttToggle);
    CHECK(result.mappings[0].channel == 14);
    CHECK(result.mappings[0].ccOrNote == 3);
    CHECK(result.mappings[0].messageType == MidiMessageType::ControlChange);
    CHECK(result.mappings[0].deviceName == "Loupedeck CT");

    CHECK(result.mappings[1].command == MidiCommandId::MicGainAdjust);
    CHECK(result.mappings[1].channel == 1);
    CHECK(result.mappings[1].ccOrNote == 1);

    CHECK(result.mappings[2].command == MidiCommandId::BandSelectDirect);
    CHECK(result.mappings[2].parameter == 2); // "40m" in the live band list
    CHECK(result.mappings[2].channel == 3);
    CHECK(result.mappings[2].ccOrNote == 7);

    CHECK_FALSE(result.entries[3].mapped); // an unknown Thetis command is reported, not dropped silently
}

TEST_CASE("Thetis native Midi2Cat export: a later mapping on the same MIDI control supersedes an earlier one", "[midi][import]") {
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const int sameControl = (5 << 16) | 0xB0;
    const QString text = QString(kNativeHeader) + NativeEntry(sameControl, "VOX", 14) + NativeEntry(sameControl, "TUNE", 76) + "</ExportMidi2Cat>\n";
    const MidiImportResult result = ImportThetisM2cFile(WriteFile(dir, text), "dev", {});
    REQUIRE(result.error.isEmpty());
    REQUIRE(result.mappings.size() == 1);
    CHECK(result.mappings[0].command == MidiCommandId::TuneToggle);
    CHECK_FALSE(result.entries[0].mapped);
    CHECK(result.entries[1].mapped);
}

TEST_CASE("The older hand-written <Command> .m2c layout still imports", "[midi][import]") {
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const QString text =
        "<?xml version=\"1.0\"?>\n<MidiControllerDefinitions>\n<Controller Channel=\"1\">\n<Command>\n"
        "<MidiMessage Type=\"CC\" Number=\"7\"/>\n<ThetisFunction>MOX</ThetisFunction>\n<InputType>Button</InputType>\n<Name>PTT</Name>\n"
        "</Command>\n</Controller>\n</MidiControllerDefinitions>\n";
    const MidiImportResult result = ImportThetisM2cFile(WriteFile(dir, text), "dev", {});
    REQUIRE(result.error.isEmpty());
    REQUIRE(result.mappings.size() == 1);
    CHECK(result.mappings[0].command == MidiCommandId::PttToggle);
    CHECK(result.mappings[0].ccOrNote == 7);
}
