#include <functional>
#include <memory>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QStringList>
#include <QThread>
#include <QWebSocket>
#include <QWebSocketServer>
#include <catch2/catch_test_macros.hpp>

#include "hl2/hardware/antenna_switch_controller.hpp"

// The antenna switch's transmit lock, checked on the wire: a loopback WebSocket server stands in for the switch and records every
// frame the controller really sends. No hardware.

namespace {

void EnsureCoreApplication() {
    if (QCoreApplication::instance()) return;
    static int argc = 1;
    static char arg0[] = "hl2_tests";
    static char* argv[] = {arg0, nullptr};
    static QCoreApplication app(argc, argv);
}

bool WaitFor(const std::function<bool()>& done, int timeoutMs) {
    QElapsedTimer timer;
    timer.start();
    while (!done()) {
        if (timer.elapsed() > timeoutMs) return false;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(2);
    }
    return true;
}

} // namespace

TEST_CASE("Antenna switch sends nothing that can move it while changes are blocked", "[antenna][safety]") {
    EnsureCoreApplication();
    QWebSocketServer server("fake antenna switch", QWebSocketServer::NonSecureMode);
    REQUIRE(server.listen(QHostAddress::LocalHost, 0));
    QStringList received;
    std::unique_ptr<QWebSocket> peer;
    QObject::connect(&server, &QWebSocketServer::newConnection, &server, [&] {
        peer.reset(server.nextPendingConnection());
        QObject::connect(peer.get(), &QWebSocket::textMessageReceived, &server, [&](const QString& m) { received << m; });
    });

    hl2::hardware::AntennaSwitchController controller;
    bool transmitting = true;
    controller.SetChangeBlocker([&] { return transmitting; });
    controller.Connect(QString("127.0.0.1:%1").arg(server.serverPort()));
    REQUIRE(WaitFor([&] { return controller.IsConnected() && peer; }, 15000));

    CHECK(controller.ChangesBlocked());
    CHECK_FALSE(controller.SelectAntenna(0));
    CHECK_FALSE(controller.SetAuto(true));
    CHECK_FALSE(controller.SetAuto(false));
    controller.SendBand(5);
    CHECK_FALSE(WaitFor([&] { return !received.isEmpty(); }, 300));

    transmitting = false;
    CHECK(controller.SelectAntenna(0));
    CHECK(controller.SetAuto(true));
    controller.SendBand(5);   // the blocked send was not remembered, so the same band still goes out
    REQUIRE(WaitFor([&] { return received.size() >= 3; }, 15000));
    CHECK(received == QStringList{R"({"action":"toggle","id":0})", R"({"action":"setAuto","val":true})", R"({"action":"band","band":5})"});

    controller.Disconnect();
}
