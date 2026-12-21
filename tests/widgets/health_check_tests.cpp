// Why isn't it working? (2026-11-29): each cause gives its own reason, a healthy state gives none, and the window shows them
// with a "Show me" that only points.
#include <algorithm>

#include <QApplication>
#include <QLabel>
#include <QPushButton>
#include <catch2/catch_test_macros.hpp>

#include "health_check.hpp"

using namespace hl2::gui;

namespace {
void EnsureApp() {
    if (!QCoreApplication::instance()) {
        static int argc = 1;
        static char arg0[] = "hl2_widget_tests";
        static char* argv[] = {arg0, nullptr};
        static QApplication app(argc, argv);
    }
}

HealthState Healthy() {
    HealthState s;
    s.connected = true;
    s.callsignSet = true;
    s.savedServers = 2;
    s.connections = 1;
    s.connectionsUp = 1;
    s.spots = 10;
    s.spotsPassingFilter = 10;
    s.spotsOnBand = 3;
    s.band = "40m";
    return s;
}

const HealthFinding* Find(const std::vector<HealthFinding>& found, const QString& words) {
    for (const HealthFinding& f : found) {
        if (f.problem.contains(words)) return &f;
    }
    return nullptr;
}
}  // namespace

TEST_CASE("A healthy state gives no reasons", "[health]") {
    CHECK(DiagnoseSound(Healthy()).empty());
    CHECK(DiagnoseTransmit(Healthy()).empty());
    CHECK(DiagnoseSpots(Healthy()).empty());
}

TEST_CASE("Not connected is said alone: nothing else is guessed at", "[health]") {
    HealthState s = Healthy();
    s.connected = false;
    s.volumePercent = 0;
    s.txPowerPercent = 0;
    for (const auto& found : {DiagnoseSound(s), DiagnoseTransmit(s)}) {
        REQUIRE(found.size() == 1);
        CHECK(found[0].level == HealthLevel::Problem);
        CHECK(found[0].fix == HealthFix::Connect);
    }
}

TEST_CASE("Each cause of silence has its own reason", "[health]") {
    const auto with = [](const auto& change) {
        HealthState s = Healthy();
        change(s);
        return DiagnoseSound(s);
    };
    CHECK(Find(with([](HealthState& s) { s.volumePercent = 0; }), "volume is at zero"));
    CHECK(Find(with([](HealthState& s) { s.volumePercent = 5; }), "very low")->level == HealthLevel::Possible);
    CHECK(Find(with([](HealthState& s) { s.squelchOn = true; }), "squelch")->fix == HealthFix::Squelch);
    CHECK(Find(with([](HealthState& s) { s.amSquelchOn = true; }), "AM squelch"));
    CHECK(Find(with([](HealthState& s) { s.fmSquelchOn = true; }), "FM squelch"));
    CHECK(Find(with([](HealthState& s) { s.freeDvOn = true; }), "FreeDV"));
    CHECK(Find(with([](HealthState& s) { s.speakerMissing = true; }), "speaker"));
    CHECK_FALSE(Find(with([](HealthState& s) { s.speakerMissing = true; s.usingAsio = true; }), "speaker"));
    CHECK(Find(with([](HealthState& s) { s.keyerRecording = true; }), "being recorded"));
    CHECK(Find(with([](HealthState& s) { s.transmittingWith = "TUNE"; }), "TUNE")->level == HealthLevel::Note);
    CHECK(Find(with([](HealthState& s) { s.noRadioData = true; }), "nothing has arrived"));
    CHECK(Find(with([](HealthState& s) { s.rx2VolumePercent = 0; }), "RX2") == nullptr);   // RX2 off: its volume does not matter
    CHECK(Find(with([](HealthState& s) { s.rx2On = true; s.rx2VolumePercent = 0; }), "RX2"));
}

TEST_CASE("Each cause of no transmit has its own reason", "[health]") {
    HealthState s = Healthy();
    s.txPowerPercent = 0;
    s.tunePowerPercent = 0;
    s.paEnabled = false;
    s.micEnabled = false;
    s.micMissing = true;
    s.voiceInCwMode = true;
    s.virtualCableOn = true;
    s.splitOn = true;
    s.transmittingWith = "PTT";
    s.antennaLocked = true;
    s.lastRefusal = "Voice Keyer refused: FreeDV is switched on";
    s.lastRefusalMinutes = 3;
    const auto found = DiagnoseTransmit(s);
    for (const char* words : {"TX Power", "TUNE power", "power amplifier", "microphone is switched off", "microphone chosen", "mode is CW", "VAC",
                              "Split", "transmitting now", "Antenna switching is blocked", "FreeDV is switched on"}) {
        INFO(words);
        CHECK(Find(found, words));
    }
    s.lastRefusalMinutes = 45;   // too old to mean anything now
    CHECK_FALSE(Find(DiagnoseTransmit(s), "Voice Keyer refused"));
    s = Healthy();
    s.receiveOnly = true;
    s.txPowerPercent = 0;
    CHECK(DiagnoseTransmit(s).size() == 1);
}

TEST_CASE("Each cause of no DX spots has its own reason", "[health]") {
    HealthState s = Healthy();
    s.callsignSet = false;
    s.savedServers = 0;
    s.connections = 0;
    s.connectionsUp = 0;
    s.spots = 0;
    auto found = DiagnoseSpots(s);
    CHECK(Find(found, "call sign"));
    CHECK(Find(found, "No DX cluster server is saved"));
    CHECK(Find(found, "Not connected"));
    s = Healthy();
    s.connectionsUp = 0;
    CHECK(Find(DiagnoseSpots(s), "answered"));
    s = Healthy();
    s.filterText = "CW";
    s.spotsPassingFilter = 0;
    s.spotsOnBand = 0;
    CHECK(Find(DiagnoseSpots(s), "hides every spot"));
    s = Healthy();
    s.spotsOnBand = 0;
    s.spotsOnSpectrum = false;
    found = DiagnoseSpots(s);
    CHECK(Find(found, "none on 40m"));
    CHECK(Find(found, "not being drawn"));
}

TEST_CASE("Only transmit refusals are remembered from the status bar", "[health]") {
    for (const char* yes : {"CW transmit refused: x", "FT8 auto TX refused: x", "Voice Keyer refused: x", "CAT TX refused: x", "Remote TX refused: x",
                            "Translated transmission refused: x", "RTTY transmit refused: x", "TX safety timer exceeded (3 min) - TX forced off",
                            "SWR 4.2:1 sustained >3.0 - TX forced off"}) {
        INFO(yes);
        CHECK(IsTransmitRefusal(yes));
    }
    for (const char* no : {"", "Recording saved", "Connection refused by the DX server", "Transmitting", "SWR 1.2"}) {
        INFO(no);
        CHECK_FALSE(IsTransmitRefusal(no));
    }
}

TEST_CASE("The window lists the reasons, says when there are none, and Show me only points", "[health]") {
    EnsureApp();
    HealthState state = Healthy();
    std::vector<HealthFix> shown;
    int tones = 0;
    HealthCheckDialog dialog([&] { return state; }, [&](HealthFix fix) { shown.push_back(fix); }, [&] { ++tones; return QString("played"); }, nullptr);
    CHECK(dialog.findChildren<QLabel*>("healthAllClear").size() == 3);
    CHECK(dialog.findChildren<QLabel*>("healthFinding").isEmpty());

    state.volumePercent = 0;
    dialog.CheckNow();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(dialog.findChildren<QLabel*>("healthFinding").size() == 1);
    for (QPushButton* button : dialog.findChildren<QPushButton*>()) {
        CHECK_FALSE(button->toolTip().isEmpty());
        if (button->text() == "Show me" || button->text() == "Play a test tone") button->click();
    }
    CHECK(shown == std::vector<HealthFix>{HealthFix::Volume});
    CHECK(tones == 1);
}

TEST_CASE("Lost radio packets are reported with their count", "[health_check]") {
    HealthState s;
    s.connected = true;
    const auto mentions = [](const HealthState& state) {
        for (const auto& f : DiagnoseSound(state))
            if (f.problem.contains("lost")) return true;
        return false;
    };
    CHECK_FALSE(mentions(s));
    s.packetsReceived = 100000;
    s.packetsLost = 7;
    CHECK(mentions(s));
}
