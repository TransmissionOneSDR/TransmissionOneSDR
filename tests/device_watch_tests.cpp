#include <catch2/catch_test_macros.hpp>

#include "linux/device_watch.hpp"

TEST_CASE("Only chosen devices that are not present are reported", "[devicewatch]") {
    const QSet<QString> present{"sink.a", "source.b"};
    CHECK(hl2::gui::MissingDevices({"", "sink.a", "source.b"}, present).isEmpty());
    CHECK(hl2::gui::MissingDevices({"sink.gone", "sink.gone", "source.b"}, present) == QStringList{"sink.gone"});
}
