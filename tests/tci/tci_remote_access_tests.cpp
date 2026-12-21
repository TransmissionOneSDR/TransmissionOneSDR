#include <catch2/catch_test_macros.hpp>

#include "hl2/tci/tci_remote_access.hpp"

using namespace hl2::tci;

TEST_CASE("The capability line the CT dial reads", "[tci][access]") {
    CHECK(FormatDialCapabilities(true) == "nn_caps:1,controls=1,settings=0,hardware=1,transmit=0;");
    CHECK(FormatDialCapabilities(false) == "nn_caps:1,controls=1,settings=0,hardware=0,transmit=0;");
}

TEST_CASE("Free text is cleaned before it goes on the wire", "[tci][access]") {
    CHECK(SanitizeWireText("  My CQ (SHACK-PC)  ", 40) == "My CQ (SHACK-PC)");
    CHECK(SanitizeWireText("a;b,c:d", 40) == "abcd");
    CHECK(SanitizeWireText("tab\there\nnew", 40) == "tabherenew");
    CHECK(SanitizeWireText("   ", 40).empty());
    CHECK(SanitizeWireText("", 40).empty());
    CHECK(SanitizeWireText(std::string(100, 'x'), 40).size() == 40);
}

TEST_CASE("Only tuning and receiver commands are control commands; transmit and streams are not", "[tci][access]") {
    for (const char* name : {"vfo", "dds", "modulation", "agc_mode", "rit_enable", "split_enable", "sql_level", "rx_volume", "rx_nb_enable_ex",
                             "rx_nr_enable", "rx_anf_enable", "rx_filter_width_ex", "drive", "rx_step_att_ex"}) {
        CHECK(IsControlCommand(name));
    }
    for (const char* name : {"trx", "tune", "iq_start", "iq_stop", "audio_start", "iq_samplerate", "rx_sensors_enable", "ready", ""}) {
        CHECK_FALSE(IsControlCommand(name));
    }
}
