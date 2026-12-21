#include <QCoreApplication>
#include <QElapsedTimer>

#include <catch2/catch_test_macros.hpp>

#include "hl2/freedv/freedv_reporter_client.hpp"

namespace {
void EnsureApp() {
    if (QCoreApplication::instance()) return;
    static int argc = 1;
    static char name[] = "hl2_tests";
    static char* argv[] = {name, nullptr};
    static QCoreApplication app(argc, argv);
}

template <class Done> bool RunUntil(Done done, int ms) {
    QElapsedTimer timer;
    timer.start();
    while (!done() && timer.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    return done();
}
} // namespace

TEST_CASE("FreeDV Reporter reports a failed connection and keeps trying until disconnected", "[freedvreporter]") {
    EnsureApp();
    hl2::freedv::FreeDvReporterClient client;
    int failures = 0, wait = 0;
    QString why;
    QObject::connect(&client, &hl2::freedv::FreeDvReporterClient::connectionFailed, &client, [&](const QString& reason, int seconds) {
        ++failures;
        why = reason;
        wait = seconds;
    });

    client.Connect("127.0.0.1:1", "", "", "test", false, false);   // nothing listens there
    REQUIRE(RunUntil([&] { return failures >= 1; }, 15000));
    CHECK_FALSE(why.isEmpty());
    CHECK(wait == 5);
    REQUIRE(RunUntil([&] { return failures >= 2; }, 20000));
    CHECK(wait == 10);
    CHECK_FALSE(client.IsConnected());

    client.Disconnect();
    CHECK_FALSE(RunUntil([&] { return failures >= 3; }, 12000));
}

// Needs the internet, so it only runs when asked for: hl2_tests "[reporterlive]" (view only, sends no call sign).
TEST_CASE("FreeDV Reporter connects to the real server", "[.reporterlive]") {
    EnsureApp();
    hl2::freedv::FreeDvReporterClient client;
    int stations = 0;
    QObject::connect(&client, &hl2::freedv::FreeDvReporterClient::stationUpdated, &client, [&] { ++stations; });
    QObject::connect(&client, &hl2::freedv::FreeDvReporterClient::connectionFailed, &client,
                     [](const QString& reason, int) { UNSCOPED_INFO("failed: " << reason.toStdString()); });

    client.Connect(hl2::freedv::FreeDvReporterClient::kDefaultHostname, "", "", "test", false);
    REQUIRE(RunUntil([&] { return client.IsConnected(); }, 30000));
    CHECK(stations > 0);
}
