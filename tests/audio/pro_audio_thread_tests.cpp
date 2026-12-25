#include <catch2/catch_test_macros.hpp>

#include <thread>

#include "hl2/audio/pro_audio_thread.hpp"

using hl2::audio::ProAudioThread;

TEST_CASE("The multimedia scheduler helper can be made and dropped on a thread, with either task", "[audio]") {
    std::thread worker([] {
        const ProAudioThread proAudio;                  // "Pro Audio"
        const ProAudioThread audio(L"Audio");           // the gentler task for the radio receive threads
        (void)proAudio.Active();
        (void)audio.Active();
    });
    worker.join();
    SUCCEED();
}

TEST_CASE("The multimedia scheduler helper does nothing for a task name Windows does not have", "[audio]") {
    bool active = true;
    std::thread worker([&active] {
        const ProAudioThread unknown(L"No Such Task Name");
        active = unknown.Active();
    });
    worker.join();
    CHECK_FALSE(active);
}
