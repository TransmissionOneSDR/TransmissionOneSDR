#include "eq_response.hpp"

#include <algorithm>
#include <cmath>

namespace hl2::gui {

double WdspEqResponseDb(std::span<const double> bandHz, std::span<const double> bandDb, double preampDb, double hz) {
    const std::size_t n = std::min(bandHz.size(), bandDb.size());
    if (n == 0) return 0.0;
    // WDSP: the amplitude beyond an end band falls as (f / end) ^ 4 below it and (end / f) ^ 4 above it.
    if (hz <= bandHz[0]) return preampDb + bandDb[0] + 80.0 * std::log10(std::max(hz, 1.0e-3) / bandHz[0]);
    if (hz >= bandHz[n - 1]) return preampDb + bandDb[n - 1] - 80.0 * std::log10(hz / bandHz[n - 1]);
    std::size_t i = 0;
    while (i + 2 < n && hz > bandHz[i + 1]) ++i;
    const double along = (hz - bandHz[i]) / (bandHz[i + 1] - bandHz[i]);
    return preampDb + bandDb[i] + along * (bandDb[i + 1] - bandDb[i]);
}

} // namespace hl2::gui
