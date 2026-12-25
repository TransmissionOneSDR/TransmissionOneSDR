#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <random>
#include <thread>
#include <vector>

#include "hl2/dab/dab_receiver.hpp"

TEST_CASE("DAB receiver starts on noise, finds nothing and stops", "[dab]") {
    hl2::dab::Receiver receiver;
    if (!hl2::dab::Receiver::Available()) {
        CHECK_FALSE(receiver.Start({}));
        return;
    }
    REQUIRE(receiver.Start([](const std::int16_t*, std::size_t, int) {}));
    std::mt19937 random(1);
    std::normal_distribution<float> noise(0.0f, 0.05f);
    std::vector<hl2::protocol2::IqSampleF> block(204800);
    for (auto& s : block) s = {noise(random), noise(random)};
    for (int i = 0; i < 5; ++i) {
        receiver.Push(block);
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    CHECK(receiver.Snapshot().services.empty());
    CHECK_FALSE(receiver.Select("nothing"));
    receiver.Stop();   // while it is waiting for more samples
}
