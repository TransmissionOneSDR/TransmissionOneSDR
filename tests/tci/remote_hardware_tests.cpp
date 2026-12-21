#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <catch2/catch_test_macros.hpp>

#include "hl2/tci/remote_hardware.hpp"

using namespace hl2::tci;

namespace {
HardwareState Sample() {
    HardwareState s;
    s.antenna.connected = true;
    s.antenna.autoMode = true;
    s.antenna.labels = {"Dipole  40M", "Delta loop  11M  27.385 MHz"};
    s.antenna.active = {false, true};
    s.antenna.wifi = "WiFi: shack (-60 dBm)";
    s.amp.connected = true;
    s.amp.operate = true;
    s.amp.band = 6;
    s.amp.gain = 2;
    s.amp.frequency = "Current: 14.200 MHz";
    s.amp.forward = "Fwd 0 W    SWR 1.0:1";
    s.amp.supply = "PA 35.0 C    13.8 V    2.0 A    Fan: Slow";
    s.rotator.connected = true;
    s.rotator.azimuthKnown = true;
    s.rotator.azimuthDeg = 123;
    s.rotator.hasTarget = true;
    s.rotator.targetDeg = 200;
    return s;
}
} // namespace

TEST_CASE("The hardware state is written as the JSON frame the dial reads", "[tci][hardware]") {
    const std::string frame = EncodeHardwareState(Sample());
    REQUIRE(frame.rfind("nn_json:", 0) == 0);
    const QJsonObject root = QJsonDocument::fromJson(QByteArray::fromStdString(frame.substr(8))).object();
    CHECK(root["type"].toString() == "hardware");
    CHECK(root["antenna"].toObject()["labels"].toArray().size() == 2);
    CHECK(root["antenna"].toObject()["active"].toArray().at(1).toBool());
    CHECK(root["amp"].toObject()["band"].toInt() == 6);
    CHECK(root["amp"].toObject()["operate"].toBool());
    CHECK(root["rot"].toObject()["az"].toInt() == 123);
    CHECK(root["rot"].toObject()["target"].toInt() == 200);
}

TEST_CASE("Only the two rotator commands are read, with the azimuth range checked", "[tci][hardware]") {
    const auto parse = [](const char* text) { return ParseHardwareCommand(TciMessage::ParseAll(text).at(0)); };
    CHECK(parse("nn_rot_go:0;") == HardwareCommand{HardwareAction::RotatorGo, 0});
    CHECK(parse("nn_rot_go:359;") == HardwareCommand{HardwareAction::RotatorGo, 359});
    CHECK(parse("nn_rot_stop;") == HardwareCommand{HardwareAction::RotatorStop, 0});
    for (const char* bad : {"nn_rot_go:360;", "nn_rot_go:-1;", "nn_rot_go:12.5;", "nn_rot_go;", "nn_rot_turn:1;", "nn_ant_select:1;",
                            "nn_amp_operate:1;", "vfo:0,0,1;"}) {
        INFO(bad);
        CHECK_FALSE(parse(bad));
    }
}
