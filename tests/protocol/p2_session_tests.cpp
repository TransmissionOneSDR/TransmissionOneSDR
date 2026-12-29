#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>

#include "hl2/protocol2/p2_session.hpp"

using namespace hl2::protocol2;
using Catch::Approx;

namespace {

constexpr uint16_t kBase = 47100;   // a simulated radio on loopback, far from the real 1024 range

struct FakeSocket {
    asio::io_context io;
    asio::ip::udp::socket socket{io};
    explicit FakeSocket(uint16_t port) {
        socket.open(asio::ip::udp::v4());
        socket.bind(asio::ip::udp::endpoint(asio::ip::address_v4::loopback(), port));
#ifdef _WIN32
        DWORD timeoutMs = 2000;
        ::setsockopt(socket.native_handle(), SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeoutMs), sizeof(timeoutMs));
#endif
    }
    std::vector<uint8_t> Receive() {
        std::vector<uint8_t> buf(2048);
        asio::ip::udp::endpoint from;
        asio::error_code ec;
        const size_t n = socket.receive_from(asio::buffer(buf), from, 0, ec);
        buf.resize(ec ? 0 : n);
        return buf;
    }
    void SendToSession(uint16_t sessionPort, std::span<const uint8_t> data) {
        socket.send_to(asio::buffer(data.data(), data.size()), asio::ip::udp::endpoint(asio::ip::address_v4::loopback(), sessionPort));
    }
};

bool WaitFor(const std::function<bool()>& done, int ms = 2000) {
    for (int i = 0; i < ms / 10; ++i) {
        if (done()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return done();
}

}  // namespace

TEST_CASE("P2 session: start sends the setup packets in order, never keys the transmitter, and stops with run = 0", "[p2][session]") {
    FakeSocket general(kBase), ddcSpecific(kBase + 1), ducSpecific(kBase + 2), highPriority(kBase + 3);

    SessionConfig config;
    config.radioAddress = asio::ip::address_v4::loopback();
    config.radioPortBase = kBase;
    config.adcCount = 2;
    config.ddcCount = 2;
    config.sampleRateKsps = 96;
    Session session(config);
    std::string error;
    REQUIRE(session.Start(&error));
    session.SetDdcFrequencyHz(0, 14'200'000.0);

    const auto g = general.Receive();
    REQUIRE(g.size() == 60);
    CHECK(g[4] == 0x00);
    CHECK(g[37] == 0x08);   // phase words
    CHECK(g[38] == 0x01);   // hardware timer
    CHECK(g[58] == 0x00);   // PA off

    const auto d = ddcSpecific.Receive();
    REQUIRE(d.size() == 1444);
    CHECK(d[4] == 2);
    CHECK(d[7] == 0x03);    // DDC0 and DDC1 on
    CHECK(d[19] == 96);

    const auto duc = ducSpecific.Receive();
    REQUIRE(duc.size() == 60);

    // first high-priority packet: run set, frequencies still zero
    auto hp = highPriority.Receive();
    REQUIRE(hp.size() == 1444);
    CHECK((hp[4] & 0x01) == 0x01);
    // the one after SetDdcFrequencyHz (or a keep-alive repeat of it) carries the phase word for 14.2 MHz
    uint32_t expected = PhaseWordFromHz(14'200'000.0);
    bool sawFrequency = false;
    for (int i = 0; i < 20 && !sawFrequency; ++i) {
        hp = highPriority.Receive();
        REQUIRE(hp.size() == 1444);
        const uint32_t w = (uint32_t(hp[9]) << 24) | (uint32_t(hp[10]) << 16) | (uint32_t(hp[11]) << 8) | hp[12];
        sawFrequency = (w == expected);
        CHECK((hp[4] & 0x1E) == 0);    // no PTT, ever
        CHECK(hp[345] == 0);           // no drive, ever
    }
    CHECK(sawFrequency);

    session.Stop();
    bool sawStop = false;
    for (int i = 0; i < 20 && !sawStop; ++i) {
        hp = highPriority.Receive();
        if (hp.size() == 1444 && (hp[4] & 0x01) == 0) sawStop = true;
    }
    CHECK(sawStop);
}

TEST_CASE("P2 session: DDC I/Q and status from the radio reach the callbacks, sequence gaps are counted", "[p2][session]") {
    FakeSocket general(kBase + 20), ddcSpecific(kBase + 21), ducSpecific(kBase + 22), highPriority(kBase + 23);
    FakeSocket ddc0Source(kBase + 20 + 11);   // the radio sends DDC0 from port base+11 and status from base+1 (the same socket it receives the DDC-specific packet on)
    FakeSocket& statusSource = ddcSpecific;

    SessionConfig config;
    config.radioAddress = asio::ip::address_v4::loopback();
    config.radioPortBase = kBase + 20;
    Session session(config);

    std::mutex m;
    std::vector<IqSampleF> got;
    std::atomic<int> ddcSeen{-1};
    std::atomic<bool> statusSeen{false};
    std::atomic<uint16_t> forwardRaw{0};
    session.SetDdcCallback([&](int ddc, std::span<const IqSampleF> s) {
        std::lock_guard lock(m);
        ddcSeen = ddc;
        got.assign(s.begin(), s.end());
    });
    session.SetStatusCallback([&](const HighPriorityStatus& s) { forwardRaw = s.forwardPowerRaw; statusSeen = true; });
    REQUIRE(session.Start());
    REQUIRE(session.LocalPort() != 0);

    auto makeDdc = [](uint32_t seq) {
        std::vector<uint8_t> b(16 + 6 * 2, 0);
        b[3] = static_cast<uint8_t>(seq);
        b[13] = 24;
        b[15] = 2;
        b[16] = 0x40;                       // I0 = +0.5
        b[22] = 0x80;                       // I1 = -1.0
        return b;
    };
    ddc0Source.SendToSession(session.LocalPort(), makeDdc(1));
    // The packet is counted just BEFORE the callback runs, so wait for the callback too (a full run failed in that gap).
    REQUIRE(WaitFor([&] { return session.DdcPacketsReceived() >= 1 && ddcSeen >= 0; }));
    {
        std::lock_guard lock(m);
        CHECK(ddcSeen == 0);
        REQUIRE(got.size() == 2);
        CHECK(got[0].i == Approx(0.5f));
        CHECK(got[1].i == Approx(-1.0f));
    }
    ddc0Source.SendToSession(session.LocalPort(), makeDdc(2));
    ddc0Source.SendToSession(session.LocalPort(), makeDdc(5));   // 3 and 4 missing
    REQUIRE(WaitFor([&] { return session.DdcPacketsReceived() >= 3; }));
    CHECK(session.DdcSequenceGaps() == 1);

    std::vector<uint8_t> status(60, 0);
    status[14] = 0x01; status[15] = 0x2C;   // forward power raw 300
    statusSource.SendToSession(session.LocalPort(), status);
    REQUIRE(WaitFor([&] { return statusSeen.load(); }));
    CHECK(forwardRaw == 300);

    session.Stop();
    CHECK_FALSE(session.Running());
}

TEST_CASE("P2 session: an ANAN gets its receive filters and antenna as it is tuned, never a transmit relay", "[p2][session][alex]") {
    FakeSocket general(kBase + 60), ddcSpecific(kBase + 61), ducSpecific(kBase + 62), highPriority(kBase + 63);
    SessionConfig config;
    config.radioAddress = asio::ip::address_v4::loopback();
    config.radioPortBase = kBase + 60;
    config.boardType = 10;   // ANAN-G2
    config.adcCount = 2;
    config.rxAntenna = 2;
    Session session(config);
    REQUIRE(session.Start());
    session.SetDdcFrequencyHz(0, 14'200'000.0);

    const auto g = general.Receive();
    REQUIRE(g.size() == 60);
    CHECK(g[58] == 0x00);   // PA still off
    CHECK(g[59] == 0x03);   // both filter boards enabled

    const auto word = [](const std::vector<uint8_t>& b, size_t at) {
        return (uint32_t(b[at]) << 24) | (uint32_t(b[at + 1]) << 16) | (uint32_t(b[at + 2]) << 8) | b[at + 3];
    };
    bool saw = false;
    for (int i = 0; i < 20 && !saw; ++i) {
        const auto hp = highPriority.Receive();
        REQUIRE(hp.size() == 1444);
        CHECK((word(hp, 1432) & (kAlexTransmitRelay | kAlexPureSignalRelay)) == 0);
        CHECK((word(hp, 1428) & (kAlexTransmitRelay | kAlexPureSignalRelay)) == 0);
        saw = word(hp, 1432) == (kAlexAntenna2 | kAlexBpf20_15) && word(hp, 1428) == kAlexBpfBypass;
    }
    CHECK(saw);
    session.Stop();
}

TEST_CASE("P2 session: what is set before Start is in the first packet the radio gets", "[p2][session]") {
    FakeSocket highPriority(kBase + 83);
    SessionConfig config;
    config.radioAddress = asio::ip::address_v4::loopback();
    config.radioPortBase = kBase + 80;
    config.boardType = 10;
    Session session(config);
    session.SetDdcFrequencyHz(0, 7'100'000.0);
    session.SetStepAttenuatorDb(0, 12);
    session.SetOpenCollector(0x04);
    REQUIRE(session.Start());

    const auto hp = highPriority.Receive();
    REQUIRE(hp.size() == 1444);
    const auto word = [&hp](size_t at) {
        return (uint32_t(hp[at]) << 24) | (uint32_t(hp[at + 1]) << 16) | (uint32_t(hp[at + 2]) << 8) | hp[at + 3];
    };
    CHECK((hp[4] & 0x01) == 0x01);
    CHECK(word(9) == PhaseWordFromHz(7'100'000.0));
    CHECK(word(1432) == (kAlexAntenna1 | kAlexBpf40_30));
    CHECK(hp[1443] == 12);
    CHECK(hp[1401] == 0x04);
    session.Stop();
}

#include "hl2/protocol2/p2_discovery.hpp"

TEST_CASE("P2 discovery: a directed probe finds a simulated radio and ignores non-Protocol-2 traffic", "[p2][discovery]") {
    FakeSocket radio(kBase + 40);
    std::thread responder([&] {
        std::vector<uint8_t> b(2048);
        asio::ip::udp::endpoint from;
        asio::error_code ec;
        const size_t n = radio.socket.receive_from(asio::buffer(b), from, 0, ec);
        if (ec || n != 60 || b[4] != 0x02) return;
        std::array<uint8_t, 60> junk{};
        junk[0] = 0xEF; junk[1] = 0xFE; junk[2] = 0x02;   // a Protocol 1 style reply: must be ignored
        radio.socket.send_to(asio::buffer(junk), from);
        std::array<uint8_t, 60> r{};
        r[4] = 2; r[5] = 0x11; r[10] = 0x66; r[11] = 10; r[12] = 43; r[13] = 26; r[20] = 4; r[21] = 1;
        radio.socket.send_to(asio::buffer(r), from);
    });
    const auto found = hl2::protocol2::Discovery::Directed(asio::ip::address_v4::loopback(), kBase + 40, std::chrono::milliseconds(800));
    responder.join();
    REQUIRE(found.size() == 1);
    CHECK(found[0].reply.boardType == 10);
    CHECK(found[0].reply.mac[0] == 0x11);
    CHECK(found[0].reply.firmwareVersion == 26);
    CHECK(found[0].endpoint.port() == kBase + 40);
}

TEST_CASE("P2 discovery: with several replies a free radio wins and the lowest MAC breaks ties", "[p2][discovery]") {
    auto radio = [](bool inUse, uint8_t macLast) {
        hl2::protocol2::DiscoveredRadio r;
        r.reply.inUse = inUse;
        r.reply.mac = {0, 0x1c, 0xc0, 0, 0, macLast};
        return r;
    };
    CHECK(hl2::protocol2::Discovery::PickRadio({}) == -1);
    CHECK(hl2::protocol2::Discovery::PickRadio({radio(false, 5)}) == 0);
    CHECK(hl2::protocol2::Discovery::PickRadio({radio(false, 7), radio(false, 3)}) == 1);   // the narrow firmware's two virtual radios: always the same one
    CHECK(hl2::protocol2::Discovery::PickRadio({radio(true, 1), radio(false, 9)}) == 1);    // one already in use elsewhere is passed over
    CHECK(hl2::protocol2::Discovery::PickRadio({radio(true, 1), radio(true, 9)}) == 0);     // all busy: still returns one so the caller can say "in use"
}

TEST_CASE("P2 transmit choices: who may transmit, drive limit, Alex words", "[p2][tx]") {
    CHECK(CanTransmit(RadioProfile::Anan, 10, kDefaultDspClockHz));
    CHECK(CanTransmit(RadioProfile::Brick2, 1, kDefaultDspClockHz));
    CHECK_FALSE(CanTransmit(RadioProfile::Anan, 6, kDefaultDspClockHz));
    CHECK_FALSE(CanTransmit(RadioProfile::Anan, 3, 125'000'000.0));
    CHECK(DriveByte(15, 100) == 255);
    CHECK(DriveByte(15, 10) == 25);
    CHECK(DriveByte(99, 10) == 25);
    CHECK(DriveByte(0, 100) == 0);
    const AlexWords tx = AnanTransmitAlexWords(ReceiveAlexWords(10, 14'200'000.0, 0.0, 2), 14'200'000.0, 2);
    CHECK((tx.alex0 & kAlexTransmitRelay) != 0);
    CHECK((tx.alex0 & kAlexAntenna2) != 0);
    CHECK((tx.alex0 & kAlexAntenna1) == 0);
    CHECK((tx.alex0 & kAlexLpf30_20) != 0);
    CHECK((tx.alex1 >> 16) == (tx.alex0 >> 16));
    std::vector<IqSampleF> iq;
    const std::array<uint8_t, 8> record{0, 0, 0, 0, 0x7F, 0xFF, 0x80, 0x01};
    AppendTxRecords(record, iq);
    REQUIRE(iq.size() == 1);
    CHECK(iq[0].i == Approx(1.0f));
    CHECK(iq[0].q == Approx(-1.0f));
}

TEST_CASE("P2 session: Key is refused unless allowed, with status and an in-range frequency; Unkey returns to receive", "[p2][session][tx]") {
    constexpr uint16_t base = 47200;
    FakeSocket general(base), ddcSpecific(base + 1), ducSpecific(base + 2), highPriority(base + 3), ducIq(base + 5);
    SessionConfig config;
    config.radioAddress = asio::ip::address_v4::loopback();
    config.radioPortBase = base;
    config.boardType = 1;
    config.profile = RadioProfile::Brick2;

    {
        Session refused(config);   // not allowed
        REQUIRE(refused.Start());
        refused.SetTxFrequencyHz(14'200'000.0);
        CHECK_FALSE(refused.Key(15, true));
        refused.Stop();
    }
    while (!general.socket.available()) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    while (general.socket.available()) general.Receive();
    while (highPriority.socket.available()) highPriority.Receive();

    config.txAllowed = true;
    config.txDriveLimitPercent = 20;
    std::atomic<int> statuses{0};
    Session session(config);
    session.SetStatusCallback([&](const HighPriorityStatus&) { statuses++; });
    REQUIRE(session.Start());
    CHECK(general.Receive()[59] == 0);   // the Brick 2 has no Alex board
    session.SetTxFrequencyHz(14'200'000.0);
    std::string error;
    CHECK_FALSE(session.Key(15, true, &error));   // nothing heard from the radio yet
    CHECK(error.find("status") != std::string::npos);

    std::array<uint8_t, 60> reply{};
    ddcSpecific.SendToSession(session.LocalPort(), reply);   // arrives from port base + 1: a status packet
    REQUIRE(WaitFor([&] { return statuses.load() > 0; }));

    session.SetTxFrequencyHz(200'000'000.0);
    CHECK_FALSE(session.Key(15, true));
    session.SetTxFrequencyHz(14'200'000.0);
    while (highPriority.socket.available()) highPriority.Receive();
    REQUIRE(session.Key(15, true));
    CHECK(session.Keyed());
    std::vector<uint8_t> hp;
    for (int i = 0; i < 20; ++i) {
        hp = highPriority.Receive();
        if (hp.size() == 1444 && (hp[4] & 0x02) != 0) break;
    }
    REQUIRE(hp.size() == 1444);
    CHECK((hp[4] & 0x02) != 0);
    CHECK(hp[345] == 51);     // 20 percent of 255
    CHECK(hp[1402] == 0x04);
    CHECK(hp[1428] == 0x08);
    CHECK(hp[1432] == 0x08);
    CHECK(hp[1443] == 31);
    CHECK(ducIq.Receive().size() == 1444);

    session.Unkey();
    CHECK_FALSE(session.Keyed());
    bool sawReceive = false;
    for (int i = 0; i < 40 && !sawReceive; ++i) {
        hp = highPriority.Receive();
        sawReceive = hp.size() == 1444 && (hp[4] & 0x02) == 0 && hp[345] == 0 && hp[1428] == 0 && hp[1402] == 0;
    }
    CHECK(sawReceive);
    CHECK_FALSE(session.TakeTransmitDropped());   // the app asked for that one

    // the session unkeys by itself, and says so once: first for a frequency outside the range, then for a radio gone quiet
    const auto heard = [&] {
        const int before = statuses.load();
        ddcSpecific.SendToSession(session.LocalPort(), reply);
        return WaitFor([&] { return statuses.load() > before; });
    };
    REQUIRE(heard());
    REQUIRE(session.Key(15, true));
    session.SetTxFrequencyHz(200'000'000.0);
    CHECK_FALSE(session.Keyed());
    CHECK(session.TakeTransmitDropped());
    CHECK_FALSE(session.TakeTransmitDropped());
    session.SetTxFrequencyHz(14'200'000.0);
    REQUIRE(heard());
    REQUIRE(session.Key(15, true));
    REQUIRE(WaitFor([&] { return !session.Keyed(); }));
    REQUIRE(WaitFor([&] { return session.TakeTransmitDropped(); }));
    session.Stop();
}
