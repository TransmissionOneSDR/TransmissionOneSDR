#include <catch2/catch_test_macros.hpp>

#include "hl2/logbook/adif.hpp"
#include "hl2/logbook/cabrillo.hpp"

using namespace hl2::logbook;

namespace {
Qso Sample() {
    Qso q;
    q.call = "w1aw";
    q.qsoDate = "20261024";
    q.timeOn = "143055";
    q.freqKhz = 14250.4;
    q.mode = "USB";
    q.rstSent = "59";
    q.rstRcvd = "57";
    q.stxString = "001";
    q.srxString = "005";
    return q;
}
} // namespace

TEST_CASE("CabrilloMode maps app modes to Cabrillo letters", "[logbook]") {
    CHECK(CabrilloMode("USB") == "PH");
    CHECK(CabrilloMode("lsb") == "PH");
    CHECK(CabrilloMode("CW") == "CW");
    CHECK(CabrilloMode("RTTY") == "RY");
    CHECK(CabrilloMode("FT8") == "DG");
    CHECK(CabrilloMode("DIGI") == "DG");
}

TEST_CASE("CabrilloQsoLine writes the columns in order", "[logbook]") {
    CHECK(CabrilloQsoLine(Sample(), "m0abc") == "QSO: 14250 PH 2026-10-24 1430 M0ABC 59 001 W1AW 57 005");
    Qso q = Sample();
    q.srxString.reset();
    CHECK(CabrilloQsoLine(q, "M0ABC").ends_with("57 -"));
}

TEST_CASE("ExportCabrillo wraps the QSO lines in a header and footer", "[logbook]") {
    CabrilloHeader h;
    h.callsign = "m0abc";
    h.contest = "TEST-CONTEST";
    const std::string text = ExportCabrillo({Sample()}, h);
    CHECK(text.starts_with("START-OF-LOG: 3.0\nCALLSIGN: M0ABC\nCONTEST: TEST-CONTEST\n"));
    CHECK(text.find("QSO: 14250 PH 2026-10-24 1430 M0ABC 59 001 W1AW 57 005\n") != std::string::npos);
    CHECK(text.ends_with("END-OF-LOG:\n"));
}

TEST_CASE("Contest exchanges survive an ADIF round trip", "[logbook]") {
    const auto back = ImportAdif(ExportAdif({Sample()}));
    REQUIRE(back.size() == 1);
    CHECK(back[0].stxString == std::optional<std::string>("001"));
    CHECK(back[0].srxString == std::optional<std::string>("005"));
}
