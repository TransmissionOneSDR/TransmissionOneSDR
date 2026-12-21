#include <catch2/catch_test_macros.hpp>

#include "hl2/cat/kenwood_cat.hpp"

using hl2::cat::ICatHost;
using hl2::cat::KenwoodCatParser;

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

TEST_CASE("CAT: ID reports the configured rig", "[cat]") {
    FakeHost host;
    KenwoodCatParser p(host);
    CHECK(p.Execute("ID") == "ID019;");
    p.SetRigId(20);
    CHECK(p.Execute("ID") == "ID020;");
    p.SetRigId(900);
    CHECK(p.Execute("ID") == "ID900;");
    CHECK(p.Execute("ID1") == "?;"); // ID has no set form
}

TEST_CASE("CAT: FA/FB read and set with 11-digit frequencies", "[cat]") {
    FakeHost host;
    KenwoodCatParser p(host);
    CHECK(p.Execute("FA") == "FA00014074000;");
    CHECK(p.Execute("FB") == "FB00007100000;");
    CHECK(p.Execute("FA00007074000") == ""); // a set gets no reply
    CHECK(host.a == 7'074'000.0);
    CHECK(p.Execute("FB00021200000") == "");
    CHECK(host.b == 21'200'000.0);
    CHECK(p.Execute("FA") == "FA00007074000;");
    CHECK(p.Execute("fa00003573000") == ""); // case-insensitive
    CHECK(host.a == 3'573'000.0);
}

TEST_CASE("CAT: malformed or refused frequency sets are answered with ?;", "[cat]") {
    FakeHost host;
    KenwoodCatParser p(host);
    CHECK(p.Execute("FA123") == "?;");           // wrong length
    CHECK(p.Execute("FA0001407400X") == "?;");    // not digits
    CHECK(host.a == 14'074'000.0);                // untouched
    host.refuseFreq = true;
    CHECK(p.Execute("FA00014200000") == "?;");    // host declined (e.g. radio not connected)
}

TEST_CASE("CAT: MD maps Kenwood mode codes through the host", "[cat]") {
    FakeHost host;
    KenwoodCatParser p(host);
    CHECK(p.Execute("MD") == "MD2;");
    CHECK(p.Execute("MD1") == "");
    CHECK(host.mode == 1);
    CHECK(p.Execute("MD") == "MD1;");
    CHECK(p.Execute("MD0") == "?;");
    CHECK(p.Execute("MD8") == "?;"); // host declines code 8
    CHECK(p.Execute("MD12") == "?;");
    host.mode = 0; // a mode the protocol can't express reads back as USB, matching the reference behavior
    CHECK(p.Execute("MD") == "MD2;");
}

TEST_CASE("CAT: IF status has the 35-character reference layout", "[cat]") {
    FakeHost host;
    KenwoodCatParser p(host);
    const std::string reply = p.Execute("IF");
    REQUIRE(reply.size() == 2 + 35 + 1);
    CHECK(reply.substr(0, 2) == "IF");
    CHECK(reply.substr(2, 11) == "00014074000"); // frequency
    CHECK(reply.substr(13, 4) == "0011");        // 1 kHz step
    CHECK(reply.substr(17, 6) == "+00000");      // no RIT
    CHECK(reply[23] == '0');                      // RIT off
    CHECK(reply[24] == '0');                      // XIT off
    CHECK(reply.substr(25, 3) == "000");
    CHECK(reply[28] == '0');                      // receiving
    CHECK(reply[29] == '2');                      // USB
    CHECK(reply[32] == '0');                      // split off
    CHECK(reply.back() == ';');

    host.rit = true;
    host.ritHz = -150;
    host.tx = true;
    host.split = true;
    host.mode = 1;
    const std::string r2 = p.Execute("IF");
    CHECK(r2.substr(17, 6) == "-00150");
    CHECK(r2[23] == '1');
    CHECK(r2[28] == '1');
    CHECK(r2[29] == '1');
    CHECK(r2[32] == '1');
}

TEST_CASE("CAT: S-meter follows the reference dBm scale", "[cat]") {
    CHECK(KenwoodCatParser::SMeterFromDbm(-140.0) == 0);
    CHECK(KenwoodCatParser::SMeterFromDbm(-73.0) == 15);  // S9
    CHECK(KenwoodCatParser::SMeterFromDbm(-13.0) == 30);  // S9+60 and beyond clamps
    CHECK(KenwoodCatParser::SMeterFromDbm(0.0) == 30);
    CHECK(KenwoodCatParser::SMeterFromDbm(-63.0) == 25);  // S9+10
    FakeHost host;
    KenwoodCatParser p(host);
    host.smeter = 15;
    CHECK(p.Execute("SM0") == "SM00015;");
    CHECK(p.Execute("SM2") == "SM00015;");
    CHECK(p.Execute("SM1") == "?;");
}

TEST_CASE("CAT: AI, PS, TQ, FR, FT", "[cat]") {
    FakeHost host;
    KenwoodCatParser p(host);
    CHECK(p.Execute("AI") == "AI0;");
    CHECK(p.Execute("AI1") == "");
    CHECK(p.Execute("AI") == "AI0;"); // never auto-informs
    CHECK(p.Execute("PS") == "PS1;");
    host.power = false;
    CHECK(p.Execute("PS") == "PS0;");
    CHECK(p.Execute("TQ") == "TQ0;");
    host.tx = true;
    CHECK(p.Execute("TQ") == "TQ1;");
    CHECK(p.Execute("FR") == "FR0;");
    CHECK(p.Execute("FT") == "FT0;");
    host.split = true;
    CHECK(p.Execute("FT") == "FT1;");
}

TEST_CASE("CAT: UP/DN step VFO A", "[cat]") {
    FakeHost host;
    KenwoodCatParser p(host);
    CHECK(p.Execute("UP") == "");
    CHECK(p.Execute("UP") == "");
    CHECK(p.Execute("DN") == "");
    CHECK(host.stepped == 1);
}

TEST_CASE("CAT: TX is refused while the host says no, and works when the gate lets it through", "[cat]") {
    FakeHost host;
    KenwoodCatParser p(host, 19, /*portIndex=*/2);
    // Gate closed (the default): TX; and TX0; are answered ?; and nothing transmits.
    CHECK(p.Execute("TX") == "?;");
    CHECK(p.Execute("TX0") == "?;");
    CHECK(host.tx == false);
    CHECK(host.lastPttPort == 2); // the request carried the port it came from
    // Gate open: accepted with no reply, like any Kenwood set command.
    host.allowTx = true;
    CHECK(p.Execute("TX") == "");
    CHECK(host.tx == true);
    CHECK(p.Execute("TX0") == "");
    // The sub receiver and malformed forms are never accepted.
    CHECK(p.Execute("TX1") == "?;");
    CHECK(p.Execute("TX9") == "?;");
    CHECK(p.Execute("TX12") == "?;");
    // RX; always goes to receive.
    CHECK(p.Execute("RX") == "");
    CHECK(host.tx == false);
    CHECK(p.Execute("RX0") == "");
    CHECK(p.Execute("RX12") == "?;");
}

TEST_CASE("CAT: unknown commands are answered with ?;", "[cat]") {
    FakeHost host;
    KenwoodCatParser p(host);
    CHECK(p.Execute("ZZ") == "?;");
    CHECK(p.Execute("XY123") == "?;");
    CHECK(p.Execute("A") == "?;");
    CHECK(p.Execute("") == "?;");
}

TEST_CASE("CAT: Feed frames commands on ';' across arbitrary chunking", "[cat]") {
    FakeHost host;
    KenwoodCatParser p(host);
    auto r1 = p.Feed("FA;MD;");
    REQUIRE(r1.size() == 2);
    CHECK(r1[0] == "FA00014074000;");
    CHECK(r1[1] == "MD2;");

    // A command split over several reads is held until its terminator arrives.
    CHECK(p.Feed("F").empty());
    CHECK(p.Feed("A0000").empty());
    auto r2 = p.Feed("7074000;ID;");
    REQUIRE(r2.size() == 1); // the FA set has no reply
    CHECK(r2[0] == "ID019;");
    CHECK(host.a == 7'074'000.0);

    // CR/LF and spaces between commands are ignored.
    auto r3 = p.Feed("\r\n FA ;\r\n");
    REQUIRE(r3.size() == 1);
    CHECK(r3[0] == "FA00007074000;");

    // Empty commands (stray ';') produce nothing.
    CHECK(p.Feed(";;;").empty());
}

TEST_CASE("CAT: line noise without a terminator cannot grow the buffer forever", "[cat]") {
    FakeHost host;
    KenwoodCatParser p(host);
    const std::string noise(1000, 'x');
    CHECK(p.Feed(noise).empty());
    // The buffer was discarded, so a clean command right after still works.
    auto r = p.Feed("ID;");
    REQUIRE(r.size() == 1);
    CHECK(r[0] == "ID019;");
}

TEST_CASE("CAT: step field table", "[cat]") {
    CHECK(KenwoodCatParser::StepField(1.0) == "0000");
    CHECK(KenwoodCatParser::StepField(10.0) == "0001");
    CHECK(KenwoodCatParser::StepField(100.0) == "0010");
    CHECK(KenwoodCatParser::StepField(1000.0) == "0011");
    CHECK(KenwoodCatParser::StepField(5000.0) == "1011");
    CHECK(KenwoodCatParser::StepField(10000.0) == "0100");
    CHECK(KenwoodCatParser::StepField(1e7) == "0111");
}

TEST_CASE("CAT: FT sets split (FT1 = transmit on VFO B)", "[cat]") {
    FakeHost host;
    KenwoodCatParser p(host);
    CHECK(p.Execute("FT1") == "");
    CHECK(host.split == true);
    CHECK(p.Execute("FT") == "FT1;");
    CHECK(p.Execute("FT0") == "");
    CHECK(host.split == false);
    CHECK(p.Execute("FT2") == "?;");
    host.refuseSplit = true; // e.g. RIT is on, or the radio is not connected
    CHECK(p.Execute("FT1") == "?;");
}

TEST_CASE("CAT: RIT on/off, clear, and 10 Hz up/down", "[cat]") {
    FakeHost host;
    KenwoodCatParser p(host);
    CHECK(p.Execute("RT") == "RT0;");
    CHECK(p.Execute("RT1") == "");
    CHECK(host.rit == true);
    CHECK(p.Execute("RT") == "RT1;");
    CHECK(p.Execute("RT2") == "?;");
    CHECK(p.Execute("RU") == "");
    CHECK(p.Execute("RU") == "");
    CHECK(p.Execute("RD") == "");
    CHECK(host.ritHz == 10);
    CHECK(p.Execute("RC") == "");
    CHECK(host.ritHz == 0);
    CHECK(host.ritCleared);
    CHECK(p.Execute("RU5") == "?;"); // the parameter forms are not supported
    CHECK(p.Execute("RC1") == "?;");
}

TEST_CASE("CAT: AG scales 0..255 to the AF volume percent", "[cat]") {
    FakeHost host;
    KenwoodCatParser p(host);
    host.afPercent = 50;
    CHECK(p.Execute("AG0") == "AG0128;"); // 50% of 255, rounded
    CHECK(p.Execute("AG") == "AG0128;");
    CHECK(p.Execute("AG0255") == "");
    CHECK(host.afPercent == 100);
    CHECK(p.Execute("AG0000") == "");
    CHECK(host.afPercent == 0);
    CHECK(p.Execute("AG0128") == "");
    CHECK(host.afPercent == 50);
    CHECK(p.Execute("AG0256") == "?;");
    CHECK(p.Execute("AG1128") == "?;"); // sub receiver
    CHECK(p.Execute("AG012") == "?;");
}

TEST_CASE("CAT: PC reads the TX power and cannot change it", "[cat]") {
    FakeHost host;
    KenwoodCatParser p(host);
    CHECK(p.Execute("PC") == "PC063;");
    host.txPower = 5;
    CHECK(p.Execute("PC") == "PC005;");
    CHECK(p.Execute("PC100") == "?;");
    CHECK(host.txPower == 5);
}

TEST_CASE("CAT: GT reads/sets the AGC constant as a raw 0..5 AGCMode, matching the reference GT/ZZGT", "[cat]") {
    FakeHost host;
    KenwoodCatParser p(host);
    host.agcMode = 3; // Medium
    CHECK(p.Execute("GT") == "GT003;");
    CHECK(p.Execute("GT000") == ""); // Off
    CHECK(host.agcMode == 0);
    CHECK(p.Execute("GT") == "GT000;");
    CHECK(p.Execute("GT004") == ""); // Fast
    CHECK(host.agcMode == 4);
    CHECK(p.Execute("GT006") == "?;");  // out of range (Custom is 5, the max)
    CHECK(p.Execute("GT9") == "?;");    // wrong length
    CHECK(p.Execute("GT00X") == "?;");  // not digits
    host.refuseAgc = true;
    CHECK(p.Execute("GT001") == "?;");  // host declined (e.g. not connected)
}

TEST_CASE("CAT: NB reads/sets noise blanker 1, main receiver", "[cat]") {
    FakeHost host;
    KenwoodCatParser p(host);
    CHECK(p.Execute("NB") == "NB0;");
    CHECK(p.Execute("NB1") == "");
    CHECK(host.nb1 == true);
    CHECK(p.Execute("NB") == "NB1;");
    CHECK(p.Execute("NB0") == "");
    CHECK(host.nb1 == false);
    CHECK(p.Execute("NB2") == "?;");
    host.refuseNb1 = true;
    CHECK(p.Execute("NB1") == "?;");
}
