#pragma once

#include <complex>
#include <cstddef>
#include <string>
#include <vector>

// RTTY (radioteletype, Baudot FSK) receive decoder, 2026-11-02. Our own implementation of the textbook method: the audio is mixed with
// the mark and the space tone, each is averaged over one bit time (a matched filter for a rectangular bit), and which of the two is
// stronger gives the line state. A character is five data bits after a start bit (space) and before a stop bit (mark); the start
// edge sets the timing for that character, then each bit is read near its end. Characters are ITA2 (Baudot) with the usual letters and
// figures shift. Qt-free, no allocation per sample; call Process from one thread at a time.
namespace hl2::textmodes {

class RttyDecoder {
public:
    explicit RttyDecoder(double sampleRate = 48000.0);

    /// markHz: the mark tone; the space tone is `shiftHz` higher, or lower when `reverse` is set. baud is 45.45 for amateur RTTY.
    void Configure(double markHz, double shiftHz = 170.0, double baud = 45.45, bool reverse = false);

    /// With auto-tune on, the decoder looks for the tone pair itself (two tones `shiftHz` apart, both carrying energy) every couple of
    /// seconds while it has no signal, instead of using the markHz it was given.
    void SetAutoTune(bool on) { _autoTune = on; }

    /// Feed receiver audio (mono). Decoded characters collect until TakeText.
    void Process(const float* samples, size_t count);

    /// Returns and clears the characters decoded since the last call ('\n' for a line feed; carriage returns are dropped).
    std::string TakeText();

    void Reset();

    [[nodiscard]] double MarkHz() const { return _markHz; }
    [[nodiscard]] double SnrDb() const { return _snrDb; }
    [[nodiscard]] bool SignalPresent() const { return _present; }

    /// ITA2 code (0..31) to a character in the letters or figures set; 0 for no printable character (shift codes, null, bell).
    [[nodiscard]] static char Baudot(int code, bool figures);

private:
    void Retune();
    void OnLineSample(bool mark);
    void FindTones();

    double _fs;
    double _markHz = 2125.0, _shiftHz = 170.0, _baud = 45.45;
    bool _reverse = false;
    bool _autoTune = false;

    int _window = 1056;                        // samples in one bit
    std::complex<double> _markPhase{1.0, 0.0}, _markStep;
    std::complex<double> _spacePhase{1.0, 0.0}, _spaceStep;
    std::vector<std::complex<float>> _markRing, _spaceRing;
    std::complex<double> _markSum{0.0, 0.0}, _spaceSum{0.0, 0.0};
    size_t _ringPos = 0;
    long long _sampleIndex = 0;

    double _ratio = 1.0;                       // slowly averaged strong-tone to floor ratio
    double _floor = 1e-9;                      // lower envelope of the weaker tone's energy: the noise
    double _snrDb = 0.0;
    bool _present = false;

    // Character state machine.
    bool _lineMark = true;                     // the debounced line state
    long long _markRun = 0;                    // samples the line has been mark without a break
    bool _armed = false;                       // saw a stable mark, so a fall to space is a start bit
    bool _inChar = false;
    long long _edgeSample = 0;                 // when the start edge was seen (the decision crossing)
    int _bitsRead = 0;
    int _code = 0;
    bool _figures = false;
    std::string _text;

    // Auto-tune.
    std::vector<float> _scan;
    long long _lastScanSample = 0;
    long long _lastSignalSample = 0;
    long long _lastCharSample = 0;
};

} // namespace hl2::textmodes
