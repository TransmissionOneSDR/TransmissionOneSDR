// A pretend receiver behind the real helper server, for testing the program's side of the RX-888 and RTL-SDR helpers.
#include <atomic>
#include <chrono>
#include <thread>

#include "server.hpp"

int wmain(int, wchar_t**) {
    std::thread thread;
    std::atomic<bool> running{false};
    std::atomic<std::uint32_t> first{0}, second{0};
    t1helper::Radio radio;
    radio.open = [](std::string*, std::string* details) { *details = "3"; return true; };
    radio.onOverload = [](std::function<void(bool)>) {};
    radio.stop = [&] {
        running = false;
        if (thread.joinable()) thread.join();
    };
    // Each sample's I is the receiver's number plus a half; Q is its frequency in MHz.
    radio.start = [&](int count, std::function<void(const t1helper::Radio::Batch&)> deliver, std::string*) {
        running = true;
        thread = std::thread([&, count, deliver = std::move(deliver)] {
            while (running) {
                t1helper::Radio::Batch batch(static_cast<std::size_t>(count));
                for (int r = 0; r < count; ++r)
                    batch[static_cast<std::size_t>(r)].assign(256, {static_cast<float>(r) + 0.5f, static_cast<float>(r ? second : first) / 1.0e6f});
                deliver(batch);
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
        });
        return true;
    };
    radio.frequency = [&](int r, std::uint32_t hz) { (r ? second : first) = hz; };
    radio.attenuation = [](int) {};
    return t1helper::Serve(radio);
}
