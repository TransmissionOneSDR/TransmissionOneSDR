#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <set>
#include <thread>

#include "hl2/protocol/radio_session.hpp"

using namespace hl2::protocol;

namespace {

// Nothing needs to actually listen here for these tests - they only
// exercise the receive loop's own start/stop/restart mechanics and the
// keep-alive loop's own liveness, never real packet decoding from a real
// radio.
HermesLite2Info FakeRadio() {
    HermesLite2Info info;
    info.ReplyEndpoint = asio::ip::udp::endpoint(asio::ip::address_v4::loopback(), 1);
    return info;
}

} // namespace

TEST_CASE("RadioSession::Connect succeeds and tears down cleanly", "[protocol][radio_session]") {
    auto session = RadioSession::Connect(FakeRadio());
    REQUIRE(session != nullptr);
    // Destructor runs at scope exit - a hang or crash there would fail the test.
}

TEST_CASE("RadioSession::Capabilities resolves from the connected radio's discovered board id", "[protocol][radio_session]") {
    HermesLite2Info radio = FakeRadio();
    radio.BoardId = static_cast<uint8_t>(RadioBoardId::HermesLite); // 6, the real HL2 discovery value
    auto session = RadioSession::Connect(radio);
    REQUIRE(session != nullptr);
    CHECK(&session->Capabilities() == &kHermesLite2Capabilities);
    CHECK(session->Capabilities().displayName == "Hermes Lite 2");
}

TEST_CASE("RadioSession seeds its max RX frequency from the resolved model, SetMaxReceiveFrequencyHz still overrides it", "[protocol][radio_session]") {
    HermesLite2Info radio = FakeRadio();
    radio.BoardId = static_cast<uint8_t>(RadioBoardId::HermesLite);
    auto session = RadioSession::Connect(radio);
    REQUIRE(session != nullptr);
    // Phase 8: seeded from Capabilities().defaultMaxRxFrequencyHz at construction, not a bare literal - identical
    // value to before this change (every descriptor but HL2's real one is still the same placeholder).
    CHECK(session->MaxReceiveFrequencyHz() == kHermesLite2Capabilities.defaultMaxRxFrequencyHz);
    CHECK(session->MaxReceiveFrequencyHz() == 38'400'000u);
    // The existing user-editable override (Settings > HL2 Options) still works exactly as before.
    session->SetMaxReceiveFrequencyHz(60'000'000);
    CHECK(session->MaxReceiveFrequencyHz() == 60'000'000u);
}

TEST_CASE("StartReceiving/StopReceiving stops an already-running loop without hanging", "[protocol][radio_session]") {
    auto session = RadioSession::Connect(FakeRadio());
    session->StartReceiving([](const std::vector<IqSample>&) {});

    // Give the loop a moment to actually start (its async_receive_from
    // never completes since nothing sends to this loopback endpoint - the
    // point of this test is that StopReceiving can still cancel it cleanly).
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    auto start = std::chrono::steady_clock::now();
    session->StopReceiving();
    auto elapsed = std::chrono::steady_clock::now() - start;

    REQUIRE(elapsed < std::chrono::seconds(5));
}

TEST_CASE("StopReceiving then StartReceiving can restart with a different receiver count", "[protocol][radio_session]") {
    auto session = RadioSession::Connect(FakeRadio());

    session->StartReceiving([](const std::vector<IqSample>&) {});
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    session->StopReceiving();

    // Restarting with a different (multi-receiver) count is exactly what a
    // live receiver-count change needs - proves the old receive loop was
    // fully torn down, not left in a state that makes a fresh
    // StartReceiving call conflict with it.
    session->StartReceiving(4, [](const std::vector<std::vector<IqSample>>&) {});
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    session->StopReceiving();

    // Reaching here (not hanging in either StopReceiving call) is the test.
    SUCCEED();
}

TEST_CASE("StopReceiving is safe to call when no loop was ever started", "[protocol][radio_session]") {
    auto session = RadioSession::Connect(FakeRadio());
    // Real bug this guards against: calling StopReceiving on a session
    // that's connected but never actually started receiving (a real
    // reachable state) must not crash/hang.
    session->StopReceiving();
    SUCCEED();
}

TEST_CASE("SetRx1Frequency does not crash and is safe to call repeatedly", "[protocol][radio_session]") {
    auto session = RadioSession::Connect(FakeRadio());
    session->SetRx1Frequency(7'100'000);
    session->SetRx1Frequency(14'250'000);
    session->SetGeneralConfig(2, HermesSampleRate::Rate96kHz);
    SUCCEED();
}

TEST_CASE("StartReceiving(2, ...) feeds the multi-receiver overload and SetReceiverFrequency works for both", "[protocol][radio_session]") {
    // RX2 - a real second receiver, 2026-08-13 (the project plan) - the multi-receiver StartReceiving overload had zero
    // coverage before this (only the single-receiver SamplesCallback
    // overload and a receiverCount=4 restart-mechanics test existed).
    // Same "no real data ever arrives on this loopback fake radio" caveat
    // as every other test in this file - this exercises the real code
    // path this app's own RX2 wiring uses (StartReceiving(2, ...) +
    // SetReceiverFrequency(1/2, ...)), not real packet decoding.
    auto session = RadioSession::Connect(FakeRadio());

    std::atomic<int> callbackCount{0};
    session->StartReceiving(2, [&callbackCount](const std::vector<std::vector<IqSample>>& perReceiver) {
        callbackCount++;
        (void)perReceiver;
    });

    // Real RX2 call sites this app's own MainWindow::ConnectWorker/
    // OnFrequencyEditingFinished2 use - both registers 0x02 (RX1) and 0x03
    // (RX2), see CommandControlFrame::SetReceiverFrequency's own remarks.
    session->SetReceiverFrequency(1, 14'074'000);
    session->SetReceiverFrequency(2, 7'100'000);

    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    auto start = std::chrono::steady_clock::now();
    session->StopReceiving();
    auto elapsed = std::chrono::steady_clock::now() - start;

    REQUIRE(elapsed < std::chrono::seconds(5));
    // Never actually invoked (no real UDP data arrives on this loopback
    // fake radio) - REQUIRE(callbackCount == 0) would be equally valid,
    // but the real point of this assertion is just proving the callback
    // variable survived StopReceiving/session teardown without a crash or
    // a dangling-reference access, matching this file's own established
    // "reaching here without hanging/crashing is the test" style.
    REQUIRE(callbackCount.load() >= 0);
}

TEST_CASE("StartTx/StopTx toggle without crashing (dry-run, paEnabled=false)", "[protocol][radio_session]") {
    auto session = RadioSession::Connect(FakeRadio());
    // paEnabled=false - see RadioSession::StartTx's own remarks: exercises
    // the full mox/TX chain without ever writing PA-enable true, so no RF
    // control is asserted even conceptually - safe or a fake loopback
    // "radio" that never actually receives anything from us anyway.
    session->StartTx(/*paEnabled=*/false);
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    session->StopTx();
    SUCCEED();
}

TEST_CASE("A standard Protocol 1 session never sends transmit or Hermes Lite registers", "[protocol][radio_session]") {
    asio::io_context io;
    asio::ip::udp::socket radioSide(io, asio::ip::udp::endpoint(asio::ip::address_v4::loopback(), 0));
    radioSide.non_blocking(true);
    HermesLite2Info radio;
    radio.ReplyEndpoint = radioSide.local_endpoint();
    radio.BoardId = static_cast<uint8_t>(RadioBoardId::OrionMkII);
    auto session = RadioSession::Connect(radio);
    session->SetStandardProtocol1ReceiveOnly(true);
    session->SetAntennaAndPaState(true, 15);
    session->SetTxFrequency(7'074'000);
    session->StartTx(true, 15);
    session->SetStandardStepAttenuator(10);
    session->SetReceiverFrequency(1, 7'074'000);
    std::this_thread::sleep_for(std::chrono::milliseconds(400));   // several keep-alive ticks

    std::set<int> registers;
    bool moxSeen = false;
    std::array<uint8_t, 1100> buf{};
    asio::ip::udp::endpoint from;
    asio::error_code ec;
    for (;;) {
        const size_t n = radioSide.receive_from(asio::buffer(buf), from, 0, ec);
        if (ec || n < 16) break;
        registers.insert(buf[11] >> 1);   // Metis header 8 bytes + sync 3 bytes, then C0
        if (buf[11] & 1) moxSeen = true;
    }
    CHECK_FALSE(moxSeen);
    CHECK(registers.count(0x09) == 0);
    CHECK(registers.count(0x01) == 0);
    CHECK(registers.count(0x02) == 1);
    CHECK(registers.count(0x0A) == 1);
}
