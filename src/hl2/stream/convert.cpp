#include "hl2/stream/convert.hpp"

#include <algorithm>
#include <cmath>
#include <thread>

#include <emmintrin.h>

namespace hl2::stream {

namespace {

inline std::uint8_t Clamp8(int v) { return static_cast<std::uint8_t>(std::clamp(v, 0, 255)); }

// Luma of one row of BGRA pixels, 16 pixels per step (SSE2); the exact same arithmetic as the scalar tail below.
void LumaRow(const std::uint8_t* row, std::uint8_t* out, int width) {
    int x = 0;
    const __m128i mask = _mm_set1_epi32(0xFF);
    const __m128i kr = _mm_set1_epi32(47), kg = _mm_set1_epi32(157), kb = _mm_set1_epi32(16), kRound = _mm_set1_epi32(128), k16 = _mm_set1_epi32(16);
    auto four = [&](const std::uint8_t* p) {
        const __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p));
        const __m128i b = _mm_and_si128(v, mask);
        const __m128i g = _mm_and_si128(_mm_srli_epi32(v, 8), mask);
        const __m128i r = _mm_and_si128(_mm_srli_epi32(v, 16), mask);
        __m128i sum = _mm_add_epi16(_mm_add_epi16(_mm_mullo_epi16(r, kr), _mm_mullo_epi16(g, kg)), _mm_add_epi16(_mm_mullo_epi16(b, kb), kRound));   // at most 56228: fits 16 bits
        return _mm_add_epi16(_mm_srli_epi16(sum, 8), k16);
    };
    for (; x + 16 <= width; x += 16) {
        const __m128i a = _mm_packs_epi32(four(row + x * 4), four(row + x * 4 + 16));
        const __m128i b = _mm_packs_epi32(four(row + x * 4 + 32), four(row + x * 4 + 48));
        _mm_storeu_si128(reinterpret_cast<__m128i*>(out + x), _mm_packus_epi16(a, b));
    }
    for (; x < width; ++x) {
        const int b = row[x * 4], g = row[x * 4 + 1], r = row[x * 4 + 2];
        out[x] = Clamp8(16 + ((47 * r + 157 * g + 16 * b + 128) >> 8));
    }
}

} // namespace

namespace {

// Converts rows [y0, y1) (both even).
void ConvertBand(const std::uint8_t* bgra, int strideBytes, int width, int height, std::uint8_t* nv12, int y0, int y1) {
    std::uint8_t* yPlane = nv12;
    std::uint8_t* uvPlane = nv12 + static_cast<size_t>(width) * height;
    // BT.709, limited range, 8-bit fixed point (x256): Y = 16 + 0.1826 R + 0.6142 G + 0.0620 B, and so on.
    for (int y = y0; y < y1; ++y) {
        const std::uint8_t* row = bgra + static_cast<size_t>(y) * strideBytes;
        std::uint8_t* out = yPlane + static_cast<size_t>(y) * width;
        LumaRow(row, out, width);
    }
    for (int y = y0; y < y1; y += 2) {
        const std::uint8_t* row0 = bgra + static_cast<size_t>(y) * strideBytes;
        const std::uint8_t* row1 = row0 + strideBytes;
        std::uint8_t* out = uvPlane + static_cast<size_t>(y / 2) * width;
        for (int x = 0; x < width; x += 2) {
            const std::uint8_t* p0 = row0 + x * 4;
            const std::uint8_t* p1 = row1 + x * 4;
            int b = p0[0] + p0[4] + p1[0] + p1[4];
            int g = p0[1] + p0[5] + p1[1] + p1[5];
            int r = p0[2] + p0[6] + p1[2] + p1[6];
            b = (b + 2) >> 2;
            g = (g + 2) >> 2;
            r = (r + 2) >> 2;
            out[x] = Clamp8(128 + ((-26 * r - 86 * g + 112 * b + 128) >> 8));       // U (Cb)
            out[x + 1] = Clamp8(128 + ((112 * r - 102 * g - 10 * b + 128) >> 8));   // V (Cr)
        }
    }
}

} // namespace

void ConvertBgraToNv12(const std::uint8_t* bgra, int strideBytes, int width, int height, std::uint8_t* nv12) {
    // The chroma pass reads the pixel to the right and the row below every 2x2 block, and writes two chroma bytes per block: odd sizes would read and
    // write one pixel / one row past the picture. The header requires even sizes; refuse rather than touch memory outside the buffers.
    if (width <= 0 || height <= 0 || (width & 1) != 0 || (height & 1) != 0) return;
    // Big pictures are split into horizontal bands, one thread each (2 from 2K, 4 from 4K): at 4K one core alone cannot keep 30 pictures a second,
    // while smaller ones stay on one thread so the rest of the program keeps its cores.
    const long long pixels = static_cast<long long>(width) * height;
    const int threads = pixels >= 6000000 ? static_cast<int>(std::clamp(std::thread::hardware_concurrency(), 1u, 4u)) : (pixels >= 2500000 ? static_cast<int>(std::clamp(std::thread::hardware_concurrency(), 1u, 2u)) : 1);
    if (threads <= 1) {
        ConvertBand(bgra, strideBytes, width, height, nv12, 0, height);
        return;
    }
    std::vector<std::thread> workers;
    int y0 = 0;
    for (int t = 0; t < threads; ++t) {
        int y1 = (t == threads - 1) ? height : ((height * (t + 1) / threads) & ~1);
        if (t < threads - 1) workers.emplace_back([=] { ConvertBand(bgra, strideBytes, width, height, nv12, y0, y1); });
        else ConvertBand(bgra, strideBytes, width, height, nv12, y0, y1);
        y0 = y1;
    }
    for (auto& w : workers) w.join();
}

std::vector<std::int16_t> MonoFloatToStereoS16(std::span<const float> mono) {
    std::vector<std::int16_t> out(mono.size() * 2);
    for (size_t i = 0; i < mono.size(); ++i) {
        const float v = std::clamp(mono[i], -1.0f, 1.0f);
        const auto s = static_cast<std::int16_t>(std::lrintf(v * 32767.0f));
        out[2 * i] = s;
        out[2 * i + 1] = s;
    }
    return out;
}

void DrainWithCatchUp(std::deque<float>& queue, std::span<float> out, size_t target, double& fraction) {
    const size_t frames = out.size();
    if (queue.size() <= target) {
        fraction = 0.0;
        const size_t n = std::min(frames, queue.size());
        for (size_t i = 0; i < n; ++i) out[i] += queue[i];
        queue.erase(queue.begin(), queue.begin() + static_cast<std::ptrdiff_t>(n));
        return;
    }
    const double excess = static_cast<double>(queue.size() - target);
    const double ratio = 1.0 + std::min(0.02, excess / 20000.0);
    double pos = fraction;
    size_t i = 0;
    for (; i < frames; ++i) {
        const auto i0 = static_cast<size_t>(pos);
        if (i0 + 1 >= queue.size()) break;
        const auto t = static_cast<float>(pos - static_cast<double>(i0));
        out[i] += queue[i0] * (1.0f - t) + queue[i0 + 1] * t;
        pos += ratio;
    }
    const size_t used = std::min(static_cast<size_t>(pos), queue.size());
    fraction = pos - static_cast<double>(used);
    queue.erase(queue.begin(), queue.begin() + static_cast<std::ptrdiff_t>(used));
}

} // namespace hl2::stream
