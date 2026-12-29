#include <catch2/catch_test_macros.hpp>

#include "digital_decode_row.hpp"
#include "table_data.hpp"
#include "vfo_favorites.hpp"
#include <QTimeZone>

using namespace hl2::gui;
using namespace hl2::gui::tabledata;

namespace {
hl2::dxcluster::Spot MakeSpot() {
    hl2::dxcluster::Spot s;
    s.dx = "K1ABC";
    s.spotter = "G0XYZ";
    s.freqKhz = 14074.0;
    s.band = "20m";
    s.mode = "FT8";
    s.time = "1234";
    s.comment = "loud";
    s.timestamp = std::chrono::system_clock::now() - std::chrono::seconds(125);
    return s;
}
} // namespace

TEST_CASE("DX spot cells are written the way the DX panel writes them", "[gui][tables]") {
    const auto cells = DxSpotCells(MakeSpot(), std::chrono::system_clock::now());
    REQUIRE(cells.size() == static_cast<int>(DxSpotColumns().size()));
    CHECK(cells[0] == "12:34");
    CHECK(cells[1] == "2m");
    CHECK(cells[2] == "K1ABC");
    CHECK(cells[3] == "14.074 MHz");
    CHECK(cells[7] == "loud");
    CHECK(FormatSpotTime("12") == QString::fromUtf8("\xE2\x80\x94"));
    CHECK(FormatSpotAge(std::chrono::seconds(7500)) == "2h05m");
    CHECK(FormatSpotAge(std::chrono::seconds(-5)) == "0s");
}

TEST_CASE("DX spot filters match band, mode and call or spotter", "[gui][tables]") {
    const auto spot = MakeSpot();
    CHECK(DxSpotMatches(spot, {}));
    CHECK(DxSpotMatches(spot, {"20m", "FT8", " k1a "}));
    CHECK(DxSpotMatches(spot, {"ALL", "ALL", "g0x"}));   // the spotter counts too
    CHECK_FALSE(DxSpotMatches(spot, {"40m", "ALL", ""}));
    CHECK_FALSE(DxSpotMatches(spot, {"ALL", "CW", ""}));
    CHECK_FALSE(DxSpotMatches(spot, {"ALL", "ALL", "zz9"}));
}

TEST_CASE("Only spots on a tunable frequency can be tuned to", "[gui][tables]") {
    auto spot = MakeSpot();
    CHECK(SpotTunable(spot));
    spot.freqKhz = 0.0;
    CHECK_FALSE(SpotTunable(spot));
    spot.freqKhz = 144000.0;
    CHECK_FALSE(SpotTunable(spot));
}

TEST_CASE("Decode cells and filters follow the Digital Decodes window", "[gui][tables]") {
    DigitalDecodeRow row;
    row.utc = QDateTime(QDate(2026, 10, 24), QTime(12, 34, 56), QTimeZone::UTC);
    row.mode = "FT8";
    row.snrDb = -7.4;
    row.freqHz = 14'074'500.0;
    row.message = "CQ K1ABC FN20";
    auto cells = DecodeCells(row);
    CHECK(cells[0] == "12:34:56");
    CHECK(cells[2] == "-7");
    CHECK(cells[3] == "14.074500");
    row.mode = "WSPR";
    CHECK(DecodeCells(row)[0] == "12:34");
    row.freqHz = 0.0;
    CHECK(DecodeCells(row)[3] == "-");

    DecodeFilter filter;
    filter.ft8 = false;
    CHECK_FALSE(DecodeMatches("FT8", filter));
    CHECK(DecodeMatches("WSPR", filter));
    CHECK_FALSE(DecodeMatches("PSK", filter));
}

TEST_CASE("Favourite cells show the slot number and six decimals", "[gui][tables]") {
    VfoFavoriteSlot fav;
    fav.FrequencyMhz = 7.074;
    fav.Notes = "40m FT8";
    const auto cells = FavoriteCells(2, fav, "USB");
    CHECK(cells == QStringList({"3", "7.074000", "USB", "40m FT8"}));
    CHECK(FormatFavoriteFrequency(0.0).isEmpty());
    fav.FrequencyMhz = 144.0;
    fav.ToMhz = 146.0;   // a scan range shows both ends
    CHECK(FavoriteFrequencyText(fav) == "144-146");
    CHECK(ScanRangeNote(144.0, 146.0, 12.5) == "2 m amateur, 12.5 kHz");
    CHECK(BandNameFor(446.1) == "PMR446");
    CHECK(BandNameFor(300.0) == "Other");
}

TEST_CASE("A HUD list's column choice is resolved against the real columns", "[gui][tables]") {
    CHECK(ResolveColumns(8, {}) == std::vector<int>({0, 2, 8, 3, 5, 7}));
    CHECK(ResolveColumns(8, {"comment", "time", "bogus", "time"}) == std::vector<int>({7, 0}));
    CHECK(ResolveColumns(8, {"bogus"}) == ResolveColumns(8, {}));
    CHECK(ResolveColumns(6, {"message"}) == std::vector<int>({4}));
    CHECK(ResolveColumns(7, {}).size() == 4);
}

TEST_CASE("HUD item kinds are told apart", "[gui][tables]") {
    CHECK(IsKnownKind(9));
    CHECK(IsKnownKind(10));
    CHECK(IsKnownKind(11));
    CHECK(IsKnownKind(12));
    CHECK(IsKnownKind(13));
    CHECK(IsAmplifierKind(13));
    CHECK_FALSE(IsAmplifierKind(12));
    CHECK(IsKnownKind(14));
    CHECK(IsListKind(14));
    CHECK(IsKnownKind(15));
    CHECK(IsMapKind(15));
    CHECK_FALSE(IsMapKind(14));
    CHECK_FALSE(IsListKind(15));
    CHECK_FALSE(IsEqKind(15));
    CHECK(IsKnownKind(16));
    CHECK(IsBeaconKind(16));
    CHECK_FALSE(IsBeaconKind(15));
    CHECK_FALSE(IsListKind(16));
    CHECK_FALSE(IsMapKind(16));
    CHECK(IsKnownKind(17));
    CHECK(IsListKind(17));
    CHECK(ColumnsForKind(17).size() == 6);
    CHECK(ResolveColumns(17, {}).size() == 6);
    CHECK(IsKnownKind(18));
    CHECK(IsVoiceKeyerKind(18));
    CHECK(IsQslKind(19));
    CHECK_FALSE(IsQslKind(18));
    CHECK(IsKnownKind(19));
    CHECK(IsKnownKind(20));
    CHECK(IsSstvKind(20));
    CHECK_FALSE(IsSstvKind(19));
    CHECK(IsKnownKind(21));   // the PureSignal badge was dropped from the saved layout while this stopped at 20
    CHECK(IsPureSignalKind(21));
    CHECK(IsKnownKind(22));
    CHECK(IsListKind(22));
    CHECK(ColumnsForKind(22).size() == 5);
    CHECK(ResolveColumns(22, {}).size() == 5);
    for (int kind = 23; kind <= 28; ++kind) {   // the window lists: every one is a list with columns of its own and a name
        INFO(kind);
        CHECK(IsListKind(kind));
        CHECK_FALSE(IsViewKind(kind));
        CHECK_FALSE(ResolveColumns(kind, {}).empty());
        CHECK_FALSE(WindowKindName(kind).isEmpty());
    }
    CHECK(ColumnsForKind(23).size() == 8);
    CHECK(ResolveColumns(25, {}).size() == 6);
    for (int kind = 29; kind <= 46; ++kind) {   // camera, YouTube chat, PSK Reporter map, Loupedeck CT layout, the boards, PureSignal, live captions
        CHECK(IsKnownKind(kind));
        CHECK(IsViewKind(kind));
        CHECK_FALSE(IsListKind(kind));
        CHECK_FALSE(WindowKindName(kind).isEmpty());
    }
    CHECK_FALSE(IsKnownKind(48));
    CHECK_FALSE(IsVoiceKeyerKind(17));
    CHECK_FALSE(IsListKind(18));
    CHECK_FALSE(IsListKind(20));
    CHECK(ColumnsForKind(14).size() == 7);
    CHECK(ResolveColumns(14, {}).size() == 4); // kHz, station, language, target
    CHECK(IsAntennaKind(12));
    CHECK_FALSE(IsAntennaKind(11));
    CHECK_FALSE(IsListKind(12));
    CHECK_FALSE(IsEqKind(12));
    CHECK(IsRotatorKind(11));
    CHECK_FALSE(IsRotatorKind(10));
    CHECK_FALSE(IsListKind(11));
    CHECK_FALSE(IsEqKind(11));
    CHECK(IsSpectrumKind(10));
    CHECK_FALSE(IsListKind(10));
    CHECK_FALSE(IsEqKind(10));
    CHECK_FALSE(IsKnownKind(-1));
    CHECK(IsListKind(8));
    CHECK_FALSE(IsListKind(9));
    CHECK(IsEqKind(5));
    CHECK_FALSE(IsEqKind(6));
    CHECK(IsToggleKind(9));
}

TEST_CASE("On/off buttons resolve for each receiver", "[gui][tables]") {
    CHECK(ResolveToggles(1, {}).size() == Toggles().size());
    const auto rx2 = ResolveToggles(2, {});
    CHECK(rx2.size() == Toggles().size() - 2);   // no NB1/NB2 on RX2
    CHECK(ResolveToggles(1, {"notch", "bogus", "nr", "notch"}) == std::vector<int>({4, 0}));
    CHECK(ResolveToggles(2, {"nb1"}).empty());
    CHECK(ResolveToggles(1, {"bogus"}).empty());
}

TEST_CASE("Favourite frequencies on 11 m / CB show three decimals", "[gui][tables]") {
    CHECK(FormatFavoriteFrequency(27.385) == "27.385");
    CHECK(FormatFavoriteFrequency(26.5) == "26.500");
    CHECK(FormatFavoriteFrequency(27.3855) == "27.385500");   // off a whole kHz: keep every digit
    CHECK(FormatFavoriteFrequency(28.074) == "28.074000");    // outside 11 m: unchanged
}

TEST_CASE("DX spot filter summary names only the filters that are on", "[gui][tables]") {
    CHECK(DxFilterSummary({}).isEmpty());
    CHECK(DxFilterSummary({"ALL", "ALL", "  "}).isEmpty());
    CHECK(DxFilterSummary({"40M", "ALL", ""}) == "40M");
    CHECK(DxFilterSummary({"40M", "CW", " g4 "}) == "40M, CW, call contains g4");
}
