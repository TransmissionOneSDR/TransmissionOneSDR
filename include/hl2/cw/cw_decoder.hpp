#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <vector>

// CW (Morse) decoder, 2026-10-19. Our own implementation from the textbook method: a bank of Goertzel tone detectors finds the
// strongest steady tone in the CW pitch range, its level is turned into key-down / key-up with a noise-relative threshold and
// hysteresis, and the element and gap lengths are timed against an adaptive dot length (so the speed follows the sender).
// Qt-free, no allocation per sample; call Process from one thread at a time.
namespace hl2::cw {

class CwDecoder {
public:
    explicit CwDecoder(double sampleRate = 48000.0);

    /// Feed receiver audio (mono). Decoded characters collect until TakeText.
    void Process(const float* samples, size_t count);

    /// Returns and clears the characters decoded since the last call (a space marks a word gap).
    std::string TakeText();

    /// Forget timing, pitch and any half-received character (after a retune).
    void Reset();

    [[nodiscard]] double ToneHz() const;        ///< the tone being followed, 0 until one has been found
    [[nodiscard]] double Wpm() const;           ///< current speed estimate (PARIS)
    [[nodiscard]] double SnrDb() const;         ///< tone against the noise around it
    [[nodiscard]] bool SignalPresent() const { return _present; }
    [[nodiscard]] int Elements() const { return _marks; }   ///< dots and dashes seen since the last Reset

    /// Maps dots and dashes (".-") to text; empty if it is not a Morse character.
    [[nodiscard]] static std::string Lookup(const std::string& pattern);

    /// The reverse: dots and dashes for a single character (letters in either case, digits, punctuation); empty if Morse has none.
    [[nodiscard]] static std::string PatternOf(char character);

private:
    void ProcessBlock(const float* block);
    void OnElement(bool keyDown, double ms);
    void FlushCharacter();

    static constexpr double kLowHz = 350.0;
    static constexpr double kStepHz = 25.0;
    static constexpr int kBins = 31;         // 350 .. 1100 Hz

    double _blockMs;
    int _blockSize;
    std::array<double, kBins> _coeff{};
    std::array<double, kBins> _smoothed{};   // slowly averaged power per bin, picks the tone
    std::vector<float> _pending;             // samples waiting for a full block
    int _bestBin = -1;
    int _marks = 0;                          // key-down elements seen since Reset (the speed is learnt fast at first)
    double _learnMin = 1e9;
    double _snrDb = 0.0;
    double _toneHz = 0.0;

    double _noise = 0.0;
    double _peak = 0.0;                      // recent strong-key amplitude
    bool _keyDown = false;
    bool _present = false;
    int _candidateRun = 0;                   // blocks the raw decision has disagreed with _keyDown
    double _runMs = 0.0;                     // how long the current key state has lasted
    double _dotMs = 80.0;
    bool _charFlushed = true;
    bool _wordFlushed = true;
    std::vector<double> _symbols;            // lengths (ms) of the key-down elements of the character being received; told apart when it ends
    std::string _text;
    static constexpr size_t kMaxSymbols = 16;
    static constexpr size_t kMaxPendingText = 4096;
};

} // namespace hl2::cw
