// The effect meters on their window and HUD (2026-12-14): the choices in the right-click menu.
#include <QApplication>
#include <QMenu>
#include <QSettings>
#include <QTemporaryDir>
#include <catch2/catch_test_macros.hpp>

#include "effect_meters.hpp"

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
// The choices are saved, so each test gets settings of its own, never the real ones.
struct KeptSettings {
    QTemporaryDir folder;
    QSettings::Format oldFormat = QSettings::defaultFormat();
    QString oldOrganisation = QCoreApplication::organizationName();
    QString oldApplication = QCoreApplication::applicationName();
    KeptSettings() {
        QCoreApplication::setOrganizationName("hl2-tests");
        QCoreApplication::setApplicationName("effect-meters");
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder.path());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        ReloadEffectMeterChoices();
    }
    ~KeptSettings() {
        QSettings::setDefaultFormat(oldFormat);
        QCoreApplication::setOrganizationName(oldOrganisation);
        QCoreApplication::setApplicationName(oldApplication);
        ReloadEffectMeterChoices();
    }
};
std::vector<EffectMeterSource> TwoMeters() {
    return {{"One", [] { return 1.0f; }, 10.0f, "-%1 dB", Qt::red}, {"Two", [] { return 2.0f; }, 10.0f, "%1%", Qt::blue}};
}
}  // namespace

TEST_CASE("Effect meters: the last one shown cannot be hidden", "[effectmeters]") {
    EnsureApp();
    const KeptSettings kept;
    EffectMetersView view(TwoMeters(), /*onHud=*/true);
    CHECK(view.Shown().size() == 2);
    view.SetShown("One", false);
    CHECK(view.Shown() == std::vector<QString>{"Two"});
    view.SetShown("Two", false);
    CHECK(view.Shown() == std::vector<QString>{"Two"});
    view.SetShown("One", true);
    CHECK(view.Shown().size() == 2);
}

TEST_CASE("Effect meters: the menu offers the background only on a HUD", "[effectmeters]") {
    EnsureApp();
    const KeptSettings kept;
    for (const bool onHud : {false, true}) {
        EffectMetersView view(TwoMeters(), onHud);
        QMenu menu;
        view.FillMenu(menu);
        CHECK(menu.actions().size() == (onHud ? 3 : 2));
    }
}

TEST_CASE("Effect meters: the style is shared and the size follows what is shown", "[effectmeters]") {
    EnsureApp();
    const KeptSettings kept;
    EffectMetersView window(TwoMeters(), false), hud(TwoMeters(), true);
    window.SetLook(EffectMeterLook::Dials);
    CHECK(hud.Look() == EffectMeterLook::Dials);
    CHECK(hud.NaturalSize() == EffectMetersSize(2, EffectMeterLook::Dials));
    window.SetShown("Two", false);
    CHECK(hud.NaturalSize() == EffectMetersSize(1, EffectMeterLook::Dials));
    hud.resize(300, 120);
    CHECK_FALSE(hud.grab().isNull());
}

TEST_CASE("Effect meters: a level with a scale below zero draws", "[effectmeters]") {
    EnsureApp();
    const KeptSettings kept;
    EffectMetersView view({{"Mic level", [] { return -12.0f; }, 0.0f, "%1 dB", Qt::green, -60.0f}}, /*onHud=*/false);
    view.resize(view.NaturalSize());
    CHECK_FALSE(view.grab().isNull());
}

TEST_CASE("Effect meters: a HUD takes only the height the meters need", "[effectmeters]") {
    EnsureApp();
    const KeptSettings kept;
    EffectMetersView hud(TwoMeters(), true);
    int refits = 0;
    hud.SetRefitHandler([&refits] { ++refits; });
    hud.resize(460, 100);
    hud.SetHudStyle(QFont(), false, kEffectMetersHudHeight);
    CHECK(hud.maximumHeight() == EffectMetersSize(2, EffectMeterLook::Bars).height());
    hud.SetShown("Two", false);
    CHECK(hud.maximumHeight() == EffectMetersSize(1, EffectMeterLook::Bars).height());
    hud.SetLook(EffectMeterLook::Leds);
    CHECK(hud.maximumHeight() == EffectMetersSize(1, EffectMeterLook::Leds).height());
    CHECK(refits == 3);
    if (const QString folder = qEnvironmentVariable("HL2_SNAPSHOT"); !folder.isEmpty()) {
        hud.SetShown("Two", true);
        for (int look = 0; look < 3; ++look) {
            hud.SetLook(static_cast<EffectMeterLook>(look));
            hud.SetHudStyle(QFont("Segoe UI"), true, kEffectMetersHudHeight);
            hud.resize(460, hud.maximumHeight());
            hud.grab().save(folder + QString("/hud%1.png").arg(look));
        }
    }
}
