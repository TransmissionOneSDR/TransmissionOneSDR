// Guards for settings that are read back at start-up: a damaged or imported settings file must not be able to make the program
// run out of memory, loop for ever or accept a duplicate. (Audit pass 3, 2026-11-11.)
#include <catch2/catch_test_macros.hpp>

#include <chrono>

#include <QCoreApplication>
#include <QSettings>
#include <QTemporaryDir>

#include "cat_serial_port.hpp"
#include "custom_gradient.hpp"
#include "hl2/midi/midi_mapping.hpp"

using namespace hl2::midi;

namespace {

void EnsureCoreApplication() {
    if (QCoreApplication::instance()) return;
    static int argc = 1;
    static char arg0[] = "hl2_tests";
    static char* argv[] = {arg0, nullptr};
    static QCoreApplication app(argc, argv);
}

// Settings in a throwaway folder, so the operator's real settings are never read or changed.
struct SettingsSandbox {
    QTemporaryDir dir;
    QString oldOrg, oldApp;
    QSettings::Format oldFormat;
    SettingsSandbox() {
        EnsureCoreApplication();
        oldOrg = QCoreApplication::organizationName();
        oldApp = QCoreApplication::applicationName();
        oldFormat = QSettings::defaultFormat();
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
        QCoreApplication::setOrganizationName("hl2-settings-guard-test");
        QCoreApplication::setApplicationName("hl2-settings-guard-test");
    }
    ~SettingsSandbox() {
        QCoreApplication::setOrganizationName(oldOrg);
        QCoreApplication::setApplicationName(oldApp);
        QSettings::setDefaultFormat(oldFormat);
    }
};

MidiMapping Mapping(int cc, MidiCommandId command = MidiCommandId::VfoTuneStep, int parameter = 0) {
    MidiMapping m;
    m.deviceName = "Test pad";
    m.channel = 1;
    m.messageType = MidiMessageType::ControlChange;
    m.ccOrNote = cc;
    m.command = command;
    m.parameter = parameter;
    return m;
}

} // namespace

TEST_CASE("MIDI mappings: merging the same set twice adds nothing the second time", "[gui][midi][settings]") {
    std::vector<MidiMapping> have = {Mapping(10)};
    const std::vector<MidiMapping> imported = {Mapping(10), Mapping(11), Mapping(12, MidiCommandId::VfoTuneStep, 3)};
    CHECK(MergeMappings(have, imported) == 2);   // CC 10 was already there
    CHECK(have.size() == 3);
    CHECK(MergeMappings(have, imported) == 0);
    CHECK(have.size() == 3);
}

TEST_CASE("MIDI mappings: the same control with another parameter or device is a different mapping", "[gui][midi][settings]") {
    CHECK_FALSE(SameMapping(Mapping(10, MidiCommandId::VfoTuneStep, 0), Mapping(10, MidiCommandId::VfoTuneStep, 1)));
    MidiMapping other = Mapping(10);
    other.deviceName = "Another pad";
    CHECK_FALSE(SameMapping(Mapping(10), other));
    CHECK(SameMapping(Mapping(10), Mapping(10)));
}

TEST_CASE("MIDI mappings: a huge stored array size is bounded when loading", "[gui][midi][settings]") {
    SettingsSandbox sandbox;
    {
        QSettings settings;
        settings.setValue("MidiMappings/size", 2000000000);
    }
    const auto start = std::chrono::steady_clock::now();
    const auto loaded = MidiMappingStore::Load();   // must not reserve two billion entries or loop that many times
    CHECK(loaded.size() <= 4096);
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(30));
}

TEST_CASE("Custom gradients: huge stored gradient and stop counts are bounded when loading", "[gui][settings]") {
    SettingsSandbox sandbox;
    {
        QSettings settings;
        settings.setValue("customGradients/size", 2000000000);
        settings.setValue("customGradients/1/id", "g1");
        settings.setValue("customGradients/1/name", "Damaged");
        settings.setValue("customGradients/1/stops/size", 2000000000);
    }
    const auto start = std::chrono::steady_clock::now();
    auto& library = hl2::gui::CustomGradientLibrary::Instance();
    library.Load();
    CHECK(library.Gradients().size() <= 500);
    for (const auto& gradient : library.Gradients()) CHECK(gradient.stops.size() <= 256);
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(60));
}

TEST_CASE("CAT serial settings: values outside the offered choices fall back to the defaults", "[gui][settings][cat]") {
    hl2::gui::CatPortConfig bad;
    bad.dataBits = 5;
    bad.parity = 9;
    bad.stopBits = 3;
    bad.flowControl = -1;
    bad.baud = 0;
    bad.Sanitize();
    CHECK(bad.dataBits == 8);
    CHECK(bad.parity == 0);
    CHECK(bad.stopBits == 1);
    CHECK(bad.flowControl == 0);
    CHECK(bad.baud == 9600);
}

TEST_CASE("CAT serial settings: every offered choice is left alone", "[gui][settings][cat]") {
    hl2::gui::CatPortConfig good;
    good.dataBits = 7;
    good.parity = 2;
    good.stopBits = 2;
    good.flowControl = 2;
    good.baud = 115200;
    const hl2::gui::CatPortConfig before = good;
    good.Sanitize();
    CHECK(good == before);
}
