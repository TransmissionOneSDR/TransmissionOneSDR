// RX-only smoke test against a REAL Hermes Lite 2 on the network -
// discover, connect, receive real IQ frames, report basic stats, then
// disconnect cleanly. Deliberately NEVER calls StartTx/keys PTT - this
// tool exists to prove the protocol/DSP core against real hardware while
// staying strictly within this project's own "no unattended TX" boundary.
//
// Usage: radio_smoke_test.exe [seconds-to-run, default 5]

#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>

#include "hl2/audio/wasapi_player.hpp"
#include "hl2/protocol/metis_discovery.hpp"
#include "hl2/protocol/radio_session.hpp"
#include "hl2/wdsp/wdsp_channel.hpp"

using namespace hl2::audio;
using namespace hl2::protocol;
using namespace hl2::wdsp;

int main(int argc, char** argv) {
    int runSeconds = argc > 1 ? std::atoi(argv[1]) : 5;

    std::printf("Broadcasting Metis discovery (port %d)...\n", MetisDiscovery::DiscoveryPort);
    auto radio = MetisDiscovery::Discover(std::nullopt, std::chrono::milliseconds(3000));
    if (!radio) {
        std::printf("No radio responded within the timeout. Is the HL2 powered on and on the same subnet?\n");
        return 1;
    }

    std::printf(
        "Found radio: MAC=%s BoardId=0x%02X FirmwareVersion=0x%02X Busy=%s GatewareBuild=%s\n",
        radio->MacAddressString().c_str(), radio->BoardId, radio->FirmwareVersion,
        radio->IsBusy ? "true" : "false",
        radio->GatewareBuild ? std::to_string(*radio->GatewareBuild).c_str() : "(none)");

    if (radio->IsBusy) {
        std::printf("Radio reports busy (in use by another session) - proceeding anyway (Metis allows it), "
                     "but this may indicate another app or session already has it open.\n");
    }

    std::printf("Connecting (RX-only - this tool never keys TX/PTT)...\n");
    auto session = RadioSession::Connect(*radio);

    // WDSP RX channel, matching the buffer size/sample rate this session's
    // own default SetGeneralConfig(1, Rate48kHz) configures the radio for.
    constexpr int SampleRate = 48000;
    constexpr int BufferSize = 1024;
    RxChannel channel(/*channel=*/0, SampleRate, BufferSize);
    channel.SetMode(RxMode::Usb);

    std::printf("Opening audio output (WASAPI, default device)...\n");
    WasapiPlayer player(SampleRate);
    player.SetVolume(0.3f); // conservative default - this is real demodulated audio through real speakers
    std::printf("Playing to: %s\n", player.DeviceName().c_str());

    std::atomic<uint64_t> totalSamples{0};
    std::atomic<uint64_t> callbackCount{0};
    std::atomic<int> lastForwardPowerRaw{-1};

    // Accumulate incoming IQ samples into a buffer, feeding WDSP exactly
    // BufferSize at a time (a single incoming Metis frame carries 126
    // samples per chunk pair - not a clean multiple of 1024, so this
    // mirrors the real app's own accumulate-then-process pattern).
    std::vector<float> accumI, accumQ;
    accumI.reserve(BufferSize * 2);
    accumQ.reserve(BufferSize * 2);

    session->StartReceiving([&](const std::vector<IqSample>& samples) {
        callbackCount++;
        totalSamples += samples.size();
        for (auto& s : samples) {
            accumI.push_back(s.I);
            accumQ.push_back(s.Q);
        }
        while (accumI.size() >= static_cast<size_t>(BufferSize)) {
            IqBuffers in;
            in.I.assign(accumI.begin(), accumI.begin() + BufferSize);
            in.Q.assign(accumQ.begin(), accumQ.begin() + BufferSize);
            accumI.erase(accumI.begin(), accumI.begin() + BufferSize);
            accumQ.erase(accumQ.begin(), accumQ.begin() + BufferSize);

            auto out = channel.Process(in);
            // Post-demod, WDSP's I output channel alone is playable mono
            // audio.
            player.Enqueue(out.I);
        }
    });

    session->OnForwardPowerRawUpdated([&](int raw) { lastForwardPowerRaw = raw; });

    // Ordering matters - StartReceiving (above) BEFORE StartIq (see
    // RadioSession::StartIq's own remarks: starting IQ first can let the
    // radio's stream back up in the OS socket buffer before anything is
    // draining it).
    session->StartIq();

    std::printf("Receiving for %d second(s)...\n", runSeconds);
    for (int i = 0; i < runSeconds; i++) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        std::printf(
            "  t=%ds  callbacks=%llu  samples=%llu  S-meter(SAv)=%.1f  fwdPowerRaw=%d\n", i + 1,
            static_cast<unsigned long long>(callbackCount.load()), static_cast<unsigned long long>(totalSamples.load()),
            channel.GetMeter(RxaMeterType::SAv), lastForwardPowerRaw.load());
    }

    session->StopIq();
    session->StopReceiving();

    std::printf(
        "\nDone. Received %llu callbacks, %llu total samples over %ds.\n",
        static_cast<unsigned long long>(callbackCount.load()), static_cast<unsigned long long>(totalSamples.load()),
        runSeconds);

    if (totalSamples.load() == 0) {
        std::printf("WARNING: zero samples received - discovery/connect worked but no IQ data arrived. "
                     "Check StartIq ordering, firewall rules for port %d, and whether another session already "
                     "has the radio streaming.\n", MetisDiscovery::DiscoveryPort);
        return 2;
    }

    return 0;
}
