#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// Text to Morse key timing for CW transmit, 2026-10-20. Our own implementation from the standard Morse timing rules (a dot is 1 unit,
// a dash 3, the gap inside a character 1, between characters 3, between words 7; the unit is 1.2 / WPM seconds - the PARIS standard).
// Prosigns are written in angle brackets, for example <AR> or <SK>. Characters Morse has no code for are skipped.
// Pure and Qt-free: the radio's transmit path pulls one key flag per output sample with NextKeys.
namespace hl2::cw {

class MorseKeyer {
public:
    /// Weight 50 is the standard 1:3 dot-to-gap ratio; higher makes the key-down time longer (and the gaps shorter), lower the reverse.
    MorseKeyer(double wpm, int weight, double sampleRate = 48000.0);
    MorseKeyer() : MorseKeyer(18.0, 50) {}

    /// Replaces any text in progress. Returns false (and leaves the keyer empty) when the text holds nothing sendable.
    bool Load(const std::string& text, double leadInSeconds = 0.0);

    /// Writes `count` key flags (1 = key down) and advances; after the last element it writes zeros.
    void NextKeys(uint8_t* out, size_t count);

    [[nodiscard]] bool Done() const { return _run >= _runs.size(); }
    [[nodiscard]] double DurationSeconds() const;
    void Clear();

    /// Dots and dashes ("-.-.") for one character or a prosign name such as "AR"; empty if there is none.
    [[nodiscard]] static std::string PatternFor(const std::string& token);

private:
    struct Run {
        bool on;
        size_t samples;
    };
    double _rate;
    double _unitSamples;
    int _weight;
    std::vector<Run> _runs;
    size_t _run = 0;
    size_t _into = 0;
    size_t _total = 0;
};

} // namespace hl2::cw
