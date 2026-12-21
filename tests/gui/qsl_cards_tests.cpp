#include <catch2/catch_test_macros.hpp>

#include "qsl_cards.hpp"

using namespace hl2::gui::qsl;

TEST_CASE("QSL card names are compared without punctuation or case", "[gui][qsl]") {
    CHECK(Normalised("G4ABC/P") == "G4ABC P");
    CHECK(Normalised("g4abc_p") == "G4ABC P");
    CHECK(Normalised("  G4ABC--P.jpg ") == "G4ABC P JPG");
    CHECK(Normalised("").isEmpty());
}

TEST_CASE("A callsign finds the cards that carry it", "[gui][qsl]") {
    const QString folder = "C:/cards";
    CHECK(CardMatches(folder, "C:/cards/G4ABC.jpg", "G4ABC", true));
    CHECK(CardMatches(folder, "C:/cards/g4abc_2024-03-15.png", "G4ABC", true));
    CHECK(CardMatches(folder, "C:/cards/2024/G4ABC/front.jpg", "G4ABC", true));   // a folder named for the call
    CHECK_FALSE(CardMatches(folder, "C:/cards/G4ABCD.jpg", "G4ABC", true));        // another station
    CHECK(CardMatches(folder, "C:/cards/G4ABCD.jpg", "G4ABC", false));             // typed in the find box: any part matches
    CHECK(CardMatches(folder, "C:/cards/G4ABC-P.jpg", "g4abc/p", true));           // a slash cannot be in a file name
    CHECK_FALSE(CardMatches(folder, "C:/cards/G4ABC.jpg", "G4ABC/P", true));
    CHECK(CardMatches(folder, "C:/cards/anything.jpg", "", true));                  // nothing asked: every card
}

TEST_CASE("The station part of a callsign is the longest piece", "[gui][qsl]") {
    CHECK(BaseCall("DL1ABC/P") == "DL1ABC");
    CHECK(BaseCall("f/dl1abc") == "DL1ABC");
    CHECK(BaseCall("G4ABC") == "G4ABC");
    CHECK(BaseCall("").isEmpty());
}

TEST_CASE("The folder name above the chosen folder is not part of a card's name", "[gui][qsl]") {
    CHECK_FALSE(CardMatches("C:/G4ABC/cards", "C:/G4ABC/cards/K1XYZ.jpg", "G4ABC", false));
}

TEST_CASE("A card can carry the date of the contact", "[gui][qsl]") {
    const QString folder = "C:/cards";
    CHECK(CardMentionsDate(folder, "C:/cards/G4ABC_20240315.jpg", "20240315"));
    CHECK(CardMentionsDate(folder, "C:/cards/G4ABC_2024-03-15.jpg", "20240315"));
    CHECK(CardMentionsDate(folder, "C:/cards/G4ABC 2024_03_15.jpg", "20240315"));
    CHECK_FALSE(CardMentionsDate(folder, "C:/cards/G4ABC_20240316.jpg", "20240315"));
    CHECK_FALSE(CardMentionsDate(folder, "C:/cards/G4ABC.jpg", ""));
}
