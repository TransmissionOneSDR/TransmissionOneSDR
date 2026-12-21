#include <catch2/catch_test_macros.hpp>

#include "../../app/hl2_gui/band_conditions.hpp"

using namespace hl2::gui;

namespace {

// A real answer from the feed (shape and values as published on 2026-09-26).
const char* kSample = R"XML(<?xml version="1.0" encoding="UTF-8" ?>
<solar>
	<solardata>
		<source url="http://www.hamqsl.com/solar.html">N0NBH</source>
		<updated> 26 Sep 2026 0736 GMT</updated>
		<solarflux>105</solarflux>
		<aindex> 20</aindex>
		<kindex> 4</kindex>
		<xray>B3.8</xray>
		<sunspots>110</sunspots>
		<solarwind>477.5</solarwind>
		<magneticfield> -1.4</magneticfield>
		<calculatedconditions>
			<band name="80m-40m" time="day">Poor</band>
			<band name="30m-20m" time="day">Fair</band>
			<band name="17m-15m" time="day">Fair</band>
			<band name="12m-10m" time="day">Poor</band>
			<band name="80m-40m" time="night">Good</band>
			<band name="30m-20m" time="night">Fair</band>
			<band name="17m-15m" time="night">Fair</band>
			<band name="12m-10m" time="night">Poor</band>
		</calculatedconditions>
		<calculatedvhfconditions>
			<phenomenon name="vhf-aurora" location="northern_hemi">Band Closed</phenomenon>
			<phenomenon name="E-Skip" location="europe">50MHz ES</phenomenon>
		</calculatedvhfconditions>
		<geomagfield>ACTIVE</geomagfield>
		<signalnoise>S3-S4</signalnoise>
	</solardata>
</solar>
)XML";

} // namespace

TEST_CASE("ParseSolarXml reads the published figures and band conditions", "[bandconditions]") {
    const SolarData d = ParseSolarXml(QByteArray(kSample));
    REQUIRE(d.valid);
    REQUIRE(d.source == "N0NBH");
    REQUIRE(d.updated == "26 Sep 2026 0736 GMT");
    REQUIRE(d.solarFlux == "105");
    REQUIRE(d.aIndex == "20");
    REQUIRE(d.kIndex == "4");
    REQUIRE(d.sunspots == "110");
    REQUIRE(d.geomagField == "ACTIVE");
    REQUIRE(d.signalNoise == "S3-S4");
    REQUIRE(d.bands.size() == 8);
    REQUIRE(d.bands[0].band == "80m-40m");
    REQUIRE_FALSE(d.bands[0].night);
    REQUIRE(d.bands[0].condition == "Poor");
    REQUIRE(d.bands[4].night);
    REQUIRE(d.bands[4].condition == "Good");
    REQUIRE(d.vhf.size() == 2);
    REQUIRE(d.vhf[1].status == "50MHz ES");
}

TEST_CASE("ParseSolarXml rejects anything that is not a usable feed", "[bandconditions]") {
    REQUIRE_FALSE(ParseSolarXml(QByteArray()).valid);
    REQUIRE_FALSE(ParseSolarXml(QByteArray("<html><body>Service unavailable</body></html>")).valid);
    REQUIRE_FALSE(ParseSolarXml(QByteArray("<solar><solardata><solarflux>100</solarflux></solardata></solar>")).valid);
    REQUIRE_FALSE(ParseSolarXml(QByteArray("<solar><solardata><calculatedconditions><band name=\"80m-40m\" time=\"day\">Good</band>")).valid); // truncated
}

TEST_CASE("BestBands and BandAdvice recommend the best groups for day or night", "[bandconditions]") {
    const SolarData d = ParseSolarXml(QByteArray(kSample));
    REQUIRE(BestBands(d, false) == QStringList({"30m-20m", "17m-15m"}));   // two Fairs, nothing better by day
    REQUIRE(BestBands(d, true) == QStringList({"80m-40m"}));               // a Good at night
    const QString day = BandAdvice(d, false);
    REQUIRE(day.contains("in daylight"));
    REQUIRE(day.contains("30m-20m and 17m-15m"));
    REQUIRE(day.contains("fair"));
    REQUIRE(day.contains("active"));                                        // K 4
    REQUIRE(BandAdvice(d, true).contains("80m-40m (good)"));
    REQUIRE(BandAdvice(SolarData{}, false) == "No band-condition data yet.");
}

TEST_CASE("BandAdvice says so when everything is poor and warns about a magnetic storm", "[bandconditions]") {
    SolarData d;
    d.valid = true;
    d.kIndex = "6";
    d.bands.push_back({"80m-40m", false, "Poor"});
    d.bands.push_back({"30m-20m", false, "Poor"});
    REQUIRE(BestBands(d, false).isEmpty());
    const QString advice = BandAdvice(d, false);
    REQUIRE(advice.contains("poor on every group"));
    REQUIRE(advice.contains("stormy"));
}

TEST_CASE("ConditionRank and KIndexMeaning", "[bandconditions]") {
    REQUIRE(ConditionRank("Good") == 3);
    REQUIRE(ConditionRank(" fair ") == 2);
    REQUIRE(ConditionRank("Poor") == 1);
    REQUIRE(ConditionRank("Band Closed") == 0);
    REQUIRE(KIndexMeaning(" 0") == "quiet");
    REQUIRE(KIndexMeaning("3") == "unsettled");
    REQUIRE(KIndexMeaning("7") == "stormy");
    REQUIRE(KIndexMeaning("n/a").isEmpty());
}

TEST_CASE("BandConditionsToScript builds the overlay call for the propagation map", "[bandconditions]") {
    const SolarData d = ParseSolarXml(QByteArray(kSample));
    const QString script = BandConditionsToScript(d, false, "#db6833", "#f0915c");
    REQUIRE(script.startsWith("renderBandConditions({"));
    REQUIRE(script.endsWith("})"));
    REQUIRE(script.contains("\"valid\":true"));
    REQUIRE(script.contains("\"night\":false"));
    REQUIRE(script.contains("\"accent\":\"#db6833\""));
    REQUIRE(script.contains("\"band\":\"30m-20m\""));
    REQUIRE(script.contains("\"day\":\"Fair\""));
    REQUIRE(script.contains("\"night\":\"Good\""));                        // 80m-40m at night
    REQUIRE(script.contains("Best bets in daylight"));
    REQUIRE(script.contains("\"flux\":\"105\""));
    REQUIRE(script.contains("\"kMeaning\":\"active\""));
    REQUIRE(script.contains("E-Skip (europe): 50MHz ES"));                   // the one open VHF phenomenon, not the closed one
    REQUIRE_FALSE(script.contains("vhf-aurora"));

    const QString none = BandConditionsToScript(SolarData{}, true, "#000000", "#ffffff");
    REQUIRE(none.contains("\"valid\":false"));
    REQUIRE_FALSE(none.contains("bands"));
}
