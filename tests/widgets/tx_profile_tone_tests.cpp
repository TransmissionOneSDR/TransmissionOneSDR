// Quick tone written into stored transmit profiles (app/hl2_gui/profile_store.hpp).
#include <array>

#include <QCoreApplication>
#include <QSettings>
#include <catch2/catch_test_macros.hpp>

#include "profile_store.hpp"

TEST_CASE("Quick tone moves only its own bands in a stored profile, within the limits", "[widgets][profiles]") {
    const QString organisation = QCoreApplication::organizationName();
    const QString application = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName("hl2-tx-profile-test");   // a settings area of its own: never the program's
    QCoreApplication::setApplicationName("hl2-tx-profile-test");
    QSettings().clear();
    constexpr std::array<double, 4> bands{70.0, 300.0, 1000.0, 3000.0};

    CHECK_FALSE(hl2::gui::NudgeStoredTxTone("Wizard", 0, 1.0, bands, -20.0, 20.0));
    CHECK(hl2::gui::ListTxProfiles().isEmpty());

    {
        QSettings settings;
        for (int i = 0; i < 4; ++i) settings.setValue(QString("txProfiles/Wizard/eqBand%1").arg(i), 19.5);
        settings.setValue("txProfiles/Wizard/eqEnabled", false);
    }
    CHECK(hl2::gui::NudgeStoredTxTone("Wizard", 0, 1.0, bands, -20.0, 20.0));
    const QSettings settings;
    CHECK(settings.value("txProfiles/Wizard/eqBand0").toDouble() == 20.0);
    CHECK(settings.value("txProfiles/Wizard/eqBand1").toDouble() == 20.0);
    CHECK(settings.value("txProfiles/Wizard/eqBand2").toDouble() == 19.5);
    CHECK(settings.value("txProfiles/Wizard/eqBand3").toDouble() == 19.5);
    CHECK(settings.value("txProfiles/Wizard/eqEnabled").toBool());

    QSettings().clear();
    QCoreApplication::setOrganizationName(organisation);
    QCoreApplication::setApplicationName(application);
}
