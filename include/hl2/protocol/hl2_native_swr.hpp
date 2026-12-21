#pragma once

#include <algorithm>
#include <cmath>

// HL2-NATIVE SWR - computed from the HL2 board's OWN onboard forward/
// reflected power bridge readings (IqPacketParser::TryDecodeForwardPowerRaw
// / TryDecodeReflectedPowerRaw, RADDR=0x01/AIN1 and RADDR=0x02/AIN2 -
// see those functions' own remarks for the register-mapping evidence,
// confirmed 2026-08-31 against a known-good reference implementation's
// source for the same hardware).
//
// Deliberately named and kept separate from SwrTripMonitor's own SWR
// input in this same directory - that one is FED an externally-sourced
// SWR reading from the Juma amplifier's own bridge (downstream of the
// amp, see swr_trip_monitor.hpp's own remarks). This file measures the
// match at the HL2's own RF output (upstream of any amp) - a genuinely
// different physical measurement point, not a replacement. Every symbol
// here carries an explicit "Hl2Native" prefix so it can never be mistaken
// for the Juma-sourced reading during later UI wiring.
namespace hl2::protocol {

class Hl2NativeSwrCalculator {
public:
    // ADC-to-volts scaling for the HL2's own onboard bridge sensors -
    // the real reference-implementation calibration for this exact
    // hardware model (refvoltage=3.3, adc_cal_offset=6, 12-bit/4095-count
    // ADC), confirmed identical for both the forward (AIN1) and reflected
    // (AIN2) legs on this hardware model. Deliberately duplicated here
    // rather than pulled from app/hl2_gui/radio_constants.hpp's own
    // kForwardPowerAdcOffset - this file lives in the protocol layer
    // (include/hl2/protocol, linked into hl2_tests via hl2_protocol) and
    // must not depend on the GUI/app layer's Qt-flavored header, matching
    // this same directory's existing precedent (iq_packet_parser.hpp is
    // also fully standalone).
    static constexpr int DefaultAdcOffset = 6;
    static constexpr double AdcFullScaleCounts = 4095.0;
    static constexpr double AdcReferenceVolts = 3.3;

    /// Below this forward bridge voltage there is no meaningful RF to measure a ratio from (an idle radio, a TUNE that never
    /// keyed, ADC noise on both legs): the SWR reads 1.0 ("nothing to report") and a sweep skips the point. 0.05 V is about
    /// 62 counts - far below the reading at any real drive level.
    static constexpr double MinValidForwardVolts = 0.05;
    /// Reported when the reflected voltage reaches the forward voltage (all the power coming back: open, short or no antenna).
    /// Physically infinite; capped so the value stays usable in a meter or chart.
    static constexpr double MaxReportedSwr = 999.0;
    /// Total reflection (reflected >= forward) is only called when forward is at least this strong. Between MinValidForwardVolts and
    /// this, ADC offsets on the two legs can make reflected look as big as forward at a very low drive level, and that must not read
    /// as a dead short (or trip the SWR protection) - it reads 1.0 as before. 0.2 V is about 248 counts.
    static constexpr double TotalReflectionMinForwardVolts = 0.2;

    /// True when there is enough forward signal for a ratio to mean anything.
    [[nodiscard]] static bool HasForwardSignal(double forwardVolts) {
        return std::isfinite(forwardVolts) && forwardVolts >= MinValidForwardVolts;
    }

    /// Raw ADC count -> bridge voltage, the same "ScaledVoltage()" step
    /// applied to both AIN1 and AIN2 before the SWR ratio below. Negative
    /// results (adcCount below the offset) clamp to 0.0 volts, matching
    /// the reference implementation's own `if (volts < 0) volts = 0;`.
    [[nodiscard]] static double ScaledVoltage(int adcCount, int adcOffset = DefaultAdcOffset) {
        double volts = (adcCount - adcOffset) / AdcFullScaleCounts * AdcReferenceVolts;
        return volts < 0.0 ? 0.0 : volts;
    }

    /// Standard reflection-coefficient SWR from forward/reflected BRIDGE
    /// VOLTAGES (Ef/Er - see ScaledVoltage above, not raw ADC counts and
    /// not watts): the standard VSWR-from-reflection-coefficient formula,
    /// `SWR = (Ef + Er) / (Ef - Er)`, plus the reference implementation's
    /// own clamp behavior (`if (float.IsNaN(swr) || float.IsInfinity(swr)
    /// || swr < 1.0f) alex_swr = 1.0f;`), traced 2026-08-31. Clamps to 1.0
    /// (perfect match) for every non-physical input: either voltage
    /// negative or non-finite, or reflectedVolts >= forwardVolts (would
    /// divide by zero or go negative) - never surfaces Inf/NaN/negative
    /// SWR to a caller.
    [[nodiscard]] static double Compute(double forwardVolts, double reflectedVolts) {
        if (!std::isfinite(forwardVolts) || !std::isfinite(reflectedVolts)) return 1.0;
        if (forwardVolts < 0.0 || reflectedVolts < 0.0) return 1.0;
        // No forward signal: nothing to measure - "1.0" here means "no reading", not "perfect" (callers that need to tell the two
        // apart, like the antenna sweep, check HasForwardSignal first).
        if (!HasForwardSignal(forwardVolts)) return 1.0;
        // Reflected >= forward with real forward power is a TOTAL mismatch, not a perfect one (clamping this to 1.0 would
        // paint an open or shorted antenna green): report the cap.
        if (reflectedVolts >= forwardVolts) return forwardVolts >= TotalReflectionMinForwardVolts ? MaxReportedSwr : 1.0;

        double swr = (forwardVolts + reflectedVolts) / (forwardVolts - reflectedVolts);
        if (!std::isfinite(swr)) return MaxReportedSwr;
        return std::clamp(swr, 1.0, MaxReportedSwr);
    }

    /// Convenience overload straight from the two raw ADC counts
    /// (IqPacketParser::TryDecodeForwardPowerRaw/TryDecodeReflectedPowerRaw's
    /// own return type) - scales both through ScaledVoltage() then calls
    /// Compute() above. The real path a future meter-tick caller will use.
    [[nodiscard]] static double ComputeFromRawAdc(int forwardRawAdc, int reflectedRawAdc) {
        return Compute(ScaledVoltage(forwardRawAdc), ScaledVoltage(reflectedRawAdc));
    }
};

} // namespace hl2::protocol
