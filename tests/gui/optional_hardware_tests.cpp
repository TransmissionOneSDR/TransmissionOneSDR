#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>

#include "optional_hardware.hpp"

using hl2::gui::LoupedeckInstalled;
using hl2::gui::OptionalDevice;
using hl2::gui::OptionalDeviceEnabled;
using hl2::gui::SetOptionalDeviceEnabled;
using hl2::gui::SetOptionalMarkerDirForTesting;

namespace {

void EnsureCoreApplication() {
    if (QCoreApplication::instance()) return;
    static int argc = 1;
    static char arg0[] = "hl2_tests";
    static char* argv[] = {arg0, nullptr};
    static QCoreApplication app(argc, argv);
}

// Settings in a throwaway folder and an installer-style "optional" folder next to the test program, both removed afterwards, so the
// operator's real settings are never read or changed.
struct Sandbox {
    QTemporaryDir settingsDir;
    QString oldOrg, oldApp;
    QSettings::Format oldFormat;
    QString optionalDir;

    Sandbox() {
        EnsureCoreApplication();
        oldOrg = QCoreApplication::organizationName();
        oldApp = QCoreApplication::applicationName();
        oldFormat = QSettings::defaultFormat();
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
        QCoreApplication::setOrganizationName("hl2-optional-hardware-test");
        QCoreApplication::setApplicationName("hl2-optional-hardware-test");
        optionalDir = settingsDir.path() + "/optional";   // private to this test: parallel test processes must not share marker files
        SetOptionalMarkerDirForTesting(optionalDir);
        QDir(optionalDir).removeRecursively();
    }
    ~Sandbox() {
        SetOptionalMarkerDirForTesting({});
        QDir(optionalDir).removeRecursively();
        QCoreApplication::setOrganizationName(oldOrg);
        QCoreApplication::setApplicationName(oldApp);
        QSettings::setDefaultFormat(oldFormat);
    }
    void Installed(std::initializer_list<const char*> ticked) {
        QDir().mkpath(optionalDir);
        QFile installed(optionalDir + "/installed.txt");
        REQUIRE(installed.open(QIODevice::WriteOnly));
        for (const char* name : ticked) {
            QFile flag(optionalDir + "/" + name + ".flag");
            REQUIRE(flag.open(QIODevice::WriteOnly));
        }
    }
};

} // namespace

TEST_CASE("Optional hardware: a build with no installer marker shows everything", "[gui][optional]") {
    Sandbox sandbox;
    CHECK(OptionalDeviceEnabled(OptionalDevice::Amplifier));
    CHECK(OptionalDeviceEnabled(OptionalDevice::AntennaSwitch));
    CHECK(OptionalDeviceEnabled(OptionalDevice::AntennaTuner));
    CHECK(OptionalDeviceEnabled(OptionalDevice::Rotator));
}

TEST_CASE("Optional hardware: a fresh install shows only what was ticked in the installer", "[gui][optional]") {
    Sandbox sandbox;
    sandbox.Installed({});   // nothing ticked
    CHECK_FALSE(OptionalDeviceEnabled(OptionalDevice::Amplifier));
    CHECK_FALSE(OptionalDeviceEnabled(OptionalDevice::AntennaSwitch));
    CHECK_FALSE(OptionalDeviceEnabled(OptionalDevice::AntennaTuner));
    CHECK_FALSE(OptionalDeviceEnabled(OptionalDevice::Rotator));

    sandbox.Installed({"amplifier", "rotator"});
    CHECK(OptionalDeviceEnabled(OptionalDevice::Amplifier));
    CHECK_FALSE(OptionalDeviceEnabled(OptionalDevice::AntennaSwitch));
    CHECK_FALSE(OptionalDeviceEnabled(OptionalDevice::AntennaTuner));
    CHECK(OptionalDeviceEnabled(OptionalDevice::Rotator));
}

TEST_CASE("Optional hardware: the operator's own choice beats the installer", "[gui][optional]") {
    Sandbox sandbox;
    sandbox.Installed({"amplifier"});
    SetOptionalDeviceEnabled(OptionalDevice::Amplifier, false);
    SetOptionalDeviceEnabled(OptionalDevice::Rotator, true);
    CHECK_FALSE(OptionalDeviceEnabled(OptionalDevice::Amplifier));
    CHECK(OptionalDeviceEnabled(OptionalDevice::Rotator));
    CHECK_FALSE(OptionalDeviceEnabled(OptionalDevice::AntennaTuner));   // untouched: still the installer's answer
}

TEST_CASE("Optional hardware: an upgrade never hides a device that was already in use", "[gui][optional]") {
    Sandbox sandbox;
    sandbox.Installed({});   // the new installer, nothing ticked
    QSettings().setValue("amplifier/port", "COM7");
    QSettings().setValue("antennaSwitchWindow/shown", true);
    QSettings().setValue("atr1000Window/shown", false);    // saved, but off: not in use
    QSettings().setValue("rotator/port", "");               // saved, but empty: not in use
    CHECK(OptionalDeviceEnabled(OptionalDevice::Amplifier));
    CHECK(OptionalDeviceEnabled(OptionalDevice::AntennaSwitch));
    CHECK_FALSE(OptionalDeviceEnabled(OptionalDevice::AntennaTuner));
    CHECK_FALSE(OptionalDeviceEnabled(OptionalDevice::Rotator));
}

TEST_CASE("The Loupedeck CT is shown only when the installer was told to add it", "[optional][loupedecksetup]") {
    {
        Sandbox sandbox;
        CHECK(LoupedeckInstalled());   // a development build or a plain unzip
    }
    {
        Sandbox sandbox;
        sandbox.Installed({"rotator"});
        CHECK_FALSE(LoupedeckInstalled());
        QSettings().setValue("ctLayoutWindow/shown", true);   // used before: the installer's No still counts
        CHECK_FALSE(LoupedeckInstalled());
    }
    {
        Sandbox sandbox;
        sandbox.Installed({"loupedeck"});
        CHECK(LoupedeckInstalled());
    }
}
