#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <functional>
#include <numbers>
#include <thread>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QThread>
#include <QWebSocket>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "hl2/tci/tci_audio_stream.hpp"
#include "hl2/tci/tci_server.hpp"
#include "tci_test_ports.hpp"

using namespace hl2::tci;
using Catch::Approx;

namespace {

uint32_t U32At(const std::vector<uint8_t>& b, size_t off) { uint32_t v; std::memcpy(&v, b.data() + off, 4); return v; }

std::vector<float> Tone(double freqHz, double rate, double amp, size_t n, size_t startIndex = 0) {
    std::vector<float> s(n);
    for (size_t k = 0; k < n; k++) s[k] = static_cast<float>(amp * std::sin(2.0 * std::numbers::pi * freqHz * static_cast<double>(startIndex + k) / rate));
    return s;
}

double Rms(const std::vector<float>& s, size_t from) {
    double sum = 0.0;
    for (size_t k = from; k < s.size(); k++) sum += static_cast<double>(s[k]) * s[k];
    return std::sqrt(sum / static_cast<double>(s.size() - from));
}

std::vector<float> Convert(AudioRateConverter& c, const std::vector<float>& in) {
    std::vector<float> out;
    c.Process(in.data(), in.size(), out);
    return out;
}

} // namespace

TEST_CASE("Audio rates, defaults and type names follow the spec", "[tci]") {
    for (int r : {8000, 12000, 24000, 48000}) REQUIRE(IsSupportedAudioRate(r));
    for (int r : {0, -1, 11025, 16000, 44100, 96000}) REQUIRE_FALSE(IsSupportedAudioRate(r));
    REQUIRE(DefaultAudioSamplesPerBlock(48000) == 2048);
    REQUIRE(DefaultAudioSamplesPerBlock(24000) == 1024);
    REQUIRE(DefaultAudioSamplesPerBlock(12000) == 512);
    REQUIRE(DefaultAudioSamplesPerBlock(8000) == 256);
    REQUIRE(ParseAudioSampleType("int16") == TciSampleType::Int16);
    REQUIRE(ParseAudioSampleType("INT24") == TciSampleType::Int24);
    REQUIRE(ParseAudioSampleType("Int32") == TciSampleType::Int32);
    REQUIRE(ParseAudioSampleType("float32") == TciSampleType::Float32);
    REQUIRE_FALSE(ParseAudioSampleType("float64").has_value());
    REQUIRE_FALSE(ParseAudioSampleType("").has_value());
}

TEST_CASE("AppendAudioSamples encodes int16 exactly and clips instead of wrapping", "[tci]") {
    const float in[] = {0.0f, 0.5f, -0.5f, 1.0f, -1.0f, 2.0f, -3.0f};
    std::vector<uint8_t> out;
    AppendAudioSamples(out, in, 7, TciSampleType::Int16, 1);
    REQUIRE(out.size() == 14);
    int16_t v[7];
    std::memcpy(v, out.data(), 14);
    REQUIRE(v[0] == 0);
    REQUIRE(v[1] == 16384);   // 0.5 * 32767 = 16383.5 -> rounds to 16384
    REQUIRE(v[2] == -16384);
    REQUIRE(v[3] == 32767);
    REQUIRE(v[4] == -32767);
    REQUIRE(v[5] == 32767);   // 2.0 clipped, NOT wrapped negative
    REQUIRE(v[6] == -32767);
}

TEST_CASE("AppendAudioSamples encodes int24 as 3 little-endian bytes", "[tci]") {
    const float in[] = {1.0f, -1.0f, 0.0f};
    std::vector<uint8_t> out;
    AppendAudioSamples(out, in, 3, TciSampleType::Int24, 1);
    REQUIRE(out == std::vector<uint8_t>{0xFF, 0xFF, 0x7F,   // +8388607
                                        0x01, 0x00, 0x80,   // -8388607 = 0xFF800001 -> low 24 bits 0x800001
                                        0x00, 0x00, 0x00});
}

TEST_CASE("AppendAudioSamples encodes int32 and float32", "[tci]") {
    const float in[] = {1.0f, -1.0f, 0.25f, 1.5f};
    std::vector<uint8_t> i32;
    AppendAudioSamples(i32, in, 4, TciSampleType::Int32, 1);
    int32_t v[4];
    std::memcpy(v, i32.data(), 16);
    REQUIRE(v[0] == 2147483647);
    REQUIRE(v[1] == -2147483647);
    REQUIRE(v[2] == 536870912);   // 0.25 * 2147483647 = 536870911.75 -> 536870912
    REQUIRE(v[3] == 2147483647);  // clipped
    std::vector<uint8_t> f32;
    AppendAudioSamples(f32, in, 4, TciSampleType::Float32, 1);
    float f[4];
    std::memcpy(f, f32.data(), 16);
    REQUIRE(f[0] == 1.0f);
    REQUIRE(f[1] == -1.0f);
    REQUIRE(f[2] == 0.25f);
    REQUIRE(f[3] == 1.0f); // clipped
}

TEST_CASE("AppendAudioSamples duplicates mono into both channels, interleaved", "[tci]") {
    const float in[] = {0.5f, -0.5f};
    std::vector<uint8_t> out;
    AppendAudioSamples(out, in, 2, TciSampleType::Int16, 2);
    REQUIRE(out.size() == 8);
    int16_t v[4];
    std::memcpy(v, out.data(), 8);
    REQUIRE(v[0] == 16384);  REQUIRE(v[1] == 16384);   // frame 0: L, R
    REQUIRE(v[2] == -16384); REQUIRE(v[3] == -16384);  // frame 1: L, R
}

TEST_CASE("AudioRateConverter at 48 kHz is a plain copy", "[tci]") {
    AudioRateConverter c(48000, 48000);
    REQUIRE(c.Valid());
    const auto in = Tone(1000, 48000, 0.5, 777);
    REQUIRE(Convert(c, in) == in);
}

TEST_CASE("AudioRateConverter only accepts 48 kHz in and the four spec rates out", "[tci]") {
    REQUIRE_FALSE(AudioRateConverter(44100, 24000).Valid());
    REQUIRE_FALSE(AudioRateConverter(48000, 44100).Valid());
    REQUIRE_FALSE(AudioRateConverter(48000, 96000).Valid());
    REQUIRE(AudioRateConverter(48000, 8000).Valid());
    REQUIRE(AudioRateConverter(48000, 12000).Valid());
    REQUIRE(AudioRateConverter(48000, 24000).Valid());
}

TEST_CASE("AudioRateConverter keeps in-band tones at unity gain and the right sample count", "[tci]") {
    struct Case { int outRate; double toneHz; };
    for (const auto& c : {Case{24000, 1000}, Case{12000, 1000}, Case{8000, 1000}, Case{8000, 3000}}) {
        INFO("out " << c.outRate << " Hz, tone " << c.toneHz << " Hz");
        AudioRateConverter conv(48000, c.outRate);
        const auto out = Convert(conv, Tone(c.toneHz, 48000, 0.5, 48000));
        REQUIRE(out.size() == static_cast<size_t>(c.outRate)); // one second in -> one second out
        REQUIRE(Rms(out, 200) == Approx(0.5 / std::numbers::sqrt2).epsilon(0.01));
    }
}

TEST_CASE("AudioRateConverter rejects out-of-band tones that would alias", "[tci]") {
    struct Case { int outRate; double toneHz; };
    // Each tone is beyond the output Nyquist and would otherwise fold back into the band at full level.
    for (const auto& c : {Case{24000, 15000}, Case{12000, 8000}, Case{8000, 6000}}) {
        INFO("out " << c.outRate << " Hz, tone " << c.toneHz << " Hz");
        AudioRateConverter conv(48000, c.outRate);
        const auto out = Convert(conv, Tone(c.toneHz, 48000, 0.5, 48000));
        REQUIRE(Rms(out, 200) < 0.5 / std::numbers::sqrt2 * 0.001); // better than -60 dB
    }
}

TEST_CASE("AudioRateConverter output does not depend on how the input is chunked", "[tci]") {
    const auto in = Tone(1234, 48000, 0.4, 20001);
    auto run = [&](const std::vector<size_t>& chunks) {
        AudioRateConverter c(48000, 8000); // factor 6: chunk edges land on every decimation phase
        std::vector<float> all;
        size_t pos = 0;
        for (size_t n : chunks) { c.Process(in.data() + pos, n, all); pos += n; }
        return all;
    };
    const auto whole = run({20001});
    const auto odd = run({1, 5, 7, 4093, 1, 3, 9999, 5892});
    REQUIRE(whole.size() == 20001 / 6);
    REQUIRE(odd == whole);
}

TEST_CASE("AudioPacketizer emits full blocks with the right header and duplicated channels", "[tci]") {
    AudioPacketizer p;
    p.Configure(0, 48000, TciSampleType::Float32, 2, 0); // spec defaults
    REQUIRE(p.ValuesPerBlock() == 2048);
    const auto mono = Tone(1000, 48000, 0.5, 1024); // 1024 frames x 2 channels = 2048 values = one block
    std::vector<std::vector<uint8_t>> blocks;
    p.Process(mono.data(), mono.size(), blocks);
    REQUIRE(blocks.size() == 1);
    const auto& b = blocks[0];
    REQUIRE(b.size() == kTciStreamHeaderBytes + 8192);
    REQUIRE(U32At(b, 0) == 0);      // receiver
    REQUIRE(U32At(b, 4) == 48000);  // rate
    REQUIRE(U32At(b, 8) == 3);      // float32
    REQUIRE(U32At(b, 20) == 2048);  // length = values, both channels counted
    REQUIRE(U32At(b, 24) == 1);     // RX_AUDIO_STREAM
    REQUIRE(U32At(b, 28) == 2);     // channels
    std::vector<float> f(2048);
    std::memcpy(f.data(), b.data() + 64, 8192);
    for (size_t k = 0; k < 1024; k++) {
        REQUIRE(f[2 * k] == mono[k]);
        REQUIRE(f[2 * k + 1] == mono[k]);
    }
}

TEST_CASE("AudioPacketizer holds a partial block until it fills, across calls", "[tci]") {
    AudioPacketizer p;
    p.Configure(1, 24000, TciSampleType::Int16, 1, 0); // default for 24 kHz = 1024 values, mono = 1024 frames
    REQUIRE(p.ValuesPerBlock() == 1024);
    const auto mono = Tone(500, 24000, 0.3, 1100);
    std::vector<std::vector<uint8_t>> blocks;
    p.Process(mono.data(), 1000, blocks);
    REQUIRE(blocks.empty());                   // 1000 < 1024: nothing yet
    p.Process(mono.data() + 1000, 100, blocks);
    REQUIRE(blocks.size() == 1);               // 1100 total -> one block, 76 samples left over
    REQUIRE(blocks[0].size() == kTciStreamHeaderBytes + 2048);
    REQUIRE(U32At(blocks[0], 0) == 1);         // receiver 1
    REQUIRE(U32At(blocks[0], 8) == 0);         // int16
    REQUIRE(U32At(blocks[0], 28) == 1);        // mono
    const auto more = Tone(500, 24000, 0.3, 948, 1100);
    p.Process(more.data(), more.size(), blocks); // 76 + 948 = 1024 -> second block
    REQUIRE(blocks.size() == 2);
}

TEST_CASE("AudioPacketizer clamps the block size to the spec range and to whole frames", "[tci]") {
    AudioPacketizer p;
    p.Configure(0, 48000, TciSampleType::Float32, 2, 50);
    REQUIRE(p.ValuesPerBlock() == 100);   // below 100 -> 100
    p.Configure(0, 48000, TciSampleType::Float32, 2, 5000);
    REQUIRE(p.ValuesPerBlock() == 2048);  // above 2048 -> 2048
    p.Configure(0, 48000, TciSampleType::Float32, 2, 101);
    REQUIRE(p.ValuesPerBlock() == 100);   // odd request with 2 channels -> whole frames
    p.Configure(0, 48000, TciSampleType::Float32, 1, 101);
    REQUIRE(p.ValuesPerBlock() == 101);   // mono keeps it
    p.Configure(0, 8000, TciSampleType::Float32, 2, -5);
    REQUIRE(p.ValuesPerBlock() == 256);   // <=0 -> the rate's default
}

TEST_CASE("AudioPacketizer keeps every block inside the 16384-byte data limit for every format", "[tci]") {
    for (auto type : {TciSampleType::Int16, TciSampleType::Int24, TciSampleType::Int32, TciSampleType::Float32}) {
        for (int ch : {1, 2}) {
            AudioPacketizer p;
            p.Configure(0, 48000, type, ch, 2048);
            const auto mono = Tone(1000, 48000, 0.5, 8192);
            std::vector<std::vector<uint8_t>> blocks;
            p.Process(mono.data(), mono.size(), blocks);
            REQUIRE_FALSE(blocks.empty());
            for (const auto& b : blocks) {
                REQUIRE(b.size() - kTciStreamHeaderBytes <= kTciStreamMaxDataBytes);
                REQUIRE(b.size() - kTciStreamHeaderBytes == 2048 * BytesPerAudioSample(type));
            }
        }
    }
}

TEST_CASE("AudioPacketizer::Configure discards samples buffered in the old format", "[tci]") {
    AudioPacketizer p;
    p.Configure(0, 48000, TciSampleType::Float32, 1, 512);
    const auto mono = Tone(1000, 48000, 0.5, 700);
    std::vector<std::vector<uint8_t>> blocks;
    p.Process(mono.data(), mono.size(), blocks);
    REQUIRE(blocks.size() == 1); // 188 samples still buffered
    p.Configure(0, 48000, TciSampleType::Int16, 1, 512); // format change: the leftover must not leak into the new stream
    blocks.clear();
    p.Process(mono.data(), 400, blocks);
    REQUIRE(blocks.empty()); // 400 < 512; had 188 leaked in it would be 588 -> a block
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

struct AudioClient {
    QWebSocket ws;
    QStringList texts;
    std::vector<std::vector<uint8_t>> blocks;
    explicit AudioClient(quint16 port) {
        QObject::connect(&ws, &QWebSocket::textMessageReceived, [this](const QString& m) { texts << m; });
        QObject::connect(&ws, &QWebSocket::binaryMessageReceived, [this](const QByteArray& b) { blocks.emplace_back(b.begin(), b.end()); });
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
    bool Ready() { return WaitFor([&] { return HasText("ready;"); }); }
};

// A 1 kHz tone stream split into 1024-sample chunks, continuing where it left off.
struct ToneSource {
    size_t index = 0;
    std::vector<float> Next(size_t n = 1024) { auto s = Tone(1000, 48000, 0.5, n, index); index += n; return s; }
};

} // namespace

TEST_CASE("TciServer sends receiver audio only after AUDIO_START, in the spec's default format", "[tci]") {
    EnsureCoreApplication();
    TciServer server;
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    server.Tick({});
    AudioClient client(port);
    REQUIRE(client.Ready());
    ToneSource tone;

    for (int k = 0; k < 20; k++) { const auto c = tone.Next(); server.PushAudio(0, c.data(), c.size()); }
    client.Pump(150);
    REQUIRE(client.blocks.empty());             // no AUDIO_START yet: nothing sent...
    REQUIRE(server.AudioDroppedChunks() == 0);  // ...and nothing queued or dropped either

    client.ws.sendTextMessage("audio_start:0;");
    REQUIRE(client.WaitFor([&] { return !client.blocks.empty(); }, [&] { const auto c = tone.Next(); server.PushAudio(0, c.data(), c.size()); }));
    const auto& b = client.blocks.front();
    REQUIRE(b.size() == kTciStreamHeaderBytes + 8192);
    REQUIRE(U32At(b, 0) == 0);
    REQUIRE(U32At(b, 4) == 48000);
    REQUIRE(U32At(b, 8) == 3);       // float32 by default
    REQUIRE(U32At(b, 20) == 2048);
    REQUIRE(U32At(b, 24) == 1);      // RX_AUDIO_STREAM
    REQUIRE(U32At(b, 28) == 2);      // stereo by default
    std::vector<float> f(2048);
    std::memcpy(f.data(), b.data() + 64, 8192);
    std::vector<float> left;
    for (size_t k = 0; k < 1024; k++) { REQUIRE(f[2 * k] == f[2 * k + 1]); left.push_back(f[2 * k]); }
    REQUIRE(Rms(left, 0) == Approx(0.5 / std::numbers::sqrt2).epsilon(0.01)); // the tone arrived intact
}

TEST_CASE("TciServer AUDIO_STOP ends the audio stream", "[tci]") {
    EnsureCoreApplication();
    TciServer server;
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    server.Tick({});
    AudioClient client(port);
    REQUIRE(client.Ready());
    ToneSource tone;
    client.ws.sendTextMessage("audio_start:0;");
    REQUIRE(client.WaitFor([&] { return !client.blocks.empty(); }, [&] { const auto c = tone.Next(); server.PushAudio(0, c.data(), c.size()); }));
    client.ws.sendTextMessage("audio_stop:0;");
    client.Pump(150);
    client.blocks.clear();
    client.WaitFor([] { return false; }, [&] { const auto c = tone.Next(); server.PushAudio(0, c.data(), c.size()); }, 250);
    REQUIRE(client.blocks.empty());
}

TEST_CASE("TciServer gives each client its own audio format", "[tci]") {
    EnsureCoreApplication();
    TciServer server;
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    server.Tick({});
    AudioClient phone(port);   // a phone: small and cheap
    AudioClient logger(port);  // another app: the defaults
    REQUIRE(phone.Ready());
    REQUIRE(logger.Ready());

    phone.ws.sendTextMessage("audio_samplerate:24000;");
    REQUIRE(phone.WaitFor([&] { return phone.HasText("audio_samplerate:24000;"); })); // the requester is told
    phone.ws.sendTextMessage("audio_stream_channels:1;");
    phone.ws.sendTextMessage("audio_stream_sample_type:int16;");
    phone.ws.sendTextMessage("audio_stream_samples:512;");
    phone.ws.sendTextMessage("audio_start:0;");
    logger.ws.sendTextMessage("audio_start:0;");

    ToneSource tone;
    const auto each = [&] { const auto c = tone.Next(); server.PushAudio(0, c.data(), c.size()); };
    REQUIRE(phone.WaitFor([&] { return !phone.blocks.empty() && !logger.blocks.empty(); }, each));

    const auto& p = phone.blocks.front();
    REQUIRE(U32At(p, 4) == 24000);   // its own rate
    REQUIRE(U32At(p, 8) == 0);       // int16
    REQUIRE(U32At(p, 28) == 1);      // mono
    REQUIRE(U32At(p, 20) == 512);    // its own block size
    REQUIRE(p.size() == kTciStreamHeaderBytes + 512 * 2);
    // ...and the tone survives the 24 kHz conversion at the right level.
    std::vector<float> pf;
    for (size_t k = 0; k < 512; k++) { int16_t s; std::memcpy(&s, p.data() + 64 + 2 * k, 2); pf.push_back(static_cast<float>(s) / 32767.0f); }
    REQUIRE(Rms(pf, 100) == Approx(0.5 / std::numbers::sqrt2).epsilon(0.02));

    const auto& l = logger.blocks.front();
    REQUIRE(U32At(l, 4) == 48000);   // untouched by the other client's choices
    REQUIRE(U32At(l, 8) == 3);
    REQUIRE(U32At(l, 28) == 2);
    REQUIRE(U32At(l, 20) == 2048);
}

TEST_CASE("TciServer refuses unsupported audio rates and tells the requester the rate in force", "[tci]") {
    EnsureCoreApplication();
    TciServer server;
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    AudioClient client(port);
    REQUIRE(client.Ready());
    client.ws.sendTextMessage("audio_samplerate:44100;");
    REQUIRE(client.WaitFor([&] { return client.HasText("audio_samplerate:48000;"); })); // still the default
    client.ws.sendTextMessage("audio_samplerate:8000;");
    REQUIRE(client.WaitFor([&] { return client.HasText("audio_samplerate:8000;"); }));
    client.ws.sendTextMessage("audio_samplerate:44100;");
    client.texts.clear();
    REQUIRE(client.WaitFor([&] { return client.HasText("audio_samplerate:8000;"); })); // keeps the last valid one
}

TEST_CASE("TciServer ignores AUDIO_START for RX2 until RX2 is enabled, then streams receiver 1", "[tci]") {
    EnsureCoreApplication();
    TciServer server;
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    TciRxState state;
    server.Tick(state); // baseline, RX2 off
    AudioClient client(port);
    REQUIRE(client.Ready());
    ToneSource tone;
    client.ws.sendTextMessage("audio_start:1;");
    client.WaitFor([] { return false; }, [&] { const auto c = tone.Next(); server.PushAudio(1, c.data(), c.size()); }, 250);
    REQUIRE(client.blocks.empty());

    state.rx2Enabled = true;
    state.rx2FrequencyMhz = 7.1;
    server.Tick(state);
    client.ws.sendTextMessage("audio_start:1;");
    REQUIRE(client.WaitFor([&] { return !client.blocks.empty(); }, [&] { const auto c = tone.Next(); server.PushAudio(1, c.data(), c.size()); }));
    REQUIRE(U32At(client.blocks.front(), 0) == 1);

    state.rx2Enabled = false; // RX2 off: its audio subscription is dropped
    server.Tick(state);
    client.Pump(150);
    client.blocks.clear();
    client.WaitFor([] { return false; }, [&] { const auto c = tone.Next(); server.PushAudio(1, c.data(), c.size()); }, 250);
    REQUIRE(client.blocks.empty());
}

TEST_CASE("TciServer takes audio pushed from another thread, as the radio thread does", "[tci]") {
    EnsureCoreApplication();
    TciServer server;
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    server.Tick({});
    AudioClient client(port);
    REQUIRE(client.Ready());
    client.ws.sendTextMessage("audio_start:0;");
    std::atomic<bool> stop{false};
    std::thread radio([&] {
        ToneSource tone;
        while (!stop.load()) {
            const auto c = tone.Next();
            server.PushAudio(0, c.data(), c.size());
            std::this_thread::sleep_for(std::chrono::milliseconds(21)); // ~ the real 1024-sample cadence at 48 kHz
        }
    });
    const bool got = client.WaitFor([&] { return client.blocks.size() >= 5; });
    stop = true;
    radio.join();
    REQUIRE(got);
    for (const auto& b : client.blocks) REQUIRE(b.size() == kTciStreamHeaderBytes + 8192);
}

TEST_CASE("TciServer drops audio chunks instead of queueing without limit when the UI thread stalls", "[tci]") {
    EnsureCoreApplication();
    TciServer server;
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    server.Tick({});
    AudioClient client(port);
    REQUIRE(client.Ready());
    ToneSource tone;
    client.ws.sendTextMessage("audio_start:0;");
    REQUIRE(client.WaitFor([&] { return !client.blocks.empty(); }, [&] { const auto c = tone.Next(); server.PushAudio(0, c.data(), c.size()); }));
    client.Pump(100); // drain so the queue is empty and the counter settled
    const int before = server.AudioDroppedChunks();
    for (int k = 0; k < 30; k++) { const auto c = tone.Next(); server.PushAudio(0, c.data(), c.size()); } // no event processing in between
    REQUIRE(server.AudioDroppedChunks() - before == 14); // cap is 16 queued -> 30 - 16 dropped
}

TEST_CASE("TciServer streams IQ and audio to the same client independently", "[tci]") {
    EnsureCoreApplication();
    TciServer server;
    server.SetIqWireSampleRate(192000);
    const quint16 port = StartOnFreePort(server);
    REQUIRE(port != 0);
    server.Tick({});
    AudioClient client(port);
    REQUIRE(client.Ready());
    client.ws.sendTextMessage("audio_start:0;");
    client.ws.sendTextMessage("iq_start:0;");
    ToneSource tone;
    std::vector<float> iq(4096, 0.1f);
    const auto each = [&] {
        const auto c = tone.Next();
        server.PushAudio(0, c.data(), c.size());
        server.PushIq(0, iq.data(), iq.data(), iq.size());
    };
    REQUIRE(client.WaitFor([&] {
        bool a = false, q = false;
        for (const auto& b : client.blocks) { if (U32At(b, 24) == 1) a = true; if (U32At(b, 24) == 0) q = true; }
        return a && q;
    }, each));
    client.ws.sendTextMessage("iq_stop:0;");
    client.Pump(200);
    client.blocks.clear();
    REQUIRE(client.WaitFor([&] { return !client.blocks.empty(); }, each));
    for (const auto& b : client.blocks) REQUIRE(U32At(b, 24) == 1); // only audio now
}
