#pragma once

#include <cstdint>
#include <vector>

// SSTV (slow-scan television) transmit audio, 2026-11-03: Martin M1 / M2, Scottie S1 / S2, Robot 36 / 72 colour and PD50 / 90 / 120 /
// 160 / 180 / 240 / 290. A picture goes in as 8-bit RGB, the audio comes out as one frequency-modulated tone (phase continuous): a VIS
// header that tells the receiver which mode follows, then the lines. 1500 Hz is black, 2300 Hz is full brightness, 1200 Hz is sync.
// Qt-free; the picture is scaled to SstvWidth(mode) x SstvHeight(mode) by the caller. sstv_decoder.hpp reads the same modes back.
namespace hl2::textmodes {

enum class SstvMode {
    MartinM1, MartinM2, ScottieS1, ScottieS2, Robot36, Robot72, Pd50, Pd90, Pd120, Pd160, Pd180, Pd240, Pd290
};

inline constexpr int kSstvWidth = 320;   // the width of the original modes; PD120 and up are wider (see SstvWidth)
inline constexpr int kSstvModeCount = 13;

/// How a line is built.
enum class SstvKind { Martin, Scottie, Robot36, Robot72, Pd };

struct SstvSpec {
    SstvMode mode;
    const char* name;
    int vis;
    int width;
    int height;
    SstvKind kind;
    double scanSeconds; // Martin / Scottie: one colour scan; PD: one component scan (Y, R-Y, B-Y); Robot: unused
};

[[nodiscard]] const SstvSpec& SstvSpecOf(SstvMode mode);

/// Picture size in pixels: 320 x 256 for Martin and Scottie, 320 x 240 for Robot, 320 x 256 for PD50 / PD90, 640 x 496 for PD120 / 180 / 240,
/// 512 x 400 for PD160 and 800 x 616 for PD290.
[[nodiscard]] int SstvWidth(SstvMode mode);
[[nodiscard]] int SstvHeight(SstvMode mode);

/// "Martin M1" and so on.
[[nodiscard]] const char* SstvModeName(SstvMode mode);

/// The VIS code of a mode (44 Martin M1, 40 Martin M2, 60 Scottie S1, 56 Scottie S2, 8 Robot 36, 12 Robot 72, 93 PD50 ...).
[[nodiscard]] int SstvVisCode(SstvMode mode);

/// Seconds the whole transmission lasts (VIS header included): about 115 s Martin M1, 59 s M2, 110 s Scottie S1, 72 s S2, 37 s Robot 36,
/// 73 s Robot 72, 50 s PD50, 91 s PD90, 127 s PD120, 162 s PD160, 188 s PD180, 249 s PD240, 290 s PD290.
[[nodiscard]] double SstvDurationSeconds(SstvMode mode);

/// `rgb` is SstvWidth(mode) * SstvHeight(mode) * 3 bytes, row by row, R G B per pixel; anything else gives empty audio. Peak 0.9.
[[nodiscard]] std::vector<float> GenerateSstvAudio(const std::vector<std::uint8_t>& rgb, SstvMode mode, double sampleRate);

/// The bands SSTV is used on and their usual (European) calling frequencies: 0 = 80 m 3730 kHz, 1 = 40 m 7043, 2 = 20 m 14230, 3 = 15 m 21340, 4 = 10 m 28680.
/// Below 10 MHz (80 and 40 m) SSTV is sent on lower sideband, above it on upper sideband.
inline constexpr int kSstvBandCount = 5;
/// `americas`: 80 m is 3845 kHz and 40 m is 7171 kHz there; the other bands are the same everywhere.
[[nodiscard]] double SstvBandKhz(int band, bool americas = false);   // 0 for a band number out of range
[[nodiscard]] const char* SstvBandName(int band);            // "80 m" and so on, "" out of range
[[nodiscard]] bool SstvBandIsLowerSideband(int band);
/// The next band after `current` (-1 = none yet) whose bit is set in `mask` (bit 0 = 80 m ... bit 4 = 10 m), going 80 m, 40 m ... 10 m and round again; -1 if the mask
/// has no band. A mask with one band keeps returning that band.
[[nodiscard]] int NextSstvScanBand(int current, int mask);

/// The colour used by Robot and PD: Y (16..235), R-Y and B-Y (16..240, 128 = grey) from RGB, and back. Shared by the sender and the receiver.
void SstvRgbToYuv(double r, double g, double b, double& y, double& ry, double& by);
void SstvYuvToRgb(double y, double ry, double by, double& r, double& g, double& b);

} // namespace hl2::textmodes
