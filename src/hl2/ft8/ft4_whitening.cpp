#include <cstddef>
#include "hl2/ft8/ft4_whitening.hpp"

namespace hl2::ft8 {

namespace {
// Required protocol constant (QEX paper Appendix A, printed as 4 lines of
// 22+22+22+11 = 77 bits - transcribed verbatim, not derived).
constexpr const char* kWhiteningBits =
    "0100101001011110100010"
    "0110110100101100001000"
    "1010011110010101010110"
    "11111000101";
} // namespace

std::array<bool, 77> Ft4Whiten(const std::array<bool, 77>& message) {
    std::array<bool, 77> out{};
    for (size_t i = 0; i < 77; ++i) out[i] = message[i] != (kWhiteningBits[i] == '1');
    return out;
}

} // namespace hl2::ft8
