// The first-start notice (2026-11-29): it stays while the work runs, shows what the work says, and returns when it is done.
#include <atomic>
#include <chrono>
#include <stdexcept>
#include <thread>

#include <QApplication>
#include <QDialog>
#include <QLabel>
#include <QTimer>
#include <catch2/catch_test_macros.hpp>

#include "setup_notice.hpp"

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
}  // namespace

TEST_CASE("The setup notice waits for the work, shows its status and cannot be dismissed", "[setupnotice]") {
    EnsureApp();
    std::atomic<bool> finished{false};
    QString shown;
    bool stillUp = false;
    QTimer::singleShot(400, qApp, [&] {
        for (QWidget* widget : QApplication::topLevelWidgets()) {
            auto* dialog = qobject_cast<QDialog*>(widget);
            if (!dialog || dialog->objectName() != "setupNotice") continue;
            dialog->reject();   // Escape: ignored
            stillUp = dialog->isVisible();
            if (auto* label = dialog->findChild<QLabel*>("setupNoticeStatus")) shown = label->text();
        }
    });
    RunWithSetupNotice("t", "e", [&] { std::this_thread::sleep_for(std::chrono::milliseconds(800)); finished = true; },
                       [] { return QStringLiteral("Planning size 64\n"); });
    CHECK(finished.load());
    CHECK(stillUp);
    CHECK(shown == "Planning size 64");
}

TEST_CASE("The setup notice passes the work's failure on", "[setupnotice]") {
    EnsureApp();
    CHECK_THROWS_AS(RunWithSetupNotice("t", "e", [] { throw std::runtime_error("no"); }, {}), std::runtime_error);
}
