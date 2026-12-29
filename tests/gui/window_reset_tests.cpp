// The installer's "reset the window layout and HUDs" choice (2026-11-27), tried on a temporary settings file, never the registry.
#include <QSettings>
#include <QTemporaryDir>
#include <catch2/catch_test_macros.hpp>

#include "window_reset.hpp"

using namespace hl2::gui;

TEST_CASE("Window layout and HUD settings are told apart from everything else", "[gui][windowreset]") {
    for (const char* key : {"mainWindow/geometry", "mainWindow/dockState", "rxMetersWindow/pos", "rxMetersWindow/width", "txMicWizardWindow/height", "heardWindow/shown",
                            "youtubeChat/geometry", "qslViewer/geometry", "txMetersWindow/spectrumFloating", "txMetersWindow/spectrumPanelGeometry",
                            "customMeters/layout", "customMeters/groupHudPos/abc", "customMetersWindow/appearanceOpen", "gui/autoOpen_Rotator",
                            "gui/spectrumWaterfallSplitter", "gui/rx1ControlsOnSpectrum", "logo/x"}) {
        INFO(key);
        CHECK(IsWindowLayoutSettingKey(key));
    }
    for (const char* key : {"digitalDecodesWindow/showFt8", "cwSkimmerWindow/callsOnly", "beaconWindow/receiver", "rxMeters/titlePercent",
                            "amplifierWindow/titlePercent", "tx/width", "captionHud/size", "dxcluster/hamCallsign", "audio/outputDeviceId",
                            "gui/accentColorPreset", "stream/sizeWidth", "installer/resetWindowsAndHuds"}) {
        INFO(key);
        CHECK_FALSE(IsWindowLayoutSettingKey(key));
    }
}

TEST_CASE("A requested window reset removes the layout once, keeps the rest and backs up what it removed", "[gui][windowreset]") {
    QTemporaryDir dir;
    QSettings settings(dir.filePath("live.ini"), QSettings::IniFormat);
    QSettings backup(dir.filePath("backup.ini"), QSettings::IniFormat);
    settings.setValue("mainWindow/geometry", "place");
    settings.setValue("customMeters/layout", "[huds]");
    settings.setValue("dxcluster/hamCallsign", "TEST1");

    CHECK(ApplyRequestedWindowReset(settings, &backup) == 0);   // not asked for: nothing changes
    CHECK(settings.contains("customMeters/layout"));

    settings.setValue(kWindowResetRequestKey, 1);   // as the installer writes it
    CHECK(ApplyRequestedWindowReset(settings, &backup) == 2);
    CHECK_FALSE(settings.contains("mainWindow/geometry"));
    CHECK_FALSE(settings.contains("customMeters/layout"));
    CHECK_FALSE(settings.contains(kWindowResetRequestKey));
    CHECK(settings.value("dxcluster/hamCallsign").toString() == "TEST1");
    CHECK(backup.value("customMeters/layout").toString() == "[huds]");
    CHECK(settings.value("txMetersWindow/shown").toBool());   // the fresh-install windows open
    CHECK(settings.value("rxMetersWindow/shown").toBool());
    CHECK(settings.value("gui/autoOpen_TX Meters").toBool());

    settings.setValue("mainWindow/geometry", "new place");
    CHECK(ApplyRequestedWindowReset(settings, &backup) == 0);   // used up: the next start keeps the layout
    CHECK(settings.contains("mainWindow/geometry"));
}

TEST_CASE("A fresh install starts with every meter shown, Power and SWR inside TX Meters", "[gui][windowreset]") {
    QTemporaryDir dir;
    QSettings settings(dir.filePath("fresh.ini"), QSettings::IniFormat);
    SetFreshInstallMeters(settings);
    CHECK(settings.value("txMeters/look", 1).toInt() == 0);
    CHECK(settings.value("rxMeters/look", 1).toInt() == 0);
    CHECK_FALSE(settings.value("txPowerSwrOwnWindow/shown", false).toBool());
}

TEST_CASE("A requested noise reset takes the receive noise settings only, once, with a backup", "[gui][windowreset]") {
    QTemporaryDir dir;
    QSettings settings(dir.filePath("live.ini"), QSettings::IniFormat);
    QSettings backup(dir.filePath("backup.ini"), QSettings::IniFormat);
    const QStringList noise{"rx/dfnLimit", "rx/snbEnabled", "rx2/nr3Enabled", "rx/nnrStrength", "rx/nb2Mode", "rx/expert/snbPasses"};
    const QStringList other{"rx/guardRxOnTx", "rx/agcMode", "rx/anfTaps", "rx2/anfGain", "rx/expert/agcMaxInput", "tx/noiseReduction/enabled", "tx/noiseReduction/depthDb"};
    for (const QString& key : noise + other) settings.setValue(key, "mine");

    CHECK(ApplyRequestedNoiseReset(settings, &backup) == 0);   // not asked for
    settings.setValue(kNoiseResetRequestKey, 1);
    CHECK(ApplyRequestedNoiseReset(settings, &backup) == noise.size());
    for (const QString& key : noise) {
        CHECK_FALSE(settings.contains(key));
        CHECK(backup.value(key).toString() == "mine");
    }
    for (const QString& key : other) CHECK(settings.value(key).toString() == "mine");
    CHECK_FALSE(settings.contains(kNoiseResetRequestKey));
}
