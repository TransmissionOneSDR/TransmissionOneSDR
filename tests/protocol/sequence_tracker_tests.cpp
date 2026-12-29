#include <catch2/catch_test_macros.hpp>

#include <array>
#include <atomic>
#include <chrono>
#include <thread>

#include "hl2/protocol/iq_packet_parser.hpp"
#include "hl2/protocol/radio_session.hpp"
#include "hl2/protocol/sequence_tracker.hpp"

using namespace hl2::protocol;

TEST_CASE("SequenceTracker counts the packets that were skipped", "[protocol][sequence_tracker]") {
    SequenceTracker t;
    CHECK(t.Add(100) == 0);   // wherever the stream starts
    CHECK(t.Add(101) == 0);
    CHECK(t.Add(105) == 3);
    CHECK(t.Add(106) == 0);
}

TEST_CASE("SequenceTracker ignores late, repeated and restarted streams", "[protocol][sequence_tracker]") {
    SequenceTracker t;
    t.Add(1000);
    CHECK(t.Add(1002) == 1);
    CHECK(t.Add(1001) == 0);   // late
    CHECK(t.Add(1002) == 0);   // repeated
    CHECK(t.Add(1003) == 0);   // still in step
    CHECK(t.Add(0) == 0);      // the radio started again
    CHECK(t.Add(1) == 0);
    t.Reset();
    CHECK(t.Add(500) == 0);
}

TEST_CASE("SequenceTracker follows the counter through its wrap", "[protocol][sequence_tracker]") {
    SequenceTracker t;
    t.Add(0xFFFFFFFEu);
    CHECK(t.Add(0xFFFFFFFFu) == 0);
    CHECK(t.Add(1u) == 1);
}

TEST_CASE("The IQ packet number is read from IQ frames only", "[protocol][sequence_tracker]") {
    std::array<uint8_t, IqPacketParser::FrameLength> frame{0xEF, 0xFE, 0x01, 0x06, 0x01, 0x02, 0x03, 0x04};
    CHECK(IqPacketParser::TryDecodeIqSequence(frame) == 0x01020304u);
    frame[3] = 0x04;   // the wideband stream has its own numbers
    CHECK_FALSE(IqPacketParser::TryDecodeIqSequence(frame).has_value());
}

TEST_CASE("A radio session asks for a 1 MB receive buffer and starts with nothing lost", "[protocol][radio_session]") {
    HermesLite2Info radio;
    radio.ReplyEndpoint = asio::ip::udp::endpoint(asio::ip::address_v4::loopback(), 1);
    auto session = RadioSession::Connect(radio);
    REQUIRE(session != nullptr);
    CHECK(session->ReceiveBufferBytes() == 1024 * 1024);
    CHECK(session->LostPackets() == 0);
}

TEST_CASE("A radio session counts the IQ packets missing from what it receives", "[protocol][radio_session]") {
    asio::io_context io;
    asio::ip::udp::socket radioSide(io, asio::ip::udp::endpoint(asio::ip::address_v4::loopback(), 0));
    HermesLite2Info radio;
    radio.ReplyEndpoint = radioSide.local_endpoint();
    const asio::ip::udp::endpoint app(asio::ip::address_v4::loopback(), 1024);
    std::array<uint8_t, IqPacketParser::FrameLength> frame{0xEF, 0xFE, 0x01, 0x06};
    for (const std::size_t at : {8u, 520u}) frame[at] = frame[at + 1] = frame[at + 2] = 0x7F;   // the two blocks' sync bytes

    // Every session binds port 1024, so a test running alongside can take these packets: try again if they did not all arrive.
    int arrived = 0;
    std::uint64_t lost = 0;
    for (int attempt = 0; attempt < 5 && arrived != 4; ++attempt) {
        auto session = RadioSession::Connect(radio);
        REQUIRE(session != nullptr);
        std::atomic<int> received{0};
        session->StartReceiving([&](const std::vector<IqSample>&) { ++received; });
        for (const std::uint8_t number : {1, 2, 6, 7}) {   // 3, 4 and 5 never come
            frame[7] = number;
            radioSide.send_to(asio::buffer(frame), app);
        }
        for (int i = 0; i < 100 && received.load() < 4; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        session->StopReceiving();
        arrived = received.load();
        lost = session->LostPackets();
    }
    CHECK(arrived == 4);
    CHECK(lost == 3);
}
