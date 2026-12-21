#include <catch2/catch_test_macros.hpp>

#include <QTemporaryDir>

#include "saved_layouts.hpp"

using namespace hl2::gui;

TEST_CASE("A saved layout holds places and style, not the radio or what the HUDs contain", "[layouts]") {
    CHECK(IsSavedLayoutKey("mainWindow/geometry"));
    CHECK(IsSavedLayoutKey("mainWindow/dockState"));
    CHECK(IsSavedLayoutKey("txMetersWindow/shown"));
    CHECK(IsSavedLayoutKey("gui/interfaceStyle"));
    CHECK(IsSavedLayoutKey("dialWindow/columns"));
    CHECK(IsSavedLayoutKey("customMeters/groupHudPos/g1"));
    CHECK(IsSavedLayoutKey("customMeters/groupStartup/g1"));
    CHECK_FALSE(IsSavedLayoutKey("customMeters/layout"));
    CHECK_FALSE(IsSavedLayoutKey("radio/lastFrequencyMhz"));
    CHECK_FALSE(IsSavedLayoutKey("tx/width"));
    CHECK_FALSE(IsSavedLayoutKey("savedLayouts/geometry"));
    CHECK(CleanLayoutName("  Contest / CW \\ 1 ") == "Contest - CW - 1");
    CHECK(CleanLayoutName("   ").isEmpty());
}

TEST_CASE("A layout is saved and put back at the next start, leaving other settings alone", "[layouts]") {
    QTemporaryDir folder;
    QSettings settings(folder.filePath("s.ini"), QSettings::IniFormat);
    settings.setValue("txMetersWindow/shown", true);
    settings.setValue("mainWindow/geometry", QByteArray("contest"));
    settings.setValue("radio/lastFrequencyMhz", 14.2);
    settings.setValue("customMeters/layout", "items before");
    RequestSaveLayout(settings, "Contest");
    RunLayoutRequest(settings);
    CHECK(SavedLayoutNames(settings) == QStringList{"Contest"});

    settings.setValue("txMetersWindow/shown", false);
    settings.setValue("mainWindow/geometry", QByteArray("casual"));
    settings.setValue("logbookWindow/shown", true);   // opened since: a layout without it closes it again
    settings.setValue("radio/lastFrequencyMhz", 7.1);
    settings.setValue("customMeters/layout", "items after");
    RequestApplyLayout(settings, "Contest");
    RunLayoutRequest(settings);
    CHECK(settings.value("txMetersWindow/shown").toBool());
    CHECK(settings.value("mainWindow/geometry").toByteArray() == QByteArray("contest"));
    CHECK_FALSE(settings.contains("logbookWindow/shown"));
    CHECK(settings.value("radio/lastFrequencyMhz").toDouble() == 7.1);
    CHECK(settings.value("customMeters/layout").toString() == "items after");
    CHECK_FALSE(settings.contains("layoutRequest/apply"));

    RequestApplyLayout(settings, "No such layout");
    RunLayoutRequest(settings);
    CHECK(settings.value("mainWindow/geometry").toByteArray() == QByteArray("contest"));
    DeleteSavedLayout(settings, "  ");
    CHECK(SavedLayoutNames(settings).size() == 1);
    DeleteSavedLayout(settings, "Contest");
    CHECK(SavedLayoutNames(settings).isEmpty());
}