#include <catch2/catch_test_macros.hpp>

#include "place_lookup.hpp"

using hl2::gui::PlaceList;

TEST_CASE("A grid square is described by a town and its country", "[places]") {
    const PlaceList list("Leeds\t53.796\t-1.548\tGB\t500000\nOtley\t53.906\t-1.694\tGB\t15000\nSuva\t-18.142\t178.441\tFJ\t80000\n");
    CHECK(list.Describe(53.90, -1.70, false) == "Otley, United Kingdom");   // the nearest
    CHECK(list.Describe(53.50, -1.00, true) == "~Leeds, United Kingdom");   // the largest in the square
    CHECK(list.Describe(-18.0, -179.9, false) == "Suva, Fiji");             // across the date line
    CHECK(list.Describe(30.0, -40.0, false).isEmpty());                     // mid-Atlantic
}

TEST_CASE("Looking up the same grid square again gives the same answer", "[places]") {
    // Answers are remembered after the first lookup; asking again, with stray spaces, must not change them. A bad grid stays empty.
    const QString first = hl2::gui::PlaceForGrid("IO82");
    CHECK(hl2::gui::PlaceForGrid("IO82") == first);
    CHECK(hl2::gui::PlaceForGrid("  IO82 ") == first);
    CHECK(hl2::gui::PlaceForGrid("not a grid").isEmpty());
    CHECK(hl2::gui::PlaceForGrid("not a grid").isEmpty());
}
