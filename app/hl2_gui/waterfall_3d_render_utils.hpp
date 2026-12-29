#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

#include <QString>
#include <QStringList>

#include "custom_gradient.hpp"

// 3D waterfall rendering utilities, 2026-08-31 - pure, QtCore-only helpers
// factored out of waterfall_3d_widget.cpp/hpp so they're directly
// unit-testable (same "pure logic split from the QOpenGLWidget" precedent
// as weather_forecast.hpp/operator_profile.hpp - see tests/CMakeLists.txt's
// own remarks on why those live here rather than in tests/gui/ requiring a
// real GL context). Everything in this file is free of QOpenGLWidget/GL
// calls entirely.
//
// Rework context: the user asked for "a different style of 3d waterfall as
// the one we have is not great" PLUS three concrete axes (color/gradient
// options, history depth & mesh quality, lighting & rendering style) - see
// waterfall_3d_widget.hpp's own header remarks for the full rendering-side
// design. This header carries the parts of that rework that don't need a
// live GL context: the mesh-density quality presets, the 3D-specific
// gradient library (separate from MeterGradientColor's own presets - the
// user explicitly asked for gradients "independent of the existing... rx
// meters" gradient system), and the row-smoothing math.
namespace hl2::gui {

// Mesh density presets, 2026-08-31 (user: "adjustable mesh density...
// performance-vs-quality tradeoff controls") - the texture that actually
// holds spectrum history stays a fixed, generous size regardless (see
// Waterfall3DWidget::kTextureCols/kTextureRows's own remarks); only the
// VISIBLE MESH's own vertex count changes here, GL_LINEAR sampling of the
// texture means fewer mesh vertices still reads as smooth, just with softer
// terrain detail - this is a real triangle-count/fill-rate tradeoff, not a
// texture-resolution one.
enum class Waterfall3DQuality { Low, Medium, High, Ultra };

struct MeshDimensions {
    int cols = 0;
    int rows = 0; // vertex rows spanning the visible history depth, NOT the texture's own row capacity
};

// Medium matches this feature's original 2026-08-24 fixed grid (128x96) -
// kept as the middle tier so an existing session's "feels about right"
// performance is still available, not silently changed out from under it.
inline MeshDimensions ResolveMeshDimensions(Waterfall3DQuality quality) {
    switch (quality) {
        case Waterfall3DQuality::Low: return {64, 48};
        case Waterfall3DQuality::Medium: return {128, 96};
        case Waterfall3DQuality::High: return {192, 144};
        case Waterfall3DQuality::Ultra: return {256, 192};
    }
    return {128, 96};
}

inline QString Waterfall3DQualityName(Waterfall3DQuality quality) {
    switch (quality) {
        case Waterfall3DQuality::Low: return QStringLiteral("Low");
        case Waterfall3DQuality::Medium: return QStringLiteral("Medium");
        case Waterfall3DQuality::High: return QStringLiteral("High");
        case Waterfall3DQuality::Ultra: return QStringLiteral("Ultra");
    }
    return QStringLiteral("Medium");
}

inline Waterfall3DQuality Waterfall3DQualityFromInt(int value) {
    switch (value) {
        case 0: return Waterfall3DQuality::Low;
        case 2: return Waterfall3DQuality::High;
        case 3: return Waterfall3DQuality::Ultra;
        default: return Waterfall3DQuality::Medium;
    }
}

// The two ways the 3D waterfall is drawn (the solid, wireframe, grid and ridge-line surfaces were removed 2026-12-04, user).
// Holographic (2026-11-29, user: the FTDX10's see-through 3D display): no surface at all. One upright glowing line per point on
// black, added together where they overlap, the floor narrowing into the distance between two grid walls. See HologramVertices.
// Dots (2026-12-01): the same view with only a short mark at the top of each streak, some of the weak ones left out.
// The numbers are the ones saved in the settings.
enum class Waterfall3DMeshStyle { Holographic = 4, Dots = 5, StackedLines = 6 };

/// A saved style that no longer exists reads as Holographic.
inline Waterfall3DMeshStyle Waterfall3DMeshStyleFromInt(int value) {
    if (value == static_cast<int>(Waterfall3DMeshStyle::Dots)) return Waterfall3DMeshStyle::Dots;
    if (value == static_cast<int>(Waterfall3DMeshStyle::StackedLines)) return Waterfall3DMeshStyle::StackedLines;
    return Waterfall3DMeshStyle::Holographic;
}

/// The style as the shaders know it: 3 = holographic, 4 = dots, 5 = stacked lines.
inline int Waterfall3DShaderMode(Waterfall3DMeshStyle style) {
    return style == Waterfall3DMeshStyle::Dots ? 4 : style == Waterfall3DMeshStyle::StackedLines ? 5 : 3;
}

/// Holographic style: how wide the farthest row is drawn, as a part of the nearest (which spans the view, in line with the spectrum).
/// The shaders carry the same number.
inline constexpr float kHologramFarWidth = 0.62f;

/// The gradient level whose colour the foot of every holographic streak (and the noise dots) takes; the tip takes the signal's own.
inline constexpr float kHologramFootLevel = 0.4f;

/// Floor lift (0..1): how far down the level scale the holographic streaks start, so that weak signals rise out of the noise.
/// The shaders carry the same numbers.
inline constexpr float HologramSignalStart(float floorLift) { return 0.22f - 0.18f * std::clamp(floorLift, 0.0f, 1.0f); }

/// Holographic heights go on past the top of the colour range, this many ranges above its foot (2026-12-01, user: stronger signals
/// did not stand higher than weaker ones: everything above the range's top, -80 dB by default, was one height). With the default
/// -130..-80 range the tallest streak is now -40 dB. The shaders carry the same number.
inline constexpr float kHologramHeadroom = 1.8f;

/// The level as the history texture's alpha holds it (0..1), which the holographic style makes its height from.
inline float HologramLevel(float db, float minDb, float maxDb) {
    if (!(maxDb > minDb)) return 0.0f;
    const float level = (db - minDb) / ((maxDb - minDb) * kHologramHeadroom);
    return std::isfinite(level) ? std::clamp(level, 0.0f, 1.0f) : 0.0f;
}

/// The level (dB) a holographic streak of this height stands for: 0 = the floor (where streaks start), 1 = the top rail of the
/// side walls. The reverse of the shaders' own height rule: height = signalPart ^ 0.9.
inline float HologramDbAtHeight(float height, float minDb, float maxDb, float floorLift) {
    const float signalPart = std::pow(std::clamp(height, 0.0f, 1.0f), 1.0f / 0.9f);
    const float start = HologramSignalStart(floorLift);
    return minDb + (start + signalPart * (kHologramHeadroom - start)) * (maxDb - minDb);
}

/// Where that height is on the nearest edge of the walls, in clip space (-1 bottom .. 1 top). The shaders carry the same numbers.
inline float HologramFrontY(float height, float heightScale) { return -0.97f + height * heightScale * 1.25f; }

/// The side walls have a rail at the floor and at each third of the height.
inline constexpr int kHologramScaleSteps = 3;

/// What a holographic vertex is, packed with its depth (0..1) as v = kind * 2 + depth.
enum class HologramVertexKind { StreakFoot = 0, StreakTip = 1, GridFloor = 2, GridWall = 3, LinePoint = 4 };

struct HologramVertex {
    float u, v;
};

/// How much of a holographic streak's height this level gives (0..1), before the shaders' own curve. `level` is
/// HologramLevel's 0..1. The shaders carry the same rule.
inline float HologramSignalPart(float level, float floorLift) {
    const float start = HologramSignalStart(floorLift);
    return std::clamp((level * kHologramHeadroom - start) / (kHologramHeadroom - start), 0.0f, 1.0f);
}

/// How brightly each streak is drawn, from how tall the streaks are on average. The streaks' light is added together, and the
/// taller they are the more of them lie over each other: one fixed brightness left the view dark with the levels set high and
/// washed it out to white with them low (2026-12-01, user: too dark even with every setting turned up).
inline float HologramExposure(float meanSignalPart, float heightScale) {
    const float overlap = std::max(meanSignalPart, 0.0f) * std::max(heightScale, 0.0f);
    return std::clamp(0.026f / std::max(overlap, 0.001f), 0.075f, 0.85f);
}

/// Where one row's streaks stand across the view (u, 0..1). `depth` is 0 at the front row, 1 at the back. With a known width in
/// screen pixels the row has one streak on the middle of every pixel it covers (each row is drawn narrower than the one in front,
/// so it has its own set). 2026-12-01 (user: a comb of lines and dark patches at the front, and too dark): a fixed 512 or so
/// streaks left black pixels between them, three out of four on a wide screen, and rows with gaps made patterns against each
/// other. A streak reads the data at its own place, so signals stay at their frequency. With no width: `wanted`, evenly spread.
inline std::vector<float> HologramColumnPositions(int wanted, int pixelWidth, float depth = 0.0f) {
    std::vector<float> out;
    if (pixelWidth < 4) {
        for (int col = 0; wanted >= 2 && col < wanted; ++col) out.push_back(static_cast<float>(col) / (wanted - 1));
        return out;
    }
    const double scale = 1.0 / (1.0 + std::clamp(depth, 0.0f, 1.0f) * (1.0 / static_cast<double>(kHologramFarWidth) - 1.0));
    const double rowPixels = scale * pixelWidth;
    const double left = (pixelWidth - rowPixels) / 2.0;
    const int first = static_cast<int>(std::ceil(left - 0.5));
    const int last = static_cast<int>(std::floor(left + rowPixels - 0.5));
    for (int pixel = first; pixel <= last; ++pixel) out.push_back(static_cast<float>(std::clamp((pixel + 0.5 - left) / rowPixels, 0.0, 1.0)));
    return out;
}

/// How many vertices at the start of HologramVertices make up the two side walls (their rails, posts and floor edges): drawing from this
/// vertex on leaves the walls out and keeps every streak. A test checks the number against the real list.
inline constexpr int kHologramGridVertices = 40;

inline HologramVertex MakeHologramVertex(float u, HologramVertexKind kind, float depth) {
    return {u, static_cast<float>(static_cast<int>(kind)) * 2.0f + depth};
}

/// The two side walls, which every 3D line list starts with (kHologramGridVertices of them).
inline void AppendHologramWalls(std::vector<HologramVertex>& out) {
    const auto vertex = [&out](float u, HologramVertexKind kind, float depth) {
        out.push_back(MakeHologramVertex(u, kind, depth));
    };
    constexpr int kPosts = 5;    // wall uprights are this many steps apart, front to back
    constexpr int kLevels = 3;   // wall rails above the floor
    for (const float side : {0.0f, 1.0f}) {
        for (int i = 0; i <= kPosts; ++i) {
            const float depth = static_cast<float>(i) / kPosts;
            vertex(side, HologramVertexKind::GridFloor, depth);
            vertex(side, HologramVertexKind::GridWall, depth);
        }
        vertex(side, HologramVertexKind::GridFloor, 0.0f);
        vertex(side, HologramVertexKind::GridFloor, 1.0f);
        // A wall rail: u carries its height as a part of the wall (below 0 = left wall, above 1 = right wall).
        for (int level = 1; level <= kLevels; ++level) {
            const float height = static_cast<float>(level) / kLevels;
            const float coded = side > 0.5f ? 1.0f + height : -height;
            vertex(coded, HologramVertexKind::GridWall, 0.0f);
            vertex(coded, HologramVertexKind::GridWall, 1.0f);
        }
    }
}

/// The holographic style's line list (two vertices a line): the grid first (the two side walls),
/// then one upright streak for each column of each row, from the farthest row to the nearest.
inline std::vector<HologramVertex> HologramVertices(int cols, int rows, int pixelWidth = 0) {
    std::vector<HologramVertex> out;
    if (cols < 2 || rows < 2) return out;
    AppendHologramWalls(out);
    // No lines across the floor, front or back (user, 2026-11-29): only the two side walls.
    for (int row = rows - 1; row >= 0; --row) {
        const float depth = static_cast<float>(row) / (rows - 1);
        for (const float u : HologramColumnPositions(cols, pixelWidth, depth)) {
            out.push_back(MakeHologramVertex(u, HologramVertexKind::StreakFoot, depth));
            out.push_back(MakeHologramVertex(u, HologramVertexKind::StreakTip, depth));
        }
    }
    return out;
}

/// Holographic and dots styles: how many history rows lie between one drawn row and the next. Above 1 the shaders look
/// through all of them, so that a brief signal is not lost between two drawn rows.
inline float HologramRowStep(int historyRows, int meshRows) {
    return meshRows > 1 ? static_cast<float>(historyRows) / static_cast<float>(meshRows - 1) : 0.0f;
}

/// Stacked lines style: how many spectrum traces stand behind each other. No more than the mesh rows of the lowest Quality,
/// so that every Quality draws this many; the shaders rely on that (they carry the number) to leave no history row out.
inline constexpr int kStackedLineCount = 48;

/// The stacked lines style's line list: the side walls, then one spectrum trace for each drawn row, farthest first, as
/// line segments from one column to the next.
inline std::vector<HologramVertex> StackedLineVertices(int cols, int rows, int pixelWidth = 0) {
    std::vector<HologramVertex> out;
    if (cols < 2 || rows < 2) return out;
    AppendHologramWalls(out);
    const int lines = std::min(rows, kStackedLineCount);
    for (int line = lines - 1; line >= 0; --line) {
        const float depth = static_cast<float>(line) / (lines - 1);
        const std::vector<float> columns = HologramColumnPositions(cols, pixelWidth, depth);
        for (std::size_t i = 1; i < columns.size(); ++i) {
            out.push_back(MakeHologramVertex(columns[i - 1], HologramVertexKind::LinePoint, depth));
            out.push_back(MakeHologramVertex(columns[i], HologramVertexKind::LinePoint, depth));
        }
    }
    return out;
}

/// The line list the chosen style is drawn from.
inline std::vector<HologramVertex> Waterfall3DVertices(Waterfall3DMeshStyle style, int cols, int rows, int pixelWidth = 0) {
    return style == Waterfall3DMeshStyle::StackedLines ? StackedLineVertices(cols, rows, pixelWidth)
                                                       : HologramVertices(cols, rows, pixelWidth);
}

// Camera presets (2026-10-17): Angled = the original fixed 3/4 view; Raised = steeper; Overhead = nearly straight down, so a weak
// signal can never hide behind a strong one (the terrain colouring still shows everything, like the flat waterfall).
enum class Waterfall3DCamera { Angled, Raised, Overhead };

inline Waterfall3DCamera Waterfall3DCameraFromInt(int value) {
    switch (value) {
        case 1: return Waterfall3DCamera::Raised;
        case 2: return Waterfall3DCamera::Overhead;
        default: return Waterfall3DCamera::Angled;
    }
}

struct Waterfall3DCameraView {
    float eye[3];
    float target[3];
    float up[3];
};

inline Waterfall3DCameraView Waterfall3DCameraViewFor(Waterfall3DCamera camera) {
    switch (camera) {
        case Waterfall3DCamera::Raised: return {{0.0f, 1.9f, 0.15f}, {0.0f, 0.0f, -1.3f}, {0.0f, 1.0f, 0.0f}};
        case Waterfall3DCamera::Overhead: return {{0.0f, 2.6f, -0.9f}, {0.0f, 0.0f, -1.1f}, {0.0f, 1.0f, 0.0f}};
        default: return {{0.0f, 1.17f, 0.75f}, {0.0f, 0.07f, -1.6f}, {0.0f, 1.0f, 0.0f}};
    }
}

// Dedicated 3D-terrain gradient library, 2026-08-31 (user: "more/custom
// color gradients specific to the 3D mesh, independent of the existing 2D
// waterfall's own gradient system") - the ORIGINAL 2026-08-24 implementation
// read whatever MeterGradientPreset happened to be selected for the RX/TX
// meters elsewhere in the app (see waterfall_3d_widget.cpp's own git-blame
// remarks on MeterGradientColor) - a real, if low-consequence, coupling:
// changing the meter gradient silently reskinned the terrain too, with no
// way to pick a different look for each. These four presets are the
// terrain's own, selected independently (Waterfall3DGradientPreset qApp
// property, mirroring the exact same "custom library wins if selected,
// otherwise fall back to a named built-in" precedent MeterGradientColor/
// SpectrumWidget::GetSpectrumFillColor already established - see
// waterfall_3d_widget.cpp's own Waterfall3DGradientColor for the consumer).
//
// Offset convention matches every other consumer of this shared
// GradientStop struct in this codebase (custom_gradient.hpp's own remarks,
// SpectrumWidget::GetSpectrumFillColor's own "0.0 at trace top" remark):
// offset 0.0 = peak/loudest/tallest, 1.0 = floor/quietest - the caller
// flips its own height/loudness fraction (`1.0 - t`) at the lookup site,
// not by inverting the stops themselves.
inline QStringList Waterfall3DBuiltinGradientNames() {
    return {"Classic Terrain", "Thermal", "Ocean Depth", "Arctic Mono", "Holo Violet", "Holo Red / Blue", "Holo Green"};
}

inline std::vector<GradientStop> Waterfall3DBuiltinGradientStops(const QString& presetName) {
    // The three "Holo" schemes are meant for the holographic style (like the FTDX10's colour choices): offset 0.6 is the colour at
    // the foot of its streaks (level 0.4, kHologramFootLevel), offset 0 the colour of the tallest. Dark below, for the other styles.
    if (presetName == "Holo Violet") {
        return {{0.0, 0x70, 0x90, 0xff}, {0.30, 0x6a, 0x4c, 0xff}, {0.60, 0xdb, 0x14, 0xf2}, {1.0, 0x0a, 0x00, 0x14}};
    }
    if (presetName == "Holo Red / Blue") {
        return {{0.0, 0xff, 0x2a, 0x2a}, {0.30, 0xb0, 0x20, 0x90}, {0.60, 0x28, 0x48, 0xff}, {1.0, 0x00, 0x02, 0x16}};
    }
    if (presetName == "Holo Green") {
        return {{0.0, 0xd8, 0xff, 0x70}, {0.30, 0x30, 0xf0, 0x50}, {0.60, 0x00, 0xa8, 0x90}, {1.0, 0x00, 0x0c, 0x0a}};
    }
    if (presetName == "Thermal") {
        // Classic FLIR-style thermal ramp - white-hot peaks fading through
        // orange/red down to near-black floor. Chosen as the NEW default
        // (see Waterfall3DWidget's own header remarks on why) - high
        // contrast between peak and floor reads clearly even before
        // per-fragment lighting is added on top, and it's a genuinely
        // different visual identity from anything else in this app's own
        // gradient presets (meters/spectrum), which was the actual ask.
        return {
            {0.0, 0xff, 0xf4, 0xc2}, // white-hot peak
            {0.18, 0xff, 0xd3, 0x3d},
            {0.40, 0xff, 0x8c, 0x1a},
            {0.65, 0xcc, 0x2b, 0x1a},
            {0.85, 0x4a, 0x0a, 0x1a},
            {1.0, 0x08, 0x02, 0x06}, // near-black floor
        };
    }
    if (presetName == "Ocean Depth") {
        return {
            {0.0, 0xe8, 0xff, 0xfa}, // sea-foam white peak
            {0.25, 0x4d, 0xe6, 0xd8},
            {0.55, 0x14, 0x8a, 0xb0},
            {0.80, 0x0b, 0x3b, 0x6b},
            {1.0, 0x01, 0x08, 0x1a}, // deep-ocean-black floor
        };
    }
    if (presetName == "Arctic Mono") {
        return {
            {0.0, 0xff, 0xff, 0xff}, // ice-white peak
            {0.35, 0xb8, 0xd6, 0xef},
            {0.70, 0x4f, 0x6f, 0x93},
            {1.0, 0x0e, 0x16, 0x24}, // slate floor
        };
    }
    // "Classic Terrain" and any unrecognized name - byte-for-byte the same
    // stops as MeterGradientColor's own "Classic VU" preset, preserving
    // this feature's original look as an explicit choice rather than a
    // live-linked default.
    return {
        {0.0, 0x4c, 0xaf, 0x7d},
        {0.55, 0x4c, 0xaf, 0x7d},
        {0.78, 0xe0, 0xa0, 0x30},
        {1.0, 0xd9, 0x4f, 0x3f},
    };
}

/// Streaks across the holographic view while its width in pixels is not yet known (once it is, there is one on every pixel, see
/// HologramColumnPositions): four for each mesh column, up to the history texture's 512 columns.
inline int HologramColumns(Waterfall3DQuality quality) { return std::min(ResolveMeshDimensions(quality).cols * 4, 512); }

// Fits one spectrum row (any length) to the history texture's column count, 2026-11-02. A 4K screen gives rows of 3840 values for
// 512 columns; picking one value per column (the old way) skipped 6 of every 7, so a narrow signal fell between the picks and
// flickered in and out of the terrain. Each column now takes the strongest value of the source values it covers (peaks survive,
// like a spectrum's peak decimation). A row shorter than the column count repeats its nearest value.
inline std::vector<float> ResampleRowPeak(const std::vector<float>& row, int cols) {
    std::vector<float> out(static_cast<size_t>(std::max(cols, 0)));
    if (row.empty() || cols <= 0) return out;
    const size_t n = row.size();
    for (int col = 0; col < cols; ++col) {
        const size_t lo = std::min((static_cast<size_t>(col) * n) / static_cast<size_t>(cols), n - 1);
        const size_t hi = std::clamp((static_cast<size_t>(col + 1) * n) / static_cast<size_t>(cols), lo + 1, n);
        out[static_cast<size_t>(col)] = *std::max_element(row.begin() + static_cast<std::ptrdiff_t>(lo), row.begin() + static_cast<std::ptrdiff_t>(hi));
    }
    return out;
}

// Row smoothing, 2026-08-31 (user: "adjustable mesh density/smoothing") - a
// symmetric moving-average box blur applied to one row's per-column dB
// values BEFORE they're mapped to gradient color and written into the
// history texture. Softens single-column noise spikes into the surrounding
// terrain rather than letting them read as sharp, isolated needles - pure
// and GL-free so it's directly testable. radius <= 0 is a no-op (returns
// the input unchanged) - the caller's "Smooth Terrain" checkbox maps
// straight to radius 0 vs 1, no separate enable flag needed here.
inline std::vector<float> SmoothRowValues(const std::vector<float>& values, int radius) {
    if (radius <= 0 || values.size() < 2) return values;
    const int n = static_cast<int>(values.size());
    std::vector<float> out(values.size());
    for (int i = 0; i < n; ++i) {
        float sum = 0.0f;
        int count = 0;
        for (int k = -radius; k <= radius; ++k) {
            int idx = i + k;
            if (idx < 0 || idx >= n) continue; // edge-clamp by omission, not wraparound - a band edge shouldn't blend with the opposite edge
            sum += values[static_cast<size_t>(idx)];
            ++count;
        }
        out[static_cast<size_t>(i)] = count > 0 ? sum / static_cast<float>(count) : values[static_cast<size_t>(i)];
    }
    return out;
}

/// The levels (dB) behind the 3D waterfall's history texture, newest row first, so a new level range can recolour all of it.
class Waterfall3DHistory {
public:
    using Palette = std::array<std::array<std::uint8_t, 3>, 256>;   // quietest first

    Waterfall3DHistory(int cols, int rows) : _cols(cols), _rows(rows) {}

    void Push(const std::vector<float>& columnDb) {
        if (static_cast<int>(columnDb.size()) != _cols) return;
        if (_db.empty()) _db.assign(static_cast<size_t>(_cols) * static_cast<size_t>(_rows), 0.0f);
        _head = (_head + _rows - 1) % _rows;
        std::copy(columnDb.begin(), columnDb.end(), _db.begin() + static_cast<std::ptrdiff_t>(_head) * _cols);
        _filled = std::min(_filled + 1, _rows);
    }
    [[nodiscard]] bool Empty() const { return _filled == 0; }

    /// The average streak height (HologramSignalPart) over the rows held, sampled, for this range. 0 with nothing held.
    [[nodiscard]] float MeanSignalPart(float minDb, float maxDb, float floorLift) const {
        double sum = 0.0;
        int count = 0;
        for (int row = 0; row < _filled; row += 4) {
            const float* levels = _db.data() + static_cast<std::ptrdiff_t>((_head + row) % _rows) * _cols;
            for (int col = row % 7; col < _cols; col += 7, ++count) sum += HologramSignalPart(HologramLevel(levels[col], minDb, maxDb), floorLift);
        }
        return count > 0 ? static_cast<float>(sum / count) : 0.0f;
    }

    /// The whole texture (RGBA8, row 0 = newest, alpha = level) for this range. Rows never filled, and levels that are not numbers, get the quietest colour.
    [[nodiscard]] std::vector<std::uint8_t> Pixels(float minDb, float maxDb, const Palette& palette) const {
        std::vector<std::uint8_t> out(static_cast<size_t>(_cols) * static_cast<size_t>(_rows) * 4);
        const float scale = maxDb > minDb ? 255.0f / (maxDb - minDb) : 0.0f;
        for (int row = 0; row < _rows; ++row) {
            const float* levels = row < _filled ? _db.data() + static_cast<std::ptrdiff_t>((_head + row) % _rows) * _cols : nullptr;
            for (int col = 0; col < _cols; ++col) {
                float t = levels ? (levels[col] - minDb) * scale : 0.0f;
                t = std::isfinite(t) ? std::clamp(t, 0.0f, 255.0f) : 0.0f;
                const auto& colour = palette[static_cast<size_t>(t + 0.5f)];
                std::uint8_t* pixel = out.data() + (static_cast<size_t>(row) * static_cast<size_t>(_cols) + static_cast<size_t>(col)) * 4;
                pixel[0] = colour[0];
                pixel[1] = colour[1];
                pixel[2] = colour[2];
                // The level itself, with headroom above the colour range: the holographic style's height, whatever the gradient.
                pixel[3] = static_cast<std::uint8_t>((levels ? HologramLevel(levels[col], minDb, maxDb) : 0.0f) * 255.0f + 0.5f);
            }
        }
        return out;
    }

private:
    int _cols;
    int _rows;
    int _head = 0;
    int _filled = 0;
    std::vector<float> _db;
};

} // namespace hl2::gui
