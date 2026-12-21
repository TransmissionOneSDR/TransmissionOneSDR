#include <QCoreApplication>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QNetworkDatagram>
#include <QThread>
#include <QUdpSocket>
#include <catch2/catch_test_macros.hpp>

#include "hl2/tci/tci_discovery.hpp"
#include "hl2/tci/tci_server.hpp"
#include "tci_test_ports.hpp"

using namespace hl2::tci;

namespace {
void EnsureCoreApplication() {
    if (QCoreApplication::instance()) return;
    static int argc = 1;
    static char arg0[] = "hl2_tests";
    static char* argv[] = {arg0, nullptr};
    static QCoreApplication app(argc, argv);
}
} // namespace

TEST_CASE("Discovery messages round trip and reject junk", "[tci][discovery]") {
    CHECK(IsDiscoveryRequest(BuildDiscoveryRequest()));
    CHECK_FALSE(IsDiscoveryRequest("hello"));
    CHECK_FALSE(IsDiscoveryRequest("TOSDR-DISCOVER 2"));

    DiscoveredPc pc;
    pc.name = "SHACK-PC";
    pc.port = 50001;
    pc.tokenRequired = true;
    const auto back = ParseDiscoveryReply(BuildDiscoveryReply(pc));
    REQUIRE(back.has_value());
    CHECK(back->name == "SHACK-PC");
    CHECK(back->port == 50001);
    CHECK(back->tokenRequired);

    CHECK_FALSE(ParseDiscoveryReply("TOSDR-HERE 1 {not json"));
    CHECK_FALSE(ParseDiscoveryReply("TOSDR-HERE 1 {\"name\":\"x\",\"port\":0}"));
    CHECK_FALSE(ParseDiscoveryReply("TOSDR-HERE 1 {\"name\":\"x\",\"port\":70000}"));
    CHECK_FALSE(ParseDiscoveryReply("something else"));
    CHECK_FALSE(ParseDiscoveryReply(QByteArray(2000, 'x')));
}

TEST_CASE("TciServer answers a discovery request, and never reveals the token", "[tci][discovery]") {
    EnsureCoreApplication();
    constexpr quint16 kTestDiscoveryPort = 50992;
    TciServer server;
    server.SetDiscoveryPort(kTestDiscoveryPort);
    server.SetAccessToken("super-secret-token");
    quint16 tciPort = 0;
    for (quint16 p = hl2::tci::testing::NextPort(), end = p + 40; p < end && tciPort == 0; ++p) {
        server.Start(p, QHostAddress::AnyIPv4);
        if (server.IsRunning()) tciPort = p;
    }
    REQUIRE(tciPort != 0);
    REQUIRE(server.DiscoveryActive());

    QUdpSocket phone;
    REQUIRE(phone.bind(QHostAddress::LocalHost, 0));
    phone.writeDatagram(BuildDiscoveryRequest(), QHostAddress::LocalHost, kTestDiscoveryPort);

    QElapsedTimer timer;
    timer.start();
    while (!phone.hasPendingDatagrams() && timer.elapsed() < 3000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(2);
    }
    REQUIRE(phone.hasPendingDatagrams());
    const QByteArray reply = phone.receiveDatagram().data();
    const auto pc = ParseDiscoveryReply(reply);
    REQUIRE(pc.has_value());
    CHECK(pc->port == tciPort);
    CHECK(pc->tokenRequired);
    CHECK_FALSE(reply.contains("super-secret-token"));

    // Anything that is not a discovery request gets no answer.
    phone.writeDatagram("who are you", QHostAddress::LocalHost, kTestDiscoveryPort);
    timer.restart();
    while (timer.elapsed() < 300) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    CHECK_FALSE(phone.hasPendingDatagrams());
    server.Stop();
}

TEST_CASE("TciServer stays silent when bound to this PC only or when discovery is off", "[tci][discovery]") {
    EnsureCoreApplication();
    {
        TciServer server;
        server.SetDiscoveryPort(50993);
        for (quint16 p = hl2::tci::testing::NextPort(), end = p + 40; p < end && !server.IsRunning(); ++p) server.Start(p, QHostAddress::LocalHost);
        REQUIRE(server.IsRunning());
        CHECK_FALSE(server.DiscoveryActive());
        server.Stop();
    }
    {
        TciServer server;
        server.SetDiscoveryPort(50994);
        server.SetDiscoveryEnabled(false);
        for (quint16 p = hl2::tci::testing::NextPort(), end = p + 40; p < end && !server.IsRunning(); ++p) server.Start(p, QHostAddress::AnyIPv4);
        REQUIRE(server.IsRunning());
        CHECK_FALSE(server.DiscoveryActive());
        server.Stop();
    }
}

TEST_CASE("Pairing messages round trip and reject junk", "[tci][discovery]") {
    PairRequest request{"Pixel 8", "4821", "9f3c2ab41d7e"};
    const auto back = ParsePairRequest(BuildPairRequest(request));
    REQUIRE(back.has_value());
    CHECK(back->name == "Pixel 8");
    CHECK(back->code == "4821");
    CHECK(back->nonce == "9f3c2ab41d7e");

    CHECK_FALSE(ParsePairRequest(BuildPairRequest({"x", "482", "9f3c2ab41d7e"})));       // code must be 4 digits
    CHECK_FALSE(ParsePairRequest(BuildPairRequest({"x", "48a1", "9f3c2ab41d7e"})));
    CHECK_FALSE(ParsePairRequest(BuildPairRequest({"x", "4821", "short"})));             // nonce too short
    CHECK_FALSE(ParsePairRequest(BuildPairRequest({"", "4821", "9f3c2ab41d7e"})));       // needs a name
    CHECK_FALSE(ParsePairRequest("TOSDR-PAIR 1 nonsense"));

    const auto allowed = ParsePairReply(BuildPairReply({"9f3c2ab41d7e", true, "tok123"}));
    REQUIRE(allowed.has_value());
    CHECK(allowed->allowed);
    CHECK(allowed->token == "tok123");
    const auto denied = ParsePairReply(BuildPairReply({"9f3c2ab41d7e", false, "ignored"}));
    REQUIRE(denied.has_value());
    CHECK_FALSE(denied->allowed);
    CHECK(denied->token.isEmpty());
    CHECK_FALSE(BuildPairReply({"9f3c2ab41d7e", false, "secret"}).contains("secret"));
}

TEST_CASE("Pairing hands the token over only after the operator allows it", "[tci][discovery]") {
    EnsureCoreApplication();
    constexpr quint16 kPort = 50995;
    TciServer server;
    server.SetDiscoveryPort(kPort);
    server.SetAccessToken("the-real-token");
    bool started = false;
    for (quint16 p = hl2::tci::testing::NextPort(), end = p + 40; p < end && !started; ++p) {
        server.Start(p, QHostAddress::AnyIPv4);
        started = server.IsRunning();
    }
    REQUIRE(started);

    int requests = 0;
    QString seenName, seenCode;
    QObject::connect(&server, &TciServer::PairingRequested, [&](const QString& name, const QString& code) {
        ++requests;
        seenName = name;
        seenCode = code;
    });

    QUdpSocket phone;
    REQUIRE(phone.bind(QHostAddress::LocalHost, 0));
    auto pump = [](int ms, const std::function<bool()>& done) {
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < ms && !done()) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            QThread::msleep(2);
        }
        return done();
    };

    // Asked, but not yet decided: nothing may come back.
    phone.writeDatagram(BuildPairRequest({"Pixel 8", "4821", "aaaaaaaa1111"}), QHostAddress::LocalHost, kPort);
    REQUIRE(pump(3000, [&] { return requests == 1; }));
    CHECK(seenName == "Pixel 8");
    CHECK(seenCode == "4821");
    CHECK_FALSE(pump(300, [&] { return phone.hasPendingDatagrams(); }));

    // A second request while the first waits is ignored.
    phone.writeDatagram(BuildPairRequest({"Other", "1111", "bbbbbbbb2222"}), QHostAddress::LocalHost, kPort);
    pump(300, [&] { return requests > 1; });
    CHECK(requests == 1);

    // Allowed: the token comes back, tagged with the first request's nonce.
    REQUIRE(server.CompletePairing(true));
    REQUIRE(pump(3000, [&] { return phone.hasPendingDatagrams(); }));
    const auto reply = ParsePairReply(phone.receiveDatagram().data());
    REQUIRE(reply.has_value());
    CHECK(reply->allowed);
    CHECK(reply->token == "the-real-token");
    CHECK(reply->nonce == "aaaaaaaa1111");
    CHECK_FALSE(server.CompletePairing(true));   // nothing is waiting any more

    // Denied: no token, and the phone is told.
    phone.writeDatagram(BuildPairRequest({"Pixel 8", "7777", "cccccccc3333"}), QHostAddress::LocalHost, kPort);
    REQUIRE(pump(3000, [&] { return requests == 2; }));
    REQUIRE(server.CompletePairing(false));
    REQUIRE(pump(3000, [&] { return phone.hasPendingDatagrams(); }));
    const QByteArray deniedBytes = phone.receiveDatagram().data();
    CHECK_FALSE(deniedBytes.contains("the-real-token"));
    const auto denied = ParsePairReply(deniedBytes);
    REQUIRE(denied.has_value());
    CHECK_FALSE(denied->allowed);
    server.Stop();
}
