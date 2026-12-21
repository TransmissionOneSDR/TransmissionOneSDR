#include <catch2/catch_test_macros.hpp>

#include "hl2/logbook/adif.hpp"

using namespace hl2::logbook;

namespace {

Qso MakeSampleQso() {
    Qso q;
    q.call = "W1AW";
    q.qsoDate = "20260906";
    q.timeOn = "143000";
    q.freqKhz = 14250.0;
    q.band = "20M";
    q.mode = "USB";
    q.rstSent = "59";
    q.rstRcvd = "57";
    q.txPowerW = 100.0;
    q.dxccName = "United States";
    q.name = "Hiram";
    q.comment = "Nice signal";
    q.gridSquare = "FN31pr";
    q.qslSent = "Y";
    q.qslSentVia = "LoTW";
    q.qslRcvd = "N";
    return q;
}

} // namespace

TEST_CASE("ExportAdif/ImportAdif round-trip preserves every field", "[adif]") {
    Qso original = MakeSampleQso();
    std::string text = ExportAdif({original});
    std::vector<Qso> parsed = ImportAdif(text);

    REQUIRE(parsed.size() == 1);
    const Qso& q = parsed[0];
    CHECK(q.call == original.call);
    CHECK(q.qsoDate == original.qsoDate);
    CHECK(q.timeOn == original.timeOn);
    REQUIRE(q.freqKhz.has_value());
    CHECK(*q.freqKhz == *original.freqKhz);
    CHECK(q.band == original.band);
    CHECK(q.mode == original.mode);
    CHECK(q.rstSent == original.rstSent);
    CHECK(q.rstRcvd == original.rstRcvd);
    REQUIRE(q.txPowerW.has_value());
    CHECK(*q.txPowerW == *original.txPowerW);
    CHECK(q.dxccName == original.dxccName);
    CHECK(q.name == original.name);
    CHECK(q.comment == original.comment);
    CHECK(q.gridSquare == original.gridSquare);
    CHECK(q.qslSent == original.qslSent);
    CHECK(q.qslSentVia == original.qslSentVia);
    CHECK(q.qslRcvd == original.qslRcvd);
    CHECK_FALSE(q.qslRcvdVia.has_value()); // MakeSampleQso never sets this - must round-trip as unset, not an empty string
}

TEST_CASE("ExportAdif/ImportAdif round-trips GRIDSQUARE and QSL_SENT_VIA/QSL_RCVD_VIA field names", "[adif]") {
    // Real ADIF field names, 2026-09-28 feature-audit addition - checks
    // the actual wire format, not just the Qso struct round-trip above.
    Qso q = MakeSampleQso();
    q.qslRcvdVia = "eQSL";
    std::string text = ExportAdif({q});
    CHECK(text.find("<GRIDSQUARE:6>FN31pr") != std::string::npos);
    CHECK(text.find("<QSL_SENT_VIA:4>LoTW") != std::string::npos);
    CHECK(text.find("<QSL_RCVD_VIA:4>eQSL") != std::string::npos);

    std::vector<Qso> parsed = ImportAdif(text);
    REQUIRE(parsed.size() == 1);
    REQUIRE(parsed[0].qslRcvdVia.has_value());
    CHECK(*parsed[0].qslRcvdVia == "eQSL");
}

TEST_CASE("ExportAdif emits a real EOH-terminated header", "[adif]") {
    std::string text = ExportAdif({MakeSampleQso()});
    CHECK(text.find("<EOH>") != std::string::npos);
    CHECK(text.find("<EOR>") != std::string::npos);
    // EOH must come before the first record's own EOR.
    CHECK(text.find("<EOH>") < text.find("<EOR>"));
}

TEST_CASE("ImportAdif handles a headerless file", "[adif]") {
    // Real, allowed ADIF shape (see adif.cpp's own remarks) - no
    // ADIF_VER/PROGRAMID/EOH at all, straight into the first record.
    std::string text = "<call:4>W1AW<qso_date:8>20260906<time_on:4>1430<band:3>20M<eor>\n";
    std::vector<Qso> parsed = ImportAdif(text);
    REQUIRE(parsed.size() == 1);
    CHECK(parsed[0].call == "W1AW");
    CHECK(parsed[0].qsoDate == "20260906");
    CHECK(parsed[0].band == "20M");
}

TEST_CASE("ImportAdif drops records missing CALL or QSO_DATE", "[adif]") {
    std::string text = "<qso_date:8>20260906<band:3>20M<eor><call:4>W1AW<eor>";
    std::vector<Qso> parsed = ImportAdif(text);
    CHECK(parsed.empty());
}

TEST_CASE("ImportAdif translates MODE=SSB + SUBMODE to this app's USB/LSB convention", "[adif]") {
    // Real strict-ADIF shape written by other logging programs - this
    // app's own ExportAdif never emits SUBMODE (see its own remarks), so
    // this exercises interop with a THIRD-PARTY file.
    std::string text = "<call:4>W1AW<qso_date:8>20260906<mode:3>SSB<submode:3>LSB<eor>";
    std::vector<Qso> parsed = ImportAdif(text);
    REQUIRE(parsed.size() == 1);
    REQUIRE(parsed[0].mode.has_value());
    CHECK(*parsed[0].mode == "LSB");
}

TEST_CASE("ImportAdif is tolerant of lowercase field/enum names", "[adif]") {
    std::string text = "<call:4>w1aw<qso_date:8>20260906<band:3>20m<mode:3>usb<eor>";
    std::vector<Qso> parsed = ImportAdif(text);
    REQUIRE(parsed.size() == 1);
    CHECK(parsed[0].call == "w1aw"); // CALL's own text case is preserved verbatim - only enums (BAND/MODE) are normalized
    CHECK(parsed[0].band == "20M");
    CHECK(parsed[0].mode == "USB");
}
