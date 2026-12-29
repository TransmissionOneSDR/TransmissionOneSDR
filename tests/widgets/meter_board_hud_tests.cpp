// A TX / RX meters board on a HUD (2026-12-26): picking another layout gives the board that layout's height at once.
#include <QAction>
#include <QApplication>
#include <QMenu>
#include <QSettings>
#include <QTemporaryDir>
#include <catch2/catch_test_macros.hpp>

#include "rx_board.hpp"
#include "tx_board.hpp"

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
// The layout is saved, so the test gets settings of its own, never the real ones.
struct KeptSettings {
    QTemporaryDir folder;
    QSettings::Format oldFormat = QSettings::defaultFormat();
    QString oldOrganisation = QCoreApplication::organizationName();
    QString oldApplication = QCoreApplication::applicationName();
    KeptSettings() {
        QCoreApplication::setOrganizationName("hl2-tests");
        QCoreApplication::setApplicationName("meter-board-hud");
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder.path());
        QSettings::setDefaultFormat(QSettings::IniFormat);
    }
    ~KeptSettings() {
        QSettings::setDefaultFormat(oldFormat);
        QCoreApplication::setOrganizationName(oldOrganisation);
        QCoreApplication::setApplicationName(oldApplication);
    }
};
void Pick(QMenu& menu, const QString& name) {
    for (QAction* action : menu.findChildren<QAction*>()) {
        if (action->text() == name) {
            action->trigger();
            return;
        }
    }
    FAIL("no such layout in the menu: " << name.toStdString());
}
}  // namespace

TEST_CASE("Meter boards: a HUD board takes the height of a newly picked layout", "[meterboard]") {
    EnsureApp();
    const KeptSettings kept;
    QSettings().setValue("txMeters/look", static_cast<int>(TxMeterLook::Grouped));
    QSettings().setValue("rxMeters/look", static_cast<int>(RxMeterLook::Grouped));
    TxBoard tx;
    RxBoard rx;
    int txRefits = 0, rxRefits = 0;
    tx.SetRefitHandler([&txRefits] { ++txRefits; });
    rx.SetRefitHandler([&rxRefits] { ++rxRefits; });
    tx.SetHudHeight(TxBoard::kDesignHeight);
    rx.SetHudHeight(RxBoard::kDesignHeight);
    CHECK(tx.maximumHeight() == TxBoard::DesignHeight(TxMeterLook::Grouped));
    CHECK(rx.maximumHeight() == RxBoard::DesignHeight(RxMeterLook::Grouped));

    QMenu txMenu, rxMenu;
    AddTxMeterLookMenu(txMenu, {});
    AddRxMeterLookMenu(rxMenu, {});
    Pick(txMenu, "Signal chain");
    Pick(rxMenu, "Big S-meter");
    CHECK(tx.maximumHeight() == TxBoard::kDesignHeight);
    CHECK(rx.maximumHeight() == RxBoard::kDesignHeight);
    CHECK(txRefits == 1);
    CHECK(rxRefits == 1);
}
