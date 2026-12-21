#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

#include <QImage>
#include <QSize>

#include "custom_gradient.hpp"

// A smooth vertical gradient without visible bands (2026-11-03, user: "the background of the spectrum has banding in the colour"). A screen shows
// 256 levels per colour, so a dark or gentle gradient, such as black to deep blue, only passes through a few dozen levels and each one becomes a flat
// stripe (wider the taller the window is - at 4K they are dozens of pixels). The cure is dithering: each pixel's exact colour is rounded up or down
// at random, with the chance of rounding up equal to the fraction left over, so the average over a few pixels is exact and the eye sees a smooth
// gradient. The "random" numbers are interleaved gradient noise, a fixed pattern with no clumps, so the picture does not shimmer between repaints.
// The OpenGL and Qt RHI spectrum shaders add the same noise (see shaders/spectrum_shape.frag), so all three drawing paths agree.
namespace hl2::gui {

/// The noise value, 0 to just under 1, for the pixel at (x, y): Jimenez's interleaved gradient noise, the same formula the shaders use.
inline float DitherNoise(int x, int y) {
    const float inner = 0.06711056f * static_cast<float>(x) + 0.00583715f * static_cast<float>(y);
    const float fractInner = inner - std::floor(inner);
    const float outer = 52.9829189f * fractInner;
    return outer - std::floor(outer);
}

/// Triangular dither, -1 to just under +1 of a colour level (the sum of two independent noises, minus one): it removes the bands completely, where plain
/// rounding noise of half a level leaves faint traces on dark gradients (seen on a bright HDR monitor, 2026-11-03). Same as the shaders' ditherTriangle.
inline float DitherTriangle(int x, int y) { return DitherNoise(x, y) + DitherNoise(x + 37, y + 91) - 1.0f; }

/// `stops` sorted by offset (0 = top, 1 = bottom), at least one; `size` in device pixels. Opaque, Format_RGB32. An empty list gives black.
inline QImage MakeDitheredVerticalGradient(const std::vector<GradientStop>& stops, const QSize& size) {
    if (size.width() <= 0 || size.height() <= 0) return {};
    QImage image(size, QImage::Format_RGB32);
    const int height = size.height();
    const int width = size.width();
    std::vector<float> rowColour(3);
    for (int y = 0; y < height; ++y) {
        const double t = (static_cast<double>(y) + 0.5) / static_cast<double>(height);
        float rgb[3] = {0.0f, 0.0f, 0.0f};
        if (!stops.empty()) {
            if (t <= stops.front().offset) {
                rgb[0] = stops.front().r; rgb[1] = stops.front().g; rgb[2] = stops.front().b;
            } else if (t >= stops.back().offset) {
                rgb[0] = stops.back().r; rgb[1] = stops.back().g; rgb[2] = stops.back().b;
            } else {
                for (size_t i = 1; i < stops.size(); ++i) {
                    if (t > stops[i].offset) continue;
                    const GradientStop& a = stops[i - 1];
                    const GradientStop& b = stops[i];
                    const double span = b.offset - a.offset;
                    const float k = span > 0.0 ? static_cast<float>((t - a.offset) / span) : 0.0f;
                    rgb[0] = a.r + (b.r - a.r) * k;
                    rgb[1] = a.g + (b.g - a.g) * k;
                    rgb[2] = a.b + (b.b - a.b) * k;
                    break;
                }
            }
        }
        auto* line = reinterpret_cast<QRgb*>(image.scanLine(y));
        for (int x = 0; x < width; ++x) {
            // Rounding to the nearest level is floor(value + 0.5). A colour that is exactly a level (a flat stretch) gets no noise, so a flat black stays
            // black instead of speckling; every other value gets the full triangular dither.
            const float n = DitherTriangle(x, y) + 0.5f;
            const auto level = [n](float v) { return std::clamp(static_cast<int>(std::floor(v + (v == std::floor(v) ? 0.5f : n))), 0, 255); };
            const int r = level(rgb[0]);
            const int g = level(rgb[1]);
            const int b = level(rgb[2]);
            line[x] = qRgb(r, g, b);
        }
    }
    return image;
}

} // namespace hl2::gui
