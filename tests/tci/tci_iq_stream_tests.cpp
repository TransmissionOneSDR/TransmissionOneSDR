#include <cmath>
#include <atomic>
#include <chrono>
#include <cstring>
#include <functional>
#include <numbers>
#include <optional>
#include <thread>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QThread>
#include <QWebSocket>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "hl2/tci/tci_iq_stream.hpp"
#include "hl2/tci/tci_server.hpp"
#include "tci_test_ports.hpp"

using namespace hl2::tci;
using Catch::Approx;

namespace {

uint32_t U32At(const std::vector<uint8_t>& block, size_t offset) {
    uint32_t v;
    std::memcpy(&v, block.data() + offset, sizeof(v));
    return v;
}

std::vector<float> FloatsOf(const std::vector<uint8_t>& block) {
    std::vector<float> out((block.size() - kTciStreamHeaderBytes) / sizeof(float));
    std::memcpy(out.data(), block.data() + kTciStreamHeaderBytes, out.size() * sizeof(float));
    return out;
}

// Runs `n` samples of a complex tone (`freqHz` at `sampleRate`, amplitude `amp`) through the encoder
// and returns every output complex sample.
std::vector<std::pair<float, float>> RunTone(IqStreamEncoder& enc, double freqHz, double sampleRate, double amp, size_t n) {
    std::vector<float> i(n), q(n);
    for (size_t k = 0; k < n; k++) {
        const double phase = 2.0 * std::numbers::pi * freqHz * static_cast<double>(k) / sampleRate;
        i[k] = static_cast<float>(amp * std::cos(phase));
        q[k] = static_cast<float>(amp * std::sin(phase));
    }
    std::vector<std::vector<uint8_t>> blocks;
    enc.Process(i.data(), q.data(), n, blocks);
    std::vector<std::pair<float, float>> out;
    for (const auto& b : blocks) {
        const auto f = FloatsOf(b);
        for (size_t k = 0; k + 1 < f.size(); k += 2) out.emplace_back(f[k], f[k + 1]);
    }
    return out;
}

double MeanMagnitude(const std::vector<std::pair<float, float>>& s, size_t from) {
    double sum = 0.0;
    for (size_t k = from; k < s.size(); k++) sum += std::hypot(s[k].first, s[k].second);
    return sum / static_cast<double>(s.size() - from);
}

} // namespace

TEST_CASE("BuildStreamBlock writes the 64-byte TCI header exactly", "[tci]") {
    const float data[4] = {1.0f, 2.0f, 3.0f, 4.0f};
    const auto block = BuildStreamBlock(1, 96000, TciSampleType::Float32, TciStreamType::Iq, 2, data, 4);
    REQUIRE(block.size() == kTciStreamHeaderBytes + 16);
    REQUIRE(U32At(block, 0) == 1);       // receiver
    REQUIRE(U32At(block, 4) == 96000);   // sample_rate
    REQUIRE(U32At(block, 8) == 3);       // format = FLOAT32
    REQUIRE(U32At(block, 12) == 0);      // codec
    REQUIRE(U32At(block, 16) == 0);      // crc
    REQUIRE(U32At(block, 20) == 4);      // length = number of REAL samples
    REQUIRE(U32At(block, 24) == 0);      // type = IQ_STREAM
    REQUIRE(U32At(block, 28) == 2);      // channels
    for (size_t off = 32; off < 64; off += 4) REQUIRE(U32At(block, off) == 0); // reserv[8]
    REQUIRE(FloatsOf(block) == std::vector<float>{1.0f, 2.0f, 3.0f, 4.0f});
}

TEST_CASE("BuildStreamBlock refuses more than 16384 data bytes", "[tci]") {
    std::vector<float> big(4097, 0.0f); // 16388 bytes
    REQUIRE_THROWS_AS(BuildStreamBlock(0, 48000, TciSampleType::Float32, TciStreamType::Iq, 2, big.data(), big.size()),
                      std::length_error);
    std::vector<float> ok(4096, 0.0f); // exactly 16384
    REQUIRE_NOTHROW(BuildStreamBlock(0, 48000, TciSampleType::Float32, TciStreamType::Iq, 2, ok.data(), ok.size()));
}

TEST_CASE("IqStreamEncoder only supports rates the 192 kHz wire can supply by exact decimation", "[tci]") {
    REQUIRE(IqStreamEncoder::IsSupportedOutputRate(192000, 48000));
    REQUIRE(IqStreamEncoder::IsSupportedOutputRate(192000, 96000));
    REQUIRE(IqStreamEncoder::IsSupportedOutputRate(192000, 192000));
    REQUIRE_FALSE(IqStreamEncoder::IsSupportedOutputRate(192000, 384000)); // would need up-sampling
    REQUIRE_FALSE(IqStreamEncoder::IsSupportedOutputRate(192000, 44100));
    REQUIRE_FALSE(IqStreamEncoder::IsSupportedOutputRate(192000, 0));
    REQUIRE_FALSE(IqStreamEncoder::IsSupportedOutputRate(192000, -48000));
    REQUIRE_FALSE(IqStreamEncoder::IsSupportedOutputRate(48000, 96000));

    IqStreamEncoder enc(0, 192000);
    REQUIRE(enc.OutputRate() == 48000); // default
    REQUIRE_FALSE(enc.SetOutputRate(384000));
    REQUIRE(enc.OutputRate() == 48000); // unchanged after a refusal
    REQUIRE(enc.SetOutputRate(96000));
    REQUIRE(enc.OutputRate() == 96000);
}

TEST_CASE("IqStreamEncoder at the wire rate passes samples through exactly, in 2048-sample blocks", "[tci]") {
    IqStreamEncoder enc(0, 192000);
    REQUIRE(enc.SetOutputRate(192000));
    std::vector<float> i(4096), q(4096);
    for (size_t k = 0; k < i.size(); k++) { i[k] = static_cast<float>(k); q[k] = -static_cast<float>(k); }
    std::vector<std::vector<uint8_t>> blocks;
    enc.Process(i.data(), q.data(), i.size(), blocks);
    REQUIRE(blocks.size() == 2);
    size_t expected = 0;
    for (const auto& b : blocks) {
        REQUIRE(b.size() == kTciStreamHeaderBytes + kTciStreamMaxDataBytes);
        REQUIRE(U32At(b, 20) == 4096); // 2048 complex = 4096 real samples
        const auto f = FloatsOf(b);
        for (size_t k = 0; k + 1 < f.size(); k += 2, expected++) {
            REQUIRE(f[k] == static_cast<float>(expected));
            REQUIRE(f[k + 1] == -static_cast<float>(expected));
        }
    }
    REQUIRE(expected == 4096);
}

TEST_CASE("IqStreamEncoder decimates by 4 with the right sample count and unity passband gain", "[tci]") {
    IqStreamEncoder enc(0, 192000);
    const auto out = RunTone(enc, 1000.0, 192000.0, 0.5, 192000);
    REQUIRE(out.size() == 48000); // exactly 1/4 of the input
    // Skip the FIR's start-up transient (129 taps = ~32 output samples), then the tone is 0.5 +- 1%.
    REQUIRE(MeanMagnitude(out, 200) == Approx(0.5).epsilon(0.01));
}

TEST_CASE("IqStreamEncoder keeps a tone at the right frequency (it isn't just scaling)", "[tci]") {
    IqStreamEncoder enc(0, 192000);
    const auto out = RunTone(enc, 6000.0, 192000.0, 0.4, 96000);
    // A 6 kHz complex tone sampled at 48 kHz advances 45 degrees per output sample.
    double sumStep = 0.0;
    int count = 0;
    for (size_t k = 300; k + 1 < out.size(); k++) {
        const double a0 = std::atan2(out[k].second, out[k].first);
        const double a1 = std::atan2(out[k + 1].second, out[k + 1].first);
        double d = a1 - a0;
        while (d < 0) d += 2.0 * std::numbers::pi;
        while (d > 2.0 * std::numbers::pi) d -= 2.0 * std::numbers::pi;
        sumStep += d;
        count++;
    }
    REQUIRE(sumStep / count == Approx(std::numbers::pi / 4.0).epsilon(0.005));
}

TEST_CASE("IqStreamEncoder rejects out-of-band energy that would alias into the band", "[tci]") {
    // 32 kHz is beyond the 24 kHz output Nyquist; without a filter it would fold to -16 kHz at full amplitude.
    IqStreamEncoder enc(0, 192000);
    const auto out = RunTone(enc, 32000.0, 192000.0, 0.5, 192000);
    REQUIRE(MeanMagnitude(out, 200) < 0.5 * 0.001); // better than -60 dB
}

TEST_CASE("IqStreamEncoder decimation by 2 is also flat and alias-free", "[tci]") {
    IqStreamEncoder enc(0, 192000);
    REQUIRE(enc.SetOutputRate(96000));
    const auto pass = RunTone(enc, 5000.0, 192000.0, 0.5, 96000);
    REQUIRE(pass.size() == 48000);
    REQUIRE(MeanMagnitude(pass, 200) == Approx(0.5).epsilon(0.01));
    enc.Reset();
    const auto stop = RunTone(enc, 60000.0, 192000.0, 0.5, 96000); // beyond the 48 kHz output Nyquist
    REQUIRE(MeanMagnitude(stop, 200) < 0.5 * 0.001);
}

TEST_CASE("IqStreamEncoder output does not depend on how the input is split into chunks", "[tci]") {
    const size_t total = 20000;
    std::vector<float> i(total), q(total);
    for (size_t k = 0; k < total; k++) {
        i[k] = std::sin(0.01f * static_cast<float>(k)) + 0.3f * std::sin(0.9f * static_cast<float>(k));
        q[k] = std::cos(0.013f * static_cast<float>(k));
    }
    auto collect = [&](const std::vector<size_t>& chunkSizes) {
        IqStreamEncoder enc(0, 192000);
        std::vector<float> all;
        size_t pos = 0;
        for (size_t c : chunkSizes) {
            std::vector<std::vector<uint8_t>> blocks;
            enc.Process(i.data() + pos, q.data() + pos, c, blocks);
            pos += c;
            for (const auto& b : blocks) { const auto f = FloatsOf(b); all.insert(all.end(), f.begin(), f.end()); }
        }
        return all;
    };
    const auto whole = collect({total});
    const auto odd = collect({1, 3, 4093, 7, 5000, 2, 10894}); // sums to 20000, straddles every decimation phase
    REQUIRE(whole.size() == 2 * (total / 4));
    REQUIRE(odd == whole); // bit-identical
}

TEST_CASE("IqStreamEncoder::Reset returns to a clean filter state", "[tci]") {
    std::vector<float> i(1000, 1.0f), q(1000, 0.5f);
    IqStreamEncoder a(0, 192000), b(0, 192000);
    std::vector<std::vector<uint8_t>> junk;
    a.Process(i.data(), q.data(), 777, junk); // leave history and a non-zero decimation phase behind
    a.Reset();
    std::vector<std::vector<uint8_t>> ba, bb;
    a.Process(i.data(), q.data(), i.size(), ba);
    b.Process(i.data(), q.data(), i.size(), bb);
    REQUIRE(ba == bb);
}

// ------------------------------------------------------------------- end-to-end over a real socket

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

struct IqClient {
    QWebSocket ws;
    QStringList texts;
    std::vector<QByteArray> binaries;

    explicit IqClient(quint16 port) {
        QObject::connect(&ws, &QWebSocket::textMessageReceived, [this](const QString& m) { texts << m; });
        QObject::connect(&ws, &QWebSocket::binaryMessageReceived, [this](const QByteArray& b) { binaries.push_back(b); });
        ws.open(QUrl(QString("ws://127.0.0.1:%1/").arg(port)));
    }
    bool WaitFor(const std::function<bool()>& done, const std::function<void()>& each = {}, int timeoutMs = 15000) {
        QElapsedTimer t;
        t.start();
        while (!done()) {
            if (t.elapsed() > timeoutMs) return false;
            if (each) each();
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            QThread::msleep(2);
        }
        return true;
    }
    void Pump(int ms) { WaitFor([] { return false; }, {}, ms); }
    bool HasText(const QString& s) const { return texts.contains(s); }
};

std::vector<uint8_t> AsBlock(const QByteArray& b) { return {b.begin(), b.end()}; }

struct Chunk {
    std::vector<float> i, q;
    Chunk() : i(4096), q(4096) {
        for (size_t k = 0; k < i.size(); k++) {
            i[k] = 0.3f * std::cos(0.05f * static_cast<float>(k));
            q[k] = 0.3f * std::sin(0.05f * static_cast<float>(k));
        }
    }
};

} // namespace

TEST_CASE("TciServer advertises the IQ rate and IF span in its initialization burst", "[tci]") {
    EnsureCoreApplication();
    TciServer server;
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    IqClient client(port);
    REQUIRE(client.WaitFor([&] { return client.HasText("ready;"); }));
    REQUIRE(client.HasText("iq_samplerate:48000;"));
    REQUIRE(client.HasText("if_limits:-24000,24000;"));
}

TEST_CASE("TciServer sends IQ blocks only to clients that IQ_START, with the right header", "[tci]") {
    EnsureCoreApplication();
    TciServer server;
    server.SetIqWireSampleRate(192000);
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    server.Tick({}); // baseline
    IqClient listener(port);
    IqClient bystander(port);
    REQUIRE(listener.WaitFor([&] { return listener.HasText("ready;"); }));
    REQUIRE(bystander.WaitFor([&] { return bystander.HasText("ready;"); }));

    Chunk c;
    // Nobody has sent IQ_START yet: pushing IQ neither sends nor queues anything.
    for (int k = 0; k < 20; k++) server.PushIq(0, c.i.data(), c.q.data(), c.i.size());
    listener.Pump(150);
    REQUIRE(listener.binaries.empty());
    REQUIRE(server.IqDroppedChunks() == 0);

    listener.ws.sendTextMessage("iq_start:0;");
    REQUIRE(listener.WaitFor([&] { return !listener.binaries.empty(); }, [&] { server.PushIq(0, c.i.data(), c.q.data(), c.i.size()); }));
    const auto block = AsBlock(listener.binaries.front());
    REQUIRE(block.size() == kTciStreamHeaderBytes + 1024 * 2 * sizeof(float)); // 4096 in / 4 = 1024 complex
    REQUIRE(U32At(block, 0) == 0);      // receiver 0
    REQUIRE(U32At(block, 4) == 48000);  // sample_rate
    REQUIRE(U32At(block, 8) == 3);      // FLOAT32
    REQUIRE(U32At(block, 20) == 2048);  // length = real samples
    REQUIRE(U32At(block, 24) == 0);     // IQ_STREAM
    REQUIRE(U32At(block, 28) == 2);     // channels
    bystander.Pump(100);
    REQUIRE(bystander.binaries.empty()); // never subscribed
}

TEST_CASE("TciServer IQ_STOP ends the stream", "[tci]") {
    EnsureCoreApplication();
    TciServer server;
    server.SetIqWireSampleRate(192000);
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    server.Tick({});
    IqClient client(port);
    REQUIRE(client.WaitFor([&] { return client.HasText("ready;"); }));
    Chunk c;
    client.ws.sendTextMessage("iq_start:0;");
    REQUIRE(client.WaitFor([&] { return !client.binaries.empty(); }, [&] { server.PushIq(0, c.i.data(), c.q.data(), c.i.size()); }));
    client.ws.sendTextMessage("iq_stop:0;");
    client.Pump(150); // let the stop land and any in-flight blocks drain
    client.binaries.clear();
    client.WaitFor([] { return false; }, [&] { server.PushIq(0, c.i.data(), c.q.data(), c.i.size()); }, 250);
    REQUIRE(client.binaries.empty());
}

TEST_CASE("TciServer IQ_SAMPLERATE changes the rate for everyone and refuses unsupported rates", "[tci]") {
    EnsureCoreApplication();
    TciServer server;
    server.SetIqWireSampleRate(192000);
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    server.Tick({});
    IqClient a(port);
    IqClient b(port);
    REQUIRE(a.WaitFor([&] { return a.HasText("ready;"); }));
    REQUIRE(b.WaitFor([&] { return b.HasText("ready;"); }));

    a.ws.sendTextMessage("iq_samplerate:96000;");
    REQUIRE(b.WaitFor([&] { return b.HasText("if_limits:-48000,48000;"); })); // the OTHER client is told too
    REQUIRE(b.HasText("iq_samplerate:96000;"));
    REQUIRE(server.IqSampleRate() == 96000);

    Chunk c;
    a.ws.sendTextMessage("iq_start:0;");
    REQUIRE(a.WaitFor([&] { return !a.binaries.empty(); }, [&] { server.PushIq(0, c.i.data(), c.q.data(), c.i.size()); }));
    const auto block = AsBlock(a.binaries.front());
    REQUIRE(U32At(block, 4) == 96000);
    REQUIRE(block.size() == kTciStreamHeaderBytes + kTciStreamMaxDataBytes); // 4096 in / 2 = 2048 complex = one full block

    // 384 kHz (in the spec, but beyond the wire) is refused; only the requester hears the rate in force.
    a.texts.clear();
    b.texts.clear();
    a.ws.sendTextMessage("iq_samplerate:384000;");
    REQUIRE(a.WaitFor([&] { return a.HasText("iq_samplerate:96000;"); }));
    REQUIRE(server.IqSampleRate() == 96000);
    b.Pump(100);
    REQUIRE_FALSE(b.HasText("iq_samplerate:96000;"));
}

TEST_CASE("TciServer ignores IQ_START for RX2 until RX2 is enabled, then streams receiver 1", "[tci]") {
    EnsureCoreApplication();
    TciServer server;
    server.SetIqWireSampleRate(192000);
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    hl2::tci::TciRxState state;
    server.Tick(state); // baseline, RX2 off
    IqClient client(port);
    REQUIRE(client.WaitFor([&] { return client.HasText("ready;"); }));
    Chunk c;

    client.ws.sendTextMessage("iq_start:1;"); // no RX2 yet
    client.WaitFor([] { return false; }, [&] { server.PushIq(1, c.i.data(), c.q.data(), c.i.size()); }, 250);
    REQUIRE(client.binaries.empty());

    state.rx2Enabled = true;
    state.rx2FrequencyMhz = 7.1;
    server.Tick(state);
    client.ws.sendTextMessage("iq_start:1;");
    REQUIRE(client.WaitFor([&] { return !client.binaries.empty(); }, [&] { server.PushIq(1, c.i.data(), c.q.data(), c.i.size()); }));
    REQUIRE(U32At(AsBlock(client.binaries.front()), 0) == 1); // receiver 1

    // Switching RX2 off drops the subscription, so nothing more arrives for it.
    state.rx2Enabled = false;
    server.Tick(state);
    client.Pump(150);
    client.binaries.clear();
    client.WaitFor([] { return false; }, [&] { server.PushIq(1, c.i.data(), c.q.data(), c.i.size()); }, 250);
    REQUIRE(client.binaries.empty());
}

TEST_CASE("TciServer accepts IQ pushed from another thread, as the radio thread does", "[tci]") {
    EnsureCoreApplication();
    TciServer server;
    server.SetIqWireSampleRate(192000);
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    server.Tick({});
    IqClient client(port);
    REQUIRE(client.WaitFor([&] { return client.HasText("ready;"); }));
    client.ws.sendTextMessage("iq_start:0;");

    std::atomic<bool> stop{false};
    std::thread radioThread([&] {
        Chunk c;
        while (!stop.load()) {
            server.PushIq(0, c.i.data(), c.q.data(), c.i.size());
            std::this_thread::sleep_for(std::chrono::milliseconds(20)); // ~ the real chunk cadence
        }
    });
    const bool got = client.WaitFor([&] { return client.binaries.size() >= 5; });
    stop = true;
    radioThread.join();
    REQUIRE(got);
    for (const auto& b : client.binaries) REQUIRE(b.size() == kTciStreamHeaderBytes + 8192);
}

TEST_CASE("TciServer drops IQ chunks instead of queueing without limit when the UI thread stalls", "[tci]") {
    EnsureCoreApplication();
    TciServer server;
    server.SetIqWireSampleRate(192000);
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    server.Tick({});
    IqClient client(port);
    REQUIRE(client.WaitFor([&] { return client.HasText("ready;"); }));
    Chunk c;
    client.ws.sendTextMessage("iq_start:0;");
    REQUIRE(client.WaitFor([&] { return !client.binaries.empty(); }, [&] { server.PushIq(0, c.i.data(), c.q.data(), c.i.size()); }));
    client.Pump(100); // drain so the queue is empty and the counter is settled
    const int before = server.IqDroppedChunks();

    // 20 pushes with no event processing in between: the server's own thread can't run, so the
    // backlog cap (8) must kick in rather than 20 copies piling up.
    for (int k = 0; k < 20; k++) server.PushIq(0, c.i.data(), c.q.data(), c.i.size());
    REQUIRE(server.IqDroppedChunks() - before == 12);
}
