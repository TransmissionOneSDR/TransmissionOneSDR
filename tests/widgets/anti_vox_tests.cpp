// Anti-VOX (2026-11-29): the speaker raises what the microphone must reach; off at 0; and it can only make VOX harder to key.
#include <cmath>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "anti_vox.hpp"

using namespace hl2::gui;

TEST_CASE("Anti-VOX raises the level the microphone must reach while the speaker sounds", "[antivox]") {
    CHECK(VoxHearsVoice(0.08f, 0.05f, 0.0f, 2.0f));          // quiet speaker: as before
    CHECK_FALSE(VoxHearsVoice(0.08f, 0.05f, 0.1f, 2.0f));    // the speaker's own sound is not a voice
    CHECK(VoxHearsVoice(0.30f, 0.05f, 0.1f, 2.0f));          // speaking up over it is
    CHECK(VoxHearsVoice(0.08f, 0.05f, 0.9f, 0.0f));          // off: the speaker makes no difference
    CHECK_FALSE(VoxHearsVoice(0.04f, 0.05f, 0.0f, 0.0f));
}

TEST_CASE("Anti-VOX never lets VOX key where it would not have without it", "[antivox]") {
    for (const float mic : {0.0f, 0.03f, 0.06f, 0.5f, 1.0f}) {
        for (const float speaker : {-1.0f, 0.0f, 0.2f, 1.0f}) {
            for (const float figure : {-3.0f, 0.0f, 0.5f, 5.0f}) {
                if (VoxHearsVoice(mic, 0.05f, speaker, figure)) CHECK(mic > 0.05f);
            }
        }
    }
}

TEST_CASE("Speaker level follows the volume, holds briefly, falls away and then is silence", "[antivox]") {
    SpeakerLevel level;
    CHECK(level.At(1000) == 0.0f);
    const std::vector<float> loud(480, 0.5f);
    level.Push(loud, 0.4f, 1000);
    CHECK(std::abs(level.At(1000) - 0.2f) < 1e-4f);
    CHECK(level.At(1100) > 0.12f);                 // still on its way to the microphone
    CHECK(level.At(1600) < 0.03f);
    CHECK(level.At(2000) == 0.0f);                 // nothing sent for a long while (as when transmitting)
    level.Push(loud, 1.0f, 3000);
    level.Push(std::vector<float>(480, 0.0f), 1.0f, 3050);
    CHECK(level.At(3050) > 0.35f);                 // a quiet block right after does not drop it at once
    level.Push({}, 1.0f, 3100);                    // nothing: no change
    CHECK(level.At(3100) > 0.3f);
}
