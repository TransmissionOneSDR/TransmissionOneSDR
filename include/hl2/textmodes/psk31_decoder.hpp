#pragma once

#include <complex>
#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>

// PSK31 (BPSK at 31.25 baud, varicode text) receive decoder, 2026-11-02. Our own implementation of the textbook method: the audio is
// mixed down with the carrier and averaged to 3 kHz; the signal's amplitude dips to nothing at every phase reversal, so the dips folded
// over one symbol (96 samples) show where the symbols begin; each symbol is summed, and the phase change from the symbol before gives the
// bit (no change = 1, reversal = 0). Bits are cut into varicode characters at each "00". The carrier is followed by looking at how
// fast the phase drifts. Qt-free, no allocation per sample; call Process from one thread at a time.
namespace hl2::textmodes {

class Psk31Decoder {
public:
    explicit Psk31Decoder(double sampleRate = 48000.0);

    /// The carrier to listen to (the audio frequency of the signal's centre). Set it within a few Hz (the decoder follows a drift of up to about +-5 Hz on its own).
    void SetCarrierHz(double hz);

    /// With auto-carrier on, the decoder looks for the strongest narrow signal every few seconds while nothing is locked.
    void SetAutoCarrier(bool on) { _autoCarrier = on; }

    /// The symbol rate: 31.25 (PSK31, the default), 62.5, 125, 250 or 500. Restarts the symbol timing. Above 63 baud the signal is too wide to
    /// search for, so auto-carrier is ignored.
    void SetBaud(double baud);
    void SetFast(bool psk63) { SetBaud(psk63 ? 62.5 : 31.25); }

    /// QPSK instead of BPSK: the text is convolutionally coded (K = 5, rate 1/2, the code fldigi uses) and sent as four phase shifts, 180, 90, 0
    /// and 270 degrees for the coded pairs 0 to 3. The decoder is a hard decision Viterbi decoder; its output is about 24 symbols late.
    void SetQpsk(bool on);

    void Process(const float* samples, size_t count);

    /// Returns and clears the decoded characters ('\n' for a carriage return).
    std::string TakeText();

    void Reset();

    [[nodiscard]] double CarrierHz() const { return _carrierHz; }
    [[nodiscard]] bool Locked() const { return _locked; }
    [[nodiscard]] double SnrDb() const { return _snrDb; }

    /// The varicode for an ASCII character as a string of '0' and '1' ("" if it has none), and back.
    [[nodiscard]] static std::string VaricodeOf(char c);
    [[nodiscard]] static char CharOfVaricode(const std::string& code);

private:
    void OnDecimated(std::complex<float> z);
    void OnSymbol(std::complex<double> sum);
    void HandleBit(bool bit);
    void SetStep();
    void FindCarrier();

    static constexpr int kSymbolSamples = 96;     // 3000 / 31.25 for PSK31, 6000 / 62.5 for PSK63: 96 decimated samples either way
    int _decimation = 16;                         // 8 for PSK63
    double _symbolSeconds = 0.032;                // 1 / baud
    bool _qpsk = false;
    bool _wide = false;                           // above 63 baud: no auto-carrier search
    double _dipLimit = 0.45;                      // power at the symbol boundaries against the mean must be below this for the timing to be trusted
    double _unlockContrast = 0.8;

    // Hard decision Viterbi decoder for QPSK31: 16 states, traceback depth 24.
    struct Viterbi {
        static constexpr int kDepth = 24;
        int metric[16] = {};
        std::uint8_t prev[kDepth + 1][16] = {};
        std::uint8_t inbit[kDepth + 1][16] = {};
        long long t = 0;
        void Reset();
        /// Feeds the received pair (0..3); returns the decided bit (0 or 1) from kDepth - 1 symbols ago, or -1 while it fills up.
        int Step(int rxSymbol);
    } _vit;

    double _fs;
    double _carrierHz = 1000.0;
    bool _autoCarrier = false;
    std::complex<double> _phase{1.0, 0.0}, _step;
    std::complex<double> _accum{0.0, 0.0};
    int _accumCount = 0;
    long long _sampleIndex = 0;
    long long _decIndex = 0;

    std::vector<double> _fold;                    // smoothed power per symbol phase
    std::vector<std::complex<float>> _ring;       // the last symbol's decimated samples
    std::complex<double> _sum{0.0, 0.0};
    double _energy = 0.0;                         // sum of |z|^2 over the ring
    double _coherence = 0.0;                      // smoothed share of the energy that sits at the carrier
    double _nullPhase = 0.0;                      // symbol phase at which the amplitude dips (the symbol boundary)
    bool _haveNull = false;
    long long _nextEnd = -1;                      // decimated sample index at which the next symbol ends; -1 until the timing is known
    long long _symbolCount = 0;

    std::complex<double> _previous{0.0, 0.0};
    bool _havePrevious = false;
    bool _locked = false;
    double _re2 = 0.0, _im2 = 0.0;                // smoothed squares of the differential decision's two parts
    double _snrDb = 0.0;
    std::string _bits;
    std::string _text;

    std::vector<float> _scan;
    long long _lastLockSample = 0;
    long long _lastScanSample = 0;
};

} // namespace hl2::textmodes
