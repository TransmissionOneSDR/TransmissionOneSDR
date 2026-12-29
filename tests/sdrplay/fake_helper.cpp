// The real helper around a pretend receiver with a steady signal on the wanted frequency, so the program gets I = 0.5, Q = 0.
#include <atomic>
#include <chrono>
#include <cmath>
#include <numbers>
#include <thread>
#include <vector>

#include "device.hpp"
#include "fake_api.hpp"
#include "server.hpp"

namespace {
std::atomic<bool> gRunning{false};
std::thread gFeeder;
}

int main(int argc, char** argv) {
    t1sdrplay::Api api = Fake::Make();
    api.init = [](HANDLE, sdrplay_api_CallbackFnsT* fns, void* context) {
        gRunning = true;
        gFeeder = std::thread([callback = fns->StreamACbFn, context] {
            std::vector<short> i(512), q(512);   // exactly 100 cycles of the offset, so it repeats cleanly
            for (std::size_t n = 0; n < i.size(); ++n) {
                const double phase = 2.0 * std::numbers::pi * t1sdrplay::kOffsetHz * static_cast<double>(n) / 768000.0;
                i[n] = static_cast<short>(std::lround(16384.0 * std::cos(phase)));
                q[n] = static_cast<short>(std::lround(16384.0 * std::sin(phase)));
            }
            while (gRunning) {
                callback(i.data(), q.data(), nullptr, 512, 0, context);
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
        });
        return sdrplay_api_Success;
    };
    api.uninit = [](HANDLE) {
        gRunning = false;
        if (gFeeder.joinable()) gFeeder.join();
        return sdrplay_api_Success;
    };
    return t1sdrplay::RunServer(argc, argv, &api);
}
