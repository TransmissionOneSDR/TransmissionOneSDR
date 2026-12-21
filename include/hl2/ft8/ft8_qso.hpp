#pragma once

#include <optional>
#include <string>
#include <vector>

#include "hl2/ft8/ft8_message.hpp"

// Original implementation of the standard FT8 QSO message sequence
// (2026-10-02) - the six message forms described in the QEX paper's
// Section 7 worked example (Tx1-Tx6) and illustrated in its Figure 5/6
// auto-sequencing state chart: a call, a grid exchange, a signal-report
// exchange, and sign-off. Message type 1 only (ft8_message.hpp) - CQ with
// a modifier, nonstandard/hashed calls, and the other message types in
// Table 1 (DXpedition, contest exchanges, telemetry) aren't covered here.
//
// Per the paper's own convention (confirmed against its Tx1-Tx6 example:
// "Tx1: K1JT K9AN EN50" is transmitted BY K9AN, replying TO K1JT), a type-1
// message's first callsign is who it's addressed to and the second is the
// sender's own call - every builder here takes (theirCall, myCall, ...) in
// that order to match.
namespace hl2::ft8 {

[[nodiscard]] StandardMessageFields BuildCqMessage(const std::string& myCall, const std::string& myGrid);
[[nodiscard]] StandardMessageFields BuildReplyMessage(const std::string& theirCall, const std::string& myCall,
                                                        const std::string& myGrid);
[[nodiscard]] StandardMessageFields BuildReportMessage(const std::string& theirCall, const std::string& myCall,
                                                          const std::string& report);
[[nodiscard]] StandardMessageFields BuildRogerReportMessage(const std::string& theirCall, const std::string& myCall,
                                                                const std::string& report);
[[nodiscard]] StandardMessageFields BuildRrrMessage(const std::string& theirCall, const std::string& myCall);
[[nodiscard]] StandardMessageFields Build73Message(const std::string& theirCall, const std::string& myCall);

// Renders `fields` the way an operator reads it (e.g. "CQ K1JT FN20",
// "K9AN K1JT R-12") - the same human-readable form Table 1's own examples
// use. Does not validate the fields; PackStandardMessage is still the
// source of truth for whether they're actually encodable.
[[nodiscard]] std::string FormatFt8Message(const StandardMessageFields& fields);

// Full chain: pack -> append CRC -> LDPC encode -> symbol map -> Costas
// frame -> GFSK8 synthesize (ft8_message.hpp through ft8_modulator.hpp).
// Returns std::nullopt if `fields` isn't encodable (see
// PackStandardMessage's own remarks on what it rejects).
[[nodiscard]] std::optional<std::vector<float>> SynthesizeMessageAudio(const StandardMessageFields& fields,
                                                                          float baseFrequencyHz, float sampleRateHz);

// Same, but FT4: pack -> whiten (ft4_whitening.hpp, FT4-only) -> append
// CRC -> LDPC encode -> symbol map -> 4-Costas-array frame -> GFSK4
// synthesize (ft4_symbols.hpp through ft4_modulator.hpp).
[[nodiscard]] std::optional<std::vector<float>> SynthesizeFt4MessageAudio(const StandardMessageFields& fields,
                                                                             float baseFrequencyHz,
                                                                             float sampleRateHz);

} // namespace hl2::ft8
