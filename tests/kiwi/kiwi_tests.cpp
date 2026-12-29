#include <catch2/catch_test_macros.hpp>

#include "hl2/kiwi/kiwi_protocol.hpp"

TEST_CASE("KiwiSDR filter width", "[kiwi]") {
    using hl2::kiwi::PassbandFor;
    CHECK(PassbandFor("USB").high == 2700);
    CHECK(PassbandFor("USB", 4000).low == 100);
    CHECK(PassbandFor("USB", 4000).high == 4100);
    CHECK(PassbandFor("LSB", 9000).low == -5900);
    CHECK(PassbandFor("AM", 6000).low == -3000);
    CHECK(PassbandFor("CWL", 100).low == -550);
    CHECK(PassbandFor("CWL", 100).high == -450);
}

#include "hl2/kiwi/kiwi_client.hpp"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QWebSocketServer>
#include <functional>

using namespace hl2::kiwi;

TEST_CASE("KiwiSDR addresses are read with the usual port", "[kiwi]") {
    REQUIRE(ParseAddress("example.net"));
    CHECK(ParseAddress("example.net")->port == 8073);
    CHECK(ParseAddress("http://example.net:9000/")->port == 9000);
    CHECK(ParseAddress(" 192.168.1.5:8074 ")->host == "192.168.1.5");
    CHECK_FALSE(ParseAddress(""));
    CHECK_FALSE(ParseAddress("two words"));
}

TEST_CASE("KiwiSDR tuning and sound frames", "[kiwi]") {
    CHECK(TuneCommand({7100.0, "LSB"}) == "SET mod=lsb low_cut=-2700 high_cut=-300 freq=7100.000");
    CHECK(AuthCommand("") == "SET auth t=kiwi p=#");
    CHECK(AuthCommand("a b") == "SET auth t=kiwi p=a%20b");
    const auto frame = ParseSound(QByteArray("\x02\x01\x00\x00\x00\x02\x8a\x40\x00\xc0\x00", 11));
    REQUIRE(frame);
    CHECK(frame->overload);
    CHECK(frame->dbm > -62.1);
    CHECK(frame->dbm < -61.9);
    REQUIRE(frame->samples.size() == 2);
    CHECK(frame->samples[0] == 0.5f);
    CHECK(frame->samples[1] == -0.5f);
    CHECK_FALSE(ParseSound("abc"));
    CHECK_FALSE(ParseSound(QByteArray("\x10\x00\x00\x00\x00\x00\x00\x11", 8)));   // compressed
}

TEST_CASE("KiwiSDR waterfall lines", "[kiwi]") {
    CHECK(ViewCommand({5, 14074.0}) == "SET zoom=5 cf=14074.000");
    QByteArray body(13, '\0');
    body += char(255);
    body += char(155);
    const auto line = ParseWaterfall(body, -13);
    REQUIRE(line.size() == 2);
    CHECK(line[0] == -13.0f);
    CHECK(line[1] == -113.0f);
    CHECK(ParseWaterfall(QByteArray(13, '\0'), -13).empty());
}

TEST_CASE("KiwiSDR client talks to a pretend receiver", "[kiwi]") {
    int argc = 0;
    std::unique_ptr<QCoreApplication> app;
    if (!QCoreApplication::instance()) app = std::make_unique<QCoreApplication>(argc, nullptr);
    const auto pump = [](const std::function<bool()>& done) {
        QElapsedTimer t;
        t.start();
        while (!done() && t.elapsed() < 3000) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        return done();
    };
    QWebSocketServer server("pretend", QWebSocketServer::NonSecureMode);
    REQUIRE(server.listen(QHostAddress::LocalHost));
    QStringList heard;
    QWebSocket* peer = nullptr;   // the sound connection
    QObject::connect(&server, &QWebSocketServer::newConnection, [&] {
        QWebSocket* socket = server.nextPendingConnection();
        const bool waterfall = socket->requestUrl().path().endsWith("/W/F");
        if (!waterfall) peer = socket;
        QObject::connect(socket, &QWebSocket::textMessageReceived, [&, socket, waterfall](const QString& text) {
            heard << text;
            if (waterfall) {
                if (text.startsWith("SET auth")) socket->sendBinaryMessage("MSG wf_setup");
                return;
            }
            if (text.startsWith("SET auth")) {
                peer->sendBinaryMessage("MSG badp=0");
                peer->sendBinaryMessage("MSG audio_rate=12000");
                peer->sendBinaryMessage("MSG sample_rate=12001.1");
            }
            if (text == "SET compression=0") peer->sendBinaryMessage(QByteArray("SND\x00\x01\x00\x00\x00\x02\x8a\x40\x00", 12));
        });
    });
    KiwiClient client;
    int rate = 0, frames = 0;
    QString ended;
    QObject::connect(&client, &KiwiClient::SoundStarted, [&](int r) { rate = r; });
    QObject::connect(&client, &KiwiClient::Sound, [&] { ++frames; });
    QObject::connect(&client, &KiwiClient::Ended, [&](const QString& why) { ended = why; });
    client.Connect({"127.0.0.1", server.serverPort()}, "", {14074.0, "USB"});
    REQUIRE(pump([&] { return frames == 1; }));
    CHECK(pump([&] { return heard.filter("SET zoom=").size() >= 1; }));   // the second, waterfall, connection set itself up
    CHECK(rate == 12000);
    CHECK(heard.contains("SET AR OK in=12000 out=44100"));
    CHECK(heard.contains("SET mod=usb low_cut=300 high_cut=2700 freq=14074.000"));
    client.Tune({3700.0, "LSB"});
    CHECK(pump([&] { return heard.contains("SET mod=lsb low_cut=-2700 high_cut=-300 freq=3700.000"); }));
    peer->sendBinaryMessage("MSG too_busy=4");
    CHECK(pump([&] { return !ended.isEmpty(); }));
    CHECK_FALSE(client.IsOpen());
}
