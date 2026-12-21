#include <catch2/catch_test_macros.hpp>

#include "../../app/hl2_gui/accessibility_names.hpp"

using namespace hl2::gui;

TEST_CASE("SuggestAccessibleName prefers the catalogue text, then the tooltip, then the object name", "[accessibility]") {
    REQUIRE(SuggestAccessibleName("Turn the captions on. The received audio is recognised on this PC.", "tip", "obj", "Button") == "Turn the captions on");
    REQUIRE(SuggestAccessibleName("", "Set the tuning step. Larger steps move faster.", "obj", "Button") == "Set the tuning step");
    REQUIRE(SuggestAccessibleName("", "", "_bandCombo", "Selection list") == "Band Combo");
    REQUIRE(SuggestAccessibleName("", "", "rxVolumeSlider", "Slider") == "Rx Volume Slider");
    REQUIRE(SuggestAccessibleName("", "", "", "Button") == "Button");
}

TEST_CASE("SuggestAccessibleName keeps names short and readable", "[accessibility]") {
    const QString longText = "This is a very long explanation that goes on and on without any full stop for a great many words indeed";
    const QString name = SuggestAccessibleName(longText, "", "", "x");
    REQUIRE(name.size() <= 70);
    REQUIRE(name.startsWith("This is a very long explanation"));
    REQUIRE_FALSE(name.endsWith(' '));
    REQUIRE(SuggestAccessibleName("<b>Volume</b> of the received audio. Range 0-100.", "", "", "x") == "Volume of the received audio");
    // Made-up Qt object names are not spoken.
    REQUIRE(SuggestAccessibleName("", "", "qt_scrollarea_viewport", "Scroll area") == "Scroll area");
    REQUIRE(SuggestAccessibleName("", "", "QPushButton1", "Button") == "Button");
    REQUIRE(SuggestAccessibleName("   ", "  ", "", "Slider") == "Slider");
}
