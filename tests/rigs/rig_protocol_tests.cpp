#include "hl2/rigs/rig_protocol.hpp"

#include <catch2/catch_test_macros.hpp>

#include <string>

using namespace hl2::rigs;

namespace {
std::string Bytes(std::initializer_list<int> list) {
    std::string out;
    for (const int b : list) out += static_cast<char>(b);
    return out;
}
}  // namespace

TEST_CASE("Yaesu commands", "[rigs]") {
    CHECK(FrequencyCommand(Family::Yaesu, 0, 14'250'000) == "FA014250000;");
    CHECK(FrequencyCommand(Family::Yaesu, 0, 10).empty());
    CHECK(ModeCommands(Family::Yaesu, 0, Mode::DataUsb) == std::vector<std::string>{"MD0C;"});
    CHECK(TransmitCommand(Family::Yaesu, 0, true) == "TX1;");
    CHECK(TransmitCommand(Family::Yaesu, 0, false) == "TX0;");
}

TEST_CASE("Yaesu replies, in pieces and with rubbish between", "[rigs]") {
    Parser parser(Family::Yaesu, 0);
    CHECK(parser.Feed("FA0142").empty());
    auto updates = parser.Feed("50000;MD02;?;SM0120;TX1;TX2;FA00000000x;");
    REQUIRE(updates.size() == 5);
    CHECK(updates[0].hz == 14'250'000u);
    CHECK(updates[1].mode == Mode::Usb);
    CHECK(updates[2].meter == 120);
    CHECK(updates[3].catTransmitting == true);
    CHECK(updates[4].catTransmitting == false);
}

TEST_CASE("CI-V commands", "[rigs]") {
    CHECK(FrequencyCommand(Family::Icom, 0x94, 14'250'000) == Bytes({0xFE, 0xFE, 0x94, 0xE0, 0x05, 0x00, 0x00, 0x25, 0x14, 0x00, 0xFD}));
    CHECK(TransmitCommand(Family::Icom, 0x94, false) == Bytes({0xFE, 0xFE, 0x94, 0xE0, 0x1C, 0x00, 0x00, 0xFD}));
    const auto data = ModeCommands(Family::Icom, 0x94, Mode::DataUsb);
    REQUIRE(data.size() == 2);
    CHECK(data[0] == Bytes({0xFE, 0xFE, 0x94, 0xE0, 0x06, 0x01, 0xFD}));
    CHECK(data[1] == Bytes({0xFE, 0xFE, 0x94, 0xE0, 0x1A, 0x06, 0x01, 0x01, 0xFD}));
}

TEST_CASE("CI-V replies skip the echo of our own commands", "[rigs]") {
    Parser parser(Family::Icom, 0x94);
    const std::string echo = Bytes({0xFE, 0xFE, 0x94, 0xE0, 0x03, 0xFD});
    const std::string hz = Bytes({0xFE, 0xFE, 0xE0, 0x94, 0x03, 0x00, 0x00, 0x25, 0x14, 0x00, 0xFD});
    const std::string meter = Bytes({0xFE, 0xFE, 0xE0, 0x94, 0x15, 0x02, 0x01, 0x20, 0xFD});
    const std::string tx = Bytes({0xFE, 0xFE, 0xE0, 0x94, 0x1C, 0x00, 0x01, 0xFD});
    const auto updates = parser.Feed(echo + hz + meter + tx);
    REQUIRE(updates.size() == 3);
    CHECK(updates[0].hz == 14'250'000u);
    CHECK(updates[1].meter == 120);
    CHECK(updates[2].catTransmitting == true);
    CHECK(WithData(Mode::Usb, true) == Mode::DataUsb);
}
