#include <functional>
#include <optional>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QStringList>
#include <QThread>
#include <QWebSocket>
#include <catch2/catch_test_macros.hpp>

#include "hl2/tci/tci_server.hpp"
#include "tci_test_ports.hpp"

// End-to-end tests for the remote-operation additions (RX2 + meters): a REAL
// TciServer on loopback and a REAL QWebSocket client, exchanging the actual
// wire text. Nothing here touches a radio.

using hl2::tci::TciRxState;
using hl2::tci::TciServer;
using hl2::wdsp::RxMode;

namespace {

void EnsureCoreApplication() {
    if (QCoreApplication::instance()) return;
    static int argc = 1;
    static char arg0[] = "hl2_tests";
    static char* argv[] = {arg0, nullptr};
    static QCoreApplication app(argc, argv);
}

quint16 StartOnFreePort(TciServer& server) {
    for (int attempt = 0; attempt < 40; ++attempt) {
        const quint16 port = hl2::tci::testing::NextPort();
        server.Start(port, QHostAddress::LocalHost);
        if (server.IsRunning()) return port;
    }
    return 0;
}

// Collects every text frame the server sends; pumps the Qt event loop directly
// (no exec()) so waits are bounded and deterministic.
struct TestClient {
    QWebSocket ws;
    QStringList messages;

    explicit TestClient(quint16 port) {
        QObject::connect(&ws, &QWebSocket::textMessageReceived, [this](const QString& m) { messages << m; });
        ws.open(QUrl(QString("ws://127.0.0.1:%1/").arg(port)));
    }

    // Pumps events until `done()` is true or `timeoutMs` passes; `each` runs on
    // every pass (used to keep calling server.Tick()).
    bool WaitFor(const std::function<bool()>& done, const std::function<void()>& each = {}, int timeoutMs = 15000) {
        QElapsedTimer timer;
        timer.start();
        while (!done()) {
            if (timer.elapsed() > timeoutMs) return false;
            if (each) each();
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            QThread::msleep(2);
        }
        return true;
    }

    void Pump(int ms) {
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < ms) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            QThread::msleep(2);
        }
    }

    [[nodiscard]] bool Has(const QString& message) const { return messages.contains(message); }
    bool WaitForMessage(const QString& message, const std::function<void()>& each = {}, int timeoutMs = 15000) {
        return WaitFor([&] { return Has(message); }, each, timeoutMs);
    }
};

TciRxState BaseState() {
    TciRxState s;
    s.frequencyMhz = 14.25;
    s.mode = RxMode::Usb;
    return s;
}

} // namespace

TEST_CASE("TciServer advertises one receiver while RX2 is off", "[tci]") {
    EnsureCoreApplication();
    TciServer server;
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    server.Tick(BaseState()); // baseline
    TestClient client(port);
    REQUIRE(client.WaitForMessage("ready;"));
    REQUIRE(client.Has("trx_count:1;"));
    REQUIRE_FALSE(client.Has("trx_count:2;"));
}

TEST_CASE("TciServer does not send meters until a client opts in", "[tci]") {
    EnsureCoreApplication();
    TciServer server;
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    TciRxState state = BaseState();
    state.smeterDbm = -71.5;
    server.Tick(state); // baseline
    TestClient client(port);
    REQUIRE(client.WaitForMessage("ready;"));

    // Several ticks with no subscription: no sensor frames at all.
    client.WaitFor([] { return false; }, [&] { server.Tick(state); }, 300);
    for (const QString& m : client.messages) {
        INFO(m.toStdString());
        REQUIRE_FALSE(m.startsWith("rx_channel_sensors"));
        REQUIRE_FALSE(m.startsWith("rx_sensors"));
        REQUIRE_FALSE(m.startsWith("tx_sensors"));
    }

    // Opt in: now the S-meter arrives, in the spec's format (one decimal, dBm).
    client.ws.sendTextMessage("rx_sensors_enable:true,30;");
    REQUIRE(client.WaitForMessage("rx_channel_sensors:0,0,-71.5;", [&] { server.Tick(state); }));
    REQUIRE(client.Has("rx_sensors:0,-71.5;")); // the deprecated form older clients still read
    REQUIRE_FALSE(client.Has("rx_channel_sensors:1,0,-133.0;")); // no RX2 frame while RX2 is off

    // Opt out again: the stream stops.
    client.ws.sendTextMessage("rx_sensors_enable:false;");
    client.Pump(100);
    client.messages.clear();
    client.WaitFor([] { return false; }, [&] { server.Tick(state); }, 300);
    REQUIRE(client.messages.isEmpty());
}

TEST_CASE("TciServer meters are per client: one opts in, the other stays silent", "[tci]") {
    EnsureCoreApplication();
    TciServer server;
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    TciRxState state = BaseState();
    state.smeterDbm = -90.0;
    server.Tick(state);
    TestClient listening(port);
    TestClient quiet(port);
    REQUIRE(listening.WaitForMessage("ready;"));
    REQUIRE(quiet.WaitForMessage("ready;"));
    listening.ws.sendTextMessage("rx_sensors_enable:true,30;");
    REQUIRE(listening.WaitForMessage("rx_channel_sensors:0,0,-90.0;", [&] { server.Tick(state); }));
    quiet.Pump(100);
    for (const QString& m : quiet.messages) REQUIRE_FALSE(m.startsWith("rx_channel_sensors"));
}

TEST_CASE("TciServer clamps a too-fast meter interval to the spec's 30 ms floor", "[tci]") {
    EnsureCoreApplication();
    TciServer server;
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    TciRxState state = BaseState();
    state.smeterDbm = -60.0;
    server.Tick(state);
    TestClient client(port);
    REQUIRE(client.WaitForMessage("ready;"));
    client.ws.sendTextMessage("rx_sensors_enable:true,1;"); // 1 ms requested
    // Hammer Tick() for ~300 ms: at a 30 ms floor that is at most ~11 frames, not hundreds.
    client.WaitFor([] { return false; }, [&] { server.Tick(state); }, 300);
    int frames = 0;
    for (const QString& m : client.messages) if (m.startsWith("rx_channel_sensors:0,0,")) frames++;
    REQUIRE(frames >= 1);
    REQUIRE(frames <= 12);
}

TEST_CASE("TciServer sends TX sensors only while transmitting, then one idle frame", "[tci]") {
    EnsureCoreApplication();
    TciServer server;
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    TciRxState state = BaseState();
    server.Tick(state);
    TestClient client(port);
    REQUIRE(client.WaitForMessage("ready;"));
    client.ws.sendTextMessage("tx_sensors_enable:true,30;");

    // Not transmitting: silence.
    client.WaitFor([] { return false; }, [&] { server.Tick(state); }, 250);
    for (const QString& m : client.messages) REQUIRE_FALSE(m.startsWith("tx_sensors"));

    // Transmitting: mic dBm, power W, peak W, SWR.
    state.transmitting = true;
    state.txMicDbm = -20.0;
    state.txForwardWatts = 5.0;
    state.txSwr = 1.5;
    REQUIRE(client.WaitForMessage("tx_sensors:0,-20.0,5.0,5.0,1.5;", [&] { server.Tick(state); }));

    // Back to receive: exactly one "rest" frame so the client's meters fall back.
    state.transmitting = false;
    REQUIRE(client.WaitForMessage("tx_sensors:0,-100.0,0.0,0.0,1.0;", [&] { server.Tick(state); }));
    client.messages.clear();
    client.WaitFor([] { return false; }, [&] { server.Tick(state); }, 250);
    for (const QString& m : client.messages) REQUIRE_FALSE(m.startsWith("tx_sensors"));
}

TEST_CASE("TciServer announces RX2 when it is switched on, with its state and its own S-meter", "[tci]") {
    EnsureCoreApplication();
    TciServer server;
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    TciRxState state = BaseState();
    server.Tick(state); // baseline, RX2 off
    TestClient client(port);
    REQUIRE(client.WaitForMessage("ready;"));
    client.ws.sendTextMessage("rx_sensors_enable:true,30;");

    state.rx2Enabled = true;
    state.rx2FrequencyMhz = 7.1;
    state.rx2Mode = RxMode::Lsb;
    state.rx2VolumePercent = 35;
    state.rx2SmeterDbm = -101.0;
    state.smeterDbm = -70.0;
    REQUIRE(client.WaitForMessage("trx_count:2;", [&] { server.Tick(state); }));
    REQUIRE(client.WaitForMessage("vfo:1,0,7100000;", [&] { server.Tick(state); }));
    REQUIRE(client.Has("dds:1,7100000;"));
    REQUIRE(client.Has("modulation:1,LSB;"));
    REQUIRE(client.Has("rx_volume:1,0,35;"));
    REQUIRE(client.WaitForMessage("rx_channel_sensors:1,0,-101.0;", [&] { server.Tick(state); }));
    REQUIRE(client.Has("rx_channel_sensors:0,0,-70.0;"));

    // RX2 off again: trx_count drops back to 1 and the RX2 meter frame stops.
    state.rx2Enabled = false;
    REQUIRE(client.WaitForMessage("trx_count:1;", [&] { server.Tick(state); }));
    client.messages.clear();
    client.WaitFor([] { return false; }, [&] { server.Tick(state); }, 250);
    for (const QString& m : client.messages) REQUIRE_FALSE(m.startsWith("rx_channel_sensors:1"));
}

TEST_CASE("TciServer routes receiver-1 commands to RX2 only while RX2 is enabled", "[tci]") {
    EnsureCoreApplication();
    TciServer server;
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);

    std::optional<double> rx1Freq, rx2Freq;
    std::optional<RxMode> rx2Mode;
    std::optional<int> rx2Volume;
    QObject::connect(&server, &TciServer::frequencyChangeRequested, [&](double mhz) { rx1Freq = mhz; });
    QObject::connect(&server, &TciServer::rx2FrequencyChangeRequested, [&](double mhz) { rx2Freq = mhz; });
    QObject::connect(&server, &TciServer::rx2ModeChangeRequested, [&](RxMode m) { rx2Mode = m; });
    QObject::connect(&server, &TciServer::rx2VolumeChangeRequested, [&](int v) { rx2Volume = v; });

    TciRxState state = BaseState();
    server.Tick(state); // baseline, RX2 off
    TestClient client(port);
    REQUIRE(client.WaitForMessage("ready;"));

    // RX2 off: receiver-1 commands are ignored (and must NOT fall through to RX1).
    client.ws.sendTextMessage("vfo:1,0,7100000;");
    client.ws.sendTextMessage("modulation:1,LSB;");
    client.ws.sendTextMessage("rx_volume:1,0,40;");
    client.ws.sendTextMessage("vfo:0,0,14074000;"); // in-order marker: once this lands, the three above were processed
    REQUIRE(client.WaitFor([&] { return rx1Freq.has_value(); }));
    REQUIRE(*rx1Freq == 14.074);
    REQUIRE_FALSE(rx2Freq.has_value());
    REQUIRE_FALSE(rx2Mode.has_value());
    REQUIRE_FALSE(rx2Volume.has_value());

    // RX2 on: the same commands now reach RX2, and RX1 is untouched.
    state.rx2Enabled = true;
    state.rx2FrequencyMhz = 7.0;
    server.Tick(state);
    rx1Freq.reset();
    client.ws.sendTextMessage("vfo:1,0,7100000;");
    client.ws.sendTextMessage("modulation:1,LSB;");
    client.ws.sendTextMessage("rx_volume:1,0,40;");
    REQUIRE(client.WaitFor([&] { return rx2Freq && rx2Mode && rx2Volume; }));
    REQUIRE(*rx2Freq == 7.1);
    REQUIRE(*rx2Mode == RxMode::Lsb);
    REQUIRE(*rx2Volume == 40);
    REQUIRE_FALSE(rx1Freq.has_value());

    // Only channel A (0) of receiver 1 exists; channel B (VFO B) is ignored.
    rx2Freq.reset();
    client.ws.sendTextMessage("vfo:1,1,3700000;");
    client.ws.sendTextMessage("vfo:1,0,7150000;"); // marker
    REQUIRE(client.WaitFor([&] { return rx2Freq.has_value(); }));
    REQUIRE(*rx2Freq == 7.15);

    // A receiver number that doesn't exist reaches nobody.
    rx1Freq.reset();
    rx2Freq.reset();
    client.ws.sendTextMessage("vfo:2,0,10100000;");
    client.ws.sendTextMessage("vfo:0,0,21200000;"); // marker
    REQUIRE(client.WaitFor([&] { return rx1Freq.has_value(); }));
    REQUIRE(*rx1Freq == 21.2);
    REQUIRE_FALSE(rx2Freq.has_value());
}

TEST_CASE("Spots: new clients get the list, changes are sent as differences, junk is cleaned", "[tci][spots]") {
    EnsureCoreApplication();
    TciServer server;
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    TciRxState state = BaseState();
    server.Tick(state);

    using Spot = TciServer::Spot;
    server.SetSpots({Spot{"K1ABC", "USB", 14250000, 0xFFFFD060u, "1234 big signal"},
                     Spot{"DL2XYZ", "CW", 7010000, 0xFF60FF60u, "a,b;c"}, // separators must not survive
                     Spot{"K1ABC", "LSB", 7100000, 0, "older duplicate"}, // one per callsign: first wins
                     Spot{"", "USB", 14000000, 0, "no call"}, Spot{"NOFREQ", "USB", 0, 0, "x"}});
    TestClient late(port); // connects after the spots were set -> full list in its burst
    REQUIRE(late.WaitForMessage("ready;"));
    REQUIRE(late.Has("spot:K1ABC,USB,14250000,4294955104,1234 big signal;"));
    REQUIRE(late.Has("spot:DL2XYZ,CW,7010000,4284546912,a b c;"));
    REQUIRE_FALSE(late.Has("older duplicate"));
    REQUIRE_FALSE(late.Has("NOFREQ"));

    // A change: one call moves, one disappears, one appears. Only the differences go out.
    late.messages.clear();
    server.SetSpots({Spot{"K1ABC", "USB", 14250000, 0xFFFFD060u, "1234 big signal"}, // unchanged
                     Spot{"W9NEW", "FT8", 21074000, 0xFFFFD060u, "new"}});
    REQUIRE(late.WaitForMessage("spot:W9NEW,FT8,21074000,4294955104,new;"));
    REQUIRE(late.Has("spot_delete:DL2XYZ;"));
    REQUIRE_FALSE(late.Has("spot:K1ABC"));
    server.Stop();
}

TEST_CASE("TciServer takes the phone's notch and filter width commands and reports their state", "[tci]") {
    EnsureCoreApplication();
    TciServer server;
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    int widthRequested = 0;
    int widthCount = 0;
    bool anfRequested = false;
    int anfCount = 0;
    QObject::connect(&server, &TciServer::filterWidthChangeRequested, [&](int w) { widthRequested = w; ++widthCount; });
    QObject::connect(&server, &TciServer::anfEnableChangeRequested, [&](bool on) { anfRequested = on; ++anfCount; });

    TciRxState state = BaseState();
    state.filterWidthHz = 2400;
    server.Tick(state); // baseline
    TestClient client(port);
    REQUIRE(client.WaitForMessage("ready;"));
    // The new client is told the current values straight away.
    REQUIRE(client.Has("rx_filter_width_ex:0,2400;"));
    REQUIRE(client.Has("rx_anf_enable:0,false;"));

    client.ws.sendTextMessage("rx_anf_enable:0,true;");
    client.ws.sendTextMessage("rx_filter_width_ex:0,500;");
    REQUIRE(client.WaitFor([&] { return anfCount == 1 && widthCount == 1; }));
    CHECK(anfRequested);
    CHECK(widthRequested == 500);

    // Out-of-range widths are clamped, not passed through.
    client.ws.sendTextMessage("rx_filter_width_ex:0,999999;");
    REQUIRE(client.WaitFor([&] { return widthCount == 2; }));
    CHECK(widthRequested == 10000);

    // A change made at the PC reaches the phone.
    state.anfEnabled = true;
    state.filterWidthHz = 1800;
    REQUIRE(client.WaitForMessage("rx_anf_enable:0,true;", [&] { server.Tick(state); }));
    REQUIRE(client.WaitForMessage("rx_filter_width_ex:0,1800;", [&] { server.Tick(state); }));
}
