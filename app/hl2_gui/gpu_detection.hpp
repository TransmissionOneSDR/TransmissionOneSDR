#pragma once

#include <string>
#include <vector>

// GPU detection (2026-09-10, user: "can you see if we can get more
// performance from lower end computers like my minisforum um690 with 32gb
// ram" - Ryzen 9 6900HX / Radeon 680M integrated, 8GB shared - then "can
// we have an optomize feature in our software"). Used by SettingsWindow's
// own "Optimize for This PC" action to recommend/apply lower-cost render
// settings on integrated graphics without the user having to know what
// GPU-Accelerated Spectrum/3D Waterfall/3D Terrain even are. Windows-only,
// like every other low-level Win32 call in this app (this project targets
// Windows exclusively - see main.cpp's own remarks).
//
// 2026-10-13 (user: the app must run on every Windows 11 computer and detect its graphics, internal or external): grown into a full
// picture of the PC's graphics - every adapter (laptops often have both an integrated and a dedicated one) with its make and driver
// version, whether Direct3D 11 and OpenGL 3.3 (what the GPU spectrum and 3D views need) really work on this PC, and a safety check
// at start-up that switches the GPU options off, with a notice, when they cannot work, so a PC with no graphics driver (Windows'
// "Basic Display Adapter"), a remote session or a virtual machine shows a working spectrum instead of a blank one.
namespace hl2::gui {

struct GpuInfo {
    std::string name;
    bool isIntegrated = false;
    /// False if DXGI enumeration failed entirely (no adapters found, or the
    /// DXGI factory itself couldn't be created) - callers should treat this
    /// as "unknown hardware", not silently assume integrated or dedicated.
    bool detected = false;
    unsigned long long dedicatedVideoMemoryBytes = 0;
    /// How isIntegrated was decided, for the diagnostic report: "shared memory (Direct3D 12)", "own video memory (Direct3D 12)" or
    /// "video memory size" (the fallback when Direct3D 12 could not be used).
    std::string method;
};

/// One display adapter of this PC, as DXGI reports it.
struct GpuAdapter {
    std::string name;
    std::string vendor;        // "NVIDIA", "AMD", "Intel", "Qualcomm", "Microsoft" or "Other"
    std::string driverVersion; // e.g. "31.0.15.5123", empty when the driver would not say
    bool isIntegrated = false; // uses system memory (onboard graphics) - false = a dedicated card (internal or external)
    bool isSoftware = false;   // Microsoft Basic Render Driver / WARP: no real graphics driver installed
    unsigned long long dedicatedVideoMemoryBytes = 0;
    unsigned long long sharedSystemMemoryBytes = 0;
};

struct GpuReport {
    std::vector<GpuAdapter> adapters;   // every adapter, real ones first
    int primaryIndex = -1;              // the real adapter with the most dedicated memory, -1 when none
    bool hasRealAdapter = false;        // at least one adapter that is not the software one
    bool d3d11Hardware = false;         // a hardware Direct3D 11 device can be created (needed by the Direct3D 11 renderer backend)
    std::string d3d11FeatureLevel;      // "11_1", "11_0", "10_1", "10_0" or empty
};

struct OpenGlProbe {
    bool usable = false;       // an OpenGL 3.3 core context really works (what the GPU spectrum and 3D views need)
    bool contextCreated = false;
    std::string version;       // GL_VERSION of the context that was made, empty if none
    std::string renderer;      // GL_RENDERER, e.g. "AMD Radeon(TM) Graphics" or "GDI Generic"
    std::string reason;        // plain-words reason when not usable
};

/// Detects the display adapter DXGI reports the most TRUE dedicated video
/// memory for (see gpu_detection.cpp's own remarks on why dedicated memory,
/// not WMI's AdapterRAM, is the right signal, and why picking the highest
/// naturally selects the real GPU over Microsoft's software/basic-render
/// adapter on a multi-adapter machine).
[[nodiscard]] GpuInfo DetectPrimaryGpu();

/// Every adapter plus the Direct3D 11 check. Cheap (a few milliseconds); does not need Qt.
[[nodiscard]] GpuReport DetectGpus();

/// Tries to make an OpenGL 3.3 core context on this PC (cached after the first call). Needs the QApplication to exist and must be called
/// on the GUI thread. Takes tens to a few hundred milliseconds the first time, so it is only called when a GPU option is on or being turned on.
[[nodiscard]] const OpenGlProbe& ProbeOpenGl();

/// Whether the GPU spectrum / 3D views can work with the chosen renderer backend (0 = OpenGL, 1 = Direct3D 11): the OpenGL probe for
/// OpenGL, the Direct3D 11 check for Direct3D 11. `reason` receives a plain-words explanation when it returns false.
[[nodiscard]] bool GpuRenderingUsable(int rendererBackend, std::string* reason = nullptr);

} // namespace hl2::gui
