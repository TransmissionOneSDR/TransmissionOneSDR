#pragma once

#include <cstddef>
#include <complex>
#include <deque>
#include <map>
#include <string>
#include <vector>

// RTTY and PSK31 / PSK63 transmit audio, 2026-11-03. Text in, mono float audio out (peak about 0.9), to be played in place of the
// microphone while the radio is keyed, the same way the FT8/WSPR/JTTY audio is. The tones are audio above the carrier, so the
// transmit mode must be upper sideband (or DIGU). Qt-free.
//
// The Generate functions turn a whole text into one block of audio. The Stream classes are the same modulators for typing as you go:
// Push text whenever it arrives, and Render the next stretch of audio on a timer; when nothing is queued they send the mode's idle
// (RTTY: mark tone, PSK: phase reversals), so the signal never has a gap.
namespace hl2::textmodes {

/// Baudot (ITA2) RTTY, phase-continuous FSK: `markHz` is the mark tone, the space tone is `shiftHz` higher (lower when `reverse`).
/// Idle mark leads and trails, a letters shift is sent first and every change between letters and figures, a '\n' becomes CR LF,
/// lower case is sent as upper case and characters Baudot has no code for are skipped. Each character is a start bit, five data bits
/// (least significant first) and 1.5 stop bits.
[[nodiscard]] std::vector<float> GenerateRttyAudio(const std::string& text, double markHz, double shiftHz, double baud, bool reverse,
                                                   double sampleRate);

/// BPSK31 (31.25 baud, varicode; `baud` 62.5 gives PSK63): a run of phase reversals first (idle, lets the receiver find the timing),
/// then each character's varicode followed by "00", then a short run of steady carrier. Phase changes are shaped by a raised cosine,
/// so the signal is narrow. '\n' is sent as carriage return; characters with no varicode are skipped.
[[nodiscard]] std::vector<float> GeneratePsk31Audio(const std::string& text, double carrierHz, double sampleRate, double baud = 31.25,
                                                    bool qpsk = false);

/// ITA2 code for a character: true and the code plus whether it is in the figures set; false when there is none. Space, CR and LF
/// are in both sets (`figures` is then false and the caller keeps whatever shift is current).
[[nodiscard]] bool BaudotCodeFor(char c, int& code, bool& figures);

class RttyStreamModulator {
public:
    RttyStreamModulator(double markHz, double shiftHz, double baud, bool reverse, double sampleRate);

    /// Queues text to be sent after what is already queued.
    void Push(const std::string& text);

    /// The next `samples` samples (exactly that many): the queued characters, then idle mark when the queue is empty.
    [[nodiscard]] std::vector<float> Render(std::size_t samples);

    /// Everything still queued, then 0.3 s of idle mark: the end of a transmission.
    [[nodiscard]] std::vector<float> Flush();

    /// True while queued characters have not all been sent.
    [[nodiscard]] bool Pending() const { return !_units.empty() || (_busy && _remaining > 0); }

private:
    void Emit(std::vector<float>& out);
    void Code(int code);

    double _mark, _space, _rate, _unitSamples;      // a unit is half a bit
    std::deque<int> _units;                         // line level per half bit: 1 = mark, 0 = space
    int _level = 1;
    bool _busy = false;                             // the unit being sent is a queued one, not idle
    std::size_t _remaining = 0;                     // samples left in the current unit
    double _owed = 0.0;
    double _phase = 0.0;
    bool _figures = false;
    bool _first = true;
};

class Psk31StreamModulator {
public:
    Psk31StreamModulator(double carrierHz, double sampleRate, double baud = 31.25, bool qpsk = false);

    void Push(const std::string& text);
    [[nodiscard]] std::vector<float> Render(std::size_t samples);

    /// Everything still queued, then a few reversals and a short run of steady carrier: the end of a transmission.
    [[nodiscard]] std::vector<float> Flush();

    [[nodiscard]] bool Pending() const { return !_bits.empty(); }

private:
    void Emit(std::vector<float>& out);
    void NextSymbol();

    double _carrier, _rate, _symbolSamples;
    std::deque<char> _bits;
    std::complex<double> _prev{1.0, 0.0}, _next{1.0, 0.0}; // the carrier phase of the symbol before and of this one
    bool _qpsk;
    int _shreg = 0;                                         // QPSK convolutional encoder register (5 bits)
    std::size_t _symLen = 0, _symPos = 0;
    double _owed = 0.0;
    double _phase = 0.0;
};


/// The keyboard modes built on the PSK carrier, as the Mode box numbers them: 2 PSK31, 3 PSK63, 4 PSK125, 5 PSK250, 6 PSK500, 7 QPSK31.
struct PskVariant {
    double baud;
    bool qpsk;
    const char* name;
};
[[nodiscard]] bool PskVariantOf(int modeCode, PskVariant& out);

/// The six ready-made macros (label and text) the Transmit group starts with.
[[nodiscard]] const char* DefaultMacroLabel(int index);
[[nodiscard]] const char* DefaultMacroText(int index);

/// Fills in a macro: every <NAME> (any case) is replaced from `values` (keys in upper case, e.g. "MYCALL", "THEIRCALL"); a name that
/// is not in `values` is left as it is.
[[nodiscard]] std::string ExpandMacro(const std::string& text, const std::map<std::string, std::string>& values);

} // namespace hl2::textmodes
