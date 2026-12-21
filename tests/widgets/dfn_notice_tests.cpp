#include <QApplication>
#include <catch2/catch_test_macros.hpp>

#include <QPointer>
#include <QWidget>

#include "dfn_notice.hpp"

namespace {
void EnsureApp() {
    if (!QCoreApplication::instance()) {
        static int argc = 1;
        static char arg0[] = "hl2_widget_tests";
        static char* argv[] = {arg0, nullptr};
        static QApplication app(argc, argv);
    }
}
} // namespace

TEST_CASE("The DFN notice names the receiver, stays up and blocks nothing", "[dfn_notice]") {
    EnsureApp();
    QWidget window;
    QPointer<QMessageBox> box = hl2::gui::ShowDfnStoppedNotice(&window, 2);
    REQUIRE(box);
    CHECK(box->isVisible());
    CHECK_FALSE(box->isModal());
    CHECK(box->testAttribute(Qt::WA_ShowWithoutActivating));
    CHECK(box->windowTitle().contains("RX2"));
    CHECK(box->text().contains("RX2"));
    box->close();
}
