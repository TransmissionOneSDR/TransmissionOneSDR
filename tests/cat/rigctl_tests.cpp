#include <catch2/catch_test_macros.hpp>

#include "hl2/cat/rigctl.hpp"

using hl2::cat::ICatHost;
using hl2::cat::RigctlParser;

namespace {

struct FakeHost : ICatHost {
    double a = 14'074'000.0;
    double b = 7'100'000.0;
    int mode = 2;
    bool tx = false;
    bool split = false;
    double step = 1000.0;
    bool rit = false;
    int ritHz = 0;
    int smeter = 15;
    bool power = true;
    int stepped = 0;
    bool refuseFreq = false;

    double VfoAHz() override { return a; }
    bool SetVfoAHz(double hz) override {
        if (refuseFreq) return false;
        a = hz;
        return true;
    }
    double VfoBHz() override { return b; }
    bool SetVfoBHz(double hz) override {
        b = hz;
        return true;
    }
    int ModeCode() override { return mode; }
    bool SetModeCode(int code) override {
        if (code == 8) return false;
        mode = code;
        return true;
    }
    bool Transmitting() override { return tx; }
    bool Split() override { return split; }
    double TuneStepHz() override { return step; }
    bool RitOn() override { return rit; }
    int RitHz() override { return ritHz; }
    int SMeter() override { return smeter; }
    bool PowerOn() override { return power; }
    void StepVfoA(int direction) override { stepped += direction; }
    bool refuseSplit = false;
    int ritDelta = 0;
    bool ritCleared = false;
    int afPercent = 50;
    int txPower = 63;
    bool SetRitOn(bool on) override {
        rit = on;
        return true;
    }
    void AddRitHz(int deltaHz) override {
        ritHz += deltaHz;
        ritDelta += deltaHz;
    }
    void ClearRitHz() override {
        ritHz = 0;
        ritCleared = true;
    }
    bool SetSplit(bool on) override {
        if (refuseSplit) return false;
        split = on;
        return true;
    }
    int AfGainPercent() override { return afPercent; }
    void SetAfGainPercent(int percent) override { afPercent = percent; }
    int TxPowerPercent() override { return txPower; }
    int agcMode = 3; // Medium
    bool refuseAgc = false;
    bool nb1 = false;
    bool refuseNb1 = false;
    int AgcModeCode() override { return agcMode; }
    bool SetAgcModeCode(int code) override {
        if (refuseAgc) return false;
        agcMode = code;
        return true;
    }
    bool NoiseBlanker1On() override { return nb1; }
    bool SetNoiseBlanker1On(bool on) override {
        if (refuseNb1) return false;
        nb1 = on;
        return true;
    }
    bool allowTx = false;
    int lastPttPort = -1;
    bool RequestPtt(bool transmit, int port) override {
        lastPttPort = port;
        if (!transmit) {
            tx = false;
            return true;
        }
        if (!allowTx) return false;
        tx = true;
        return true;
    }
};

} // namespace

TEST_CASE("CAT ports recognise a web browser's request and no CAT command", "[cat][rigctl]") {
    using hl2::cat::LooksLikeWebRequest;
    CHECK(LooksLikeWebRequest("POST / HTTP/1.1\r\nHost: 127.0.0.1:4532\r\n\r\nT 1\n"));
    CHECK(LooksLikeWebRequest("GET / HTTP/1.1\r\n"));
    CHECK(LooksLikeWebRequest("OPTIONS / HTTP/1.1\r\n"));
    for (const char* command : {"", "f\n", "F 14074000\n", "T 1\n", "\\get_freq\n", "+f\n", "FA;", "ID;", "TX;", "PS;", "GT;"})
        CHECK_FALSE(LooksLikeWebRequest(command));
}

TEST_CASE("rigctl: frequency get and set", "[cat][rigctl]") {
    FakeHost host;
    RigctlParser p(host);
    CHECK(p.Execute("f") == "14074000\n");
    CHECK(p.Execute("F 7074000") == "RPRT 0\n");
    CHECK(host.a == 7'074'000.0);
    CHECK(p.Execute("\\set_freq 21074000.000000") == "RPRT 0\n");
    CHECK(host.a == 21'074'000.0);
    CHECK(p.Execute("\\get_freq") == "21074000\n");
    CHECK(p.Execute("F abc") == "RPRT -1\n");
    CHECK(p.Execute("F") == "RPRT -1\n");
    host.refuseFreq = true;
    CHECK(p.Execute("F 7074000") == "RPRT -9\n");
}

TEST_CASE("rigctl: extended response mode", "[cat][rigctl]") {
    FakeHost host;
    RigctlParser p(host);
    CHECK(p.Execute("+f") == "get_freq:\nFrequency: 14074000\nRPRT 0\n");
    CHECK(p.Execute("+F 7074000") == "set_freq: 7074000\nRPRT 0\n");
    CHECK(p.Execute("+\\get_mode") == "get_mode:\nMode: USB\nPassband: 2400\nRPRT 0\n");
    CHECK(p.Execute(";t") == "get_ptt:;PTT: 0;RPRT 0\n");
    CHECK(p.Execute("+F abc") == "set_freq: abc\nRPRT -1\n");
    CHECK(p.Execute("+l AF") == "get_level: AF\nLevel Value: " + p.Execute("l AF") + "RPRT 0\n");
}

TEST_CASE("rigctl: mode names map to the Kenwood codes", "[cat][rigctl]") {
    FakeHost host;
    RigctlParser p(host);
    CHECK(p.Execute("m") == "USB\n2400\n");
    CHECK(p.Execute("M LSB 0") == "RPRT 0\n");
    CHECK(host.mode == 1);
    CHECK(p.Execute("m") == "LSB\n2400\n");
    CHECK(p.Execute("M PKTUSB 3000") == "RPRT 0\n");
    CHECK(host.mode == 9);
    CHECK(p.Execute("m") == "PKTUSB\n3000\n");
    CHECK(p.Execute("M CW 500") == "RPRT 0\n");
    CHECK(p.Execute("m") == "CW\n500\n");
    CHECK(p.Execute("M NOSUCH 0") == "RPRT -1\n");
    CHECK(RigctlParser::ModeCodeFromName("pktlsb") == 6);
}

TEST_CASE("rigctl: PTT is gated and reports the port", "[cat][rigctl]") {
    FakeHost host;
    RigctlParser p(host, 3);
    CHECK(p.Execute("t") == "0\n");
    CHECK(p.Execute("T 1") == "RPRT -9\n"); // gate closed
    CHECK(host.lastPttPort == 3);
    host.allowTx = true;
    CHECK(p.Execute("T 1") == "RPRT 0\n");
    CHECK(p.Execute("t") == "1\n");
    CHECK(p.Execute("T 0") == "RPRT 0\n");
    CHECK(p.Execute("t") == "0\n");
}

TEST_CASE("rigctl: VFO, split and RIT", "[cat][rigctl]") {
    FakeHost host;
    RigctlParser p(host);
    CHECK(p.Execute("v") == "VFOA\n");
    CHECK(p.Execute("V VFOA") == "RPRT 0\n");
    CHECK(p.Execute("V VFOB") == "RPRT -11\n");
    CHECK(p.Execute("s") == "0\nVFOA\n");
    CHECK(p.Execute("S 1 VFOB") == "RPRT 0\n");
    CHECK(host.split);
    CHECK(p.Execute("s") == "1\nVFOB\n");
    CHECK(p.Execute("i") == "7100000\n");
    CHECK(p.Execute("I 7150000") == "RPRT 0\n");
    CHECK(host.b == 7'150'000.0);
    CHECK(p.Execute("j") == "0\n");
    CHECK(p.Execute("J 250") == "RPRT 0\n");
    CHECK(host.rit);
    CHECK(host.ritHz == 250);
    CHECK(p.Execute("j") == "250\n");
    CHECK(p.Execute("J 0") == "RPRT 0\n");
    CHECK_FALSE(host.rit);
}

TEST_CASE("rigctl: levels", "[cat][rigctl]") {
    FakeHost host;
    RigctlParser p(host);
    host.smeter = 15;
    CHECK(p.Execute("l STRENGTH") == "0\n");   // S9
    host.smeter = 0;
    CHECK(p.Execute("l STRENGTH") == "-54\n"); // S0
    host.smeter = 30;
    CHECK(p.Execute("l STRENGTH") == "60\n");  // S9+60
    CHECK(p.Execute("l AF") == "0.500000\n");
    CHECK(p.Execute("L AF 0.25") == "RPRT 0\n");
    CHECK(host.afPercent == 25);
    CHECK(p.Execute("L AF 7") == "RPRT 0\n");
    CHECK(host.afPercent == 100);
    CHECK(p.Execute("l RFPOWER") == "0.630000\n");
    CHECK(p.Execute("l NOSUCH") == "RPRT -11\n");
    CHECK(p.Execute("L KEYSPD 20") == "RPRT -11\n");
}

TEST_CASE("rigctl: the connect-time conversation", "[cat][rigctl]") {
    FakeHost host;
    RigctlParser p(host);
    CHECK(p.Execute("\\chk_vfo") == "0\n");
    const std::string state = p.Execute("\\dump_state");
    CHECK(state.rfind("1\n1\n0\n", 0) == 0);                     // protocol 1, model, ITU region
    CHECK(state.find("\n0 0 0 0 0 0 0\n") != std::string::npos);   // range list terminators
    CHECK(state.size() >= 5);
    CHECK(state.substr(state.size() - 5) == "done\n");             // key=value block sent after \chk_vfo
    CHECK(state.find("ptt_type=0x1") != std::string::npos);

    RigctlParser fresh(host); // no \chk_vfo first: the old format without the key=value block
    const std::string old = fresh.Execute("\\dump_state");
    CHECK(old.find("done") == std::string::npos);
    CHECK(old.find("vfo_ops") == std::string::npos);

    CHECK(p.Execute("\\get_powerstat") == "1\n");
    CHECK(p.Execute("\\get_info") == "Transmission One SDR\n");
}

TEST_CASE("rigctl: framing, unknown commands and quit", "[cat][rigctl]") {
    FakeHost host;
    RigctlParser p(host);
    auto replies = p.Feed("f\nm\r\nF 70");
    REQUIRE(replies.size() == 2);
    CHECK(replies[0] == "14074000\n");
    CHECK(replies[1] == "USB\n2400\n");
    replies = p.Feed("74000\n");
    REQUIRE(replies.size() == 1);
    CHECK(replies[0] == "RPRT 0\n");
    CHECK(host.a == 7'074'000.0);

    CHECK(p.Execute("z") == "RPRT -4\n");
    CHECK(p.Execute("\\nosuchthing") == "RPRT -4\n");
    CHECK(p.Execute("ff") == "RPRT -4\n");
    CHECK(p.Execute("").empty());

    CHECK_FALSE(p.CloseRequested());
    (void)p.Feed("q\n");
    CHECK(p.CloseRequested());
    p.Reset();
    CHECK_FALSE(p.CloseRequested());

    RigctlParser flood(host);
    CHECK(flood.Feed(std::string(10'000, 'x')).empty()); // no newline: dropped, not kept forever
    auto after = flood.Feed("f\n");
    REQUIRE(after.size() == 1);
    CHECK(after[0] == "7074000\n"); // the fake host was retuned above
}
