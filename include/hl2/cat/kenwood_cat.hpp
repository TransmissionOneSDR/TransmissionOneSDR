#pragma once

#include <string>
#include <string_view>
#include <vector>

// Kenwood TS-2000 style CAT ("cat control"), 2026-09-21 - user reversed the earlier no-CAT decision so the app works
// with older accessories (loggers, band decoders, amps, tuners). Command formats follow a known-good reference
// implementation's own CAT layer (ID/FA/FB/FR/FT/IF/MD/SM/AI/PS...), which speaks the Kenwood protocol: ASCII commands
// ending in ';', a set command gets no reply, a read gets "<cmd><data>;", anything unknown or malformed gets "?;".
//
// This header is deliberately pure C++ (no Qt, no serial port): the parser talks to the app through ICatHost, so the
// exact same code serves every serial port and is unit-tested without hardware. Stage 1 (this file) covers reading
// and tuning; TX;/RX; go to ICatHost::RequestPtt, which the app runs through the opt-in "Allow CAT PTT" gate
// (cat_tx_gate.hpp, stage 2): with the gate off (the default at every launch) TX; is refused with "?;".
namespace hl2::cat {

/// What the CAT parser needs from the running app. Called on whatever thread owns the serial port (the GUI thread in
/// NN-SDR), so implementations may touch widgets directly.
class ICatHost {
public:
    virtual ~ICatHost() = default;

    /// VFO A = RX1's tuned frequency; VFO B = RX2's when RX2 is on, otherwise the split TX frequency.
    [[nodiscard]] virtual double VfoAHz() = 0;
    virtual bool SetVfoAHz(double hz) = 0;
    [[nodiscard]] virtual double VfoBHz() = 0;
    virtual bool SetVfoBHz(double hz) = 0;
    /// Kenwood mode code 1..9 (1 LSB, 2 USB, 3 CW, 4 FM, 5 AM, 6 FSK/DIGL, 7 CW-R, 9 FSK-R/DIGU); 0 = not representable.
    [[nodiscard]] virtual int ModeCode() = 0;
    /// Returns false if the code isn't valid.
    virtual bool SetModeCode(int code) = 0;
    [[nodiscard]] virtual bool Transmitting() = 0;
    [[nodiscard]] virtual bool Split() = 0;
    [[nodiscard]] virtual double TuneStepHz() = 0;
    [[nodiscard]] virtual bool RitOn() = 0;
    [[nodiscard]] virtual int RitHz() = 0;
    /// Kenwood S-meter units 0..30 (0..15 is S0..S9, 15..30 is S9..S9+60).
    [[nodiscard]] virtual int SMeter() = 0;
    [[nodiscard]] virtual bool PowerOn() = 0;
    /// One tuning step of VFO A (`direction` +1 / -1), by the app's own tuning step.
    virtual void StepVfoA(int direction) = 0;
    /// TX; (`transmit` true) or RX; (false) from CAT port `port` (0..2). Keying goes through the CAT PTT gate
    /// (Settings > CAT, "Allow CAT PTT", off at every launch); returns false if the request is refused. RX; is always
    /// honoured and returns true.
    virtual bool RequestPtt(bool transmit, int port) = 0;

    // Stage 3 additions.
    /// RIT on/off; false if it cannot be changed right now.
    virtual bool SetRitOn(bool on) = 0;
    /// Adds `deltaHz` to the RIT offset (works even while RIT is off, matching the reference behavior); RC; clears it.
    virtual void AddRitHz(int deltaHz) = 0;
    virtual void ClearRitHz() = 0;
    /// Split on/off (FT1; FT0;); false if it cannot be changed right now.
    virtual bool SetSplit(bool on) = 0;
    /// AF (speaker) volume, 0..100 %.
    [[nodiscard]] virtual int AfGainPercent() = 0;
    virtual void SetAfGainPercent(int percent) = 0;
    /// TX drive / power setting, 0..100 % (read only over CAT: changing it stays a local decision).
    [[nodiscard]] virtual int TxPowerPercent() = 0;

    // Stage 4 additions.
    /// AGC speed/mode, 0..5 (Off/Long/Slow/Medium/Fast/Custom) - matches hl2::wdsp::AgcMode's own values, which in
    /// turn match the reference AGCMode enum used by its GT; command exactly (no remapping needed either direction).
    [[nodiscard]] virtual int AgcModeCode() = 0;
    /// Returns false if `code` is out of range or there is no session to apply it to.
    virtual bool SetAgcModeCode(int code) = 0;
    /// Noise blanker 1 (main receiver), on/off.
    [[nodiscard]] virtual bool NoiseBlanker1On() = 0;
    virtual bool SetNoiseBlanker1On(bool on) = 0;
};

/// Stream framer + command interpreter for one CAT port. Not thread-safe; use one per port.
class KenwoodCatParser {
public:
    /// `rigId` is what ID; reports: 19 = TS-2000 (the reference default), 20 = TS-480, 13 = TS-50S, 900 = SDR-1000.
    /// `portIndex` (0..2) tells the host which CAT port a TX;/RX; came from, for the PTT gate.
    explicit KenwoodCatParser(ICatHost& host, int rigId = 19, int portIndex = 0) : _host(host), _rigId(rigId), _port(portIndex) {}

    void SetRigId(int rigId) { _rigId = rigId; }
    [[nodiscard]] int RigId() const { return _rigId; }

    /// Feeds raw bytes from the serial port; returns the replies (each already ending in ';') for every complete
    /// command found. Partial commands are kept until their ';' arrives. Garbage without a ';' is capped so a noisy
    /// line can never grow the buffer without bound.
    [[nodiscard]] std::vector<std::string> Feed(std::string_view bytes);

    /// Runs one command (without its trailing ';'). Returns the reply including ';', or "" when a set command
    /// produces none.
    [[nodiscard]] std::string Execute(std::string_view command);

    /// The S-meter conversion the reference implementation uses (dBm -> Kenwood 0..30), exposed so the app side can share it.
    [[nodiscard]] static int SMeterFromDbm(double dbm);

    /// Kenwood 4-character step field for the IF; reply, from a tuning step in Hz (the reference's own table).
    [[nodiscard]] static std::string StepField(double stepHz);

private:
    [[nodiscard]] std::string Status();
    [[nodiscard]] static std::string Freq11(double hz);

    ICatHost& _host;
    int _rigId;
    int _port;
    std::string _buffer;
};

} // namespace hl2::cat
