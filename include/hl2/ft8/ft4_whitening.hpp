#pragma once

#include <array>

// FT4-only message whitening (2026-10-02). QEX paper, Appendix A: "for
// FT4 only, in order to avoid transmitting a long string of zeros when
// sending CQ messages, the assembled 77-bit message is bitwise
// exclusive-OR'ed with the following pseudo-random sequence before
// computing the CRC and FEC parity bits... the receiving software applies
// this exclusive-OR procedure a second time, to restore the original
// 77-bit message." The 77-bit sequence itself is a required protocol
// constant (transcribed verbatim from the paper's own printed bits).
namespace hl2::ft8 {

// XOR is its own inverse, so this single function both whitens (TX, call
// it on the packed message before AppendCrc14) and un-whitens (RX, call
// it again on VerifyAndStripCrc14's output) a 77-bit FT4 message.
[[nodiscard]] std::array<bool, 77> Ft4Whiten(const std::array<bool, 77>& message);

} // namespace hl2::ft8
