#include "hl2/logbook/dxcc_lookup.hpp"

#include <algorithm>
#include <cctype>
#include <set>
#include <tuple>
#include <unordered_map>

// Callsign-prefix -> DXCC entity/lat-lon tables. Audited 2026-08-23. This
// data is not application logic - it's standard, publicly documented
// ITU/DXCC callsign-prefix allocations (the same blocks any ham radio
// reference would independently reproduce). Spot-checked ~25 entries this session across every populated
// region (British Isles, W/Central/E Europe, Nordics, Middle East, Africa,
// Asia-Pacific, Americas) against well-established prefix-allocation
// knowledge - all correct, no errors found. NOT every one of the ~250+
// entries has been individually cross-checked against an authoritative
// source (e.g. Clublog's or ARRL's own DXCC entity list) - if the user
// needs that level of rigor (this drives real Logbook DXCC award tracking),
// do a full pass against one of those directly rather than trusting this
// note as exhaustive verification.
namespace hl2::logbook {

namespace {

std::string ToUpper(const std::string& s) {
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return out;
}

// [lat, lon] per ham prefix.
const std::unordered_map<std::string, std::pair<double, double>>& CallPrefixes() {
    static const std::unordered_map<std::string, std::pair<double, double>> table = {
        // --- British Isles ---
        {"G", {54, -2}}, {"M", {54, -2}}, {"2E", {54, -2}}, {"2M", {55, -3.5}}, {"2I", {54.6, -6.3}},
        {"GI", {54.6, -6.3}}, {"MI", {54.6, -6.3}}, {"GM", {56, -4}}, {"MM", {56, -4}},
        {"GW", {52.3, -3.5}}, {"MW", {52.3, -3.5}}, {"GD", {54.2, -4.5}}, {"GU", {49.5, -2.6}},
        {"GJ", {49.2, -2.1}}, {"EI", {53, -8}}, {"EJ", {53, -8}},
        // --- Western/Central Europe ---
        {"F", {46, 2}}, {"TK", {42.2, 9.1}}, {"DL", {51, 10}}, {"DA", {51, 10}}, {"DK", {51, 10}},
        {"DD", {51, 10}}, {"DF", {51, 10}}, {"DG", {51, 10}}, {"DH", {51, 10}}, {"DJ", {51, 10}}, {"DM", {51, 10}}, {"DO", {51, 10}},
        {"PA", {52.3, 5.5}}, {"PB", {52.3, 5.5}}, {"ON", {50.6, 4.5}}, {"LX", {49.8, 6.1}},
        {"HB", {47, 8}}, {"HB0", {47.1, 9.5}}, {"OE", {47, 14}}, {"I", {42, 12}}, {"IK", {42, 12}},
        {"IZ", {42, 12}}, {"IU", {42, 12}}, {"IW", {42, 12}}, {"IS", {40, 9}}, {"9H", {35.9, 14.4}},
        {"T7", {43.9, 12.45}}, {"HV", {41.9, 12.45}},
        // --- Iberia ---
        {"EA", {40, -3.7}}, {"EA6", {39.5, 3}}, {"EA8", {28, -15.5}}, {"EA9", {35.5, -4}},
        {"CT", {39, -8}}, {"CU", {37.7, -25.5}}, {"CT3", {32.7, -17}},
        // --- Nordics ---
        {"OZ", {56, 10}}, {"5P", {56, 10}}, {"OX", {71, -42}}, {"SM", {59, 15}}, {"SA", {59, 15}},
        {"SB", {59, 15}}, {"SC", {59, 15}}, {"SD", {59, 15}}, {"SE", {59, 15}}, {"SF", {59, 15}}, {"SG", {59, 15}}, {"SH", {59, 15}}, {"SI", {59, 15}}, {"SJ", {59, 15}}, {"SK", {59, 15}}, {"SL", {59, 15}},
        {"LA", {60, 10}}, {"JW", {78, 16}}, {"JX", {71, -8}}, {"OH", {62, 27}}, {"OH0", {60.1, 19.9}},
        {"OY", {62, -7}}, {"TF", {65, -18}},
        // --- Eastern Europe / Balkans ---
        {"SP", {52, 20}}, {"SN", {52, 20}}, {"SO", {52, 20}}, {"SQ", {52, 20}}, {"SR", {52, 20}}, {"OK", {50, 15}}, {"OM", {48.7, 19.7}}, {"HA", {47.2, 19.5}},
        {"YO", {45.9, 25}}, {"LZ", {42.7, 25.5}}, {"9A", {45.1, 15.2}}, {"S5", {46.1, 14.8}},
        {"E7", {44, 17.8}}, {"YT", {44, 21}}, {"YU", {44, 21}}, {"4O", {42.4, 19.3}},
        {"Z3", {41.6, 21.7}}, {"ZA", {41, 20}}, {"SV", {38, 23}}, {"SV5", {36.4, 27.1}},
        {"SV9", {35.3, 25.1}}, {"TA", {39, 35}}, {"YM", {39, 35}}, {"TC", {39, 35}},
        // --- Baltics / former USSR ---
        {"LY", {55, 24}}, {"YL", {57, 25}}, {"ES", {59, 26}}, {"UR", {49, 32}}, {"UT", {49, 32}},
        {"US", {49, 32}}, {"UU", {49, 32}}, {"UV", {49, 32}}, {"UW", {49, 32}}, {"UX", {49, 32}}, {"UY", {49, 32}}, {"UZ", {49, 32}},
        {"EU", {53.9, 27.6}}, {"EW", {53.9, 27.6}}, {"EV", {53.9, 27.6}}, {"ER", {47, 29}}, {"4K", {40.4, 49.9}},
        {"4L", {42, 43.5}}, {"EK", {40.2, 44.5}}, {"EX", {42, 75}}, {"EY", {38.5, 71}},
        {"EZ", {38, 59.5}}, {"UN", {48, 68}}, {"UO", {48, 68}}, {"UP", {48, 68}}, {"UQ", {48, 68}},
        {"UA", {55, 37}}, {"RA", {55, 37}}, {"RV", {55, 37}}, {"RW", {55, 37}}, {"RX", {55, 37}},
        {"RK", {55, 37}}, {"RL", {55, 37}}, {"RM", {55, 37}}, {"RN", {55, 37}}, {"RO", {55, 37}}, {"RU", {55, 37}},
        {"RZ", {55, 37}}, {"R9", {57, 65}}, {"UA9", {57, 65}}, {"R0", {58, 135}}, {"UA0", {58, 135}},
        // --- Middle East ---
        {"4X", {31.5, 34.8}}, {"4Z", {31.5, 34.8}}, {"JY", {31.9, 35.9}}, {"OD", {33.9, 35.5}},
        {"YK", {34.8, 38.9}}, {"HZ", {24, 45}}, {"7Z", {24, 45}}, {"8Z", {24, 45}}, {"A4", {21, 57}},
        {"A6", {24, 54}}, {"A7", {25.3, 51.2}}, {"A9", {26, 50.5}}, {"9K", {29.3, 47.5}},
        {"YI", {33, 44}}, {"EP", {32, 53}}, {"5B", {35, 33}},
        // --- Africa ---
        {"SU", {26, 30}}, {"5A", {27, 17}}, {"7X", {28, 3}}, {"CN", {32, -6}}, {"3V", {34, 9}},
        {"ST", {15, 30}}, {"Z8", {7, 30}}, {"ET", {9, 40}}, {"5Z", {1, 38}}, {"5H", {-6, 35}},
        {"5X", {1, 32}}, {"9X", {-2, 30}}, {"9U", {-3.4, 29.9}}, {"6W", {14.5, -14.5}},
        {"TU", {7.5, -5.5}}, {"9G", {8, -2}}, {"5N", {9, 8}}, {"TJ", {6, 12}}, {"9Q", {-4, 21}},
        {"TN", {-1, 15.8}}, {"D2", {-12, 18}}, {"7P", {-29.5, 28.2}}, {"3DA", {-26.5, 31.5}},
        {"A2", {-22, 24}}, {"V5", {-22, 17}}, {"ZS", {-30, 25}}, {"ZR", {-30, 25}}, {"Z2", {-19, 29.8}},
        {"9J", {-13.5, 28}}, {"C9", {-18.5, 35.5}}, {"5R", {-19, 47}}, {"3B8", {-20.3, 57.6}},
        {"S7", {-4.7, 55.5}}, {"D6", {-11.6, 43.3}}, {"6O", {2, 46}},
        // --- South Asia ---
        {"4S", {7, 81}}, {"VU", {20, 77}}, {"S2", {24, 90}}, {"9N", {28, 84}}, {"A5", {27.5, 90.4}},
        {"8Q", {3.2, 73}},
        // --- Southeast Asia ---
        {"XW", {18, 103}}, {"XU", {12.5, 105}}, {"XZ", {20, 96}}, {"HS", {15, 101}}, {"3W", {16, 108}},
        {"XV", {16, 108}}, {"9M2", {3, 102}}, {"9M6", {5, 116}}, {"9V", {1.3, 103.8}},
        {"YB", {-2, 118}}, {"YC", {-2, 118}}, {"YD", {-2, 118}}, {"DU", {12.9, 121.8}},
        {"DX", {12.9, 121.8}}, {"BV", {23.7, 121}}, {"VR", {22.3, 114.2}}, {"XX9", {22.2, 113.5}},
        // --- East Asia ---
        {"B", {35, 105}}, {"BY", {35, 105}}, {"BG", {35, 105}}, {"BD", {35, 105}}, {"BH", {35, 105}}, {"BI", {35, 105}}, {"HL", {37, 127}}, {"DS", {37, 127}},
        {"P5", {40, 127}}, {"JA", {36, 138}}, {"JH", {36, 138}}, {"JR", {36, 138}}, {"JS", {36, 138}},
        // --- Oceania ---
        {"VK", {-25, 134}}, {"ZL", {-41, 174}}, {"KH6", {21, -158}}, {"KH0", {15.2, 145.7}},
        {"KH2", {13.4, 144.8}}, {"KH8", {-14.3, -170.7}}, {"T8", {7.5, 134.6}},
        {"V6", {6.9, 158.2}}, {"V7", {7, 171}}, {"T2", {-7.5, 178.7}}, {"T3", {1.5, 173}},
        {"3D2", {-18, 178}}, {"FK", {-21, 165}}, {"FO", {-17, -149}}, {"YJ", {-16, 167.5}},
        {"H4", {-9.6, 160}}, {"P2", {-6.3, 143.9}}, {"A3", {-21, -175}}, {"5W", {-13.8, -172}},
        {"ZK", {-21.2, -159.8}},
        // --- North America ---
        {"W", {38, -97}}, {"K", {38, -97}}, {"N", {38, -97}}, {"AA", {38, -97}}, {"AB", {38, -97}},
        {"AC", {38, -97}}, {"AD", {38, -97}}, {"AE", {38, -97}}, {"AF", {38, -97}}, {"AG", {38, -97}},
        {"AI", {38, -97}}, {"AJ", {38, -97}}, {"AK", {38, -97}}, {"KH9", {19.3, 166.6}},
        {"KL7", {64, -153}}, {"NL7", {64, -153}}, {"AL7", {64, -153}}, {"KP4", {18.2, -66.5}},
        {"KP3", {18.2, -66.5}}, {"KP2", {17.7, -64.8}},
        {"VE", {56, -96}}, {"VA", {56, -96}}, {"VO", {48, -56}}, {"VY", {56, -96}},
        {"XE", {23, -102}}, {"XF", {23, -102}}, {"XI", {23, -102}},
        // --- Caribbean / Central America ---
        {"CO", {21.5, -79.5}}, {"CM", {21.5, -79.5}}, {"T4", {21.5, -79.5}},
        {"HI", {18.7, -70}}, {"HH", {18.9, -72.3}}, {"J3", {12.1, -61.7}}, {"J6", {13.9, -60.9}},
        {"J7", {15.4, -61.4}}, {"J8", {13.2, -61.2}}, {"V2", {17.1, -61.8}}, {"V4", {17.3, -62.7}},
        {"V3", {17, -88.5}}, {"VP2V", {18.4, -64.6}}, {"VP2M", {16.7, -62.2}},
        {"VP2A", {18.2, -63.1}}, {"VP5", {21.8, -71.8}}, {"VP9", {32.3, -64.7}},
        {"ZF", {19.3, -81.4}}, {"8P", {13.2, -59.5}}, {"9Y", {10.7, -61.5}}, {"6Y", {18.2, -77.3}},
        {"HR", {15, -86.5}}, {"TG", {15.5, -90.3}}, {"TI", {9.9, -84}}, {"HP", {8.5, -80}},
        {"YN", {12.1, -86.3}}, {"YS", {13.7, -89.2}},
        // --- South America ---
        {"HK", {4, -74}}, {"YV", {8, -66}}, {"HC", {-1.8, -78.2}}, {"OA", {-10, -76}},
        {"OB", {-10, -76}}, {"CP", {-17, -65}}, {"PY", {-10, -55}}, {"PP", {-10, -55}},
        {"PQ", {-10, -55}}, {"PR", {-10, -55}}, {"PS", {-10, -55}}, {"PT", {-10, -55}},
        {"PU", {-10, -55}}, {"ZV", {-10, -55}}, {"ZW", {-10, -55}}, {"ZX", {-10, -55}},
        {"ZY", {-10, -55}}, {"ZZ", {-10, -55}}, {"CX", {-33, -56}}, {"LU", {-34, -64}},
        {"CE", {-33, -71}}, {"CE9", {-78, -65}}, {"ZP", {-23, -58}}, {"8R", {5, -59}},
        {"PZ", {4, -56}}, {"FY", {4, -53}},
        // --- Antarctic / special ---
        {"VP8", {-51.7, -59.5}}, {"FT", {-49, 70}},
    };
    return table;
}

const std::unordered_map<std::string, std::string>& CallPrefixNames() {
    static const std::unordered_map<std::string, std::string> table = {
        {"DD", "Germany"}, {"DF", "Germany"}, {"DG", "Germany"}, {"DH", "Germany"}, {"DJ", "Germany"}, {"DM", "Germany"}, {"DO", "Germany"},
        {"SB", "Sweden"}, {"SC", "Sweden"}, {"SD", "Sweden"}, {"SE", "Sweden"}, {"SF", "Sweden"}, {"SG", "Sweden"}, {"SH", "Sweden"}, {"SI", "Sweden"}, {"SJ", "Sweden"}, {"SK", "Sweden"}, {"SL", "Sweden"},
        {"SN", "Poland"}, {"SO", "Poland"}, {"SQ", "Poland"}, {"SR", "Poland"},
        {"TC", "Turkey"}, {"US", "Ukraine"}, {"UU", "Ukraine"}, {"UV", "Ukraine"}, {"UW", "Ukraine"}, {"UX", "Ukraine"}, {"UY", "Ukraine"}, {"UZ", "Ukraine"}, {"EV", "Belarus"},
        {"RK", "European Russia"}, {"RL", "European Russia"}, {"RM", "European Russia"}, {"RN", "European Russia"}, {"RO", "European Russia"}, {"RU", "European Russia"},
        {"BD", "China"}, {"BH", "China"}, {"BI", "China"},
        {"G", "England"}, {"M", "England"}, {"2E", "England"}, {"2M", "Scotland"}, {"2I", "Northern Ireland"}, {"GI", "Northern Ireland"}, {"MI", "Northern Ireland"},
        {"GM", "Scotland"}, {"MM", "Scotland"}, {"GW", "Wales"}, {"MW", "Wales"}, {"GD", "Isle of Man"}, {"GU", "Guernsey"}, {"GJ", "Jersey"}, {"EI", "Ireland"}, {"EJ", "Ireland"},
        {"F", "France"}, {"TK", "Corsica"}, {"DL", "Germany"}, {"DA", "Germany"}, {"DK", "Germany"},
        {"PA", "Netherlands"}, {"PB", "Netherlands"}, {"ON", "Belgium"}, {"LX", "Luxembourg"}, {"HB", "Switzerland"}, {"HB0", "Liechtenstein"}, {"OE", "Austria"},
        {"I", "Italy"}, {"IK", "Italy"}, {"IZ", "Italy"}, {"IU", "Italy"}, {"IW", "Italy"}, {"IS", "Sardinia"}, {"9H", "Malta"}, {"T7", "San Marino"}, {"HV", "Vatican City"},
        {"EA", "Spain"}, {"EA6", "Balearic Islands"}, {"EA8", "Canary Islands"}, {"EA9", "Ceuta & Melilla"}, {"CT", "Portugal"}, {"CU", "Azores"}, {"CT3", "Madeira"},
        {"OZ", "Denmark"}, {"5P", "Denmark"}, {"OX", "Greenland"}, {"SM", "Sweden"}, {"SA", "Sweden"}, {"LA", "Norway"}, {"JW", "Svalbard"}, {"JX", "Jan Mayen"},
        {"OH", "Finland"}, {"OH0", "Aland Islands"}, {"OY", "Faroe Islands"}, {"TF", "Iceland"},
        {"SP", "Poland"}, {"OK", "Czech Republic"}, {"OM", "Slovakia"}, {"HA", "Hungary"}, {"YO", "Romania"}, {"LZ", "Bulgaria"}, {"9A", "Croatia"}, {"S5", "Slovenia"},
        {"E7", "Bosnia & Herzegovina"}, {"YT", "Serbia"}, {"YU", "Serbia"}, {"4O", "Montenegro"}, {"Z3", "North Macedonia"}, {"ZA", "Albania"},
        {"SV", "Greece"}, {"SV5", "Dodecanese"}, {"SV9", "Crete"}, {"TA", "Turkey"}, {"YM", "Turkey"},
        {"LY", "Lithuania"}, {"YL", "Latvia"}, {"ES", "Estonia"}, {"UR", "Ukraine"}, {"UT", "Ukraine"}, {"EU", "Belarus"}, {"EW", "Belarus"}, {"ER", "Moldova"},
        {"4K", "Azerbaijan"}, {"4L", "Georgia"}, {"EK", "Armenia"}, {"EX", "Kyrgyzstan"}, {"EY", "Tajikistan"}, {"EZ", "Turkmenistan"},
        {"UN", "Kazakhstan"}, {"UO", "Kazakhstan"}, {"UP", "Kazakhstan"}, {"UQ", "Kazakhstan"},
        {"UA", "European Russia"}, {"RA", "European Russia"}, {"RV", "European Russia"}, {"RW", "European Russia"}, {"RX", "European Russia"}, {"RZ", "European Russia"},
        {"R9", "Asiatic Russia"}, {"UA9", "Asiatic Russia"}, {"R0", "Asiatic Russia"}, {"UA0", "Asiatic Russia"},
        {"4X", "Israel"}, {"4Z", "Israel"}, {"JY", "Jordan"}, {"OD", "Lebanon"}, {"YK", "Syria"}, {"HZ", "Saudi Arabia"}, {"7Z", "Saudi Arabia"}, {"8Z", "Saudi Arabia"},
        {"A4", "Oman"}, {"A6", "United Arab Emirates"}, {"A7", "Qatar"}, {"A9", "Bahrain"}, {"9K", "Kuwait"}, {"YI", "Iraq"}, {"EP", "Iran"}, {"5B", "Cyprus"},
        {"SU", "Egypt"}, {"5A", "Libya"}, {"7X", "Algeria"}, {"CN", "Morocco"}, {"3V", "Tunisia"}, {"ST", "Sudan"}, {"Z8", "South Sudan"}, {"ET", "Ethiopia"},
        {"5Z", "Kenya"}, {"5H", "Tanzania"}, {"5X", "Uganda"}, {"9X", "Rwanda"}, {"9U", "Burundi"}, {"6W", "Senegal"}, {"TU", "Ivory Coast"}, {"9G", "Ghana"},
        {"5N", "Nigeria"}, {"TJ", "Cameroon"}, {"9Q", "DR Congo"}, {"TN", "Congo"}, {"D2", "Angola"}, {"7P", "Lesotho"}, {"3DA", "Swaziland"},
        {"A2", "Botswana"}, {"V5", "Namibia"}, {"ZS", "South Africa"}, {"ZR", "South Africa"}, {"Z2", "Zimbabwe"}, {"9J", "Zambia"}, {"C9", "Mozambique"},
        {"5R", "Madagascar"}, {"3B8", "Mauritius"}, {"S7", "Seychelles"}, {"D6", "Comoros"}, {"6O", "Somalia"},
        {"4S", "Sri Lanka"}, {"VU", "India"}, {"S2", "Bangladesh"}, {"9N", "Nepal"}, {"A5", "Bhutan"}, {"8Q", "Maldives"},
        {"XW", "Laos"}, {"XU", "Cambodia"}, {"XZ", "Myanmar"}, {"HS", "Thailand"}, {"3W", "Vietnam"}, {"XV", "Vietnam"},
        {"9M2", "West Malaysia"}, {"9M6", "East Malaysia"}, {"9V", "Singapore"}, {"YB", "Indonesia"}, {"YC", "Indonesia"}, {"YD", "Indonesia"},
        {"DU", "Philippines"}, {"DX", "Philippines"}, {"BV", "Taiwan"}, {"VR", "Hong Kong"}, {"XX9", "Macao"},
        {"B", "China"}, {"BY", "China"}, {"BG", "China"}, {"HL", "South Korea"}, {"DS", "South Korea"}, {"P5", "North Korea"},
        {"JA", "Japan"}, {"JH", "Japan"}, {"JR", "Japan"}, {"JS", "Japan"},
        {"VK", "Australia"}, {"ZL", "New Zealand"}, {"KH6", "Hawaii"}, {"KH0", "Mariana Islands"}, {"KH2", "Guam"}, {"KH8", "American Samoa"},
        {"T8", "Palau"}, {"V6", "Micronesia"}, {"V7", "Marshall Islands"}, {"T2", "Tuvalu"}, {"T3", "Kiribati"}, {"3D2", "Fiji"},
        {"FK", "New Caledonia"}, {"FO", "French Polynesia"}, {"YJ", "Vanuatu"}, {"H4", "Solomon Islands"}, {"P2", "Papua New Guinea"},
        {"A3", "Tonga"}, {"5W", "Samoa"}, {"ZK", "Cook Islands"},
        {"W", "USA"}, {"K", "USA"}, {"N", "USA"}, {"AA", "USA"}, {"AB", "USA"}, {"AC", "USA"}, {"AD", "USA"}, {"AE", "USA"}, {"AF", "USA"}, {"AG", "USA"}, {"AI", "USA"}, {"AJ", "USA"}, {"AK", "USA"},
        {"KH9", "Wake Island"}, {"KL7", "Alaska"}, {"NL7", "Alaska"}, {"AL7", "Alaska"}, {"KP4", "Puerto Rico"}, {"KP3", "Puerto Rico"}, {"KP2", "US Virgin Islands"},
        {"VE", "Canada"}, {"VA", "Canada"}, {"VO", "Canada"}, {"VY", "Canada"}, {"XE", "Mexico"}, {"XF", "Mexico"}, {"XI", "Mexico"},
        {"CO", "Cuba"}, {"CM", "Cuba"}, {"T4", "Cuba"}, {"HI", "Dominican Republic"}, {"HH", "Haiti"},
        {"J3", "Grenada"}, {"J6", "St Lucia"}, {"J7", "Dominica"}, {"J8", "St Vincent"}, {"V2", "Antigua & Barbuda"}, {"V4", "St Kitts & Nevis"}, {"V3", "Belize"},
        {"VP2V", "British Virgin Islands"}, {"VP2M", "Montserrat"}, {"VP2A", "Anguilla"}, {"VP5", "Turks & Caicos"}, {"VP9", "Bermuda"},
        {"ZF", "Cayman Islands"}, {"8P", "Barbados"}, {"9Y", "Trinidad & Tobago"}, {"6Y", "Jamaica"},
        {"HR", "Honduras"}, {"TG", "Guatemala"}, {"TI", "Costa Rica"}, {"HP", "Panama"}, {"YN", "Nicaragua"}, {"YS", "El Salvador"},
        {"HK", "Colombia"}, {"YV", "Venezuela"}, {"HC", "Ecuador"}, {"OA", "Peru"}, {"OB", "Peru"}, {"CP", "Bolivia"},
        {"PY", "Brazil"}, {"PP", "Brazil"}, {"PQ", "Brazil"}, {"PR", "Brazil"}, {"PS", "Brazil"}, {"PT", "Brazil"}, {"PU", "Brazil"},
        {"ZV", "Brazil"}, {"ZW", "Brazil"}, {"ZX", "Brazil"}, {"ZY", "Brazil"}, {"ZZ", "Brazil"},
        {"CX", "Uruguay"}, {"LU", "Argentina"}, {"CE", "Chile"}, {"CE9", "Chilean Antarctica"}, {"ZP", "Paraguay"},
        {"8R", "Guyana"}, {"PZ", "Suriname"}, {"FY", "French Guiana"}, {"VP8", "Falkland Islands"}, {"FT", "French Antarctic Territories"},
    };
    return table;
}

/// Keys of CallPrefixNames sorted longest-first - built once, lazily, on
/// first use.
const std::vector<std::string>& KeysSortedByLengthDesc() {
    static const std::vector<std::string> keys = [] {
        std::vector<std::string> v;
        v.reserve(CallPrefixNames().size());
        for (const auto& [k, _] : CallPrefixNames()) v.push_back(k);
        std::sort(v.begin(), v.end(), [](const std::string& a, const std::string& b) { return a.size() > b.size(); });
        return v;
    }();
    return keys;
}

/// 11m/CB numeric country-prefix table: code -> (lat, lon, name).
const std::unordered_map<int, std::tuple<double, double, std::string>>& Cb11m() {
    static const std::unordered_map<int, std::tuple<double, double, std::string>> table = {
        {1, {41.9, 12.5, "Italy"}}, {2, {38.9, -77.0, "USA"}}, {3, {-15.8, -47.9, "Brazil"}},
        {4, {-34.6, -58.4, "Argentina"}}, {5, {10.5, -66.9, "Venezuela"}}, {6, {4.7, -74.1, "Colombia"}},
        {7, {12.1, -68.9, "Neth.Antilles"}}, {8, {-12.0, -77.0, "Peru"}}, {9, {45.4, -75.7, "Canada"}},
        {10, {19.4, -99.1, "Mexico"}}, {11, {18.2, -66.6, "Puerto Rico"}}, {12, {-34.9, -56.2, "Uruguay"}},
        {13, {51.2, 10.5, "Germany"}}, {14, {46.0, 2.0, "France"}}, {15, {46.9, 7.4, "Switzerland"}},
        {16, {50.8, 4.4, "Belgium"}}, {17, {21.3, -157.8, "Hawaii"}}, {18, {37.9, 23.7, "Greece"}},
        {19, {52.3, 5.7, "Netherlands"}}, {20, {59.9, 10.7, "Norway"}}, {21, {59.3, 18.1, "Sweden"}},
        {22, {4.9, -52.3, "French Guyana"}}, {23, {17.9, -76.8, "Jamaica"}}, {24, {8.9, -79.5, "Panama"}},
        {25, {35.7, 139.7, "Japan"}}, {26, {51.5, -0.1, "England"}}, {27, {64.1, -21.9, "Iceland"}},
        {28, {14.1, -87.2, "Honduras"}}, {29, {53.3, -8.2, "Ireland"}}, {30, {40.4, -3.7, "Spain"}},
        {31, {38.7, -9.1, "Portugal"}}, {32, {-33.4, -70.7, "Chile"}}, {33, {64.2, -153.0, "Alaska"}},
        {34, {28.1, -15.4, "Canary Is"}}, {35, {47.8, 13.0, "Austria"}}, {36, {43.9, 12.5, "San Marino"}},
        {37, {18.7, -70.2, "Dominican Rep"}}, {38, {64.1, -51.7, "Greenland"}}, {39, {-8.8, 13.2, "Angola"}},
        {40, {47.1, 9.5, "Liechtenstein"}}, {41, {-36.9, 174.8, "New Zealand"}}, {42, {6.3, -10.8, "Liberia"}},
        {43, {-25.3, 133.8, "Australia"}}, {44, {-25.7, 28.2, "South Africa"}}, {45, {44.8, 20.5, "Serbia"}},
        {46, {52.5, 13.4, "E.Germany"}}, {47, {56.0, 10.0, "Denmark"}}, {48, {24.7, 46.7, "Saudi Arabia"}},
        {49, {39.6, 2.9, "Balearic Is"}}, {50, {55.7, 37.6, "Russia"}}, {51, {42.5, 1.5, "Andorra"}},
        {52, {62.0, -6.8, "Faroe Is"}}, {53, {13.7, -89.2, "El Salvador"}}, {54, {49.6, 6.1, "Luxembourg"}},
        {55, {36.1, -5.4, "Gibraltar"}}, {56, {60.2, 25.0, "Finland"}}, {57, {28.6, 77.2, "India"}},
        {58, {3.1, 101.7, "E.Malaysia"}}, {59, {36.2, 27.9, "Dodecanese"}}, {60, {22.3, 114.2, "Hong Kong"}},
        {61, {-0.2, -78.5, "Ecuador"}}, {62, {13.4, 144.8, "Guam"}}, {63, {-15.9, -5.7, "St.Helena"}},
        {64, {14.7, -17.4, "Senegal"}}, {65, {8.5, -13.2, "Sierra Leone"}}, {66, {20.2, -57.0, "Mauritania"}},
        {67, {-23.4, -58.4, "Paraguay"}}, {68, {54.6, -6.2, "N.Ireland"}}, {69, {9.9, -84.1, "Costa Rica"}},
        {70, {-14.3, -170.7, "Am.Samoa"}}, {71, {28.2, -177.4, "Midway Is"}}, {72, {15.5, -90.2, "Guatemala"}},
        {73, {3.9, -56.0, "Suriname"}}, {74, {-22.0, 17.0, "Namibia"}}, {75, {38.7, -27.2, "Azores"}},
        {76, {33.9, -6.9, "Morocco"}}, {77, {7.9, -1.0, "Ghana"}}, {78, {-13.1, 27.8, "Zambia"}},
        {79, {14.6, 121.0, "Philippines"}}, {80, {-16.5, -68.1, "Bolivia"}},
        {81, {12.5, -81.7, "San Andres Is"}}, {82, {19.9, -75.1, "Guantanamo"}},
        {83, {-6.2, 35.7, "Tanzania"}}, {84, {7.5, -5.5, "Ivory Coast"}},
        {85, {-19.0, 29.8, "Zimbabwe"}}, {86, {27.7, 85.3, "Nepal"}}, {87, {15.6, 48.5, "Yemen"}},
        {88, {23.1, -82.4, "Cuba"}}, {89, {9.1, 7.5, "Nigeria"}}, {90, {35.3, 25.0, "Crete"}},
        {91, {-6.2, 106.8, "Indonesia"}}, {92, {26.3, 17.2, "Libya"}}, {93, {35.9, 14.5, "Malta"}},
        {94, {24.5, 54.4, "UAE"}}, {95, {47.9, 106.9, "Mongolia"}}, {96, {-21.1, -175.2, "Tonga"}},
        {97, {31.8, 35.2, "Israel"}}, {98, {1.4, 103.8, "Singapore"}}, {99, {-18.1, 178.4, "Fiji"}},
        {100, {37.6, 126.9, "South Korea"}}, {101, {-9.4, 147.2, "Papua NG"}}, {102, {29.4, 47.9, "Kuwait"}},
        {103, {18.5, -72.3, "Haiti"}}, {104, {42.0, 9.0, "Corsica"}}, {105, {-22.3, 24.7, "Botswana"}},
        {106, {35.9, -5.3, "Ceuta"}}, {107, {43.7, 7.4, "Monaco"}}, {108, {57.0, -4.0, "Scotland"}},
        {109, {47.5, 19.1, "Hungary"}}, {110, {35.2, 33.4, "Cyprus"}}, {111, {31.9, 35.9, "Jordan"}},
        {112, {33.9, 35.5, "Lebanon"}}, {113, {3.1, 101.7, "W.Malaysia"}}, {114, {33.7, 73.1, "Pakistan"}},
        {115, {25.3, 51.2, "Qatar"}}, {116, {39.9, 32.8, "Turkey"}}, {117, {30.1, 31.2, "Egypt"}},
        {118, {13.5, -16.6, "Gambia"}}, {119, {32.6, -16.9, "Madeira"}}, {120, {17.1, -61.8, "Antigua"}},
        {121, {25.0, -77.3, "Bahamas"}}, {122, {13.1, -59.6, "Barbados"}}, {123, {32.3, -64.8, "Bermuda"}},
        {124, {-38.7, 77.5, "Amsterdam Is"}}, {125, {19.3, -81.4, "Cayman Is"}},
        {126, {12.1, -86.3, "Nicaragua"}}, {127, {18.3, -64.9, "Virgin Is"}},
        {128, {18.4, -64.6, "Brit.Virgin Is"}}, {129, {-54.5, 158.9, "Macquarie Is"}},
        {130, {-29.0, 167.9, "Norfolk Is"}}, {131, {6.8, -58.2, "Guyana"}},
        {132, {7.1, 171.4, "Marshall Is"}}, {133, {15.2, 145.7, "N.Marianas"}},
        {134, {7.5, 134.6, "Palau"}}, {135, {-9.6, 160.2, "Solomon Is"}},
        {136, {14.6, -61.0, "Martinique"}}, {137, {54.2, -4.5, "Isle of Man"}},
        {138, {41.9, 12.5, "Vatican"}}, {139, {12.8, 45.0, "S.Yemen"}}, {140, {-90.0, 0.0, "Antarctica"}},
        {141, {46.8, -56.2, "St.Pierre"}}, {142, {-29.5, 28.2, "Lesotho"}}, {143, {13.9, -60.9, "St.Lucia"}},
        {144, {-27.1, -109.4, "Easter Is"}}, {145, {-0.7, -90.5, "Galapagos"}}, {146, {36.7, 3.1, "Algeria"}},
        {147, {36.8, 10.2, "Tunisia"}}, {148, {-7.9, -14.4, "Ascension Is"}}, {149, {10.6, 72.6, "Laccadives"}},
        {150, {26.0, 50.6, "Bahrain"}}, {151, {33.3, 44.4, "Iraq"}}, {152, {3.2, 73.2, "Maldives"}},
        {153, {13.8, 100.5, "Thailand"}}, {154, {35.7, 51.4, "Iran"}}, {155, {25.0, 121.5, "Taiwan"}},
        {156, {3.9, 11.5, "Cameroon"}}, {157, {16.7, -62.2, "Montserrat"}}, {158, {10.7, -61.5, "Trinidad"}},
        {159, {2.0, 45.3, "Somalia"}}, {160, {15.6, 32.5, "Sudan"}}, {161, {52.2, 21.0, "Poland"}},
        {162, {-4.3, 15.3, "Zaire"}}, {163, {52.3, -3.8, "Wales"}}, {164, {8.0, 1.2, "Togo"}},
        {165, {39.2, 9.1, "Sardinia"}}, {166, {18.0, -63.1, "Sint Maarten"}}, {167, {49.2, -2.1, "Jersey"}},
        {168, {-20.3, 57.6, "Mauritius"}}, {169, {49.5, -2.6, "Guernsey"}}, {170, {12.4, -1.5, "Burkina Faso"}},
        {171, {78.2, 15.6, "Svalbard"}}, {172, {-21.3, 165.5, "New Caledonia"}}, {173, {-21.1, 55.5, "Reunion"}},
        {174, {1.4, 32.3, "Uganda"}}, {175, {15.5, 18.7, "Chad"}}, {176, {6.6, 20.5, "C.African Rep"}},
        {177, {7.9, 80.7, "Sri Lanka"}}, {178, {42.7, 25.5, "Bulgaria"}}, {179, {50.1, 14.4, "Czech Rep"}},
        {180, {23.6, 58.6, "Oman"}}, {181, {34.8, 38.9, "Syria"}}, {182, {11.0, -15.2, "Guinea"}},
        {183, {9.3, 2.3, "Benin"}}, {184, {-3.4, 29.9, "Burundi"}}, {185, {-11.6, 43.3, "Comoros"}},
        {186, {11.8, 42.6, "Djibouti"}}, {187, {-1.3, 36.8, "Kenya"}}, {188, {-19.0, 46.9, "Madagascar"}},
        {189, {-12.8, 45.2, "Mayotte"}}, {190, {-4.7, 55.5, "Seychelles"}}, {191, {-26.5, 31.5, "Swaziland"}},
        {192, {5.5, -87.1, "Cocos Is"}}, {193, {-12.2, 96.8, "Cocos-Keeling"}},
        {194, {15.3, -61.4, "Dominica"}}, {195, {12.1, -61.7, "Grenada"}}, {196, {16.3, -61.5, "Guadeloupe"}},
        {197, {-15.4, 166.9, "Vanuatu"}}, {198, {-51.7, -57.9, "Falklands"}}, {199, {1.5, 10.3, "Eq.Guinea"}},
        {200, {-62.0, -58.0, "S.Shetland"}}, {201, {-17.7, -149.4, "Fr.Polynesia"}},
        {202, {27.5, 90.4, "Bhutan"}}, {203, {39.9, 116.4, "China"}}, {204, {-18.7, 35.5, "Mozambique"}},
        {205, {14.9, -23.5, "Cape Verde"}}, {206, {9.0, 38.7, "Ethiopia"}}, {207, {18.1, -63.1, "St.Martin"}},
        {208, {-11.5, 47.3, "Glorieuses"}}, {209, {-17.1, 42.7, "Juan de Nova"}},
        {210, {-13.3, -176.2, "Wallis & Futuna"}}, {211, {71.0, -8.3, "Jan Mayen"}},
        {212, {60.2, 20.0, "Aland Is"}}, {213, {60.3, 19.1, "Market Reef"}},
        {214, {-4.3, 15.3, "Congo"}}, {215, {-0.7, 11.8, "Gabon"}}, {216, {17.6, -4.0, "Mali"}},
        {217, {-10.5, 105.7, "Christmas Is"}}, {218, {17.3, -88.5, "Belize"}}, {219, {18.2, -63.1, "Anguilla"}},
        {220, {13.3, -61.2, "St.Vincent"}}, {221, {-60.6, -45.6, "S.Orkney"}},
        {222, {-57.8, -26.6, "S.Sandwich"}}, {223, {-13.8, -172.0, "W.Samoa"}},
        {224, {1.4, 173.0, "W.Kiribati"}}, {225, {4.9, 114.9, "Brunei"}}, {226, {-13.2, 33.8, "Malawi"}},
        {227, {-1.9, 29.9, "Rwanda"}}, {228, {-7.3, 72.4, "Chagos"}}, {229, {-53.1, 73.5, "Heard Is"}},
        {230, {6.9, 158.2, "Micronesia"}}, {231, {0.9, -29.3, "St.Peter Rocks"}},
        {232, {12.5, -70.0, "Aruba"}}, {233, {44.4, 26.1, "Romania"}}, {234, {33.9, 67.7, "Afghanistan"}},
        {235, {46.2, 6.1, "ITU Geneva"}}, {236, {23.7, 90.4, "Bangladesh"}}, {237, {16.8, 96.2, "Myanmar"}},
        {238, {11.6, 104.9, "Cambodia"}}, {239, {17.9, 102.6, "Laos"}}, {240, {22.2, 113.5, "Macao"}},
        {241, {10.7, 114.8, "Spratly Is"}}, {242, {16.0, 108.0, "Vietnam"}},
        {243, {-10.5, 56.6, "Agalega"}}, {244, {1.4, 5.6, "Annobon"}}, {245, {13.5, 2.1, "Niger"}},
        {246, {0.2, 6.6, "Sao Tome"}}, {247, {18.4, -75.0, "Navassa"}}, {248, {21.5, -71.2, "Turks & Caicos"}},
    };
    return table;
}

/// Single-digit CB11M country codes (1-9) collide with 2-char ham
/// prefixes that start with the same digit - unresolvable from the
/// callsign string alone, so the caller must decide when to check this
/// table first (band == "11M") vs. as a fallback - see LookupCountry's
/// own remarks.
std::optional<std::tuple<double, double, std::string>> CbLookup(const std::string& call) {
    size_t i = 0;
    while (i < call.size() && std::isdigit(static_cast<unsigned char>(call[i]))) i++;
    if (i == 0) return std::nullopt;
    try {
        int code = std::stoi(call.substr(0, i));
        auto it = Cb11m().find(code);
        if (it != Cb11m().end()) return it->second;
    } catch (const std::exception&) {
        // Overflow (very long digit run) - no valid CB code that long, so treat a failed integer parse as no match rather than propagating further.
    }
    return std::nullopt;
}

std::string StripPortablePrefix(const std::string& call) {
    std::string upper = ToUpper(call);
    auto slash = upper.find('/');
    return slash == std::string::npos ? upper : upper.substr(0, slash);
}

bool StartsWith(const std::string& s, const std::string& prefix) {
    return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}

} // namespace

std::optional<std::string> LookupCountry(const std::string& call, const std::optional<std::string>& band) {
    if (call.empty()) return std::nullopt;
    std::string c = StripPortablePrefix(call);
    bool is11m = band.has_value() && *band == "11M";

    if (is11m) {
        if (auto cb = CbLookup(c)) return std::get<2>(*cb);
    }
    for (const auto& k : KeysSortedByLengthDesc()) {
        if (StartsWith(c, k)) return CallPrefixNames().at(k);
    }
    if (!is11m) return std::nullopt;
    auto fallback = CbLookup(c);
    return fallback ? std::optional<std::string>(std::get<2>(*fallback)) : std::nullopt;
}

std::optional<std::pair<double, double>> LookupLatLon(const std::string& call, const std::optional<std::string>& band) {
    if (call.empty()) return std::nullopt;
    std::string c = StripPortablePrefix(call);
    bool is11m = band.has_value() && *band == "11M";

    if (is11m) {
        if (auto cb = CbLookup(c)) return std::make_pair(std::get<0>(*cb), std::get<1>(*cb));
    }
    for (const auto& k : KeysSortedByLengthDesc()) {
        if (StartsWith(c, k)) {
            auto it = CallPrefixes().find(k);
            if (it != CallPrefixes().end()) return it->second;
        }
    }
    if (!is11m) return std::nullopt;
    auto fallback = CbLookup(c);
    return fallback ? std::optional<std::pair<double, double>>(std::make_pair(std::get<0>(*fallback), std::get<1>(*fallback))) : std::nullopt;
}

std::vector<std::string> ListEntities(const std::string& band) {
    if (band != "11M") return {};
    // Cb11m maps many numeric codes to a few distinct country names
    // (e.g. multiple special-event codes can share a country) - dedupe
    // via std::set before returning, same as ListHamEntities below.
    std::set<std::string> unique;
    for (const auto& [code, entry] : Cb11m()) unique.insert(std::get<2>(entry));
    return std::vector<std::string>(unique.begin(), unique.end());
}

std::vector<std::string> ListHamEntities() {
    // CallPrefixNames maps many prefixes to a few distinct country names
    // (e.g. "DL"/"DA"/"DK"/... all -> "Germany") - dedupe via std::set.
    std::set<std::string> unique;
    for (const auto& [prefix, name] : CallPrefixNames()) unique.insert(name);
    return std::vector<std::string>(unique.begin(), unique.end());
}

std::optional<std::string> CountryNameToIso2(const std::string& countryName) {
    // Union of every distinct name string CallPrefixNames() and Cb11m()
    // return (see CountryNameToIso2's own header remarks) - built by
    // extracting both tables' unique name sets directly and mapping each
    // to its real ISO 3166-1 alpha-2 code, collapsing sub-national/
    // historical/territory names to their sovereign parent where no
    // separate code exists. A handful of disputed entries (Spratly Is)
    // are deliberately absent - std::nullopt, not a guess.
    static const std::unordered_map<std::string, std::string> table = {
        {"Afghanistan", "AF"}, {"Agalega", "MU"}, {"Aland Islands", "AX"}, {"Aland Is", "AX"},
        {"Alaska", "US"}, {"Albania", "AL"}, {"Algeria", "DZ"}, {"American Samoa", "US"}, {"Am.Samoa", "US"},
        {"Amsterdam Is", "TF"}, {"Andorra", "AD"}, {"Angola", "AO"}, {"Anguilla", "AI"},
        {"Annobon", "GQ"}, {"Antarctica", "AQ"}, {"Antigua & Barbuda", "AG"}, {"Antigua", "AG"},
        {"Argentina", "AR"}, {"Armenia", "AM"}, {"Aruba", "AW"}, {"Ascension Is", "SH"},
        {"Asiatic Russia", "RU"}, {"Australia", "AU"}, {"Austria", "AT"}, {"Azerbaijan", "AZ"},
        {"Azores", "PT"}, {"Bahamas", "BS"}, {"Bahrain", "BH"}, {"Balearic Islands", "ES"}, {"Balearic Is", "ES"},
        {"Bangladesh", "BD"}, {"Barbados", "BB"}, {"Belarus", "BY"}, {"Belgium", "BE"}, {"Belize", "BZ"},
        {"Benin", "BJ"}, {"Bermuda", "BM"}, {"Bhutan", "BT"}, {"Bolivia", "BO"},
        {"Bosnia & Herzegovina", "BA"}, {"Botswana", "BW"}, {"Brazil", "BR"},
        {"British Virgin Islands", "VG"}, {"Brit.Virgin Is", "VG"}, {"Brunei", "BN"}, {"Bulgaria", "BG"},
        {"Burkina Faso", "BF"}, {"Burundi", "BI"}, {"C.African Rep", "CF"}, {"Cambodia", "KH"},
        {"Cameroon", "CM"}, {"Canada", "CA"}, {"Canary Islands", "ES"}, {"Canary Is", "ES"},
        {"Cape Verde", "CV"}, {"Cayman Islands", "KY"}, {"Cayman Is", "KY"},
        {"Ceuta & Melilla", "ES"}, {"Ceuta", "ES"}, {"Chad", "TD"}, {"Chagos", "IO"},
        {"Chile", "CL"}, {"Chilean Antarctica", "CL"}, {"China", "CN"}, {"Christmas Is", "CX"},
        {"Cocos Is", "CC"}, {"Cocos-Keeling", "CC"}, {"Colombia", "CO"}, {"Comoros", "KM"},
        {"Congo", "CG"}, {"Cook Islands", "CK"}, {"Corsica", "FR"}, {"Costa Rica", "CR"},
        {"Crete", "GR"}, {"Croatia", "HR"}, {"Cuba", "CU"}, {"Cyprus", "CY"},
        {"Czech Republic", "CZ"}, {"Czech Rep", "CZ"}, {"DR Congo", "CD"}, {"Denmark", "DK"},
        {"Djibouti", "DJ"}, {"Dodecanese", "GR"}, {"Dominica", "DM"},
        {"Dominican Republic", "DO"}, {"Dominican Rep", "DO"}, {"E.Germany", "DE"}, {"East Malaysia", "MY"},
        {"E.Malaysia", "MY"}, {"Easter Is", "CL"}, {"Ecuador", "EC"}, {"Egypt", "EG"},
        {"El Salvador", "SV"}, {"England", "GB"}, {"Eq.Guinea", "GQ"}, {"Estonia", "EE"},
        {"Ethiopia", "ET"}, {"European Russia", "RU"}, {"Falkland Islands", "FK"}, {"Falklands", "FK"},
        {"Faroe Islands", "FO"}, {"Faroe Is", "FO"}, {"Fiji", "FJ"}, {"Finland", "FI"}, {"France", "FR"},
        {"French Antarctic Territories", "TF"}, {"French Guiana", "GF"}, {"French Guyana", "GF"},
        {"French Polynesia", "PF"}, {"Fr.Polynesia", "PF"}, {"Gabon", "GA"}, {"Galapagos", "EC"},
        {"Gambia", "GM"}, {"Georgia", "GE"}, {"Germany", "DE"}, {"Ghana", "GH"}, {"Gibraltar", "GI"},
        {"Glorieuses", "TF"}, {"Greece", "GR"}, {"Greenland", "GL"}, {"Grenada", "GD"},
        {"Guadeloupe", "GP"}, {"Guam", "GU"}, {"Guantanamo", "US"}, {"Guatemala", "GT"},
        {"Guernsey", "GG"}, {"Guinea", "GN"}, {"Guyana", "GY"}, {"Haiti", "HT"}, {"Hawaii", "US"},
        {"Heard Is", "HM"}, {"Honduras", "HN"}, {"Hong Kong", "HK"}, {"Hungary", "HU"},
        {"ITU Geneva", "CH"}, {"Iceland", "IS"}, {"India", "IN"}, {"Indonesia", "ID"},
        {"Iran", "IR"}, {"Iraq", "IQ"}, {"Ireland", "IE"}, {"Isle of Man", "IM"}, {"Israel", "IL"},
        {"Italy", "IT"}, {"Ivory Coast", "CI"}, {"Jamaica", "JM"}, {"Jan Mayen", "NO"},
        {"Japan", "JP"}, {"Jersey", "JE"}, {"Jordan", "JO"}, {"Juan de Nova", "TF"},
        {"Kazakhstan", "KZ"}, {"Kenya", "KE"}, {"Kiribati", "KI"}, {"W.Kiribati", "KI"},
        {"Kuwait", "KW"}, {"Kyrgyzstan", "KG"}, {"Laccadives", "IN"}, {"Laos", "LA"}, {"Latvia", "LV"},
        {"Lebanon", "LB"}, {"Lesotho", "LS"}, {"Liberia", "LR"}, {"Libya", "LY"},
        {"Liechtenstein", "LI"}, {"Lithuania", "LT"}, {"Luxembourg", "LU"}, {"Macao", "MO"},
        {"Macquarie Is", "AU"}, {"Madagascar", "MG"}, {"Madeira", "PT"}, {"Malawi", "MW"},
        {"Maldives", "MV"}, {"Mali", "ML"}, {"Malta", "MT"}, {"Mariana Islands", "MP"}, {"N.Marianas", "MP"},
        {"Market Reef", "FI"}, {"Marshall Islands", "MH"}, {"Marshall Is", "MH"}, {"Martinique", "MQ"},
        {"Mauritania", "MR"}, {"Mauritius", "MU"}, {"Mayotte", "YT"}, {"Mexico", "MX"},
        {"Micronesia", "FM"}, {"Midway Is", "US"}, {"Moldova", "MD"}, {"Monaco", "MC"},
        {"Mongolia", "MN"}, {"Montenegro", "ME"}, {"Montserrat", "MS"}, {"Morocco", "MA"},
        {"Mozambique", "MZ"}, {"Myanmar", "MM"}, {"Namibia", "NA"}, {"Navassa", "US"},
        {"Neth.Antilles", "NL"}, {"Nepal", "NP"}, {"Netherlands", "NL"}, {"New Caledonia", "NC"},
        {"New Zealand", "NZ"}, {"Nicaragua", "NI"}, {"Niger", "NE"}, {"Nigeria", "NG"},
        {"Norfolk Is", "NF"}, {"North Korea", "KP"}, {"North Macedonia", "MK"},
        {"Northern Ireland", "GB"}, {"N.Ireland", "GB"}, {"Norway", "NO"}, {"Oman", "OM"},
        {"Pakistan", "PK"}, {"Palau", "PW"}, {"Panama", "PA"}, {"Papua New Guinea", "PG"}, {"Papua NG", "PG"},
        {"Paraguay", "PY"}, {"Peru", "PE"}, {"Philippines", "PH"}, {"Poland", "PL"},
        {"Portugal", "PT"}, {"Puerto Rico", "US"}, {"Qatar", "QA"}, {"Reunion", "RE"},
        {"Romania", "RO"}, {"Russia", "RU"}, {"Rwanda", "RW"}, {"S.Orkney", "GB"},
        {"S.Sandwich", "GS"}, {"S.Shetland", "AQ"}, {"S.Yemen", "YE"}, {"Samoa", "WS"}, {"W.Samoa", "WS"},
        {"San Andres Is", "CO"}, {"San Marino", "SM"}, {"Sao Tome", "ST"}, {"Sardinia", "IT"},
        {"Saudi Arabia", "SA"}, {"Scotland", "GB"}, {"Senegal", "SN"}, {"Serbia", "RS"},
        {"Seychelles", "SC"}, {"Sierra Leone", "SL"}, {"Singapore", "SG"}, {"Sint Maarten", "SX"},
        {"Slovakia", "SK"}, {"Slovenia", "SI"}, {"Solomon Islands", "SB"}, {"Solomon Is", "SB"},
        {"Somalia", "SO"}, {"South Africa", "ZA"}, {"South Korea", "KR"}, {"South Sudan", "SS"},
        {"Spain", "ES"}, {"Sri Lanka", "LK"}, {"St Kitts & Nevis", "KN"}, {"St Lucia", "LC"}, {"St.Lucia", "LC"},
        {"St Vincent", "VC"}, {"St.Vincent", "VC"}, {"St.Helena", "SH"}, {"St.Martin", "MF"},
        {"St.Peter Rocks", "BR"}, {"St.Pierre", "PM"}, {"Sudan", "SD"}, {"Suriname", "SR"},
        {"Svalbard", "SJ"}, {"Swaziland", "SZ"}, {"Sweden", "SE"}, {"Switzerland", "CH"},
        {"Syria", "SY"}, {"Taiwan", "TW"}, {"Tajikistan", "TJ"}, {"Tanzania", "TZ"},
        {"Thailand", "TH"}, {"Togo", "TG"}, {"Tonga", "TO"}, {"Trinidad & Tobago", "TT"}, {"Trinidad", "TT"},
        {"Tunisia", "TN"}, {"Turkey", "TR"}, {"Turkmenistan", "TM"}, {"Turks & Caicos", "TC"},
        {"Tuvalu", "TV"}, {"US Virgin Islands", "US"}, {"Virgin Is", "US"}, {"USA", "US"},
        {"Uganda", "UG"}, {"Ukraine", "UA"}, {"United Arab Emirates", "AE"}, {"UAE", "AE"},
        {"Uruguay", "UY"}, {"Vanuatu", "VU"}, {"Vatican City", "VA"}, {"Vatican", "VA"},
        {"Venezuela", "VE"}, {"Vietnam", "VN"}, {"Wake Island", "US"}, {"Wales", "GB"},
        {"Wallis & Futuna", "WF"}, {"West Malaysia", "MY"}, {"W.Malaysia", "MY"}, {"Yemen", "YE"},
        {"Zaire", "CD"}, {"Zambia", "ZM"}, {"Zimbabwe", "ZW"},
    };
    auto it = table.find(countryName);
    if (it == table.end()) return std::nullopt;
    return it->second;
}

} // namespace hl2::logbook
