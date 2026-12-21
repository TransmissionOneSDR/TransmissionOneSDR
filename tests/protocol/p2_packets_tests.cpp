#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "hl2/protocol2/p2_packets.hpp"

using namespace hl2::protocol2;
using Catch::Approx;

// Byte offsets below are taken from the openHPSDR Ethernet Protocol v4.4 specification (see p2_packets.hpp).

TEST_CASE("P2: discovery request is 60 bytes with 0x02 at byte 4", "[p2]") {
    const auto p = BuildDiscoveryRequest();
    REQUIRE(p.size() == 60);
    CHECK(p[4] == 0x02);
    for (size_t i = 0; i < p.size(); ++i) {
        if (i != 4) CHECK(p[i] == 0);
    }
}

TEST_CASE("P2: discovery reply parses board, versions and DDC count; rejects streaming data and bad status", "[p2]") {
    std::array<uint8_t, 60> r{};
    r[4] = 2;
    for (int i = 0; i < 6; ++i) r[5 + i] = static_cast<uint8_t>(0xA0 + i);
    r[11] = 10; r[12] = 41; r[13] = 27; r[20] = 4; r[21] = 1; r[22] = 0; r[23] = 1;
    const auto parsed = ParseDiscoveryReply(r);
    REQUIRE(parsed.has_value());
    CHECK_FALSE(parsed->inUse);
    CHECK(parsed->mac[0] == 0xA0);
    CHECK(parsed->mac[5] == 0xA5);
    CHECK(parsed->boardType == static_cast<uint8_t>(BoardType::Saturn));
    CHECK(parsed->protocolVersion == 41);
    CHECK(parsed->firmwareVersion == 27);
    CHECK(parsed->numDdcs == 4);
    CHECK(parsed->usesPhaseWord);
    CHECK(parsed->betaVersion == 1);

    r[4] = 3;
    CHECK(ParseDiscoveryReply(r)->inUse);
    r[4] = 5;
    CHECK_FALSE(ParseDiscoveryReply(r).has_value());
    r[4] = 2; r[3] = 1;   // non-zero sequence
    CHECK_FALSE(ParseDiscoveryReply(r).has_value());
    CHECK_FALSE(ParseDiscoveryReply(std::vector<uint8_t>(1444, 0)).has_value());   // a data packet, not a reply
}

TEST_CASE("P2: phase word round trip and known values", "[p2]") {
    CHECK(PhaseWordFromHz(0.0) == 0u);
    CHECK(PhaseWordFromHz(122'880'000.0 / 2.0) == 0x80000000u);   // half the DSP clock
    const uint32_t w = PhaseWordFromHz(14'200'000.0);
    CHECK(HzFromPhaseWord(w) == Approx(14'200'000.0).margin(0.02));   // about 0.029 Hz per count
    CHECK(PhaseWordFromHz(1e12) == 0xFFFFFFFFu);                      // clamps
}

TEST_CASE("P2: power conversion follows the spec formula", "[p2]") {
    // W = (adc / 4095 * c1)^2 / c2 ; full scale on ANAN-100 constants (3.3, 0.095)
    CHECK(PowerWattsFromAdc(4095, 3.3, 0.095) == Approx(3.3 * 3.3 / 0.095));
    CHECK(PowerWattsFromAdc(0, 3.3, 0.095) == 0.0);
}

TEST_CASE("P2: general packet places flags and ports at the spec offsets", "[p2]") {
    GeneralPacket g;
    g.sequence = 0x01020304;
    g.ddcSpecificPort = 0x0401;
    g.highPriorityToRadioPort = 0x0403;
    g.ddc0Port = 0x040B;
    g.alexEnableMask = 0x03;
    g.paEnable = true;
    const auto p = BuildGeneralPacket(g);
    REQUIRE(p.size() == 60);
    CHECK(p[0] == 0x01); CHECK(p[3] == 0x04);
    CHECK(p[4] == 0x00);
    CHECK(p[5] == 0x04); CHECK(p[6] == 0x01);
    CHECK(p[9] == 0x04); CHECK(p[10] == 0x03);
    CHECK(p[17] == 0x04); CHECK(p[18] == 0x0B);
    CHECK(p[37] == 0x08);   // phase words
    CHECK(p[38] == 0x01);   // hardware reset timer on
    CHECK(p[39] == 0x00);   // big-endian, 3-byte
    CHECK(p[58] == 0x01);
    CHECK(p[59] == 0x03);
}

TEST_CASE("P2: DDC specific packet enable bits, per-DDC blocks and sync bytes", "[p2]") {
    DdcSpecificPacket d;
    d.adcCount = 2;
    d.ditherMask = 0x01;
    d.ddc[0] = {true, 0, 192, 24, 0};
    d.ddc[1] = {true, 1, 192, 24, 0};
    d.ddc[9] = {true, 1, 1536, 24, 0x02};
    const auto p = BuildDdcSpecificPacket(d);
    REQUIRE(p.size() == 1444);
    CHECK(p[4] == 2);
    CHECK(p[5] == 0x01);
    CHECK(p[7] == 0x03);    // DDC0 and DDC1
    CHECK(p[8] == 0x02);    // DDC9 = bit 1 of the second enable byte
    CHECK(p[17] == 0); CHECK(p[18] == 0); CHECK(p[19] == 192); CHECK(p[22] == 24);    // DDC0: ADC0, 192 ksps, 24 bits
    CHECK(p[23] == 1);                                                                  // DDC1 on ADC1
    CHECK(p[17 + 6 * 9] == 1);
    CHECK(p[18 + 6 * 9] == 0x06); CHECK(p[19 + 6 * 9] == 0x00);                         // 1536 = 0x0600
    CHECK(p[1363 + 9] == 0x02);
    CHECK(p[1363] == 0);
}

TEST_CASE("P2: DUC specific packet CW bits, mic options and TX attenuators", "[p2]") {
    DucSpecificPacket d;
    d.cwEnabled = true; d.iambic = true; d.sidetone = true; d.breakIn = true;
    d.sidetoneLevel = 200;   // over the 127 limit
    d.sidetoneHz = 700;
    d.keyerWpm = 25;
    d.keyerWeight = 70;      // over the 66 limit
    d.hangMs = 300;
    d.rfDelayMs = 20;
    d.micBoost = true; d.xlrMic = true;
    d.txStepAttenuatorDb = {10, 20, 40};
    const auto p = BuildDucSpecificPacket(d);
    REQUIRE(p.size() == 60);
    CHECK(p[5] == (0x02 | 0x08 | 0x10 | 0x80));
    CHECK(p[6] == 127);
    CHECK(p[7] == 0x02); CHECK(p[8] == 0xBC);        // 700
    CHECK(p[9] == 25);
    CHECK(p[10] == 66);
    CHECK(p[11] == 0x01); CHECK(p[12] == 0x2C);      // 300
    CHECK(p[13] == 20);
    CHECK(p[15] == 192);                              // DUC0 sample rate, fixed
    CHECK(p[16] == 24);
    CHECK(p[50] == (0x02 | 0x20));
    CHECK(p[59] == 10); CHECK(p[58] == 20); CHECK(p[57] == 31);   // ADC0, ADC1, ADC2 (clamped to 31 dB)
}

TEST_CASE("P2: high priority packet carries run/PTT, frequencies, drive, OC, Alex and attenuators", "[p2]") {
    HighPriorityPacket h;
    h.sequence = 7;
    h.run = true;
    h.ptt[0] = true;
    h.ddcPhaseWord[0] = 0x11223344;
    h.ddcPhaseWord[1] = 0xAABBCCDD;
    h.ducPhaseWord = 0x01020304;
    h.drive = 200;
    h.clientControl = 0x0001;
    h.catTcpPort = 0x1234;
    h.openCollector = 0x1E;
    h.alex0 = 0x80000001;
    h.alex1 = 0x00020003;
    h.stepAttenuatorAdc0Db = 12;
    h.stepAttenuatorAdc1Db = 99;   // clamps to 31
    const auto p = BuildHighPriorityPacket(h);
    REQUIRE(p.size() == 1444);
    CHECK(p[3] == 7);
    CHECK(p[4] == 0x03);
    CHECK(p[9] == 0x11); CHECK(p[12] == 0x44);
    CHECK(p[13] == 0xAA); CHECK(p[16] == 0xDD);
    CHECK(p[329] == 0x01); CHECK(p[332] == 0x04);
    CHECK(p[345] == 200);
    CHECK(p[1396] == 0x00); CHECK(p[1397] == 0x01);
    CHECK(p[1398] == 0x12); CHECK(p[1399] == 0x34);
    CHECK(p[1401] == 0x1E);
    CHECK(p[1432] == 0x80); CHECK(p[1435] == 0x01);
    CHECK(p[1428] == 0x00); CHECK(p[1429] == 0x02); CHECK(p[1431] == 0x03);
    CHECK(p[1442] == 31);
    CHECK(p[1443] == 12);
}

TEST_CASE("P2: high priority status decodes the documented fields", "[p2]") {
    std::array<uint8_t, 60> b{};
    b[3] = 9;
    b[4] = 0x01 | 0x10;               // PTT, PLL locked
    b[5] = 0x02;                      // ADC1 overload
    b[6] = 0x01; b[7] = 0x00;         // exciter 256
    b[14] = 0x0F; b[15] = 0xFF;       // forward 4095
    b[22] = 0x00; b[23] = 0x20;       // reverse 32
    b[30] = 0x05;
    b[31] = 0x00; b[32] = 0x10;
    b[39] = 0x7F; b[40] = 0xFF;
    b[41] = 0x00; b[42] = 0x01;
    b[49] = 0x0A; b[50] = 0x00;
    b[57] = 0x01; b[58] = 0x02;       // user ADC0
    b[59] = 0x81;
    const auto s = ParseHighPriorityStatus(b);
    REQUIRE(s.has_value());
    CHECK(s->sequence == 9);
    CHECK(s->ptt); CHECK(s->pllLocked); CHECK_FALSE(s->dot);
    CHECK(s->adcOverloadMask == 0x02);
    CHECK(s->exciterPowerRaw == 256);
    CHECK(s->forwardPowerRaw == 4095);
    CHECK(s->reversePowerRaw == 32);
    CHECK(s->fifoFlags == 0x05);
    CHECK(s->ddcFifoDepth == 16);
    CHECK(s->adc0MaxMagnitude == 0x7FFF);
    CHECK(s->adc1MaxMagnitude == 1);
    CHECK(s->supplyRaw == 0x0A00);
    CHECK(s->userAdcRaw[0] == 0x0102);
    CHECK(s->userInputs == 0x81);
    CHECK_FALSE(ParseHighPriorityStatus(std::span<const uint8_t>(b.data(), 59)).has_value());
}

TEST_CASE("P2: DDC packet decodes 24-bit signed I/Q and rejects other widths", "[p2]") {
    std::vector<uint8_t> b(16 + 6 * 2, 0);
    b[3] = 5;
    b[11] = 0x2A;                                       // timestamp low byte
    b[13] = 24;
    b[15] = 2;                                          // two samples
    b[16] = 0x40; b[17] = 0x00; b[18] = 0x00;           // I0 = +0.5
    b[19] = 0xC0; b[20] = 0x00; b[21] = 0x00;           // Q0 = -0.5
    b[22] = 0x80; b[23] = 0x00; b[24] = 0x00;           // I1 = -1.0
    b[25] = 0x00; b[26] = 0x00; b[27] = 0x00;           // Q1 = 0
    const auto d = ParseDdcPacket(b);
    REQUIRE(d.has_value());
    CHECK(d->sequence == 5);
    CHECK(d->timestamp == 0x2A);
    REQUIRE(d->samples.size() == 2);
    CHECK(d->samples[0].i == Approx(0.5f));
    CHECK(d->samples[0].q == Approx(-0.5f));
    CHECK(d->samples[1].i == Approx(-1.0f));
    CHECK(d->samples[1].q == 0.0f);
    b[13] = 16;
    CHECK_FALSE(ParseDdcPacket(b).has_value());
    b[13] = 24; b[15] = 3;   // claims more samples than the buffer holds
    CHECK_FALSE(ParseDdcPacket(b).has_value());
}

TEST_CASE("P2: DUC I/Q, audio and mic packets use the documented layouts", "[p2]") {
    const std::vector<IqSampleF> iq = {{0.5f, -0.5f}, {1.5f, -2.0f}};   // second pair clips to full scale
    const auto p = BuildDucIqPacket(3, iq);
    REQUIRE(p.size() == 1444);
    CHECK(p[3] == 3);
    CHECK(p[4] == 0x40); CHECK(p[5] == 0x00); CHECK(p[6] == 0x00);
    CHECK(p[7] == 0xC0);
    CHECK(p[10] == 0x7F); CHECK(p[11] == 0xFF); CHECK(p[12] == 0xFF);
    CHECK(p[13] == 0x80); CHECK(p[14] == 0x00);
    CHECK(p[16] == 0);   // unused slots stay zero

    std::vector<int16_t> left(64, 0), right(64, 0);
    left[0] = 0x0102; right[0] = -2; right[63] = 0x7FFF;
    const auto a = BuildAudioPacket(1, left, right);
    REQUIRE(a.size() == 260);
    CHECK(a[4] == 0x01); CHECK(a[5] == 0x02);
    CHECK(a[6] == 0xFF); CHECK(a[7] == 0xFE);
    CHECK(a[258] == 0x7F); CHECK(a[259] == 0xFF);

    std::vector<uint8_t> mic(132, 0);
    mic[4] = 0xFF; mic[5] = 0xFE;
    mic[130] = 0x00; mic[131] = 0x07;
    const auto m = ParseMicPacket(mic);
    REQUIRE(m.has_value());
    REQUIRE(m->size() == 64);
    CHECK((*m)[0] == -2);
    CHECK((*m)[63] == 7);
    CHECK_FALSE(ParseMicPacket(std::span<const uint8_t>(mic.data(), 100)).has_value());
}

#include "hl2/protocol2/p2_resampler.hpp"

TEST_CASE("P2 resampler: x4 interpolation keeps level and length, and a low tone stays a tone", "[p2]") {
    InterpolatingResampler up(4);
    std::vector<IqSampleF> in(400, IqSampleF{0.5f, -0.25f}), out;   // DC
    up.Process(in, out);
    REQUIRE(out.size() == 1600);
    CHECK(out[1500].i == Approx(0.5f).margin(0.01f));
    CHECK(out[1500].q == Approx(-0.25f).margin(0.01f));

    InterpolatingResampler tone(2);
    std::vector<IqSampleF> sine, up2;
    for (int n = 0; n < 600; ++n) sine.push_back({static_cast<float>(std::cos(2.0 * 3.14159265358979 * 0.05 * n)), static_cast<float>(std::sin(2.0 * 3.14159265358979 * 0.05 * n))});
    tone.Process(sine, up2);
    REQUIRE(up2.size() == 1200);
    double power = 0.0;
    for (size_t n = 600; n < 1200; ++n) power += double(up2[n].i) * up2[n].i + double(up2[n].q) * up2[n].q;
    CHECK(power / 600.0 == Approx(1.0).margin(0.02));   // unit-amplitude complex tone keeps unit power

    InterpolatingResampler bypass(1);
    std::vector<IqSampleF> same, outSame{};
    same.push_back({1.0f, 2.0f});
    bypass.Process(same, outSame);
    REQUIRE(outSame.size() == 1);
    CHECK(outSame[0].q == 2.0f);
}
