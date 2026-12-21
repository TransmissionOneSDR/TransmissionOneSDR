#include "hl2/audio/audio_devices.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace hl2::audio;

// Deliberately does NOT test WasapiPlayer/WasapiCapture themselves here -
// those open a real live audio stream on construction (see each class's
// own header remarks), which isn't something a test suite should do as a
// side effect. Enumeration opens no stream at all, so it's safe to run
// for real on whatever machine hl2_tests runs on.

TEST_CASE("ListOutputDevices runs against the real system and returns at least one active render endpoint", "[audio]") {
    auto devices = ListOutputDevices();
    REQUIRE_FALSE(devices.empty());
    for (auto& d : devices) {
        REQUIRE_FALSE(d.id.empty());
        REQUIRE_FALSE(d.name.empty());
    }
}

TEST_CASE("ListInputDevices runs against the real system without throwing", "[audio]") {
    // Not asserting non-empty here - unlike output, a dev machine could
    // genuinely have zero active microphones plugged in at test time.
    auto devices = ListInputDevices();
    for (auto& d : devices) {
        REQUIRE_FALSE(d.id.empty());
        REQUIRE_FALSE(d.name.empty());
    }
}

TEST_CASE("ListOutputDevices ids are unique", "[audio]") {
    auto devices = ListOutputDevices();
    for (size_t i = 0; i < devices.size(); i++)
        for (size_t j = i + 1; j < devices.size(); j++) REQUIRE(devices[i].id != devices[j].id);
}
