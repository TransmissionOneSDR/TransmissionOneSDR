#pragma once

#include <algorithm>
#include <cmath>
#include <QColor>

namespace hl2::gui {

// Gamma remap for the SPECTRUM FILL gradient lookup specifically (not the
// trace line, not meters) - a real hard-won fix for a real prior user
// report ("unless i run the
// spectrum in full height we don't see the gradients"): most real receive
// content sits near the noise floor, so a plain linear gradient lookup
// spends nearly all of a typical trace's fill sampling just one end of the
// gradient, only reaching the rest of its colors during genuine
// strong-signal peaks. This spreads ordinary band-noise content out across
// more of the gradient's color range while leaving both true endpoints (0
// and 1) unchanged. 2.5 matches that source's own chosen constant exactly.
//
// NOT applied verbatim as that source's own `fraction^gamma` - this
// codebase's own fraction convention is the OPPOSITE of that source's:
// here 0=floor/quiet and 1=peak/loud throughout both SpectrumWidget and
// OpenGLSpectrumRenderer (that source used 0=loud/peak, 1=quiet/floor).
// Raising a near-zero fraction to a power>1 would make it SMALLER (push
// quiet content further toward the quiet end - the opposite of the
// intended effect), so this applies the mirrored curve
// `1 - (1-t)^gamma` instead, which produces the same real effect (pull
// near-floor content toward the colorful/loud end of the gradient) for
// this codebase's own inverted convention. Verified by hand against the
// source's own numbers before shipping (e.g. a value close to its
// "quiet" end moves only slightly under either formula; a mid-range value
// moves substantially toward the "loud" end under both, by the same
// magnitude) - a straight copy of the source's own formula would have
// been silently wrong here.
constexpr float kFillGradientGamma = 2.5f;

inline float ApplyFillGradientGamma(float linearFraction) {
    float t = std::clamp(linearFraction, 0.0f, 1.0f);
    return 1.0f - std::pow(1.0f - t, kFillGradientGamma);
}

} // namespace hl2::gui
