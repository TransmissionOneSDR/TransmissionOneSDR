#include <catch2/catch_test_macros.hpp>

#include <algorithm>

#include "hl2/logbook/dxcc_lookup.hpp"

using namespace hl2::logbook;

TEST_CASE("DxccLookup::LookupCountry matches ham prefixes, longest wins", "[logbook]") {
    REQUIRE(LookupCountry("G0ABC", std::nullopt) == "England");
    REQUIRE(LookupCountry("M0XYZ", std::nullopt) == "England");
    REQUIRE(LookupCountry("GM4ABC", std::nullopt) == "Scotland");
    REQUIRE(LookupCountry("JA1XYZ", "20M") == "Japan");
    // Longest-prefix-match: "EA6" (Balearic Islands) must win over the
    // shorter "EA" (Spain) prefix - real DXCC-distinguishing case.
    REQUIRE(LookupCountry("EA6ABC", std::nullopt) == "Balearic Islands");
    REQUIRE(LookupCountry("EA1ABC", std::nullopt) == "Spain");
    // "HB0" (Liechtenstein) must win over "HB" (Switzerland).
    REQUIRE(LookupCountry("HB0XYZ", std::nullopt) == "Liechtenstein");
    REQUIRE(LookupCountry("HB9ABC", std::nullopt) == "Switzerland");
}

TEST_CASE("DxccLookup::LookupCountry strips a portable suffix before matching", "[logbook]") {
    REQUIRE(LookupCountry("G0ABC/M", std::nullopt) == "England");
    REQUIRE(LookupCountry("G0ABC/P", std::nullopt) == "England");
    REQUIRE(LookupCountry("VK2ABC/QRP", std::nullopt) == "Australia");
    REQUIRE(LookupCountry("ja1xyz/1", std::nullopt) == "Japan"); // lowercase input, case-insensitive
}

TEST_CASE("DxccLookup::LookupCountry returns nullopt for an unrecognized prefix off-11M", "[logbook]") {
    // "ZZ9ZZZ" is NOT a good "unmatched" example - "ZZ" is a real ham
    // prefix (Brazil's own special series) and correctly matches; a
    // digits-only call matches no ham prefix (every real ham prefix
    // starts with a letter) so it's a genuine negative case instead.
    REQUIRE_FALSE(LookupCountry("0000000", std::nullopt).has_value());
    REQUIRE_FALSE(LookupCountry("", std::nullopt).has_value());
    REQUIRE_FALSE(LookupCountry("0000", "20M").has_value());
}

TEST_CASE("DxccLookup::LookupCountry checks the numeric CB table first on 11M", "[logbook]") {
    // "14SD120" - code 14 = France (Cb11m table), even though the string
    // also happens to start with digit-adjacent ham-style characters.
    REQUIRE(LookupCountry("14SD120", "11M") == "France");
    // Code 26 = England.
    REQUIRE(LookupCountry("26AB001", "11M") == "England");
    // A call with no leading digits on 11M falls through to the ham-prefix
    // table (still tried even on 11M, just after the numeric table).
    REQUIRE(LookupCountry("G0ABC", "11M") == "England");
}

TEST_CASE("DxccLookup::LookupCountry falls back to the CB table on 11M when the ham table has no match", "[logbook]") {
    // "9XY1234" starts with ham prefix "9X" (Rwanda) when NOT on 11M...
    REQUIRE(LookupCountry("9XY1234", std::nullopt) == "Rwanda");
    // ...but on 11M, the numeric CB table (code 9 = Canada) is checked
    // FIRST and wins - the real collision this class's own remarks
    // document (single-digit CB codes vs. 2-char ham prefixes starting
    // with the same digit).
    REQUIRE(LookupCountry("9XY1234", "11M") == "Canada");
}

TEST_CASE("DxccLookup::LookupCountry off-11M ham prefixes are unaffected by the CB table", "[logbook]") {
    // Off 11M, "9X" (Rwanda) must NOT be shadowed by the CB table at all.
    REQUIRE(LookupCountry("9X5XY", std::nullopt) == "Rwanda");
}

TEST_CASE("DxccLookup::LookupLatLon returns an approximate position for a matched prefix", "[logbook]") {
    auto pos = LookupLatLon("G0ABC", std::nullopt);
    REQUIRE(pos.has_value());
    REQUIRE(pos->first == 54);
    REQUIRE(pos->second == -2);

    auto cbPos = LookupLatLon("26AB001", "11M");
    REQUIRE(cbPos.has_value());
    REQUIRE(cbPos->first == 51.5);
    REQUIRE(cbPos->second == -0.1);

    REQUIRE_FALSE(LookupLatLon("0000000", std::nullopt).has_value());
}

TEST_CASE("DxccLookup::CountryNameToIso2 spot-checks across regions", "[logbook]") {
    REQUIRE(CountryNameToIso2("England") == "GB");
    REQUIRE(CountryNameToIso2("Scotland") == "GB");
    REQUIRE(CountryNameToIso2("Germany") == "DE");
    REQUIRE(CountryNameToIso2("Japan") == "JP");
    REQUIRE(CountryNameToIso2("USA") == "US");
    REQUIRE(CountryNameToIso2("Hawaii") == "US"); // sub-national - collapses to the sovereign parent
    REQUIRE(CountryNameToIso2("Czech Republic") == "CZ");
    REQUIRE(CountryNameToIso2("Czech Rep") == "CZ"); // Cb11m's own abbreviated spelling of the same entity
    REQUIRE_FALSE(CountryNameToIso2("Not A Real Country").has_value());
}

TEST_CASE("DxccLookup::CountryNameToIso2 covers every distinct name either table can return", "[logbook]") {
    // Completeness check, not a spot-check - every name ListHamEntities()/
    // ListEntities("11M") can actually hand back from LookupCountry MUST
    // resolve here, or a real spot naming that entity would silently show
    // no flag. Catches a typo/omission in the mapping table directly,
    // rather than relying on manual spot-checks above to happen to cover
    // it. "Spratly Is" is the one deliberate exception (disputed
    // territory, genuinely no sensible ISO2/flag) - see
    // CountryNameToIso2's own header remarks.
    for (const auto& name : ListHamEntities()) {
        INFO("ham entity: " << name);
        CHECK(CountryNameToIso2(name).has_value());
    }
    for (const auto& name : ListEntities("11M")) {
        if (name == "Spratly Is") continue;
        INFO("11m entity: " << name);
        CHECK(CountryNameToIso2(name).has_value());
    }
}

TEST_CASE("DxccLookup::ListEntities(\"11M\") returns the distinct CB/11m country list", "[logbook]") {
    auto entities = ListEntities("11M");
    REQUIRE_FALSE(entities.empty());
    // Real entries from Cb11m (code 14 = France, code 26 = England) -
    // both proven reachable via LookupCountry in the tests above.
    REQUIRE(std::find(entities.begin(), entities.end(), "France") != entities.end());
    REQUIRE(std::find(entities.begin(), entities.end(), "England") != entities.end());
    // Cb11m's own 248 numeric codes (1-248, as of this table's own last
    // entry) each carry a distinct country/region name - no dedup
    // collisions in this particular table (unlike CallPrefixNames below),
    // so the returned list's size should match the table's own entry
    // count exactly.
    REQUIRE(entities.size() == 248);
}

TEST_CASE("DxccLookup::ListEntities returns empty for a non-11M band", "[logbook]") {
    REQUIRE(ListEntities("20M").empty());
    REQUIRE(ListEntities("").empty());
}

TEST_CASE("DxccLookup::ListHamEntities returns the distinct ham DXCC entity list", "[logbook]") {
    auto entities = ListHamEntities();
    REQUIRE_FALSE(entities.empty());
    REQUIRE(std::find(entities.begin(), entities.end(), "England") != entities.end());
    REQUIRE(std::find(entities.begin(), entities.end(), "Japan") != entities.end());
    REQUIRE(std::find(entities.begin(), entities.end(), "Germany") != entities.end());
    // CallPrefixNames maps many prefixes (DL/DA/DK/DD/DF/DG/DH/DJ/DM/DO)
    // to the single name "Germany" - dedupe must collapse that down.
    REQUIRE(std::count(entities.begin(), entities.end(), "Germany") == 1);
}
