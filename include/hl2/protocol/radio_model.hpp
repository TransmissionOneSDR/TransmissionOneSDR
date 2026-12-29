#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

// Radio model abstraction, Phase 1 (2026-09-22) - the first step toward
// supporting the wider family of HPSDR-protocol radios (HPSDR/Hermes/
// Anan-10/10E/100/100B/100D/200D/OrionMkII/Anan-7000D/8000D/G2/G2-1K/G2E/
// Anvelina-Pro3/HermesLite/RedPitaya). This project has only
// ever supported the Hermes Lite 2, with every radio-specific constant
// (forward-power bridge physics, max RX frequency, receiver-count cap...)
// hardcoded directly at its point of use across radio_constants.hpp,
// radio_session.hpp and command_control_frame.hpp.
//
// This header introduces the capability-descriptor SHAPE a real multi-radio
// build would key off the discovered board id, and seeds it with exactly
// the values this app already hardcoded elsewhere - nothing outside this
// file and its tests consumes it yet, so adding it changes no behavior.
// Wiring RadioSession/the TX-power path to actually READ from a resolved
// RadioCapabilities instead of their own literals is deliberately left for
// a later phase, once a second radio model exists to make that consumption
// meaningful - rewiring the live TX-power code path for an abstraction
// nothing yet uses would be needless risk to this app's only real supported
// radio today.
namespace hl2::protocol {

/// HPSDR discovery board-ID byte values - the standard HPSDR-protocol
/// board-id enum (verified directly against a known-good reference
/// implementation's own source), which is exactly what the discovery
/// reply's board-ID byte already carries on the wire (see
/// MetisDiscovery::TryParseReply). IMPORTANT: several user-facing model
/// names share ONE board id - e.g. board id 1 ("Hermes") covers both the
/// ANAN-10 and ANAN-100, and board id 5 ("OrionMkII") covers the
/// ANAN-7000D(LE), ANAN-8000D(LE), Orion MkII, Apache Labs Anvelina-Pro3
/// AND RedPitaya all at once. Board id alone can never fully disambiguate
/// the full model list; other software resolves the rest via a
/// user-facing "which radio is this" H/W Select choice, not further wire
/// data. Not a problem yet: every radio this app has ever actually
/// discovered reports board id 6 (HermesLite).
enum class RadioBoardId : uint8_t {
    Atlas = 0,       // Metis, in HPSDR-family software terms
    Hermes = 1,      // ANAN-10, ANAN-100
    HermesII = 2,    // ANAN-10E, ANAN-100B
    Angelia = 3,      // ANAN-100D
    Orion = 4,        // ANAN-200D
    OrionMkII = 5,    // ANAN-7000D(LE), ANAN-8000D(LE), Orion MkII, Apache Labs ANV3, RedPitaya
    HermesLite = 6,   // Hermes Lite 2 - this app's only supported radio today
    Saturn = 10,      // ANAN-G2
    SaturnMkII = 11,  // ANAN-G2-1K
    HermesC10 = 20,   // ANAN-G2E
    Unknown = 255,
};

/// What this app needs to know about a connected radio, beyond the raw
/// protocol bytes. Every field's value, for the descriptors below, is
/// sourced directly from a known-good reference implementation's own
/// per-model forward/reflected-power calibration switch - never guessed
/// or copied across models. Forward and reflected power get their
/// OWN bridge/offset pair rather than one shared pair: HL2 happens to use
/// identical values for both directions, but real Hermes boards do NOT
/// (see kHermesCapabilities's own remarks) - collapsing them to one pair
/// would have silently been wrong the moment a second model was added.
struct RadioCapabilities {
    RadioBoardId boardId;
    std::string_view displayName;
    /// This app's OWN multi-receiver scope cap (CommandControlFrame::
    /// SetReceiverFrequency's own remarks) - the wire protocol itself
    /// allows up to 12 (SetGeneralConfig's 4-bit receiver-count field).
    /// Currently the same for every model: an app-wide policy, not a
    /// per-radio hardware ceiling, so there is nothing to diverge yet.
    int maxReceivers;
    /// Default RX tuning ceiling, Hz - RadioSession's own real stock
    /// Hermes Lite 2 value (SetMaxReceiveFrequencyHz's default) for
    /// HermesLite2; NOT yet independently characterized for any other
    /// model (a reference implementation's own calibration switch has no
    /// equivalent hardcoded ceiling to source from - it is closer to a
    /// per-installation ADC/mixer fact than a fixed constant) - other
    /// descriptors below reuse this same conservative value with an
    /// explicit note rather than inventing one.
    uint32_t defaultMaxRxFrequencyHz;
    /// The ADC's own reference voltage, volts - every model sourced so far
    /// shares the SAME value across its own forward and reflected leg (3.3V
    /// for HL2/Hermes/Angelia, 5.0V for Orion and up), so one field covers
    /// both rather than two that have never actually differed in practice.
    double referenceVoltageVolts;
    /// Forward-power bridge resistance, ohms, and raw-ADC-count offset
    /// before the volts conversion.
    double forwardPowerBridgeOhms;
    int forwardPowerAdcOffset;
    /// Same shape, the REVERSE/reflected leg (a distinct calibration case
    /// from the forward leg above) - see RawHl2NativeReflectedPowerWatts's
    /// own remarks for HL2's real values.
    double reflectedPowerBridgeOhms;
    int reflectedPowerAdcOffset;
    /// Several models apply a DIFFERENT reflected-power bridge resistance
    /// specifically on 6m (a band-conditional override on the reflected
    /// leg ONLY - the forward leg has no such override for any model).
    /// nullopt = no override, the
    /// normal reflectedPowerBridgeOhms applies on every band. This app's own
    /// kBands table has no 6m entry at all (HL2 hardware doesn't cover it),
    /// so this is never consumed yet - included because the real, sourced
    /// value exists for several models and silently dropping it would be a
    /// gap for whichever model actually needs it later.
    std::optional<double> sixMeterReflectedPowerBridgeOverrideOhms;
    /// True/false when this radio's ADC architecture (one ADC feeding every
    /// DSP sub-receiver vs. independent per-receiver ADCs) has actually been
    /// verified against a real source - see AutoAttenuateController's own
    /// header remarks for HL2's real single-ADC assumption. nullopt means
    /// not yet independently verified for this model - deliberately NOT
    /// defaulted to either true or false, since guessing this wrong would
    /// misrepresent real hardware architecture, not just an unset placeholder.
    std::optional<bool> singleSharedAdc;
};

inline constexpr RadioCapabilities kHermesLite2Capabilities{
    RadioBoardId::HermesLite,
    "Hermes Lite 2",
    /*maxReceivers=*/4,
    /*defaultMaxRxFrequencyHz=*/38'400'000,
    /*referenceVoltageVolts=*/3.3,
    /*forwardPowerBridgeOhms=*/1.5,
    /*forwardPowerAdcOffset=*/6,
    /*reflectedPowerBridgeOhms=*/1.5,
    /*reflectedPowerAdcOffset=*/6,
    /*sixMeterReflectedPowerBridgeOverrideOhms=*/std::nullopt, // HERMESLITE's own case has no B6M override
    /*singleSharedAdc=*/true,
};

/// Board id 1 - a generic/unselected Hermes board ("ANAN-10, ANAN-100").
/// The reference implementation's own forward/reflected-power calibration
/// switches have no explicit case for a plain Hermes - it falls into their
/// shared `default:` branch, which is why the values below (unlike HL2's)
/// differ between the forward and reflected leg: reflected uses offset 3,
/// forward uses offset 6, both share the same 0.09 ohm bridge and 3.3V
/// reference. Real Hermes-family radios selected more specifically (ANAN-
/// 100/100B, ANAN-100D) DO get their own distinct case (0.095 ohm, offset
/// 3) - not modeled here yet, since this app has no way to tell a bare
/// Hermes apart from an ANAN-10 from board id alone (see RadioBoardId's
/// own remarks) until a per-model picker exists; this descriptor is
/// deliberately the conservative shared "default" case the reference
/// implementation itself falls back to for the same reason.
inline constexpr RadioCapabilities kHermesCapabilities{
    RadioBoardId::Hermes,
    "Hermes",
    /*maxReceivers=*/4,
    /*defaultMaxRxFrequencyHz=*/kHermesLite2Capabilities.defaultMaxRxFrequencyHz, // not yet characterized for Hermes - see this struct's own remarks
    /*referenceVoltageVolts=*/3.3,
    /*forwardPowerBridgeOhms=*/0.09,
    /*forwardPowerAdcOffset=*/6,
    /*reflectedPowerBridgeOhms=*/0.09,
    /*reflectedPowerAdcOffset=*/3,
    /*sixMeterReflectedPowerBridgeOverrideOhms=*/std::nullopt, // the `default:` case (what a plain Hermes falls into) has no B6M override
    /*singleSharedAdc=*/std::nullopt, // not independently verified for this model
};

/// Board id 2 - a generic/unselected HermesII board ("ANAN-10E, ANAN-100B,
/// HermesII"). Same shape and reasoning as kHermesCapabilities above:
/// ANAN-10E has no explicit case in the reference calibration switches
/// (falls into `default:`), while ANAN-100B DOES (sharing ANAN-100/
/// ANAN-100D's own 0.095 ohm case) - board id 2 alone cannot tell them
/// apart, so this is deliberately the same conservative `default:` values,
/// not a guess at which submodel is actually connected.
inline constexpr RadioCapabilities kHermesIICapabilities{
    RadioBoardId::HermesII,
    "Hermes II",
    /*maxReceivers=*/4,
    /*defaultMaxRxFrequencyHz=*/kHermesLite2Capabilities.defaultMaxRxFrequencyHz, // not yet characterized - see this struct's own remarks
    /*referenceVoltageVolts=*/3.3,
    /*forwardPowerBridgeOhms=*/0.09,
    /*forwardPowerAdcOffset=*/6,
    /*reflectedPowerBridgeOhms=*/0.09,
    /*reflectedPowerAdcOffset=*/3,
    /*sixMeterReflectedPowerBridgeOverrideOhms=*/std::nullopt, // the `default:` case has no B6M override
    /*singleSharedAdc=*/std::nullopt, // not independently verified for this model
};

/// Board id 3 - unambiguously ANAN-100D ("Angelia = 3, // ANAN-100D", a
/// 1:1 board-id-to-model mapping, unlike Hermes/HermesII above). Has its
/// own explicit case in both reference calibration switches, sharing its
/// exact numbers with ANAN-100/100B's own case.
inline constexpr RadioCapabilities kAngeliaCapabilities{
    RadioBoardId::Angelia,
    "Angelia (ANAN-100D)",
    /*maxReceivers=*/4,
    /*defaultMaxRxFrequencyHz=*/kHermesLite2Capabilities.defaultMaxRxFrequencyHz, // not yet characterized for Angelia - see this struct's own remarks
    /*referenceVoltageVolts=*/3.3,
    /*forwardPowerBridgeOhms=*/0.095,
    /*forwardPowerAdcOffset=*/6,
    /*reflectedPowerBridgeOhms=*/0.095,
    /*reflectedPowerAdcOffset=*/3,
    /*sixMeterReflectedPowerBridgeOverrideOhms=*/0.5, // ANAN100D case: `if (_tx_band == Band.B6M) bridge_volt = 0.5f;`
    /*singleSharedAdc=*/std::nullopt, // not independently verified for this model
};

/// Board id 4 - unambiguously ANAN-200D ("Orion = 4, // ANAN-200D", 1:1).
/// The first model sourced so far with a 5.0V ADC reference instead of
/// 3.3V - the reason referenceVoltageVolts exists as its own field rather
/// than an assumed constant.
inline constexpr RadioCapabilities kOrionCapabilities{
    RadioBoardId::Orion,
    "Orion (ANAN-200D)",
    /*maxReceivers=*/4,
    /*defaultMaxRxFrequencyHz=*/kHermesLite2Capabilities.defaultMaxRxFrequencyHz, // not yet characterized for Orion - see this struct's own remarks
    /*referenceVoltageVolts=*/5.0,
    /*forwardPowerBridgeOhms=*/0.108,
    /*forwardPowerAdcOffset=*/4,
    /*reflectedPowerBridgeOhms=*/0.108,
    /*reflectedPowerAdcOffset=*/2,
    /*sixMeterReflectedPowerBridgeOverrideOhms=*/0.5, // ANAN200D case: `if (_tx_band == Band.B6M) bridge_volt = 0.5f;`
    /*singleSharedAdc=*/std::nullopt, // not independently verified for this model
};

/// Board ids 10, 11 and 20 - ANAN-G2 (Saturn), ANAN-G2-1K (SaturnMkII) and
/// ANAN-G2E (HermesC10) respectively, each a 1:1 board-id-to-model mapping
/// ("Saturn = 10, // ANAN-G2", "SaturnMKII = 11, // ANAN-G2: MKII board?",
/// "HermesC10 = 20, // ANAN-G2E"). All three share ONE case in both
/// reference calibration switches, alongside ANAN-7000D and RedPitaya
/// (`case HPSDRModel.ANAN7000D: case HPSDRModel.ANVELINAPRO3: case
/// HPSDRModel.ANAN_G2E: case HPSDRModel.ANAN_G2: case HPSDRModel.ANAN_G2_1K:
/// case HPSDRModel.REDPITAYA:`) - not a guess that they happen to match, it
/// is genuinely the same case in the source. NOT added here: RadioBoardId::
/// OrionMkII (board id 5) - it covers BOTH this case (ANAN-7000D) AND a
/// second, DIFFERENT case (ORIONMKII/ANAN8000D) depending on which specific
/// model is actually selected - board id alone cannot resolve which
/// of the two to use, and picking one arbitrarily would be exactly the kind
/// of guess this file has otherwise avoided; it stays an honest gap (falls
/// back to kHermesLite2Capabilities, unreachable in today's real usage)
/// until a per-model picker exists, same as RadioBoardId's own remarks
/// already flag for Hermes/HermesII.
inline constexpr RadioCapabilities kSaturnCapabilities{
    RadioBoardId::Saturn,
    "Saturn (ANAN-G2)",
    /*maxReceivers=*/4,
    /*defaultMaxRxFrequencyHz=*/kHermesLite2Capabilities.defaultMaxRxFrequencyHz, // not yet characterized - see this struct's own remarks
    /*referenceVoltageVolts=*/5.0,
    /*forwardPowerBridgeOhms=*/0.12,
    /*forwardPowerAdcOffset=*/32,
    /*reflectedPowerBridgeOhms=*/0.15,
    /*reflectedPowerAdcOffset=*/28,
    /*sixMeterReflectedPowerBridgeOverrideOhms=*/0.7, // shared case: `if (_tx_band == Band.B6M) bridge_volt = 0.7f;`
    /*singleSharedAdc=*/std::nullopt, // not independently verified for this model
};

inline constexpr RadioCapabilities kSaturnMkIICapabilities{
    RadioBoardId::SaturnMkII,
    "Saturn MkII (ANAN-G2-1K)",
    /*maxReceivers=*/4,
    /*defaultMaxRxFrequencyHz=*/kHermesLite2Capabilities.defaultMaxRxFrequencyHz,
    /*referenceVoltageVolts=*/5.0,
    /*forwardPowerBridgeOhms=*/0.12,
    /*forwardPowerAdcOffset=*/32,
    /*reflectedPowerBridgeOhms=*/0.15,
    /*reflectedPowerAdcOffset=*/28,
    /*sixMeterReflectedPowerBridgeOverrideOhms=*/0.7,
    /*singleSharedAdc=*/std::nullopt,
};

inline constexpr RadioCapabilities kHermesC10Capabilities{
    RadioBoardId::HermesC10,
    "ANAN-G2E",
    /*maxReceivers=*/4,
    /*defaultMaxRxFrequencyHz=*/kHermesLite2Capabilities.defaultMaxRxFrequencyHz,
    /*referenceVoltageVolts=*/5.0,
    /*forwardPowerBridgeOhms=*/0.12,
    /*forwardPowerAdcOffset=*/32,
    /*reflectedPowerBridgeOhms=*/0.15,
    /*reflectedPowerAdcOffset=*/28,
    /*sixMeterReflectedPowerBridgeOverrideOhms=*/0.7,
    /*singleSharedAdc=*/std::nullopt,
};

/// Board id 5 (OrionMkII) covers two different calibration sets, so it cannot be resolved by board id alone and is NOT
/// part of CapabilitiesForBoardId/KnownModels (those stay exactly as they were for the Hermes Lite 2 app). Added
/// 2026-10-22 from the Thetis source's own forward/reflected power calibration switches (console.cs
/// computeAlexFwdPower / computeRefPower): ORIONMKII and ANAN8000D share one case; ANAN7000D (also Anvelina Pro3
/// and Red Pitaya) shares the Saturn/G2 case already above. Pick by the model the operator selects.
inline constexpr RadioCapabilities kAnan8000DCapabilities{
    RadioBoardId::OrionMkII,
    "ANAN-8000DLE / Orion MkII",
    /*maxReceivers=*/4,
    /*defaultMaxRxFrequencyHz=*/kHermesLite2Capabilities.defaultMaxRxFrequencyHz,
    /*referenceVoltageVolts=*/5.0,
    /*forwardPowerBridgeOhms=*/0.08,
    /*forwardPowerAdcOffset=*/18,
    /*reflectedPowerBridgeOhms=*/0.08,
    /*reflectedPowerAdcOffset=*/16,
    /*sixMeterReflectedPowerBridgeOverrideOhms=*/0.08,   // same value as the normal bridge, so no real override
    /*singleSharedAdc=*/std::nullopt,
};

inline constexpr RadioCapabilities kAnan7000DCapabilities{
    RadioBoardId::OrionMkII,
    "ANAN-7000DLE / Anvelina Pro3",
    /*maxReceivers=*/4,
    /*defaultMaxRxFrequencyHz=*/kHermesLite2Capabilities.defaultMaxRxFrequencyHz,
    /*referenceVoltageVolts=*/5.0,
    /*forwardPowerBridgeOhms=*/0.12,
    /*forwardPowerAdcOffset=*/32,
    /*reflectedPowerBridgeOhms=*/0.15,
    /*reflectedPowerAdcOffset=*/28,
    /*sixMeterReflectedPowerBridgeOverrideOhms=*/0.7,
    /*singleSharedAdc=*/std::nullopt,
};

/// The two board-id-5 models, for a future "which radio is this" choice on Protocol 2 radios.
[[nodiscard]] constexpr const RadioCapabilities& CapabilitiesForOrionMkII(bool is8000) {
    return is8000 ? kAnan8000DCapabilities : kAnan7000DCapabilities;
}

/// ANAN-100 (board id 1) and ANAN-100B (board id 2): the 0.095 ohm case shared with the ANAN-100D (Angelia) above, so the exact numbers are
/// the same as kAngeliaCapabilities with the model name and board id of the radio. Added 2026-10-23 for the model picker; ANAN-10 and
/// ANAN-10E keep the generic Hermes / Hermes II descriptors (the reference's `default:` case).
inline constexpr RadioCapabilities kAnan100Capabilities{
    RadioBoardId::Hermes, "ANAN-100", 4, kHermesLite2Capabilities.defaultMaxRxFrequencyHz, 3.3, 0.095, 6, 0.095, 3, 0.5, std::nullopt,
};
inline constexpr RadioCapabilities kAnan100BCapabilities{
    RadioBoardId::HermesII, "ANAN-100B", 4, kHermesLite2Capabilities.defaultMaxRxFrequencyHz, 3.3, 0.095, 6, 0.095, 3, 0.5, std::nullopt,
};

/// Codes for the models that share a board id with another (or are not one of KnownModels), used by Settings > Radio Options > Radio model.
/// Plain board ids (0-255) keep meaning "that board's default descriptor"; these codes are above that range.
inline constexpr int kModelCodeAnan100 = 1001;
inline constexpr int kModelCodeAnan100B = 1002;
inline constexpr int kModelCode7000 = 1003;
inline constexpr int kModelCode8000 = 1004;

/// Descriptor for a model code above; nullptr for anything else.
[[nodiscard]] constexpr const RadioCapabilities* CapabilitiesForModelCode(int code) {
    switch (code) {
    case kModelCodeAnan100: return &kAnan100Capabilities;
    case kModelCodeAnan100B: return &kAnan100BCapabilities;
    case kModelCode7000: return &kAnan7000DCapabilities;
    case kModelCode8000: return &kAnan8000DCapabilities;
    default: return nullptr;
    }
}

/// The extra models the picker offers beyond KnownModels(), with their codes, in picker order.
struct ExtraModel { int code; const RadioCapabilities* capabilities; };
[[nodiscard]] constexpr std::array<ExtraModel, 4> ExtraPickerModels() {
    return {{{kModelCodeAnan100, &kAnan100Capabilities},
             {kModelCodeAnan100B, &kAnan100BCapabilities},
             {kModelCode7000, &kAnan7000DCapabilities},
             {kModelCode8000, &kAnan8000DCapabilities}}};
}

/// Returns the capability descriptor for `boardId`. Phase 4 (2026-09-22):
/// HermesLite, Hermes, Angelia, Orion, Saturn, SaturnMkII and HermesC10 now
/// resolve to their own real, sourced descriptors (Angelia/Orion/
/// Saturn/SaturnMkII/HermesC10 unambiguously, one board id to one model
/// each). RadioBoardId::OrionMkII (board id 5) is deliberately NOT resolved
/// to its own descriptor - see kSaturnCapabilities's own remarks for why:
/// it covers two genuinely different reference constant sets depending on
/// the specific model, which board id alone cannot disambiguate. Every
/// unresolved board id falls back to kHermesLite2Capabilities as the
/// safest known default - this app cannot yet identify or safely run any
/// of those other radios, and every radio it has ever actually discovered
/// reports board id 6 anyway, so that fallback is not reachable in today's
/// real usage.
[[nodiscard]] constexpr const RadioCapabilities& CapabilitiesForBoardId(RadioBoardId boardId) {
    switch (boardId) {
    case RadioBoardId::Hermes: return kHermesCapabilities;
    case RadioBoardId::HermesII: return kHermesIICapabilities;
    case RadioBoardId::Angelia: return kAngeliaCapabilities;
    case RadioBoardId::Orion: return kOrionCapabilities;
    case RadioBoardId::Saturn: return kSaturnCapabilities;
    case RadioBoardId::SaturnMkII: return kSaturnMkIICapabilities;
    case RadioBoardId::HermesC10: return kHermesC10Capabilities;
    case RadioBoardId::HermesLite:
    default: return kHermesLite2Capabilities;
    }
}

/// Every model this app has a real, sourced capability descriptor for today, in the order a "which radio is this"
/// picker UI should list them - HermesLite2 first (this app's own actual, tested radio), then board-id
/// order for the rest. Deliberately does NOT include the ambiguous/unmodeled board ids (OrionMkII, or Atlas which
/// is the base Metis identity, not one of the 16 named HPSDR-family radios) - there is nothing correct to offer for those
/// yet; a picker built from this list can only ever offer a real, verified choice.
[[nodiscard]] constexpr std::array<const RadioCapabilities*, 8> KnownModels() {
    return {&kHermesLite2Capabilities, &kHermesCapabilities,   &kHermesIICapabilities, &kAngeliaCapabilities,
            &kOrionCapabilities,       &kSaturnCapabilities,   &kSaturnMkIICapabilities, &kHermesC10Capabilities};
}

} // namespace hl2::protocol
