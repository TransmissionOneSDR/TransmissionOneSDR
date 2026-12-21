#include <catch2/catch_test_macros.hpp>

#include "hl2/logbook/csv.hpp"

using namespace hl2::logbook;

TEST_CASE("CSV export then import round-trips a QSO", "[logbook][csv]") {
    Qso q;
    q.call = "W1AW";
    q.qsoDate = "20260906";
    q.timeOn = "143000";
    q.freqKhz = 27185.0;
    q.band = "11M";
    q.mode = "AM";
    q.rstSent = "59";
    q.comment = "has, comma and \"quotes\"";
    q.cbChannel = "19";
    auto text = ExportCsv({q});
    auto r = ImportCsv(text);
    REQUIRE(r.qsos.size() == 1);
    const Qso& b = r.qsos[0];
    CHECK(b.call == "W1AW");
    CHECK(b.qsoDate == "20260906");
    CHECK(b.timeOn == "143000");
    REQUIRE(b.freqKhz.has_value());
    CHECK(*b.freqKhz == 27185.0);
    CHECK(*b.band == "11M");
    CHECK(*b.comment == "has, comma and \"quotes\"");
    CHECK(*b.cbChannel == "19");
}

TEST_CASE("CSV import of a typical CB log: semicolons, dd/mm/yyyy, channel only", "[logbook][csv]") {
    const std::string csv =
        "Date;Time;Callsign;Channel;Notes\r\n"
        "25/12/2025;18:05;Bear 1;19;merry xmas\r\n"
        "03/01/2026;0930;27DX123;CH 14;\r\n";
    auto r = ImportCsv(csv);
    REQUIRE(r.qsos.size() == 2);
    CHECK(r.dayFirst);
    CHECK(r.qsos[0].qsoDate == "20251225");
    CHECK(r.qsos[0].timeOn == "180500");
    CHECK(r.qsos[0].call == "BEAR 1");
    CHECK(*r.qsos[0].band == "11M");
    CHECK(*r.qsos[0].freqKhz == 27185.0);
    CHECK(r.qsos[1].qsoDate == "20260103");
    CHECK(r.qsos[1].timeOn == "093000");
    CHECK(*r.qsos[1].cbChannel == "14");
}

TEST_CASE("CSV import reads month-first when a month-first date proves it", "[logbook][csv]") {
    auto r = ImportCsv("Date,Call\n12/25/2025,AAA\n01/03/2026,BBB\n");
    REQUIRE(r.qsos.size() == 2);
    CHECK_FALSE(r.dayFirst);
    CHECK(r.qsos[1].qsoDate == "20260103");
}

TEST_CASE("CSV import frequency units and band derivation", "[logbook][csv]") {
    auto a = ImportCsv("\xEF\xBB\xBF" "QSO Date,Time On,Call,Frequency (MHz)\n2026-01-02,10:00:30,K1ABC,14.250\n");
    REQUIRE(a.qsos.size() == 1);
    CHECK(*a.qsos[0].freqKhz == 14250.0);
    CHECK(*a.qsos[0].band == "20M");
    CHECK(a.qsos[0].timeOn == "100030");
    auto b = ImportCsv("Date,Call,Freq kHz\n20260102,K1ABC,7100\n");
    REQUIRE(b.qsos.size() == 1);
    CHECK(*b.qsos[0].band == "40M");
}

TEST_CASE("CSV import combined date-time column and skipped rows", "[logbook][csv]") {
    auto r = ImportCsv("Timestamp,Call\n2026-02-03 04:05:06,AAA\nnonsense,BBB\n2026-02-03 05:00,\n");
    REQUIRE(r.qsos.size() == 1);
    CHECK(r.qsos[0].qsoDate == "20260203");
    CHECK(r.qsos[0].timeOn == "040506");
    CHECK(r.rowsRead == 3);
    CHECK(r.rowsSkipped == 2);
}

TEST_CASE("CSV import explains a file it cannot use", "[logbook][csv]") {
    CHECK_FALSE(ImportCsv("Foo,Bar\n1,2\n").problem.empty());
    CHECK_FALSE(ImportCsv("Call,Date\n").problem.empty());
}

TEST_CASE("CB channel table", "[logbook][csv]") {
    CHECK(CbChannelMhz(1) == 26.965);
    CHECK(CbChannelMhz(23) == 27.255);
    CHECK(CbChannelMhz(40) == 27.405);
    CHECK(CbChannelMhz(41) == 0.0);
}

TEST_CASE("CSV import of a DX/UTC/SQSL style CB export", "[logbook][csv]") {
    const std::string csv =
        "DX,DATE,UTC,FREQUENCY,MODE,RST,WKD,PATH,SUBMITTER,REMARKS,SQSL,RQSL,QSL_info\r\n"
        "19FB025,21/06/2026,15:36,27515,USB,5/7,WKD,SP,68CT080,\"Thank You for the QSO 73\",2026-11-01,2026-11-01,\r\n"
        "13LR4000,03/06/2026,10:15,27545,USB,5/9,WKD,SP,68CT080,\"Hi, amazing\",,,\r\n";
    auto res = hl2::logbook::ImportCsv(csv);
    REQUIRE(res.problem.empty());
    REQUIRE(res.qsos.size() == 2);
    CHECK(res.qsos[0].call == "19FB025");
    CHECK(res.qsos[0].qsoDate == "20260621");
    CHECK(res.qsos[0].timeOn == "153600");
    REQUIRE(res.qsos[0].freqKhz);
    CHECK(*res.qsos[0].freqKhz == 27515.0);
    CHECK(res.qsos[0].band == "11M");
    CHECK(res.qsos[0].qslSent == "Y");
    CHECK(res.qsos[0].qslRcvd == "Y");
    CHECK(res.qsos[0].rstSent == "5/7");
    CHECK(res.qsos[1].qslSent != "Y");
}
