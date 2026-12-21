#include <catch2/catch_test_macros.hpp>

#include "whats_new.hpp"

using namespace hl2::gui;

TEST_CASE("What's new is shown only for notes not yet seen", "[gui]") {
    CHECK_FALSE(WhatsNewSince(0, /*firstRunCompleted=*/false, 3).has_value());   // fresh install
    CHECK(WhatsNewSince(0, true, 3) == 0);                                        // upgraded from a build without this feature
    CHECK(WhatsNewSince(1, true, 3) == 1);
    CHECK_FALSE(WhatsNewSince(3, true, 3).has_value());                           // already seen
    CHECK_FALSE(WhatsNewSince(5, true, 3).has_value());
    CHECK_FALSE(WhatsNewSince(0, true, 0).has_value());                           // nothing to tell
}

TEST_CASE("What's new text lists newer entries only and the built-in history is valid", "[gui]") {
    CHECK(LatestWhatsNewRevision() >= 1);
    CHECK(WhatsNewHtml(0).contains("<li>"));
    CHECK_FALSE(WhatsNewHtml(LatestWhatsNewRevision()).contains("<li>"));
}
