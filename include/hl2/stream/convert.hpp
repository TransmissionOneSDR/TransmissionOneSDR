#pragma once

#include <cstdint>
#include <deque>
#include <span>
#include <vector>

// Pixel and sample format conversions for the live stream encoders. Plain C++.
namespace hl2::stream {

/// Converts a 32-bit BGRA picture (rows `strideBytes` apart) to NV12 (a full-size Y plane followed by an interleaved half-size UV plane),
/// BT.709 limited range, the colour space YouTube expects for HD. `width` and `height` must be even. `nv12` receives width * height * 3 / 2 bytes.
void ConvertBgraToNv12(const std::uint8_t* bgra, int strideBytes, int width, int height, std::uint8_t* nv12);

/// Mono float samples (-1..1) to interleaved 16-bit stereo (the same sample in both channels), clipped.
[[nodiscard]] std::vector<std::int16_t> MonoFloatToStereoS16(std::span<const float> mono);

/// Adds `frames` samples taken from the front of `queue` into `out` (which already holds `frames` values) and removes what was used. While the queue holds more
/// than `target` samples (the source runs slightly faster than the stream clock) it is read a little faster, up to 2 %, by linear interpolation, so the surplus
/// drains away smoothly instead of becoming lag; at or under the target it is a plain copy. `fraction` carries the read position between calls.
void DrainWithCatchUp(std::deque<float>& queue, std::span<float> out, size_t target, double& fraction);

} // namespace hl2::stream
