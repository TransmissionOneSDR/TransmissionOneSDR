#include <catch2/catch_test_macros.hpp>

#include <random>
#include <vector>

#include "hl2/sensors/decoder.hpp"

TEST_CASE("Sensor decoder runs on noise and stray bursts without inventing readings", "[sensors]") {
    if (!hl2::sensors::Decoder::Available()) SKIP("built without third_party/rtl_433");
    hl2::sensors::Decoder decoder;
    std::mt19937 random(1);
    std::uniform_real_distribution<float> noise(-0.002f, 0.002f);
    std::vector<hl2::protocol2::IqSampleF> samples(400000);
    std::vector<hl2::sensors::Reading> readings;
    for (int block = 0; block < 5; ++block) {
        for (std::size_t i = 0; i < samples.size(); ++i) {
            const float burst = (i / 1000) % 7 == 0 && i < 100000 ? 0.5f : 0.0f;
            samples[i] = {burst + noise(random), noise(random)};
        }
        decoder.Feed(samples, readings);
    }
    CHECK(readings.empty());
}
