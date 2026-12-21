#pragma once

#include <array>
#include <optional>
#include <string>

// PureSignal operating logic (2026-11-07): the decisions around WDSP's calcc engine, kept pure so they can be tested without a radio.
// Written from scratch for this app. The thresholds below are the working numbers seen in the PureSignal dock of another HL2 program
// (Lyra); they are NOT yet confirmed against this app's own feedback level on a real radio and are plain constants so they can be corrected.
//
// IMPORTANT: this app still has no feedback data path (WDSP's pscc() is never fed transmitted + feedback samples - see
// TxChannel::SetPureSignalControl), so CheckArm() refuses with FeedbackPathMissing until that exists and has been tried on a dummy load.
// Nothing here switches PureSignal on by itself.
namespace hl2::wdsp {

/// Feedback level from the engine (GetPSInfo's feedback value, 0-256). Below kFeedbackLow the coupler is starved, above kFeedbackHot it is
/// overdriven; in between is where the correction works.
inline constexpr int kFeedbackLowBelow = 129;
inline constexpr int kFeedbackHotAbove = 181;

enum class FeedbackZone { None, Low, Good, Hot };   // None: no reading (not transmitting, or nothing measured)
[[nodiscard]] FeedbackZone ClassifyFeedback(int level);
[[nodiscard]] const char* FeedbackZoneName(FeedbackZone zone);

/// PureSignal is held off in these modes (digital, DRM, CW and FM transmit with their own constant-envelope or keyed signals; correction
/// there is useless or harmful). `mode` is the mode's name in any case, e.g. "DIGU", "usb".
[[nodiscard]] bool PureSignalAllowedInMode(const std::string& mode);

/// WDSP 2.1.1 guide: GetPSInfo[6] == 2 means the operator is probably severely over-driving the amplifier, and the guide suggests showing a warning.
[[nodiscard]] inline bool IsSevereOverdrive(int solutionChecks) { return solutionChecks == 2; }
inline constexpr const char* kOverdriveWarning = "WARNING - PROBABLE SEVERE OVER-DRIVE. CHECK YOUR DRIVE LEVEL!";

enum class ArmBlock { None, FeedbackPathMissing, NotConnected, DigitalMode, DummyLoadNotConfirmed, Transmitting };
struct ArmRequest {
    bool feedbackPathAvailable = false;   // this app's feedback data path exists and has been verified (false for now)
    bool radioConnected = false;
    std::string mode;                     // the transmit mode name
    bool dummyLoadConfirmed = false;      // the operator ticked the dummy-load acknowledgement
    bool transmitting = false;            // arming is done while idle
};
/// Why PureSignal may not be armed now, or None. Checked in this order: feedback path, connected, mode, dummy load, transmitting.
[[nodiscard]] ArmBlock CheckArm(const ArmRequest& request);
[[nodiscard]] const char* ArmBlockText(ArmBlock block);   // plain-language reason shown to the operator

/// Automatic TX attenuation for the feedback coupler, remembered per band. Higher dB = more attenuation = lower feedback. The HL2 TX step
/// attenuator runs -28...+31 dB. Each new reading outside the good zone moves straight to where it should land (up to kMaxStepDb at once), and
/// the caller restarts the calibration after a move. A band with nothing remembered starts at full attenuation, the safe end.
class PsAutoAttenuator {
public:
    static constexpr int kMinDb = -28;
    static constexpr int kMaxDb = 31;
    static constexpr int kBands = 16;           // band index 0..15 (0 = unknown: adjusted like any other, but not saved)
    static constexpr int kMaxStepDb = 10;

    PsAutoAttenuator() { _db.fill(kMaxDb); }

    [[nodiscard]] int Attenuation(int band) const;
    void SetAttenuation(int band, int db);   // clamped; ignored for an invalid band
    /// Feed one NEW feedback reading taken while transmitting with PureSignal on (0 or less = too weak to measure).
    /// Returns the band's new attenuation if it moved.
    std::optional<int> Update(int band, int feedbackLevel);

    /// "band:db,band:db" for the bands that are not at full attenuation; Deserialize ignores anything malformed.
    [[nodiscard]] std::string Serialize() const;
    void Deserialize(const std::string& text);

private:
    std::array<int, kBands> _db{};
};

/// What the small PureSignal badge on the TX meters shows (2026-11-08).
enum class PsIndicator {
    Off,           // PureSignal is not switched on
    Ready,         // on, waiting for transmit
    Learning,      // transmitting, correction not yet learned
    Working,       // transmitting, correction applied, feedback in the good zone
    NeedsAdjust,   // correction applied but the feedback level is outside the good zone (the automatic adjustment is working on it)
    Overdrive,     // WDSP reports probable severe over-drive
    Paused         // correction paused by the operator for the spectrum comparison
};
struct PsIndicatorInput {
    bool armed = false;
    bool transmitting = false;
    bool correctionApplied = false;
    bool paused = false;
    int feedbackLevel = 0;
    bool severeOverdrive = false;
};
[[nodiscard]] PsIndicator ClassifyIndicator(const PsIndicatorInput& input);
[[nodiscard]] const char* IndicatorText(PsIndicator state);          // short, for the badge ("Corrected")
[[nodiscard]] const char* IndicatorExplanation(PsIndicator state);   // one sentence, for the tooltip

} // namespace hl2::wdsp
