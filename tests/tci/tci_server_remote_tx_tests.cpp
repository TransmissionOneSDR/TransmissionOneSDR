#include <cmath>
#include <cstring>
#include <functional>
#include <numbers>
#include <optional>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QThread>
#include <QWebSocket>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include "hl2/tci/tci_audio_stream.hpp"
#include "hl2/tci/tci_phone_stream.hpp"
#include "hl2/tci/remote_hardware.hpp"
#include "hl2/tci/tci_server.hpp"
#include "tci_test_ports.hpp"

// End-to-end tests of remote transmit: a REAL TciServer, REAL WebSocket clients, and a FAKE CLOCK, so
// "TX ends after 1.5 s of silence" and "TX ends after 60 s" are proven exactly, instantly, and with no
// radio. Nothing here can key a transmitter - the server only ever emits signals; the tests stand in
// for the application.

using namespace hl2::tci;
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

uint32_t U32At(const QByteArray& b, int off) { uint32_t v; std::memcpy(&v, b.constData() + off, 4); return v; }

struct Phone {
    QWebSocket ws;
    QStringList texts;
    std::vector<QByteArray> binaries;
    bool disconnected = false;
    explicit Phone(quint16 port, const QString& token = "secret") {
        QObject::connect(&ws, &QWebSocket::textMessageReceived, [this](const QString& m) { texts << m; });
        QObject::connect(&ws, &QWebSocket::binaryMessageReceived, [this](const QByteArray& b) { binaries.push_back(b); });
        QObject::connect(&ws, &QWebSocket::disconnected, [this] { disconnected = true; });
        const QString q = token.isEmpty() ? QString() : "?token=" + token;
        ws.open(QUrl(QString("ws://127.0.0.1:%1/%2").arg(port).arg(q)));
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
    void Pump(int ms) { WaitFor([] { return false; }, ms); }
    bool Ready() { return WaitFor([&] { return texts.contains("ready;"); }); }
    bool Has(const QString& s) const { return texts.contains(s); }
    int CountText(const QString& s) const { return static_cast<int>(texts.count(s)); }
};

// What the "application" is asked to do.
struct Events {
    int keyRequests = 0;
    bool lastKeyWasTune = false;
    QStringList unkeys;
    QStringList refusals;
    int freqChanges = 0;
    std::vector<float> sinkAudio;
    int sinkCalls = 0;
};

struct Rig {
    TciServer server;
    Events ev;
    qint64 fake = 1'000'000; // fake "now" in ms
    quint16 port = 0;

    explicit Rig(bool withToken = true, bool armed = true) {
        EnsureCoreApplication();
        server.SetClockForTesting([this] { return fake; });
        if (withToken) server.SetAccessToken("secret");
        RemoteTxPolicy p;
        p.enabled = armed;
        p.maxPttMs = 60'000;
        p.maxTuneMs = 10'000;
        p.heartbeatMs = 1'500;
        p.startGraceMs = 1'000;
        server.SetRemoteTxPolicy(p);
        port = StartOnFreePort(server);
        QObject::connect(&server, &TciServer::remoteTxKeyRequested, [this](bool tune) { ev.keyRequests++; ev.lastKeyWasTune = tune; });
        QObject::connect(&server, &TciServer::remoteTxUnkeyRequested, [this](const QString& r) { ev.unkeys << r; });
        QObject::connect(&server, &TciServer::remoteTxRefused, [this](const QString&, const QString& r) { ev.refusals << r; });
        QObject::connect(&server, &TciServer::frequencyChangeRequested, [this](double) { ev.freqChanges++; });
        server.SetTxAudioSink([this](const std::vector<float>& s) { ev.sinkCalls++; ev.sinkAudio.insert(ev.sinkAudio.end(), s.begin(), s.end()); });
        server.Tick({}); // baseline
    }
    void Advance(qint64 ms) { fake += ms; server.TickSafety(); }
    void Policy(const std::function<void(RemoteTxPolicy&)>& edit) {
        RemoteTxPolicy p = server.RemoteTxPolicySnapshot();
        edit(p);
        server.SetRemoteTxPolicy(p);
    }
    bool WaitKeyed(Phone& p, bool keyed = true) { return p.WaitFor([&] { return server.RemoteTxKeyed() == keyed; }); }
};

// A TX_AUDIO_STREAM block: mono int16 at `rate` carrying a tone.
QByteArray TxAudio(uint32_t rate, size_t frames, double toneHz = 1000.0, double amp = 0.5) {
    std::vector<int16_t> pcm(frames);
    for (size_t k = 0; k < frames; k++) pcm[k] = static_cast<int16_t>(amp * 32767.0 * std::sin(2.0 * std::numbers::pi * toneHz * static_cast<double>(k) / rate));
    const auto block = BuildStreamBlockRaw(0, rate, TciSampleType::Int16, TciStreamType::TxAudio, 1, static_cast<uint32_t>(frames),
                                           reinterpret_cast<const uint8_t*>(pcm.data()), pcm.size() * 2);
    return QByteArray(reinterpret_cast<const char*>(block.data()), static_cast<qsizetype>(block.size()));
}

} // namespace

TEST_CASE("Remote TX is refused while the master switch is off, and the requester is told it is not transmitting", "[tci][txsafety][e2e]") {
    Rig rig(/*withToken=*/true, /*armed=*/false);
    REQUIRE(rig.port != 0);
    Phone phone(rig.port);
    REQUIRE(phone.Ready());
    phone.ws.sendTextMessage("trx:0,true,tci;");
    REQUIRE(phone.WaitFor([&] { return !rig.ev.refusals.isEmpty(); }));
    REQUIRE(rig.ev.refusals.front() == "remote TX is switched off");
    REQUIRE(rig.ev.keyRequests == 0);
    REQUIRE_FALSE(rig.server.RemoteTxKeyed());
    REQUIRE(rig.server.RemoteTxRefusedCount() == 1);
    REQUIRE(phone.WaitFor([&] { return phone.CountText("trx:0,false;") >= 1; })); // its PTT indicator reverts
}

TEST_CASE("Remote TX is refused when no access token is configured, whatever the client says", "[tci][txsafety][e2e]") {
    Rig rig(/*withToken=*/false, /*armed=*/true);
    REQUIRE(rig.port != 0);
    Phone phone(rig.port, /*token=*/"");
    REQUIRE(phone.Ready());
    phone.ws.sendTextMessage("trx:0,true,tci;");
    REQUIRE(phone.WaitFor([&] { return !rig.ev.refusals.isEmpty(); }));
    REQUIRE(rig.ev.refusals.front() == "an access token must be set for remote TX");
    REQUIRE(rig.ev.keyRequests == 0);
}

TEST_CASE("An authenticated client keys PTT with signal source tci: the application is asked once", "[tci][txsafety][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    Phone phone(rig.port);
    REQUIRE(phone.Ready());
    phone.ws.sendTextMessage("trx:0,true,tci;");
    REQUIRE(rig.WaitKeyed(phone));
    REQUIRE(rig.ev.keyRequests == 1);
    REQUIRE_FALSE(rig.ev.lastKeyWasTune);
    REQUIRE(rig.server.RemoteTxOwnerPeer() == "127.0.0.1");
    // Repeating the request is a heartbeat, not a second key-down.
    phone.ws.sendTextMessage("trx:0,true,tci;");
    phone.Pump(150);
    REQUIRE(rig.ev.keyRequests == 1);
    REQUIRE(rig.server.RemoteTxRefusedCount() == 0);
}

TEST_CASE("PTT without signal source tci is refused, so the local microphone can never be keyed remotely", "[tci][txsafety][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    Phone phone(rig.port);
    REQUIRE(phone.Ready());
    for (const char* cmd : {"trx:0,true;", "trx:0,true,mic1;", "trx:0,true,micpc;", "trx:0,true,mic2;", "trx:0,true,ecoder2;"}) {
        rig.ev.refusals.clear();
        phone.ws.sendTextMessage(cmd);
        REQUIRE(phone.WaitFor([&] { return !rig.ev.refusals.isEmpty(); }));
        INFO(cmd);
        REQUIRE(rig.ev.refusals.front().startsWith("PTT must name signal source tci"));
    }
    REQUIRE(rig.ev.keyRequests == 0);
    REQUIRE_FALSE(rig.server.RemoteTxKeyed());
}

TEST_CASE("Signal source tci is matched case-insensitively", "[tci][txsafety][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    Phone phone(rig.port);
    REQUIRE(phone.Ready());
    phone.ws.sendTextMessage("TRX:0,true,TCI;");
    REQUIRE(rig.WaitKeyed(phone));
}

TEST_CASE("TUNE needs no signal source, but only transceiver 0 can transmit at all", "[tci][txsafety][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    Phone phone(rig.port);
    REQUIRE(phone.Ready());
    phone.ws.sendTextMessage("trx:1,true,tci;");
    REQUIRE(phone.WaitFor([&] { return !rig.ev.refusals.isEmpty(); }));
    REQUIRE(rig.ev.refusals.front() == "only transceiver 0 can transmit");
    REQUIRE(rig.ev.keyRequests == 0);
    phone.ws.sendTextMessage("tune:0,true;");
    REQUIRE(rig.WaitKeyed(phone));
    REQUIRE(rig.ev.lastKeyWasTune);
    REQUIRE(rig.server.RemoteTxIsTune());
}

TEST_CASE("Dead-man: silence for longer than the heartbeat ends remote TX and tells the client", "[tci][txsafety][e2e]") {
    Rig rig; // heartbeat 1500 ms
    REQUIRE(rig.port != 0);
    Phone phone(rig.port);
    REQUIRE(phone.Ready());
    phone.ws.sendTextMessage("trx:0,true,tci;");
    REQUIRE(rig.WaitKeyed(phone));
    rig.Advance(1'400);
    REQUIRE(rig.server.RemoteTxKeyed());        // still inside the window
    REQUIRE(rig.ev.unkeys.isEmpty());
    rig.Advance(200);                           // 1600 ms of silence
    REQUIRE_FALSE(rig.server.RemoteTxKeyed());
    REQUIRE(rig.ev.unkeys == QStringList{"heartbeat lost"});
    phone.texts.clear();
    REQUIRE(phone.WaitFor([&] { return phone.Has("trx:0,false;"); }));
}

TEST_CASE("Dead-man: a client that keeps sending commands keeps its TX alive", "[tci][txsafety][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    Phone phone(rig.port);
    REQUIRE(phone.Ready());
    phone.ws.sendTextMessage("trx:0,true,tci;");
    REQUIRE(rig.WaitKeyed(phone));
    for (int i = 0; i < 6; i++) {
        rig.fake += 1'000;
        phone.ws.sendTextMessage("rx_volume:0,0,40;"); // any valid command is a heartbeat
        phone.Pump(80);                                 // let the server process it (it stamps the fake clock)
        rig.server.TickSafety();
        REQUIRE(rig.server.RemoteTxKeyed());
    }
    REQUIRE(rig.ev.unkeys.isEmpty());
    REQUIRE(rig.server.RemoteTxHeartbeatAgeMs() <= 1'000);
}

TEST_CASE("Dead-man: unparseable junk is not a heartbeat", "[tci][txsafety][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    Phone phone(rig.port);
    REQUIRE(phone.Ready());
    phone.ws.sendTextMessage("trx:0,true,tci;");
    REQUIRE(rig.WaitKeyed(phone));
    rig.fake += 1'000;
    phone.ws.sendTextMessage("this is not a tci command");
    phone.ws.sendTextMessage(";;;;");
    phone.Pump(120);
    rig.Advance(700); // 1700 ms since the real key-down
    REQUIRE_FALSE(rig.server.RemoteTxKeyed());
    REQUIRE(rig.ev.unkeys == QStringList{"heartbeat lost"});
}

TEST_CASE("Time limit: PTT ends at the configured limit even with a perfect heartbeat", "[tci][txsafety][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    rig.Policy([](RemoteTxPolicy& p) { p.maxPttMs = 5'000; });
    Phone phone(rig.port);
    REQUIRE(phone.Ready());
    phone.ws.sendTextMessage("trx:0,true,tci;");
    REQUIRE(rig.WaitKeyed(phone));
    for (int i = 0; i < 5; i++) {
        rig.fake += 1'000;
        phone.ws.sendTextMessage("trx:0,true,tci;"); // the client re-asserts every second
        phone.Pump(80);
        rig.server.TickSafety();
    }
    INFO("keyedFor=" << rig.server.RemoteTxKeyedForMs() << " heartbeatAge=" << rig.server.RemoteTxHeartbeatAgeMs() << " maxPtt=" << rig.server.RemoteTxPolicySnapshot().maxPttMs);
    REQUIRE(rig.server.RemoteTxKeyed());        // exactly at 5000 ms: still allowed
    rig.fake += 100;
    phone.ws.sendTextMessage("trx:0,true,tci;");
    phone.Pump(80);
    rig.server.TickSafety();
    REQUIRE_FALSE(rig.server.RemoteTxKeyed());
    REQUIRE(rig.ev.unkeys == QStringList{"time limit reached"});
}

TEST_CASE("TUNE ends at its own shorter limit", "[tci][txsafety][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    rig.Policy([](RemoteTxPolicy& p) { p.maxTuneMs = 3'000; });
    Phone phone(rig.port);
    REQUIRE(phone.Ready());
    phone.ws.sendTextMessage("tune:0,true;");
    REQUIRE(rig.WaitKeyed(phone));
    for (int i = 0; i < 3; i++) { rig.fake += 1'000; phone.ws.sendTextMessage("tune:0,true;"); phone.Pump(80); rig.server.TickSafety(); }
    REQUIRE(rig.server.RemoteTxKeyed());
    rig.fake += 50;
    phone.ws.sendTextMessage("tune:0,true;");
    phone.Pump(80);
    rig.server.TickSafety();
    REQUIRE_FALSE(rig.server.RemoteTxKeyed());
    REQUIRE(rig.ev.unkeys == QStringList{"time limit reached"});
    REQUIRE(phone.WaitFor([&] { return phone.Has("tune:0,false;"); }));
}

TEST_CASE("The owner disconnecting ends remote TX immediately", "[tci][txsafety][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    {
        Phone phone(rig.port);
        REQUIRE(phone.Ready());
        phone.ws.sendTextMessage("trx:0,true,tci;");
        REQUIRE(rig.WaitKeyed(phone));
        phone.ws.close();
        REQUIRE(phone.WaitFor([&] { return !rig.server.RemoteTxKeyed(); }));
    }
    REQUIRE(rig.ev.unkeys == QStringList{"client disconnected"});
}

TEST_CASE("Another client disconnecting does not end someone else's remote TX", "[tci][txsafety][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    Phone owner(rig.port);
    REQUIRE(owner.Ready());
    owner.ws.sendTextMessage("trx:0,true,tci;");
    REQUIRE(rig.WaitKeyed(owner));
    {
        Phone bystander(rig.port);
        REQUIRE(bystander.Ready());
        bystander.ws.close();
        bystander.Pump(200);
    }
    owner.Pump(100);
    REQUIRE(rig.server.RemoteTxKeyed());
    REQUIRE(rig.ev.unkeys.isEmpty());
}

TEST_CASE("Switching the master switch off ends a running remote TX at once", "[tci][txsafety][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    Phone phone(rig.port);
    REQUIRE(phone.Ready());
    phone.ws.sendTextMessage("trx:0,true,tci;");
    REQUIRE(rig.WaitKeyed(phone));
    rig.Policy([](RemoteTxPolicy& p) { p.enabled = false; });
    REQUIRE_FALSE(rig.server.RemoteTxKeyed());
    REQUIRE(rig.ev.unkeys == QStringList{"remote TX switched off"});
}

TEST_CASE("Removing or changing the access token ends a running remote TX and drops the client", "[tci][txsafety][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    Phone phone(rig.port);
    REQUIRE(phone.Ready());
    phone.ws.sendTextMessage("trx:0,true,tci;");
    REQUIRE(rig.WaitKeyed(phone));
    rig.server.SetAccessToken(""); // token removed
    REQUIRE_FALSE(rig.server.RemoteTxKeyed());
    REQUIRE_FALSE(rig.ev.unkeys.isEmpty());
    REQUIRE(phone.WaitFor([&] { return phone.disconnected; }));
}

TEST_CASE("Stopping the server ends a running remote TX", "[tci][txsafety][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    Phone phone(rig.port);
    REQUIRE(phone.Ready());
    phone.ws.sendTextMessage("trx:0,true,tci;");
    REQUIRE(rig.WaitKeyed(phone));
    rig.server.Stop();
    REQUIRE_FALSE(rig.server.RemoteTxKeyed());
    REQUIRE(rig.ev.unkeys == QStringList{"remote server stopped"});
}

TEST_CASE("Any client can ask to stop a remote TX; a stop request never affects a local transmission", "[tci][txsafety][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    Phone owner(rig.port);
    Phone other(rig.port);
    REQUIRE(owner.Ready());
    REQUIRE(other.Ready());

    // Nothing remote is keyed: a stop request does nothing (in particular it cannot unkey the operator).
    other.ws.sendTextMessage("trx:0,false;");
    other.Pump(150);
    REQUIRE(rig.ev.unkeys.isEmpty());

    owner.ws.sendTextMessage("trx:0,true,tci;");
    REQUIRE(rig.WaitKeyed(owner));
    other.ws.sendTextMessage("trx:0,false;");
    REQUIRE(owner.WaitFor([&] { return !rig.server.RemoteTxKeyed(); }));
    REQUIRE(rig.ev.unkeys == QStringList{"released by client"});
}

TEST_CASE("A second client cannot take over a remote TX that is already running", "[tci][txsafety][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    Phone owner(rig.port);
    Phone other(rig.port);
    REQUIRE(owner.Ready());
    REQUIRE(other.Ready());
    owner.ws.sendTextMessage("trx:0,true,tci;");
    REQUIRE(rig.WaitKeyed(owner));
    other.ws.sendTextMessage("trx:0,true,tci;");
    REQUIRE(other.WaitFor([&] { return !rig.ev.refusals.isEmpty(); }));
    REQUIRE(rig.ev.refusals.front() == "already transmitting");
    REQUIRE(rig.ev.keyRequests == 1);
    REQUIRE(rig.server.RemoteTxOwnerPeer() == "127.0.0.1");
}

TEST_CASE("While a remote TX runs, frequency, mode, split and drive are frozen for every client", "[tci][txsafety][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    Phone owner(rig.port);
    Phone other(rig.port);
    REQUIRE(owner.Ready());
    REQUIRE(other.Ready());

    // Before: a retune from anyone is honoured (existing behaviour).
    other.ws.sendTextMessage("vfo:0,0,14074000;");
    REQUIRE(other.WaitFor([&] { return rig.ev.freqChanges == 1; }));

    owner.ws.sendTextMessage("trx:0,true,tci;");
    REQUIRE(rig.WaitKeyed(owner));
    other.ws.sendTextMessage("vfo:0,0,7100000;");
    other.ws.sendTextMessage("dds:0,7100000;");
    owner.ws.sendTextMessage("vfo:0,0,21000000;");   // even the owner may not retune mid-transmission
    other.ws.sendTextMessage("split_enable:0,true;");
    other.ws.sendTextMessage("drive:0,100;");
    other.Pump(250);
    REQUIRE(rig.ev.freqChanges == 1);                // none of them got through

    owner.ws.sendTextMessage("trx:0,false;");
    REQUIRE(owner.WaitFor([&] { return !rig.server.RemoteTxKeyed(); }));
    other.ws.sendTextMessage("vfo:0,0,7100000;");    // and afterwards it works again
    REQUIRE(other.WaitFor([&] { return rig.ev.freqChanges == 2; }));
}

TEST_CASE("The application reporting that it could not key releases the gate at once", "[tci][txsafety][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    QObject::connect(&rig.server, &TciServer::remoteTxKeyRequested, [&](bool) { rig.server.ReportRemoteKeyResult(false); });
    Phone phone(rig.port);
    REQUIRE(phone.Ready());
    phone.ws.sendTextMessage("trx:0,true,tci;");
    REQUIRE(phone.WaitFor([&] { return !rig.ev.unkeys.isEmpty(); }));
    REQUIRE_FALSE(rig.server.RemoteTxKeyed());
    REQUIRE(rig.ev.unkeys == QStringList{"transmitter did not start"});
    REQUIRE(phone.WaitFor([&] { return phone.Has("trx:0,false;"); }));
}

TEST_CASE("If the radio never actually transmits, the gate lets go after the grace period", "[tci][txsafety][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    Phone phone(rig.port);
    REQUIRE(phone.Ready());
    phone.ws.sendTextMessage("trx:0,true,tci;");
    REQUIRE(rig.WaitKeyed(phone));
    TciRxState notTransmitting; // the app's per-tick report
    rig.fake += 500;
    rig.server.Tick(notTransmitting);
    REQUIRE(rig.server.RemoteTxKeyed());      // still within the grace period
    rig.fake += 600;
    phone.ws.sendTextMessage("rx_volume:0,0,40;"); phone.Pump(80); // heartbeat so only the start check can end it
    rig.server.Tick(notTransmitting);
    REQUIRE_FALSE(rig.server.RemoteTxKeyed());
    REQUIRE(rig.ev.unkeys == QStringList{"transmitter did not start"});
}

TEST_CASE("If the radio was transmitting and then stops (operator or safety trip), the gate lets go", "[tci][txsafety][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    Phone phone(rig.port);
    REQUIRE(phone.Ready());
    phone.ws.sendTextMessage("trx:0,true,tci;");
    REQUIRE(rig.WaitKeyed(phone));
    TciRxState tx;
    tx.transmitting = true;
    rig.fake += 200;
    rig.server.Tick(tx);
    REQUIRE(rig.server.RemoteTxKeyed());
    TciRxState off;   // the operator pressed PTT off, or the SWR trip fired
    rig.fake += 200;
    rig.server.Tick(off);
    REQUIRE_FALSE(rig.server.RemoteTxKeyed());
    REQUIRE(rig.ev.unkeys == QStringList{"ended locally"});
}

TEST_CASE("Remote microphone audio reaches the transmitter path, upsampled to 48 kHz", "[tci][txsafety][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    Phone phone(rig.port);
    REQUIRE(phone.Ready());
    phone.ws.sendTextMessage("trx:0,true,tci;");
    REQUIRE(rig.WaitKeyed(phone));
    for (int i = 0; i < 20; i++) phone.ws.sendBinaryMessage(TxAudio(8000, 160)); // 20 x 20 ms of a 1 kHz tone at 8 kHz
    REQUIRE(phone.WaitFor([&] { return rig.ev.sinkCalls >= 20; }));
    REQUIRE(rig.ev.sinkAudio.size() == 20u * 160u * 6u); // 8 kHz -> 48 kHz is exactly x6
    double sum = 0.0;
    size_t n = 0;
    for (size_t k = 3'000; k < rig.ev.sinkAudio.size(); k++, n++) sum += static_cast<double>(rig.ev.sinkAudio[k]) * rig.ev.sinkAudio[k];
    REQUIRE(std::sqrt(sum / static_cast<double>(n)) > 0.30); // 0.5 amplitude sine = 0.354 RMS, so the tone came through
    REQUIRE(std::sqrt(sum / static_cast<double>(n)) < 0.40);
    REQUIRE(rig.server.TxAudioMalformedCount() == 0);
}

TEST_CASE("Valid TX audio counts as a heartbeat, so a client streaming audio keeps its TX alive", "[tci][txsafety][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    Phone phone(rig.port);
    REQUIRE(phone.Ready());
    phone.ws.sendTextMessage("trx:0,true,tci;");
    REQUIRE(rig.WaitKeyed(phone));
    for (int i = 0; i < 6; i++) {
        rig.fake += 1'000;
        phone.ws.sendBinaryMessage(TxAudio(24000, 480));
        const int before = rig.ev.sinkCalls;
        REQUIRE(phone.WaitFor([&] { return rig.ev.sinkCalls > before; }));
        rig.server.TickSafety();
        REQUIRE(rig.server.RemoteTxKeyed());
    }
}

TEST_CASE("Malformed TX audio is rejected whole, counted, and is NOT a heartbeat", "[tci][txsafety][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    Phone phone(rig.port);
    REQUIRE(phone.Ready());
    phone.ws.sendTextMessage("trx:0,true,tci;");
    REQUIRE(rig.WaitKeyed(phone));
    rig.fake += 1'000;
    QByteArray bad = TxAudio(8000, 160);
    bad.chop(7);                                   // truncated block
    phone.ws.sendBinaryMessage(bad);
    phone.ws.sendBinaryMessage(QByteArray(10, '\x01')); // far too short
    REQUIRE(phone.WaitFor([&] { return rig.server.TxAudioMalformedCount() == 2; }));
    REQUIRE(rig.ev.sinkCalls == 0);                // nothing from a bad block reached the transmitter
    rig.Advance(700);                              // 1700 ms since the last REAL sign of life
    REQUIRE_FALSE(rig.server.RemoteTxKeyed());
    REQUIRE(rig.ev.unkeys == QStringList{"heartbeat lost"});
}

TEST_CASE("TX audio is accepted only from the owner, only during PTT", "[tci][txsafety][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    Phone owner(rig.port);
    Phone stranger(rig.port);
    REQUIRE(owner.Ready());
    REQUIRE(stranger.Ready());

    // Not transmitting yet: audio is discarded unread.
    owner.ws.sendBinaryMessage(TxAudio(8000, 160));
    REQUIRE(owner.WaitFor([&] { return rig.server.TxAudioIgnoredCount() == 1; }));
    REQUIRE(rig.ev.sinkCalls == 0);

    owner.ws.sendTextMessage("trx:0,true,tci;");
    REQUIRE(rig.WaitKeyed(owner));
    stranger.ws.sendBinaryMessage(TxAudio(8000, 160)); // a bystander cannot inject audio
    REQUIRE(stranger.WaitFor([&] { return rig.server.TxAudioIgnoredCount() == 2; }));
    REQUIRE(rig.ev.sinkCalls == 0);
    owner.ws.sendBinaryMessage(TxAudio(8000, 160));
    REQUIRE(owner.WaitFor([&] { return rig.ev.sinkCalls == 1; }));

    owner.ws.sendTextMessage("trx:0,false;");
    REQUIRE(owner.WaitFor([&] { return !rig.server.RemoteTxKeyed(); }));
    owner.ws.sendBinaryMessage(TxAudio(8000, 160));    // after the key-up: discarded again
    REQUIRE(owner.WaitFor([&] { return rig.server.TxAudioIgnoredCount() == 3; }));
    REQUIRE(rig.ev.sinkCalls == 1);
}

TEST_CASE("TX audio is ignored during a remote TUNE", "[tci][txsafety][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    Phone phone(rig.port);
    REQUIRE(phone.Ready());
    phone.ws.sendTextMessage("tune:0,true;");
    REQUIRE(rig.WaitKeyed(phone));
    phone.ws.sendBinaryMessage(TxAudio(8000, 160));
    REQUIRE(phone.WaitFor([&] { return rig.server.TxAudioIgnoredCount() == 1; }));
    REQUIRE(rig.ev.sinkCalls == 0);
}

TEST_CASE("An oversized message makes the server drop the sender - and if it owned the TX, the TX ends", "[tci][txsafety][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    Phone phone(rig.port);
    REQUIRE(phone.Ready());
    phone.ws.sendTextMessage("trx:0,true,tci;");
    REQUIRE(rig.WaitKeyed(phone));
    phone.ws.sendBinaryMessage(QByteArray(200 * 1024, 'x')); // far beyond any legitimate block
    REQUIRE(phone.WaitFor([&] { return !rig.server.RemoteTxKeyed(); }, 5000));
    REQUIRE(rig.ev.unkeys == QStringList{"client disconnected"});
}

TEST_CASE("While remote PTT runs the server paces TX_CHRONO requests to the client, and stops when it ends", "[tci][txsafety][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    Phone phone(rig.port);
    REQUIRE(phone.Ready());
    phone.ws.sendTextMessage("trx:0,true,tci;");
    REQUIRE(rig.WaitKeyed(phone));
    for (int i = 0; i < 5; i++) {
        rig.fake += 20;
        phone.ws.sendTextMessage("rx_volume:0,0,40;"); // keep it alive while time moves
        phone.Pump(40);
        rig.server.TickSafety();
    }
    REQUIRE(phone.WaitFor([&] { return phone.binaries.size() >= 4; }));
    for (const auto& b : phone.binaries) {
        REQUIRE(b.size() == 64);             // a request carries no audio
        REQUIRE(U32At(b, 24) == 3);          // TX_CHRONO
        REQUIRE(U32At(b, 4) == 48000);       // the client's own audio format (defaults)
        REQUIRE(U32At(b, 28) == 2);
        REQUIRE(U32At(b, 20) == 1920);       // 20 ms x 48 kHz x 2 channels
    }
    phone.ws.sendTextMessage("trx:0,false;");
    REQUIRE(phone.WaitFor([&] { return !rig.server.RemoteTxKeyed(); }));
    phone.binaries.clear();
    rig.Advance(100);
    phone.Pump(100);
    REQUIRE(phone.binaries.empty());         // no more requests once it has ended
}

TEST_CASE("No TX_CHRONO during TUNE (there is no audio to request)", "[tci][txsafety][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    Phone phone(rig.port);
    REQUIRE(phone.Ready());
    phone.ws.sendTextMessage("tune:0,true;");
    REQUIRE(rig.WaitKeyed(phone));
    for (int i = 0; i < 4; i++) { rig.fake += 20; phone.ws.sendTextMessage("rx_volume:0,0,40;"); phone.Pump(40); rig.server.TickSafety(); }
    phone.Pump(100);
    REQUIRE(phone.binaries.empty());
}

TEST_CASE("The real timer, not just a test hook, enforces the dead-man", "[tci][txsafety][e2e]") {
    // No fake clock here: the server's own 20 ms QTimer and the real clock end a silent remote TX.
    EnsureCoreApplication();
    TciServer server;
    server.SetAccessToken("secret");
    RemoteTxPolicy p;
    p.enabled = true;
    p.heartbeatMs = 300; // shortened so the test is quick; 250 is the enforced floor
    server.SetRemoteTxPolicy(p);
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    QStringList unkeys;
    QObject::connect(&server, &TciServer::remoteTxUnkeyRequested, [&](const QString& r) { unkeys << r; });
    server.Tick({});
    Phone phone(port);
    REQUIRE(phone.Ready());
    phone.ws.sendTextMessage("trx:0,true,tci;");
    REQUIRE(phone.WaitFor([&] { return server.RemoteTxKeyed(); }));
    REQUIRE(phone.WaitFor([&] { return !unkeys.isEmpty(); }, 3000)); // then say nothing at all
    REQUIRE(unkeys == QStringList{"heartbeat lost"});
    REQUIRE_FALSE(server.RemoteTxKeyed());
}

// ---- what a token client may do, the roster and the kill switch ------------------------------------------------------------------------

TEST_CASE("With controls switched off a token client cannot tune; switching them on again restores it", "[tci][access][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    Phone phone(rig.port);
    REQUIRE(phone.Ready());

    rig.server.SetRemoteControlsAllowed(false);
    phone.ws.sendTextMessage("vfo:0,0,7074000;");
    phone.ws.sendTextMessage("modulation:0,usb;");
    REQUIRE(phone.WaitFor([&] { return rig.server.PermissionRefusedCount() == 2; }));
    CHECK(rig.ev.freqChanges == 0);

    // Listening still works with controls off: the stream commands are accepted.
    phone.ws.sendTextMessage("iq_start:0;");
    phone.Pump(100);
    CHECK_FALSE(phone.disconnected);

    rig.server.SetRemoteControlsAllowed(true);
    phone.ws.sendTextMessage("vfo:0,0,7074000;");
    REQUIRE(phone.WaitFor([&] { return rig.ev.freqChanges == 1; }));
    CHECK(rig.server.PermissionRefusedCount() == 2);
}

TEST_CASE("A token-less legacy client is not restricted by the controls switch", "[tci][access][e2e]") {
    Rig rig(/*withToken=*/false);
    REQUIRE(rig.port != 0);
    Phone legacy(rig.port, QString());
    REQUIRE(legacy.Ready());
    rig.server.SetRemoteControlsAllowed(false);
    legacy.ws.sendTextMessage("vfo:0,0,7074000;");
    REQUIRE(legacy.WaitFor([&] { return rig.ev.freqChanges == 1; }));
    CHECK(rig.server.PermissionRefusedCount() == 0);
}

TEST_CASE("The roster shows each client and whether it used the token", "[tci][access][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    Phone phone(rig.port);
    REQUIRE(phone.Ready());
    const auto clients = rig.server.Clients();
    REQUIRE(clients.size() == 1);
    CHECK(clients[0].authenticated);
    CHECK_FALSE(clients[0].peer.isEmpty());
}

TEST_CASE("Disconnect all drops every client with the reason, and ends a remote transmission", "[tci][access][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    Phone a(rig.port);
    Phone b(rig.port);
    REQUIRE(a.Ready());
    REQUIRE(b.Ready());
    a.ws.sendTextMessage("trx:0,true,tci;");
    REQUIRE(rig.WaitKeyed(a));

    CHECK(rig.server.DisconnectAll("disconnected by the operator") == 2);
    REQUIRE(a.WaitFor([&] { return a.disconnected && b.disconnected; }));
    CHECK(a.ws.closeReason() == "disconnected by the operator");
    CHECK(a.ws.closeCode() == QWebSocketProtocol::CloseCodePolicyViolated);
    REQUIRE(a.WaitFor([&] { return rig.server.Clients().empty(); }));   // the server's own sockets finish closing a moment later
    CHECK_FALSE(rig.server.RemoteTxKeyed());
    CHECK(rig.server.DisconnectAll("again") == 0);
}

// ---- the CT dial's feed, and what is no longer offered to other clients ----------------------------------------------------------------

TEST_CASE("The nn_ feed goes to the CT dial only; other clients are sent none of it and its commands do nothing for them", "[tci][dial][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    int hardwareCommands = 0;
    rig.server.SetHardwareHandler([&](const HardwareCommand&) { ++hardwareCommands; return std::string(); });
    rig.server.PushDecode({1000, "FT8", -12.0, 14074000, "K1ABC", "CQ K1ABC FN42"});
    rig.server.SetKeyerState({{0, "CQ", 3.0}}, -1);
    Phone phone(rig.port);
    Phone legacyStyle(rig.port, "secret&client=other");
    REQUIRE(phone.Ready());
    rig.server.PushDecode({1015, "FT8", -3.0, 14074000, "W9XYZ", "CQ W9XYZ EN52"});
    rig.server.SetPureSignalText("Corrected");
    for (const char* command : {"nn_hw_get;", "nn_rot_go:90;", "nn_ant_select:1;", "nn_set:a,1;", "nn_keyer_play:0;", "nn_cw_send:TEST;"})
        phone.ws.sendTextMessage(command);
    phone.Pump(300);
    for (const auto& t : phone.texts) CHECK_FALSE(t.startsWith("nn_"));
    CHECK(hardwareCommands == 0);
    CHECK_FALSE(rig.server.RemoteTxKeyed());
    CHECK(rig.ev.keyRequests == 0);
}

TEST_CASE("A dial that used the token but is not allowed as the local dial gets the feed without the rotator", "[tci][dial][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    rig.server.SetAllowLocalDial(false);
    int hardwareCommands = 0;
    rig.server.SetHardwareHandler([&](const HardwareCommand&) { ++hardwareCommands; return std::string(); });
    for (int i = 0; i < 8; ++i)
        rig.server.PushDecode({1000 + i, "FT8", -12.0, 14074000, "K" + std::to_string(i) + "ABC", "CQ; with, separators: " + std::to_string(i)});
    rig.server.PushDecode({-1, "FT8", 0.0, 14074000, "BAD", "dropped"});
    rig.server.SetKeyerState({{2, "My; CQ", 3.0}, {99, "out of range", 3.0}, {3, "empty", 0.0}}, -1);
    Phone dial(rig.port, "secret&client=t1dial");
    REQUIRE(dial.Ready());
    CHECK(dial.Has("nn_caps:1,controls=1,settings=0,hardware=0,transmit=0;"));
    CHECK(dial.Has("nn_keyer_clip:2,3.0,My CQ;"));
    CHECK(dial.Has("nn_keyer_state:-1;"));
    CHECK(dial.Has("nn_ps:Off;"));
    const QString all = dial.texts.join('\n');
    CHECK(all.count("nn_dec:") == 5);                    // the newest few only
    CHECK(all.contains("CQ with separators 7;"));        // cleaned
    CHECK_FALSE(all.contains("K2ABC"));
    CHECK_FALSE(all.contains("BAD"));
    dial.ws.sendTextMessage("nn_rot_go:90;");
    dial.Pump(250);
    CHECK(hardwareCommands == 0);
    rig.server.ClearDecodes();
    REQUIRE(dial.WaitFor([&] { return dial.Has("nn_dec_clear;"); }));
}

TEST_CASE("Frequency, mode and drive are frozen for everyone while a Voice Keyer clip plays or CW is sent", "[tci][txsafety][e2e]") {
    Rig rig;
    REQUIRE(rig.port != 0);
    Phone phone(rig.port);
    REQUIRE(phone.Ready());
    rig.server.SetKeyerState({{0, "CQ", 3.0}}, 0);
    phone.ws.sendTextMessage("vfo:0,0,7074000;");
    phone.Pump(200);
    CHECK(rig.ev.freqChanges == 0);
    rig.server.SetKeyerState({{0, "CQ", 3.0}}, -1);
    rig.server.SetCwState(true);
    phone.ws.sendTextMessage("vfo:0,0,7074000;");
    phone.Pump(200);
    CHECK(rig.ev.freqChanges == 0);
    rig.server.SetCwState(false);
    phone.ws.sendTextMessage("vfo:0,0,7074000;");
    REQUIRE(phone.WaitFor([&] { return rig.ev.freqChanges == 1; }));
}

TEST_CASE("Testing option: without a token a local app may transmit only while the option is on", "[tci][txsafety][e2e]") {
    for (const bool withToken : {false, true}) {
        Rig rig(withToken, /*armed=*/true);
        rig.Policy([](RemoteTxPolicy& p) { p.allowNoTokenLocal = true; });
        REQUIRE(rig.port != 0);
        Phone phone(rig.port, /*token=*/"");
        REQUIRE(phone.Ready());
        phone.ws.sendTextMessage("trx:0,true,tci;");
        REQUIRE(rig.WaitKeyed(phone));
        // Switching it off ends the transmission at once.
        rig.Policy([](RemoteTxPolicy& p) { p.allowNoTokenLocal = false; });
        REQUIRE_FALSE(rig.server.RemoteTxKeyed());
        REQUIRE(rig.ev.unkeys.size() == 1);
        if (withToken) REQUIRE(phone.WaitFor([&] { return phone.disconnected; }));
    }
}

TEST_CASE("Testing option: the master switch still rules", "[tci][txsafety][e2e]") {
    Rig rig(/*withToken=*/false, /*armed=*/false);
    rig.Policy([](RemoteTxPolicy& p) { p.allowNoTokenLocal = true; });
    Phone phone(rig.port, /*token=*/"");
    REQUIRE(phone.Ready());
    phone.ws.sendTextMessage("tune:0,true;");
    REQUIRE(phone.WaitFor([&] { return !rig.ev.refusals.isEmpty(); }));
    REQUIRE(rig.ev.keyRequests == 0);
}

TEST_CASE("Testing option: on its own it lets nobody in, and the controls switch applies to those it lets in", "[tci][txsafety][e2e]") {
    {
        Rig rig(/*withToken=*/true, /*armed=*/false);
        rig.Policy([](RemoteTxPolicy& p) { p.allowNoTokenLocal = true; });
        Phone phone(rig.port, /*token=*/"");
        REQUIRE(phone.WaitFor([&] { return phone.disconnected; }));
    }
    Rig rig(/*withToken=*/true, /*armed=*/true);
    rig.Policy([](RemoteTxPolicy& p) { p.allowNoTokenLocal = true; });
    rig.server.SetRemoteControlsAllowed(false);
    Phone phone(rig.port, /*token=*/"");
    REQUIRE(phone.Ready());
    phone.ws.sendTextMessage("vfo:0,0,7074000;");
    phone.Pump(250);
    CHECK(rig.ev.freqChanges == 0);
}

TEST_CASE("Phone streams: asked for, receiver audio comes as Opus and the spectrum as lines; Opus talk audio reaches the transmitter", "[tci][phone][e2e]") {
    Rig rig;
    Phone phone(rig.port);
    REQUIRE(phone.Ready());
    phone.ws.sendTextMessage("nn_phone:1;");
    REQUIRE(phone.WaitFor([&] { return phone.Has("nn_phone:opus,spectrum;"); }));
    phone.ws.sendTextMessage("nn_opus:true;audio_start:0;iq_samplerate:48000;nn_spec:0,true;");
    phone.Pump(200);

    std::vector<float> audio(48000), i(192000 / 4), q(192000 / 4);
    for (size_t k = 0; k < audio.size(); k++) audio[k] = 0.5f * static_cast<float>(std::sin(2.0 * std::numbers::pi * 1000.0 * static_cast<double>(k) / 48000.0));
    for (size_t k = 0; k < i.size(); k++) { // a carrier 12 kHz above centre
        i[k] = 0.5f * static_cast<float>(std::cos(2.0 * std::numbers::pi * 12000.0 * static_cast<double>(k) / 192000.0));
        q[k] = 0.5f * static_cast<float>(std::sin(2.0 * std::numbers::pi * 12000.0 * static_cast<double>(k) / 192000.0));
    }
    rig.server.PushAudio(0, audio.data(), 4800);
    rig.server.PushIq(0, i.data(), q.data(), i.size());
    auto typeOf = [](const QByteArray& b) { return U32At(b, 24); };
    auto count = [&](uint32_t type) { return std::count_if(phone.binaries.begin(), phone.binaries.end(), [&](const QByteArray& b) { return typeOf(b) == type; }); };
    REQUIRE(phone.WaitFor([&] { return count(kStreamOpusRx) >= 4 && count(kStreamSpectrum) >= 1; }));
    REQUIRE(count(1) == 0); // no uncompressed audio
    REQUIRE(count(0) == 0); // no raw IQ
    for (const auto& b : phone.binaries) {
        if (typeOf(b) == kStreamOpusRx) REQUIRE(b.size() < 64 + 200);
        if (typeOf(b) != kStreamSpectrum) continue;
        REQUIRE(b.size() == 64 + static_cast<qsizetype>(kSpectrumBins));
        const auto* line = reinterpret_cast<const uint8_t*>(b.constData()) + 64;
        const auto peak = std::max_element(line, line + kSpectrumBins) - line;
        REQUIRE(std::abs(static_cast<int>(peak) - 768) <= 1); // 12 kHz of 48 kHz, right of the middle
    }

    // Talk: Opus packets from the phone are decoded and reach the transmitter at 48 kHz.
    phone.ws.sendTextMessage("trx:0,true,tci;");
    REQUIRE(rig.WaitKeyed(phone));
    OpusRxEncoder encoder; // 24 kHz packets decode correctly at 8 kHz too
    std::vector<std::vector<uint8_t>> packets;
    std::vector<float> speech(2400);
    for (size_t k = 0; k < speech.size(); k++) speech[k] = 0.5f * static_cast<float>(std::sin(2.0 * std::numbers::pi * 700.0 * static_cast<double>(k) / 24000.0));
    encoder.Process(speech.data(), speech.size(), packets);
    REQUIRE(packets.size() == 5);
    for (const auto& p : packets) {
        const auto block = BuildStreamBlockRaw(0, kOpusTxRate, TciSampleType::Int16, static_cast<TciStreamType>(kStreamOpusTx), 1,
                                               static_cast<uint32_t>(p.size()), p.data(), p.size());
        phone.ws.sendBinaryMessage(QByteArray(reinterpret_cast<const char*>(block.data()), static_cast<qsizetype>(block.size())));
    }
    REQUIRE(phone.WaitFor([&] { return rig.ev.sinkAudio.size() >= 4000; }));
    REQUIRE(*std::max_element(rig.ev.sinkAudio.begin(), rig.ev.sinkAudio.end()) > 0.2f);
}
