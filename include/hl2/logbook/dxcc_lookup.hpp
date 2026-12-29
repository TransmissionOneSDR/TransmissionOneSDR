#pragma once

#include <optional>
#include <string>
#include <utility>
#include <vector>

// Logbook Phase 1 (2026-08-13, the project plan) - callsign ->
// country name (and lat/lon) lookup (data pasted verbatim below, not
// re-derived/approximated). Pure static
// data, zero new dependency, zero network calls.
//
// Two tables: a curated ham-prefix table (string prefix -> country,
// longest match wins) and a separate digit-led CB/11m numeric table
// (calls like "14SD120" - the leading digits are a numeric country code,
// not a ham prefix). See LookupCountry's own remarks for why CB11M is
// checked FIRST when band == "11M" (single-digit CB codes collide with
// real 2-char ham prefixes starting with the same digit).
namespace hl2::logbook {

/// Longest-prefix-match against the curated ham table, falling back to
/// (or, for 11M, trying first) the numeric CB/11m table - returns
/// std::nullopt if nothing matches. `call` is stripped of a portable
/// suffix first ("CALL/1" -> "CALL").
[[nodiscard]] std::optional<std::string> LookupCountry(const std::string& call, const std::optional<std::string>& band);

/// Same matching algorithm as LookupCountry, returning an approximate
/// [lat, lon] instead of a country name - not used by Phase 1's GUI (no
/// map view yet, see the plan's own non-goals list) but exposed here
/// since the data table carries it and a future Stats/Maps phase
/// will want it without re-deriving this data a second time.
[[nodiscard]] std::optional<std::pair<double, double>> LookupLatLon(const std::string& call, const std::optional<std::string>& band);

/// Stats Window Phase 1 (2026-08-14) - enumerable entity-name lists for
/// DXCC Award Progress, exposing the internal static tables (previously
/// private to dxcc_lookup.cpp) that LookupCountry/LookupLatLon already
/// search. `band` == "11M" returns the distinct country names from the
/// internal CB/11m numeric table (Cb11m); any other value returns an
/// empty list (no other band has its own entity table today).
[[nodiscard]] std::vector<std::string> ListEntities(const std::string& band);

/// Distinct entity names from the internal ham DXCC prefix table
/// (CallPrefixNames).
[[nodiscard]] std::vector<std::string> ListHamEntities();

/// Spectrum spot-flag feature (2026-08-27) - maps an entity/country name,
/// AS RETURNED BY LookupCountry (either table - CallPrefixNames' ham
/// names or Cb11m's own, sometimes differently-abbreviated, 11m names),
/// to its real ISO 3166-1 alpha-2 code. A sub-national DXCC entity with
/// no code of its own (a US state, a UK home nation, an uninhabited
/// territory) maps to its real sovereign parent's code instead - there
/// is no separate flag for "Alaska" or "Scotland", so this deliberately
/// collapses to US/GB etc. rather than leaving those unmapped. A
/// handful of disputed/unclaimed entries (e.g. Spratly Is) have no
/// sensible code and return std::nullopt. NOT the same list as
/// ListEntities/ListHamEntities above - this covers the UNION of both
/// tables' distinct name strings, including every abbreviated spelling
/// variant Cb11m uses that CallPrefixNames doesn't (e.g. "Czech Rep" as
/// well as "Czech Republic").
[[nodiscard]] std::optional<std::string> CountryNameToIso2(const std::string& countryName);

} // namespace hl2::logbook
