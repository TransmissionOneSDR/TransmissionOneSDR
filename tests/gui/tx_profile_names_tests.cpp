#include <catch2/catch_test_macros.hpp>

#include "../../app/hl2_gui/tx_profile_names.hpp"

using namespace hl2::gui;

TEST_CASE("TX profiles: the wizard's names keep their stored form", "[gui][txprofile]") {
    CHECK(WizardTxProfileName(2700.0, 0.0, {}) == "Auto 2.7 kHz");
    CHECK(WizardTxProfileName(5000.0, -1.0, {}) == "Auto 5 kHz Rag-chew");
    CHECK(WizardTxProfileName(2400.0, 1.0, "a1b2c3") == "Auto 2.4 kHz DX [a1b2c3]");
    CHECK(TxMicTag({}).isEmpty());
    CHECK(TxMicTag("some microphone").size() == 6);
}

TEST_CASE("TX profiles: the list shows your own first, then this microphone's wizard profiles by readable name", "[gui][txprofile]") {
    const QStringList stored = {"Auto 10 kHz", "Auto 2.7 kHz DX", "Auto 2.7 kHz", "Auto 2.7 kHz Rag-chew", "Auto 3 kHz [a1b2c3]", "Contest", "Auto tune notes"};
    const auto list = BuildTxProfileList(stored, {});
    REQUIRE(list.size() == 6);   // the other microphone's is left out
    CHECK(list[0].label == "Contest");
    CHECK(list[1].label == "Auto tune notes");   // not the wizard's form, so the operator's own
    CHECK(list[2].label == "Wizard: 2.7 kHz - Rag-chew");
    CHECK(list[3].label == "Wizard: 2.7 kHz - Natural");
    CHECK(list[4].label == "Wizard: 2.7 kHz - Contest / DX");
    CHECK(list[4].name == "Auto 2.7 kHz DX");   // shown differently, stored as before
    CHECK(list[5].label == "Wizard: 10 kHz - Natural");

    const auto other = BuildTxProfileList(stored, "a1b2c3");
    REQUIRE(other.size() == 3);
    CHECK(other[2].label == "Wizard: 3 kHz - Natural");
    CHECK(other[2].name == "Auto 3 kHz [a1b2c3]");
}

TEST_CASE("TX profiles: every name the wizard can make is recognised as its own", "[gui][txprofile]") {
    for (const double widthHz : {1800.0, 2400.0, 2700.0, 3000.0, 3500.0, 4000.0, 4500.0, 5000.0, 8000.0, 10000.0, 12000.0, 15000.0, 20000.0}) {
        for (const double style : {-1.0, 0.0, 1.0}) {
            const QString name = WizardTxProfileName(widthHz, style, "0f9e8d");
            const auto list = BuildTxProfileList({name}, "0f9e8d");
            REQUIRE(list.size() == 1);
            CHECK(list[0].label.startsWith("Wizard: "));
        }
    }
}
