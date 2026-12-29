#include <catch2/catch_test_macros.hpp>

#include "hl2/hardware/rotator_protocol.hpp"

using namespace hl2::hardware;

TEST_CASE("Rotator commands for each kind of controller") {
    CHECK(RotatorMoveCommand(RotatorProtocol::Gs232, 7) == "M007\r");
    CHECK(RotatorMoveCommand(RotatorProtocol::Dcu1, 85) == "AP1085;AM1;");
    CHECK(RotatorMoveCommand(RotatorProtocol::Easycomm, 270) == "AZ270.0\n");
    CHECK(RotatorMoveCommand(RotatorProtocol::Rotctld, 270) == "P 270 0\n");
    CHECK(RotatorMoveCommand(RotatorProtocol::PstRotator, 85) == "<PST><AZIMUTH>85</AZIMUTH></PST>");
    CHECK(RotatorStopCommand(RotatorProtocol::Gs232) == "A\r");
    CHECK(RotatorStopCommand(RotatorProtocol::Dcu1) == ";AS1;");
    CHECK(RotatorJogCommand(RotatorProtocol::Gs232, true) == "R\r");
    CHECK(RotatorJogCommand(RotatorProtocol::Rotctld, true).empty());
}

TEST_CASE("Rotator replies are read for each kind of controller") {
    CHECK(ParseRotatorReply(RotatorProtocol::Gs232, "+0180") == 180);
    CHECK(ParseRotatorReply(RotatorProtocol::Dcu1, ";045") == 45);
    CHECK(ParseRotatorReply(RotatorProtocol::Easycomm, "AZ123.4 EL0.0") == 123);
    CHECK(ParseRotatorReply(RotatorProtocol::Rotctld, "Azimuth: -90.000000") == 270);
    CHECK_FALSE(ParseRotatorReply(RotatorProtocol::Rotctld, "Elevation: 45.0"));
    CHECK_FALSE(ParseRotatorReply(RotatorProtocol::Rotctld, "RPRT 0"));
    CHECK(ParseRotatorReply(RotatorProtocol::PstRotator, "AZ:359") == 359);
    CHECK_FALSE(ParseRotatorReply(RotatorProtocol::PstRotator, "TGA:100"));
    CHECK_FALSE(ParseRotatorReply(RotatorProtocol::Easycomm, "AZ"));
}

TEST_CASE("Antenna offset and end limits") {
    const RotatorCalibration offset{30, 0, 359};
    CHECK(offset.ToAntenna(350) == 20);
    CHECK(offset.ToRotator(20) == 350);
    CHECK(offset.Command(10) == 340);

    const RotatorCalibration limited{0, 10, 300};
    CHECK(limited.Limited());
    CHECK(limited.Command(10) == 10);
    CHECK_FALSE(limited.Command(5));
    CHECK_FALSE(limited.Command(320));
}
