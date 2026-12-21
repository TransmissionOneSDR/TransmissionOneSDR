#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <deque>

#include "hl2/stream/convert.hpp"
#include "hl2/stream/flv.hpp"
#include "hl2/stream/rtmp.hpp"

using namespace hl2::stream;

TEST_CASE("AMF0 writer and reader round trip", "[stream]") {
    AmfWriter w;
    w.String("connect").Number(1).ObjectStart().Key("app").String("live2").Key("fpad").Bool(false).ObjectEnd().Null();
    const auto values = ParseAmf(w.Data());
    REQUIRE(values.size() == 4);
    CHECK(values[0].Str() == "connect");
    CHECK(values[1].Number() == 1.0);
    REQUIRE(values[2].Object() != nullptr);
    CHECK(values[2].Object()->at("app").Str() == "live2");
    CHECK(!values[3].IsString());
}

TEST_CASE("AMF0 number is a big-endian IEEE double", "[stream]") {
    AmfWriter w;
    w.Number(1.0);
    const Bytes expected = {0x00, 0x3F, 0xF0, 0, 0, 0, 0, 0, 0};
    CHECK(w.Data() == expected);
}

TEST_CASE("Annex B splitting and AVCC conversion", "[stream]") {
    const Bytes stream = {0, 0, 0, 1, 0x67, 1, 2, 3, 4,           // SPS
                          0, 0, 1, 0x68, 9, 9,                    // PPS
                          0, 0, 0, 1, 0x09, 0xF0,                 // delimiter
                          0, 0, 0, 1, 0x65, 0xAA, 0xBB, 0xCC};    // IDR slice
    const auto nals = SplitAnnexB(stream);
    REQUIRE(nals.size() == 4);
    CHECK(nals[0].size() == 5);
    CHECK(nals[1].size() == 3);
    const AvccFrame frame = AnnexBToAvcc(stream);
    CHECK(frame.keyframe);
    CHECK(frame.sps == Bytes{0x67, 1, 2, 3, 4});
    CHECK(frame.pps == Bytes{0x68, 9, 9});
    CHECK(frame.payload == Bytes{0, 0, 0, 4, 0x65, 0xAA, 0xBB, 0xCC});

    const Bytes p = {0, 0, 1, 0x41, 7, 7};
    const AvccFrame inter = AnnexBToAvcc(p);
    CHECK(!inter.keyframe);
    CHECK(inter.payload == Bytes{0, 0, 0, 3, 0x41, 7, 7});
}

TEST_CASE("Decoder config and AudioSpecificConfig", "[stream]") {
    const Bytes sps = {0x67, 0x42, 0xC0, 0x1F, 0xAA};
    const Bytes pps = {0x68, 0xCE};
    const Bytes cfg = BuildAvcDecoderConfig(sps, pps);
    CHECK(cfg[0] == 1);
    CHECK(cfg[1] == 0x42);
    CHECK(cfg[3] == 0x1F);
    CHECK(cfg[5] == 0xE1);
    CHECK(cfg.size() == 6 + 2 + sps.size() + 1 + 2 + pps.size());
    CHECK(BuildAudioSpecificConfig(48000, 2) == Bytes{0x11, 0x90});
    CHECK(BuildAudioSpecificConfig(44100, 2) == Bytes{0x12, 0x10});
}

TEST_CASE("FLV tag bodies", "[stream]") {
    const Bytes payload = {1, 2, 3};
    CHECK(MakeVideoTagBody(true, false, payload) == Bytes{0x17, 1, 0, 0, 0, 1, 2, 3});
    CHECK(MakeVideoTagBody(false, false, payload) == Bytes{0x27, 1, 0, 0, 0, 1, 2, 3});
    CHECK(MakeVideoTagBody(true, true, payload)[1] == 0);
    CHECK(MakeAudioTagBody(true, payload) == Bytes{0xAF, 0, 1, 2, 3});
    CHECK(MakeAudioTagBody(false, payload) == Bytes{0xAF, 1, 1, 2, 3});
    const auto meta = ParseAmf(BuildOnMetaData(1280, 720, 30, 2500, 128, 48000, 2));
    REQUIRE(meta.size() == 2);
    CHECK(meta[0].Str() == "onMetaData");
    CHECK(meta[1].Object()->at("width").Number() == 1280);
}

TEST_CASE("RTMP chunk encoding matches the spec", "[stream]") {
    RtmpMessage m;
    m.type = 8;
    m.timestamp = 0x0102;
    m.streamId = 1;
    m.payload = Bytes(5, 0x55);
    const Bytes wire = EncodeRtmpMessage(4, m, 128);
    const Bytes expected = {0x04, 0x00, 0x01, 0x02, 0x00, 0x00, 0x05, 0x08, 0x01, 0, 0, 0, 0x55, 0x55, 0x55, 0x55, 0x55};
    CHECK(wire == expected);
}

TEST_CASE("RTMP messages survive chunking and extended timestamps", "[stream]") {
    for (std::uint32_t ts : {0u, 1000u, 0xFFFFFFu, 0x01000000u}) {
        RtmpMessage m;
        m.type = 9;
        m.timestamp = ts;
        m.streamId = 1;
        m.payload.resize(10000);
        for (size_t i = 0; i < m.payload.size(); ++i) m.payload[i] = static_cast<std::uint8_t>(i * 7);
        const Bytes wire = EncodeRtmpMessage(5, m, 4096);
        RtmpChunkReader reader;
        reader.SetChunkSize(4096);
        RtmpMessage out;   // fed in small pieces to test partial input
        bool got = false;
        for (size_t i = 0; i < wire.size(); i += 333) {
            reader.Feed(std::span<const std::uint8_t>(wire).subspan(i, std::min<size_t>(333, wire.size() - i)));
            if (reader.Next(out)) {
                got = true;
                break;
            }
        }
        REQUIRE(got);
        CHECK(out.type == 9);
        CHECK(out.timestamp == ts);
        CHECK(out.streamId == 1);
        CHECK(out.payload == m.payload);
    }
}

namespace {

// A scripted RTMP server: answers the handshake and the connect / createStream / publish commands the way an ingest server does.
class FakeServer : public Transport {
public:
    bool refuse = false;
    std::vector<std::string> commands;
    size_t mediaMessages = 0;

    bool Send(std::span<const std::uint8_t> data) override {
        if (handshakeIn < 1 + 1536 + 1536) {
            const size_t take = std::min(data.size(), 1 + 1536 + 1536 - handshakeIn);
            handshakeIn += take;
            if (handshakeIn >= 1 + 1536 && !s0s1s2Queued) {   // C0 + C1 are in: answer with S0 S1 S2
                Bytes s(1 + 2 * 1536, 0x11);
                s[0] = 3;
                Queue(s);
                s0s1s2Queued = true;
            }
            data = data.subspan(take);
        }
        reader.Feed(data);
        RtmpMessage m;
        while (reader.Next(m)) Handle(m);
        return true;
    }
    int Receive(std::uint8_t* buffer, size_t max, int) override {
        if (out.empty()) return 0;
        const size_t n = std::min(max, out.size());
        for (size_t i = 0; i < n; ++i) {
            buffer[i] = out.front();
            out.pop_front();
        }
        return static_cast<int>(n);
    }

private:
    void Queue(const Bytes& b) { out.insert(out.end(), b.begin(), b.end()); }
    void Reply(int csid, std::uint32_t streamId, const Bytes& amf) {
        RtmpMessage r;
        r.type = 20;
        r.streamId = streamId;
        r.payload = amf;
        Queue(EncodeRtmpMessage(csid, r, 128));
    }
    void Handle(const RtmpMessage& m) {
        if (m.type == 1) {
            reader.SetChunkSize((m.payload[0] << 24) | (m.payload[1] << 16) | (m.payload[2] << 8) | m.payload[3]);
            return;
        }
        if (m.type == 8 || m.type == 9 || m.type == 18) {
            ++mediaMessages;
            return;
        }
        if (m.type != 20) return;
        const auto v = ParseAmf(m.payload);
        const std::string name = v[0].Str();
        commands.push_back(name);
        if (name == "connect") {
            AmfWriter w;
            w.String("_result").Number(1).Null().ObjectStart().Key("level").String("status").Key("code").String("NetConnection.Connect.Success").ObjectEnd();
            Reply(3, 0, w.Data());
        } else if (name == "createStream") {
            AmfWriter w;
            w.String("_result").Number(v[1].Number()).Null().Number(1);
            Reply(3, 0, w.Data());
        } else if (name == "publish") {
            AmfWriter w;
            w.String("onStatus").Number(0).Null().ObjectStart().Key("level").String(refuse ? "error" : "status")
                .Key("code").String(refuse ? "NetStream.Publish.BadName" : "NetStream.Publish.Start").ObjectEnd();
            Reply(5, 1, w.Data());
        }
    }
    size_t handshakeIn = 0;
    bool s0s1s2Queued = false;
    RtmpChunkReader reader;
    std::deque<std::uint8_t> out;
};

} // namespace

TEST_CASE("RtmpPublisher connects, publishes and sends media", "[stream]") {
    FakeServer server;
    RtmpPublisher pub(server);
    std::string error;
    REQUIRE(pub.Connect("live2", "rtmp://a.rtmp.youtube.com/live2", "abcd-efgh", &error));
    CHECK(pub.StreamId() == 1);
    const std::vector<std::string> expected = {"connect", "releaseStream", "FCPublish", "createStream", "publish"};
    CHECK(server.commands == expected);
    REQUIRE(pub.SendMetadata(BuildOnMetaData(1280, 720, 30, 2500, 128, 48000, 2)));
    REQUIRE(pub.SendAudio(0, MakeAudioTagBody(false, Bytes(300, 1))));
    REQUIRE(pub.SendVideo(33, MakeVideoTagBody(true, false, Bytes(9000, 2))));
    CHECK(server.mediaMessages == 3);
    CHECK(pub.Poll());
    CHECK(pub.BytesSent() > 9000);
}

TEST_CASE("RtmpPublisher reports a refused stream key", "[stream]") {
    FakeServer server;
    server.refuse = true;
    RtmpPublisher pub(server);
    std::string error;
    CHECK(!pub.Connect("live2", "rtmp://a.rtmp.youtube.com/live2", "bad", &error));
    CHECK(error.find("BadName") != std::string::npos);
}

TEST_CASE("DrainWithCatchUp copies plainly at or under the target and drains a surplus smoothly", "[stream]") {
    std::deque<float> q;
    double fraction = 0.0;
    for (int i = 0; i < 1024; ++i) q.push_back(static_cast<float>(i));
    std::vector<float> out(1024, 0.0f);
    DrainWithCatchUp(q, out, 3072, fraction);
    CHECK(q.empty());
    CHECK(out[0] == 0.0f);
    CHECK(out[1023] == 1023.0f);
    // A source 1 % fast for 60 seconds: 480 samples of surplus pile up every second. The queue must settle near the target, not grow to seconds.
    q.clear();
    fraction = 0.0;
    double phase = 0.0;
    size_t maxQueue = 0;
    std::vector<float> frame(1024);
    for (int block = 0; block < 60 * 48000 / 1024; ++block) {
        for (int i = 0; i < 1024 * 101 / 100; ++i) q.push_back(static_cast<float>(std::sin(phase += 0.05)));
        std::fill(frame.begin(), frame.end(), 0.0f);
        DrainWithCatchUp(q, frame, 3072, fraction);
        maxQueue = std::max(maxQueue, q.size());
    }
    CHECK(maxQueue < 6000);   // about 125 ms at most, against 96000 (2 s) before
    // The interpolated output is a smooth sine: no sample jumps by more than the sine itself would.
    for (size_t i = 1; i < frame.size(); ++i) REQUIRE(std::abs(frame[i] - frame[i - 1]) < 0.12f);
}

TEST_CASE("BGRA to NV12 luma matches the plain formula on random pictures of odd sizes", "[stream]") {
    std::uint32_t seed = 12345;
    auto next = [&] {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<std::uint8_t>(seed >> 24);
    };
    for (auto size : {std::pair{64, 32}, std::pair{66, 34}, std::pair{18, 8}, std::pair{130, 10}}) {
        const int w = size.first, h = size.second;
        std::vector<std::uint8_t> bgra(static_cast<size_t>(w) * h * 4);
        for (auto& v : bgra) v = next();
        std::vector<std::uint8_t> nv12(static_cast<size_t>(w) * h * 3 / 2);
        ConvertBgraToNv12(bgra.data(), w * 4, w, h, nv12.data());
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const int b = bgra[(static_cast<size_t>(y) * w + x) * 4], g = bgra[(static_cast<size_t>(y) * w + x) * 4 + 1], r = bgra[(static_cast<size_t>(y) * w + x) * 4 + 2];
                const int expected = std::clamp(16 + ((47 * r + 157 * g + 16 * b + 128) >> 8), 0, 255);
                REQUIRE(nv12[static_cast<size_t>(y) * w + x] == expected);
            }
        }
    }
}
