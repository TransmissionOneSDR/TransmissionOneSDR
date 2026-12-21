#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "hl2/tci/tci_command.hpp"

using namespace hl2::tci;

// Wire format verified directly against real TCI client behaviour - see
// tci_command.hpp's own remarks (lowercase keywords, ';'-terminated,
// comma-separated args).

TEST_CASE("TciCommand::Parse handles a no-arg command", "[tci]") {
    auto cmd = TciCommand::Parse("ready");
    REQUIRE(cmd.Name == "ready");
    REQUIRE(cmd.Args.empty());
}

TEST_CASE("TciCommand::Parse handles a multi-arg command and lowercases the name", "[tci]") {
    auto cmd = TciCommand::Parse("VFO:0,0,14074000");
    REQUIRE(cmd.Name == "vfo");
    REQUIRE(cmd.Args.size() == 3);
    REQUIRE(cmd.Arg(0) == "0");
    REQUIRE(cmd.Arg(1) == "0");
    REQUIRE(cmd.Arg(2) == "14074000");
    REQUIRE(cmd.ArgLong(2) == 14074000);
}

TEST_CASE("TciCommand::Parse trims whitespace around args", "[tci]") {
    auto cmd = TciCommand::Parse("modulation: 0 , usb ");
    REQUIRE(cmd.Name == "modulation");
    REQUIRE(cmd.Arg(0) == "0");
    REQUIRE(cmd.Arg(1) == "usb");
}

TEST_CASE("TciCommand::ArgBool is case-insensitive for true/false", "[tci]") {
    auto cmd = TciCommand::Parse("trx:0,True");
    REQUIRE(cmd.ArgBool(1) == true);
    auto cmd2 = TciCommand::Parse("trx:0,false");
    REQUIRE(cmd2.ArgBool(1) == false);
}

TEST_CASE("TciCommand::ArgDouble parses a fractional argument - e.g. sql_level's own dB value", "[tci]") {
    auto cmd = TciCommand::Parse("sql_level:0,-12.5");
    REQUIRE(cmd.ArgDouble(1) == Catch::Approx(-12.5));
}

TEST_CASE("TciCommand::Format produces lowercase, semicolon-terminated output - the TCI wire convention", "[tci]") {
    // Command keywords are lowercase on the wire (e.g. "vfo:0,0,14074000;"
    // not "VFO:..." - see tci_command.hpp's own remarks).
    REQUIRE(TciCommand::Format("READY") == "ready;");
    REQUIRE(TciCommand::Format("VFO", {"0", "0", "14074000"}) == "vfo:0,0,14074000;");
}

TEST_CASE("TciMessage::ParseAll splits a multi-command frame", "[tci]") {
    auto commands = TciMessage::ParseAll("protocol:Test,2.0;device:HERMESLITE;ready;");
    REQUIRE(commands.size() == 3);
    REQUIRE(commands[0].Name == "protocol");
    REQUIRE(commands[1].Name == "device");
    REQUIRE(commands[2].Name == "ready");
}

TEST_CASE("TciMessage::ParseAll ignores empty segments", "[tci]") {
    auto commands = TciMessage::ParseAll(";;ready;;");
    REQUIRE(commands.size() == 1);
    REQUIRE(commands[0].Name == "ready");
}
