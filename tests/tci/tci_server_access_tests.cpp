#include <algorithm>
#include <functional>
#include <memory>
#include <vector>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QThread>
#include <QEventLoop>
#include <QHostAddress>
#include <QTimer>
#include <QWebSocket>
#include <catch2/catch_test_macros.hpp>

#include "hl2/tci/tci_access_policy.hpp"
#include "hl2/tci/tci_server.hpp"
#include "tci_test_ports.hpp"

// End-to-end access-control tests: a REAL TciServer on loopback and a REAL
// QWebSocket client, so what's verified is the actual handshake behaviour a
// phone would see, not just the pure helpers. (The "outside the local
// network" refusal itself can't be provoked over loopback; that rule is
// covered by the IsLocalNetworkAddress tests and is checked in the same code
// path, just before the token check.)

namespace {

void EnsureCoreApplication() {
    if (QCoreApplication::instance()) return;
    static int argc = 1;
    static char arg0[] = "hl2_tests";
    static char* argv[] = {arg0, nullptr};
    static QCoreApplication app(argc, argv);
}

// Starts a server on the first free port in a small high range, or returns 0.
quint16 StartOnFreePort(hl2::tci::TciServer& server) {
    for (int attempt = 0; attempt < 40; ++attempt) {
        const quint16 port = hl2::tci::testing::NextPort();
        server.Start(port, QHostAddress::LocalHost);
        if (server.IsRunning()) return port;
    }
    return 0;
}

struct Outcome {
    bool receivedBurst = false; // got the initialization burst (i.e. was let in)
    bool closed = false;
};

// Connects a client to `url` and waits (bounded) until it either receives a
// message from the server or is disconnected.
Outcome Connect(const QString& url) {
    Outcome out;
    QWebSocket client;
    QEventLoop loop;
    QObject::connect(&client, &QWebSocket::textMessageReceived, &loop, [&](const QString&) {
        out.receivedBurst = true;
        loop.quit();
    });
    QObject::connect(&client, &QWebSocket::disconnected, &loop, [&] {
        out.closed = true;
        loop.quit();
    });
    QTimer::singleShot(15000, &loop, &QEventLoop::quit);
    client.open(QUrl(url));
    loop.exec();
    client.close();
    return out;
}

} // namespace

TEST_CASE("TciServer without a token admits a local client and sends the initialization burst", "[tci]") {
    EnsureCoreApplication();
    hl2::tci::TciServer server;
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    const Outcome out = Connect(QString("ws://127.0.0.1:%1/").arg(port));
    REQUIRE(out.receivedBurst);
    REQUIRE(server.RejectedCount() == 0);
}

TEST_CASE("TciServer with a token refuses a client with no token, without sending any radio state", "[tci]") {
    EnsureCoreApplication();
    hl2::tci::TciServer server;
    server.SetAccessToken("s3cret-token");
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    const Outcome out = Connect(QString("ws://127.0.0.1:%1/").arg(port));
    REQUIRE_FALSE(out.receivedBurst); // the burst discloses frequency/mode/TX state - must not be sent
    REQUIRE(out.closed);
    REQUIRE(server.RejectedCount() == 1);
    REQUIRE(server.ClientCount() == 0);
}

TEST_CASE("TciServer with a token refuses a wrong token", "[tci]") {
    EnsureCoreApplication();
    hl2::tci::TciServer server;
    server.SetAccessToken("s3cret-token");
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    const Outcome out = Connect(QString("ws://127.0.0.1:%1/?token=wrong").arg(port));
    REQUIRE_FALSE(out.receivedBurst);
    REQUIRE(out.closed);
    REQUIRE(server.RejectedCount() == 1);
    REQUIRE(server.ClientCount() == 0);
}

TEST_CASE("TciServer with a token admits the correct token", "[tci]") {
    EnsureCoreApplication();
    hl2::tci::TciServer server;
    server.SetAccessToken("s3cret-token");
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    const Outcome out = Connect(QString("ws://127.0.0.1:%1/?token=s3cret-token").arg(port));
    REQUIRE(out.receivedBurst);
    REQUIRE(server.RejectedCount() == 0);
}

// ------------------------------------------------------------------ changing the token while running

namespace {
// A connected client we can watch: has the server's initialization burst arrived, and has it been disconnected?
struct LiveClient {
    QWebSocket ws;
    bool gotBurst = false;
    bool disconnected = false;
    QString closeReason;
    explicit LiveClient(const QString& url) {
        QObject::connect(&ws, &QWebSocket::textMessageReceived, [this](const QString& m) { if (m == "ready;") gotBurst = true; });
        QObject::connect(&ws, &QWebSocket::disconnected, [this] { disconnected = true; closeReason = ws.closeReason(); });
        ws.open(QUrl(url));
    }
    bool WaitFor(const std::function<bool()>& done, int timeoutMs = 15000) {
        QElapsedTimer t;
        t.start();
        while (!done()) {
            if (t.elapsed() > timeoutMs) return false;
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            QThread::msleep(2);
        }
        return true;
    }
};
} // namespace

TEST_CASE("Adding a token to an open TciServer disconnects the clients already connected", "[tci]") {
    EnsureCoreApplication();
    hl2::tci::TciServer server; // starts with NO token, like a server that was left open
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    LiveClient open(QString("ws://127.0.0.1:%1/").arg(port));
    REQUIRE(open.WaitFor([&] { return open.gotBurst; }));
    REQUIRE(server.ClientCount() == 1);

    REQUIRE(server.SetAccessToken("new-token") == 1); // one live session dropped
    REQUIRE(open.WaitFor([&] { return open.disconnected; }));
    REQUIRE(open.closeReason == "access token changed");
    REQUIRE(open.WaitFor([&] { return server.ClientCount() == 0; }));

    // ...and it cannot simply reconnect without the token, but can with it.
    LiveClient without(QString("ws://127.0.0.1:%1/").arg(port));
    REQUIRE(without.WaitFor([&] { return without.disconnected; }));
    REQUIRE_FALSE(without.gotBurst);
    LiveClient with(QString("ws://127.0.0.1:%1/?token=new-token").arg(port));
    REQUIRE(with.WaitFor([&] { return with.gotBurst; }));
}

TEST_CASE("Clearing the token on a running TciServer lets token-less clients in again", "[tci]") {
    EnsureCoreApplication();
    hl2::tci::TciServer server;
    server.SetAccessToken("s3cret");
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    LiveClient authed(QString("ws://127.0.0.1:%1/?token=s3cret").arg(port));
    REQUIRE(authed.WaitFor([&] { return authed.gotBurst; }));

    REQUIRE(server.SetAccessToken("") == 1); // rotating to "none" also ends the old session
    REQUIRE(authed.WaitFor([&] { return authed.disconnected; }));
    LiveClient anon(QString("ws://127.0.0.1:%1/").arg(port));
    REQUIRE(anon.WaitFor([&] { return anon.gotBurst; }));
}

TEST_CASE("Setting the same token again leaves connected clients alone", "[tci]") {
    EnsureCoreApplication();
    hl2::tci::TciServer server;
    server.SetAccessToken("same");
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    LiveClient client(QString("ws://127.0.0.1:%1/?token=same").arg(port));
    REQUIRE(client.WaitFor([&] { return client.gotBurst; }));
    REQUIRE(server.SetAccessToken("same") == 0); // e.g. Copy address re-applies the current token
    client.WaitFor([] { return false; }, 200);
    REQUIRE_FALSE(client.disconnected);
    REQUIRE(server.ClientCount() == 1);
}

// ------------------------------------------------------------------ the Loupedeck CT dial on this PC (2026-11-30)

TEST_CASE("Only a dial on this PC, not a web page, counts as the local dial", "[tci]") {
    using hl2::tci::IsLocalDialRequest;
    const QUrl dial("ws://127.0.0.1:50001/?client=t1dial");
    CHECK(IsLocalDialRequest(QHostAddress("127.0.0.1"), dial, ""));
    CHECK(IsLocalDialRequest(QHostAddress("::1"), dial, ""));
    CHECK(IsLocalDialRequest(QHostAddress("::ffff:127.0.0.1"), dial, ""));
    CHECK_FALSE(IsLocalDialRequest(QHostAddress("192.168.1.20"), dial, ""));
    CHECK_FALSE(IsLocalDialRequest(QHostAddress("::ffff:192.168.1.20"), dial, ""));
    CHECK_FALSE(IsLocalDialRequest(QHostAddress("100.64.0.5"), dial, ""));
    CHECK_FALSE(IsLocalDialRequest(QHostAddress("127.0.0.1"), dial, "https://example.com"));
    CHECK_FALSE(IsLocalDialRequest(QHostAddress("127.0.0.1"), dial, "null"));
    CHECK_FALSE(IsLocalDialRequest(QHostAddress("127.0.0.1"), QUrl("ws://127.0.0.1:50001/"), ""));
    for (const char* allowed : {"nn_dial_face", "vfo", "rx_volume", "rx_sensors_enable", "tx_sensors_enable", "nn_hw_get", "nn_rot_go", "nn_rot_stop",
                                "rx_filter_width_ex", "agc_mode", "sql_enable", "sql_level", "rx_nb_enable_ex", "rx_nr_enable", "rx_anf_enable"})
        CHECK(hl2::tci::IsLocalDialCommand(allowed));
    for (const char* refused : {"trx", "tune", "drive", "tune_drive", "modulation", "nn_dial_band", "split_enable", "dds", "nn_set", "nn_settings_get",
                                "nn_ant_select", "nn_amp_operate", "nn_cw_send", "nn_keyer_play", "nn_fav_set", "audio_start", "iq_start"})
        CHECK_FALSE(hl2::tci::IsLocalDialCommand(refused));
}

namespace {
struct Watching : LiveClient {
    QStringList heard;
    explicit Watching(const QString& url) : LiveClient(url) {
        QObject::connect(&ws, &QWebSocket::textMessageReceived, [this](const QString& m) { heard << m; });
    }
    [[nodiscard]] bool Heard(const QString& part) const {
        return std::any_of(heard.begin(), heard.end(), [&](const QString& m) { return m.contains(part); });
    }
};
} // namespace

TEST_CASE("The local CT dial needs no token, and without one can only tune, set volume and turn the rotator", "[tci]") {
    EnsureCoreApplication();
    hl2::tci::TciServer server;
    server.SetAccessToken("s3cret-token");
    std::vector<hl2::tci::HardwareCommand> hardware;
    server.SetHardwareHandler([&](const hl2::tci::HardwareCommand& command) {
        hardware.push_back(command);
        return std::string();
    });
    int tunes = 0, drives = 0, modes = 0;
    QObject::connect(&server, &hl2::tci::TciServer::frequencyChangeRequested, [&](double) { ++tunes; });
    QObject::connect(&server, &hl2::tci::TciServer::driveChangeRequested, [&](int) { ++drives; });
    QObject::connect(&server, &hl2::tci::TciServer::modeChangeRequested, [&](auto) { ++modes; });
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    Watching dial(QString("ws://127.0.0.1:%1/?client=t1dial").arg(port));
    REQUIRE(dial.WaitFor([&] { return dial.gotBurst; }));
    CHECK(dial.Heard("hardware=1"));
    CHECK(dial.Heard("transmit=0"));

    // Commands are handled in order, so the rotator reply shows the ones before it have been dealt with.
    for (const char* command : {"drive:0,100;", "modulation:0,AM;", "trx:0,true;", "nn_ant_select:2;", "nn_amp_operate:1;",
                                "vfo:0,0,14100000;", "nn_rot_go:90;", "nn_rot_stop;", "nn_hw_get;"})
        dial.ws.sendTextMessage(command);
    REQUIRE(dial.WaitFor([&] { return dial.Heard("\"type\":\"hardware\""); }));
    CHECK(tunes == 1);
    CHECK(drives == 0);
    CHECK(modes == 0);
    REQUIRE(hardware.size() == 2);
    CHECK(hardware[0] == hl2::tci::HardwareCommand{hl2::tci::HardwareAction::RotatorGo, 90});
    CHECK(hardware[1].action == hl2::tci::HardwareAction::RotatorStop);
    CHECK_FALSE(dial.Heard("trx:0,true"));

    // While this PC itself is transmitting, the dial cannot retune; the rotator reply shows the command was dealt with.
    hl2::tci::TciRxState radio;
    server.Tick(radio);
    radio.transmitting = true;
    server.Tick(radio);
    dial.heard.clear();
    dial.ws.sendTextMessage("vfo:0,0,7100000;");
    dial.ws.sendTextMessage("nn_hw_get;");
    REQUIRE(dial.WaitFor([&] { return dial.Heard("\"type\":\"hardware\""); }));
    CHECK(tunes == 1);
    radio.transmitting = false;
    server.Tick(radio);
    dial.heard.clear();
    dial.ws.sendTextMessage("vfo:0,0,7100000;");
    dial.ws.sendTextMessage("nn_hw_get;");
    REQUIRE(dial.WaitFor([&] { return dial.Heard("\"type\":\"hardware\""); }));
    CHECK(tunes == 2);

    // A program that does not say it is the dial still needs the token.
    LiveClient other(QString("ws://127.0.0.1:%1/").arg(port));
    REQUIRE(other.WaitFor([&] { return other.disconnected; }));
    CHECK_FALSE(other.gotBurst);

    // Switching it off drops the dial, and it cannot get back in without the token.
    CHECK(server.SetAllowLocalDial(false) == 1);
    REQUIRE(dial.WaitFor([&] { return dial.disconnected; }));
    LiveClient again(QString("ws://127.0.0.1:%1/?client=t1dial").arg(port));
    REQUIRE(again.WaitFor([&] { return again.disconnected; }));
    CHECK_FALSE(again.gotBurst);
}

TEST_CASE("The local CT dial can read the amplifier, antenna switch, decodes and PureSignal, and adjust receiver settings, but nothing else", "[tci]") {
    EnsureCoreApplication();
    hl2::tci::TciServer server;
    server.SetAccessToken("s3cret-token");
    int widths = 0, agcs = 0, sqls = 0, nrs = 0, drives = 0, ampCommands = 0;
    int lastWidth = 0;
    QObject::connect(&server, &hl2::tci::TciServer::filterWidthChangeRequested, [&](int hz) { ++widths; lastWidth = hz; });
    QObject::connect(&server, &hl2::tci::TciServer::agcModeChangeRequested, [&](auto) { ++agcs; });
    QObject::connect(&server, &hl2::tci::TciServer::squelchLevelChangeRequested, [&](double) { ++sqls; });
    QObject::connect(&server, &hl2::tci::TciServer::nrEnableChangeRequested, [&](bool) { ++nrs; });
    QObject::connect(&server, &hl2::tci::TciServer::driveChangeRequested, [&](int) { ++drives; });
    server.SetHardwareHandler([&](const hl2::tci::HardwareCommand&) { ++ampCommands; return std::string(); });
    hl2::tci::HardwareState hardware;
    hardware.amp.connected = true;
    hardware.amp.operate = true;
    hardware.amp.band = 6;
    hardware.antenna.connected = true;
    hardware.antenna.labels = {"Port 1 20m"};
    hardware.antenna.active = {true};
    server.SetHardwareState(hardware);
    server.PushDecode({1000, "FT8", -12.0, 14074000, "K1ABC", "CQ K1ABC FN42"});
    server.SetPureSignalText("PureSignal corrected");
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    Watching dial(QString("ws://127.0.0.1:%1/?client=t1dial").arg(port));
    REQUIRE(dial.WaitFor([&] { return dial.gotBurst; }));
    // What was already there when it connected.
    REQUIRE(dial.WaitFor([&] { return dial.Heard("nn_ps:PureSignal corrected;") && dial.Heard("K1ABC"); }));
    dial.ws.sendTextMessage("nn_hw_get;");
    REQUIRE(dial.WaitFor([&] { return dial.Heard("\"type\":\"hardware\"") && dial.Heard("\"operate\":true"); }));
    // And what happens afterwards.
    server.PushDecode({1015, "FT8", -3.0, 14074000, "W9XYZ", "CQ W9XYZ EN52"});
    server.SetPureSignalText("PureSignal off");
    REQUIRE(dial.WaitFor([&] { return dial.Heard("W9XYZ") && dial.Heard("nn_ps:PureSignal off;"); }));

    for (const char* command : {"rx_filter_width_ex:0,2400;", "agc_mode:0,fast;", "sql_level:0,-80;", "rx_nr_enable:0,true;", "drive:0,100;",
                                "nn_amp_operate:1;", "nn_ant_select:2;", "nn_hw_get;"}) {
        dial.heard.clear();
        dial.ws.sendTextMessage(command);
    }
    REQUIRE(dial.WaitFor([&] { return dial.Heard("\"type\":\"hardware\""); }));
    CHECK(widths == 1);
    CHECK(lastWidth == 2400);
    CHECK(agcs == 1);
    CHECK(sqls == 1);
    CHECK(nrs == 1);
    CHECK(drives == 0);
    CHECK(ampCommands == 0);
}

TEST_CASE("The local CT dial tells the server what its screen shows; nobody else can", "[tci]") {
    EnsureCoreApplication();
    hl2::tci::TciServer server;
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    int changes = 0;
    QObject::connect(&server, &hl2::tci::TciServer::ctDialChanged, [&] { ++changes; });

    LiveClient other(QString("ws://127.0.0.1:%1/").arg(port));
    REQUIRE(other.WaitFor([&] { return other.gotBurst; }));
    other.ws.sendTextMessage("nn_dial_face:rx1,X,Y,,,0,0,0,0,-1,-1;");
    other.WaitFor([] { return false; }, 300);
    CHECK_FALSE(server.CtDial());

    auto dial = std::make_unique<LiveClient>(QString("ws://127.0.0.1:%1/?client=t1dial").arg(port));
    REQUIRE(dial->WaitFor([&] { return dial->gotBurst; }));
    dial->ws.sendTextMessage(QString::fromUtf8("nn_dial_face:rx1,RX1  USB  2.7k,14.074.000,Signal S7,step 100 Hz,370,677,1,0,-1,-1;"));
    REQUIRE(dial->WaitFor([&] { return server.CtDial().has_value(); }));
    CHECK(server.CtDial()->screen == "rx1");
    CHECK(server.CtDial()->main == "14.074.000");
    CHECK(server.CtDial()->footer == "step 100 Hz");
    CHECK(server.CtDial()->ringPermille == 370);
    CHECK(server.CtDial()->redPermille == 677);
    CHECK(server.CtDial()->style == 1);

    // An empty line stays empty; out-of-range numbers are brought into range; nonsense is ignored.
    dial->ws.sendTextMessage(QString::fromUtf8("nn_dial_face:rotator,ROTATOR,225\xC2\xB0,,turn to pick,-5,9999,7,1,999,-7;"));
    REQUIRE(dial->WaitFor([&] { return server.CtDial() && server.CtDial()->screen == "rotator"; }));
    CHECK(server.CtDial()->middle.empty());
    CHECK(server.CtDial()->main == "225\xC2\xB0");
    CHECK(server.CtDial()->ringPermille == -1);
    CHECK(server.CtDial()->redPermille == 1000);
    CHECK(server.CtDial()->style == 2);
    CHECK(server.CtDial()->compass);
    CHECK(server.CtDial()->azimuth == 359);
    CHECK(server.CtDial()->wanted == -1);
    // The transmit-meters and status screens are shown too.
    dial->ws.sendTextMessage("nn_dial_face:tx,TX,4.8 W,SWR 1.2,Mic -18 dB,960,1000,2,0,-1,-1;");
    REQUIRE(dial->WaitFor([&] { return server.CtDial() && server.CtDial()->screen == "tx"; }));
    CHECK(server.CtDial()->main == "4.8 W");
    dial->ws.sendTextMessage("nn_dial_face:status,RX1,20 m,USB  2.7k,RX2 off,-1,1000,1,0,-1,-1;");
    REQUIRE(dial->WaitFor([&] { return server.CtDial() && server.CtDial()->screen == "status"; }));
    const int before = changes;
    dial->ws.sendTextMessage("nn_dial_face:evil,a,b,c,d,0,0,0,0,0,0;nn_dial_face:rx1,too,few;nn_dial_face:rx1,a,b,c,d,x,0,0,0,0,0;");
    dial->WaitFor([] { return false; }, 300);
    CHECK(changes == before);

    dial.reset();   // leaving the page
    REQUIRE(other.WaitFor([&] { return !server.CtDial().has_value(); }));
    CHECK(changes == before + 1);
}

TEST_CASE("SetAccessToken with nobody connected returns 0", "[tci]") {
    hl2::tci::TciServer server;
    REQUIRE(server.SetAccessToken("x") == 0);
    REQUIRE(server.AccessToken() == "x");
}

TEST_CASE("Stopping the TciServer closes connected clients promptly with a close frame", "[tci]") {
    EnsureCoreApplication();
    hl2::tci::TciServer server;
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    LiveClient client(QString("ws://127.0.0.1:%1/").arg(port));
    REQUIRE(client.WaitFor([&] { return client.gotBurst; }));

    server.Stop();
    // A phone must learn about this at once (so it can reconnect), not after a 10 s ping timeout.
    REQUIRE(client.WaitFor([&] { return client.disconnected; }, 1500));
    REQUIRE(client.closeReason == "server stopped");
    REQUIRE(server.ClientCount() == 0);
}
