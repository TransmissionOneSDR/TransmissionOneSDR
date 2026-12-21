// The right-click settings links (2026-11-29): which each HUD item gets, and that following one selects the right tabs. The tab and
// section titles are also checked against the Settings window's own source, so renaming one there cannot quietly break a link.
#include <set>

#include <QApplication>
#include <QComboBox>
#include <QFile>
#include <QGroupBox>
#include <QScrollArea>
#include <QTabWidget>
#include <QVBoxLayout>
#include <catch2/catch_test_macros.hpp>

#include "settings_links.hpp"

using namespace hl2::gui;

namespace {
void EnsureApp() {
    if (!QCoreApplication::instance()) {
        static int argc = 1;
        static char arg0[] = "hl2_widget_tests";
        static char* argv[] = {arg0, nullptr};
        static QApplication app(argc, argv);
    }
}

std::vector<SettingsLink> EveryLink() {
    std::vector<SettingsLink> all{SpectrumLookLink(), Terrain3DLink(1), Terrain3DLink(2), ReceiverLink(1), ReceiverLink(2), MeterLookLink()};
    for (int kind = 0; kind <= 31; ++kind) {
        for (const SettingsLink& link : HudSettingsLinks({{kind, "tx.fwd"}})) all.push_back(link);
    }
    for (const SettingsLink& link : HudSettingsLinks({{0, "atr.swr"}})) all.push_back(link);
    return all;
}
}  // namespace

TEST_CASE("Each HUD gets the settings of what it shows, once each", "[settingslinks]") {
    const auto antenna = HudSettingsLinks({{12, {}}});
    REQUIRE(antenna.size() == 1);
    CHECK(antenna[0].label == "Antenna switch settings...");
    CHECK(antenna[0].tabs == QStringList{"Connections", "Hardware"});
    CHECK(antenna[0].section == "Antenna Switch");

    CHECK(HudSettingsLinks({{11, {}}})[0].section == "Rotator");
    CHECK(HudSettingsLinks({{13, {}}})[0].section == "Amplifier");
    CHECK(HudSettingsLinks({{0, "atr.power"}})[0].section == "ATR-1000");
    CHECK(HudSettingsLinks({{18, {}}})[0].tabs == QStringList{"Transmit", "Voice Keyer"});

    const auto meters = HudSettingsLinks({{0, "tx.fwd"}, {0, "tx.alc"}, {11, {}}, {0, "rx1.smeter"}});
    REQUIRE(meters.size() == 2);
    CHECK(meters[0].label == "Meter style settings...");
    CHECK(meters[1].label == "Rotator settings...");

    CHECK(HudSettingsLinks({{1, {}}, {2, {}}, {16, {}}, {29, {}}}).empty());   // nothing of their own in Settings
    for (const SettingsLink& link : EveryLink()) {
        INFO(link.label.toStdString());
        CHECK(link.label.endsWith("..."));
        CHECK(link.tabs.size() >= 2);
    }
}

TEST_CASE("Following a link selects its tabs through nested pages and finds its section", "[settingslinks]") {
    EnsureApp();
    QTabWidget root;
    root.addTab(new QWidget, "Transmit");
    auto* devicesPage = new QWidget;
    auto* devicesLayout = new QVBoxLayout(devicesPage);
    auto* inner = new QTabWidget(devicesPage);
    devicesLayout->addWidget(inner);
    root.addTab(devicesPage, "Devices");
    inner->addTab(new QWidget, "TCI Server");
    auto* scroll = new QScrollArea;   // pages are wrapped in scroll areas
    auto* page = new QWidget;
    auto* layout = new QVBoxLayout(page);
    auto* rotator = new QGroupBox("Rotator", page);
    auto* combo = new QComboBox(page);
    combo->setObjectName("meterStyleCombo");
    layout->addWidget(rotator);
    layout->addWidget(combo);
    scroll->setWidget(page);
    inner->addTab(scroll, "External Devices");

    CHECK(SelectSettingsPage(&root, {"x...", {"Devices", "External Devices"}, "Rotator"}) == rotator);
    for (const ushort arrow : {0x25BE, 0x25B8}) {   // a foldable section, open or folded, as the real Settings window titles it
        rotator->setTitle(QString(QChar(arrow)) + " Rotator");
        CHECK(SelectSettingsPage(&root, {"x...", {"Devices", "External Devices"}, "Rotator"}) == rotator);
    }
    rotator->setTitle("Rotator");
    CHECK(root.currentIndex() == 1);
    CHECK(inner->currentIndex() == 1);
    CHECK(SelectSettingsPage(&root, {"x...", {"Devices", "External Devices"}, "meterStyleCombo"}) == combo);
    CHECK(SelectSettingsPage(&root, {"x...", {"Devices", "External Devices"}, {}}) == scroll);
    CHECK(SelectSettingsPage(&root, {"x...", {"Devices", "External Devices"}, "No such section"}) == scroll);
    CHECK(SelectSettingsPage(&root, {"x...", {"Devices", "No such page"}, {}}) == nullptr);
    CHECK(SelectSettingsPage(&root, {"x...", {"Transmit", "No inner tabs"}, {}}) == nullptr);
}

TEST_CASE("Every settings link names tabs and sections the Settings window really has", "[settingslinks]") {
    QFile source(QStringLiteral(HL2_SETTINGS_WINDOW_SOURCE));
    REQUIRE(source.open(QIODevice::ReadOnly));
    const QString code = QString::fromUtf8(source.readAll());
    std::set<QString> names;
    for (const SettingsLink& link : EveryLink()) {
        for (const QString& tab : link.tabs) names.insert(tab);
        if (link.section.isEmpty()) continue;
        if (link.section.endsWith("3D Terrain") || link.section == "Antenna Switch") names.insert(link.section);
        else names.insert(link.section);
    }
    for (const QString& name : names) {
        INFO(name.toStdString());
        CHECK(code.contains('"' + name + '"'));
    }
}
