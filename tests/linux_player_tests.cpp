#include <catch2/catch_test_macros.hpp>

#include "hl2/audio/wasapi_capture.hpp"
#include "hl2/audio/wasapi_player.hpp"

#include <atomic>
#include <chrono>
#include <memory>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

// Silence only. Passes without checking anything where there is no sound system.
TEST_CASE("The Linux player and microphone start, run and stop", "[.linuxsound]") {
    std::unique_ptr<hl2::audio::WasapiPlayer> player;
    std::unique_ptr<hl2::audio::WasapiCapture> capture;
    std::atomic<int> blocks{0};
    try {
        player = std::make_unique<hl2::audio::WasapiPlayer>(48000, std::string(), false, 1, 100);
        capture = std::make_unique<hl2::audio::WasapiCapture>(48000, 480, [&](std::span<const float>) { ++blocks; });
    } catch (const std::exception&) {
        return;
    }
    player->Enqueue(std::vector<float>(48000, 0.0f));
    std::this_thread::sleep_for(1500ms);
    CHECK(blocks.load() > 50);
    const auto before = std::chrono::steady_clock::now();
    capture.reset();
    player.reset();
    CHECK(std::chrono::steady_clock::now() - before < 1s);
}
