#include "receiver_list.hpp"

#include <catch2/catch_test_macros.hpp>

using hl2::gui::ParseReceiverList;

TEST_CASE("The public receiver list keeps what can be played", "[receivers]") {
    const auto list = ParseReceiverList(R"([
        {"name":"Quiet","hostname":"a.example.org","port":80,"software":"UberSDR","users":1,"max_users":10},
        {"name":"Other kind","hostname":"b.example.org","port":80,"software":"PhantomSDR+","users":99},
        {"name":"Busy\n one","hostname":"c.example.org","port":8080,"software":"UberSDR","users":7,"location_country":"Spain"},
        {"name":"Bad host","hostname":"evil.org/path?x","software":"UberSDR"},
        {"name":"A kiwi","hostname":"d.example.org","port":8074,"software":"KiwiSDR"}
    ])");
    REQUIRE(list.size() == 3);
    CHECK(list[0].name == "Busy one");
    CHECK(list[0].address == "c.example.org:8073");
    CHECK(list[0].country == "Spain");
    CHECK(list[2].address == "d.example.org:8074");
    CHECK(ParseReceiverList("not json").isEmpty());
}
