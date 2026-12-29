#pragma once
// "Optimize for This PC", measured (2026-11-06; user: the optimiser must really set performance levels for weak laptops with shared
// graphics and use the extra power of strong machines, not just guess from integrated-vs-dedicated graphics).
//
// Three pieces: DetectHardwareProfile (cores, memory, display scale and refresh rate), MeasureRenderCost (really paints the spectrum and
// waterfall at this PC's current widget size with the user's own colour settings and times it) and RecommendRender (pure arithmetic: how
// many frames a second the GUI thread can afford, and which renderer). The arithmetic is separate so it can be unit-tested.
#include <algorithm>
#include <string>
#include <vector>

namespace hl2::gui {

struct HardwareProfile {
    int logicalCores = 4;
    double ramGb = 8.0;
    bool integratedGpu = false;   // shares system memory
    bool gpuUsable = true;        // a real driver with OpenGL 3.3 / Direct3D 11 that can draw the GPU spectrum
    double screenRefreshHz = 60.0;
    double displayScale = 1.0;    // 1.25 = Windows scaling 125 percent
};

struct RenderMeasurement {
    bool valid = false;
    double spectrumMs = 0.0;      // one spectrum paint (CPU renderer) at the measured size, median
    double waterfallMs = 0.0;     // one waterfall paint, median
    int spectrumWidthPx = 0;      // the size that was painted (logical pixels)
    int spectrumHeightPx = 0;
};

struct RenderRecommendation {
    bool gpuSpectrum = false;
    int spectrumFps = 30;
    int quality3d = 0;            // 0 low, 1 medium, 2 high
    int historyRows3d = 64;
    bool enable3d = false;        // whether the 3D views are worth switching on (never forced on, only left allowed)
    double estimatedFrameMs = 0;  // GUI-thread time per frame of the chosen path with two receivers open
    double estimatedLoadPercent = 0; // that frame time at the chosen frame rate, as a share of one core
    std::vector<std::string> reasons;
};

/// Snaps a frame rate down to the usual steps the Spectrum FPS box offers (15 .. 144).
inline int SnapFpsDown(double fps) {
    static const int kSteps[] = {15, 20, 24, 30, 40, 45, 60, 72, 90, 120, 144};
    int best = kSteps[0];
    for (int s : kSteps) if (s <= fps + 1e-9) best = s;
    return best;
}

/// The recommendation. receivers = how many receivers' spectrums to plan for (2 = both open, the worst case).
/// The GUI thread is also doing everything else (meters, overlays, windows), so only part of it is given to the spectrum:
/// budgetFraction of one frame interval, less a fixed allowance for the rest of the window.
inline RenderRecommendation RecommendRender(const HardwareProfile& hw, const RenderMeasurement& m, int receivers = 2) {
    RenderRecommendation r;
    constexpr double kOtherWindowMs = 1.5;   // overlays, meters, group boxes repainted with each frame (measured about 1.4 ms)
    const double budgetFraction = (hw.logicalCores >= 8 && hw.ramGb >= 16.0 && !hw.integratedGpu) ? 0.60 : 0.50;

    // Renderer: the GPU spectrum only on a real dedicated card whose driver works. Integrated graphics keep the CPU renderer (the
    // driver-quality risk the app already guards against) - the frame rate is what is tuned for them.
    r.gpuSpectrum = !hw.integratedGpu && hw.gpuUsable;
    if (hw.integratedGpu) r.reasons.push_back("Integrated graphics share system memory: the CPU spectrum is kept and the frame rate is chosen from the measured cost.");
    else if (!hw.gpuUsable) r.reasons.push_back("The graphics driver cannot draw the GPU spectrum here: the CPU spectrum is kept.");
    else r.reasons.push_back("A dedicated graphics card is available: the GPU draws the spectrum.");

    if (!m.valid) {
        // Nothing measured: fall back to the earlier fixed presets.
        r.spectrumFps = hw.integratedGpu ? 30 : 60;
    } else {
        const double perFrameCpu = receivers * (m.spectrumMs + m.waterfallMs) + kOtherWindowMs;
        const double perFrameGpu = receivers * m.waterfallMs + kOtherWindowMs + 0.5 * receivers;   // the GPU trace costs the GUI thread little
        r.estimatedFrameMs = r.gpuSpectrum ? perFrameGpu : perFrameCpu;
        double fps = 1000.0 * budgetFraction / std::max(0.5, r.estimatedFrameMs);
        // No point drawing faster than the screen shows, and the spectrum FFT workers have to keep up too: 120 at most on a strong PC
        // (many cores, plenty of memory, real graphics card), 60 elsewhere.
        const bool strongPc = hw.logicalCores >= 8 && hw.ramGb >= 16.0 && !hw.integratedGpu;
        fps = std::min(fps, std::max(30.0, std::min(hw.screenRefreshHz, strongPc ? 120.0 : 60.0)));
        r.spectrumFps = SnapFpsDown(std::max(15.0, fps));
        r.estimatedLoadPercent = r.estimatedFrameMs * r.spectrumFps / 10.0;
        if (r.estimatedFrameMs * 15.0 / 10.0 > 100.0 * budgetFraction)
            r.reasons.push_back("Even 15 frames a second is heavy at this size: a smaller spectrum window or the waterfall switched off would help.");
    }

    // 3D views: only worth enabling with a dedicated card and some CPU/RAM headroom; low everywhere else.
    const bool strong = !hw.integratedGpu && hw.gpuUsable && hw.logicalCores >= 6 && hw.ramGb >= 12.0;
    r.enable3d = strong;
    r.quality3d = strong ? 2 : (hw.integratedGpu || hw.logicalCores <= 4 ? 0 : 1);
    r.historyRows3d = strong ? 256 : (r.quality3d == 0 ? 64 : 128);
    if (strong) r.reasons.push_back("Plenty of cores and memory: 3D views get their high-quality settings.");
    else if (hw.logicalCores <= 4 || hw.ramGb < 8.0) r.reasons.push_back("Few cores or little memory: 3D views get their lightest settings.");
    return r;
}

/// Reads this PC's cores, memory, display scale and refresh rate (the graphics fields are filled by the caller from gpu_detection).
HardwareProfile DetectHardwareProfile();

/// Paints a spectrum and a waterfall of the given logical size several times (with the user's own colour settings, random-looking data) and
/// returns the median paint times. Takes roughly a tenth of a second. Overlays, HUDs and the other windows are not part of it.
RenderMeasurement MeasureRenderCost(int spectrumWidthPx, int spectrumHeightPx, int waterfallWidthPx, int waterfallHeightPx);

} // namespace hl2::gui
