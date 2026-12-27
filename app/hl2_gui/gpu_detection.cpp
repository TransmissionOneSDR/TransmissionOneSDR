#include "gpu_detection.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <d3d12.h>
#include <dxgi.h>
#else
#include <filesystem>
#include <fstream>
#endif

#include <algorithm>
#include <cstdio>
#include <iterator>

#include <QByteArray>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QSurfaceFormat>

namespace hl2::gui {

namespace {

#ifdef _WIN32
std::string WideToUtf8(const wchar_t* wide) {
    if (!wide) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string result(static_cast<size_t>(len) - 1, '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide, -1, result.data(), len, nullptr, nullptr);
    return result;
}

// Real threshold reasoning: DXGI's own DedicatedVideoMemory field is the
// correct modern signal for "does this adapter have its own VRAM" - unlike
// WMI's Win32_VideoController.AdapterRAM (known to misreport/cap on modern
// drivers, and conflates dedicated with shared memory on some integrated
// parts). Even budget dedicated GPUs report several hundred MB to multiple
// GB of TRUE dedicated memory; integrated parts (Intel UHD/Iris, AMD Radeon
// Graphics on Ryzen APUs like this project's own UM690/680M reference
// machine) report their large "8GB shared" figure as SharedSystemMemory,
// not DedicatedVideoMemory, which typically comes back well under 512MB
// (often a small BIOS-configured UMA carve-out, sometimes near-zero).
// 512MB sits safely below any real dedicated GPU and above any real
// integrated part's own dedicated carve-out.
constexpr unsigned long long kIntegratedThresholdBytes = 512ull * 1024 * 1024;

// Whether the adapter shares the computer's memory (an integrated GPU) rather than having its own video memory, from Direct3D 12's
// own memory-architecture query. 2026-10-08 (user: Optimize for This PC reports some PCs as having a dedicated card when they have
// onboard graphics): the memory-size rule below misjudges integrated graphics whose BIOS sets aside 512 MB or more (common on AMD
// Ryzen laptops and mini PCs). Loaded at run time so the program still starts on a machine without Direct3D 12.
// Returns true/false when known, false in `known` when it could not be asked.
bool AdapterSharesSystemMemory(IDXGIAdapter1* adapter, bool& known) {
    known = false;
    HMODULE d3d12 = LoadLibraryW(L"d3d12.dll");
    if (!d3d12) return false;
    using CreateDeviceFn = HRESULT(WINAPI*)(IUnknown*, D3D_FEATURE_LEVEL, REFIID, void**);
    const auto createDevice = reinterpret_cast<CreateDeviceFn>(reinterpret_cast<void*>(GetProcAddress(d3d12, "D3D12CreateDevice")));
    bool shares = false;
    if (createDevice) {
        ID3D12Device* device = nullptr;
        if (SUCCEEDED(createDevice(adapter, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), reinterpret_cast<void**>(&device))) && device) {
            D3D12_FEATURE_DATA_ARCHITECTURE architecture{};
            if (SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_ARCHITECTURE, &architecture, sizeof architecture))) {
                shares = architecture.UMA != FALSE;
                known = true;
            }
            device->Release();
        }
    }
    FreeLibrary(d3d12);
    return shares;
}

std::string VendorName(UINT vendorId) {
    switch (vendorId) {
        case 0x10DE: return "NVIDIA";
        case 0x1002: case 0x1022: return "AMD";
        case 0x8086: case 0x8087: return "Intel";
        case 0x5143: return "Qualcomm";
        case 0x1414: return "Microsoft";
        default: return "Other";
    }
}

// The driver version DXGI keeps for the adapter ("31.0.15.5123"), or empty when the driver would not say.
std::string DriverVersion(IDXGIAdapter1* adapter) {
    LARGE_INTEGER version{};
    if (FAILED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &version))) return {};
    char text[64];
    std::snprintf(text, sizeof text, "%u.%u.%u.%u", static_cast<unsigned>(HIWORD(version.HighPart)), static_cast<unsigned>(LOWORD(version.HighPart)),
                  static_cast<unsigned>(HIWORD(version.LowPart)), static_cast<unsigned>(LOWORD(version.LowPart)));
    return text;
}

// Whether a real (hardware) Direct3D 11 device can be created, and at which feature level. Loaded at run time so a PC without
// Direct3D 11 still starts the program.
void CheckDirect3D11(GpuReport& report) {
    HMODULE d3d11 = LoadLibraryW(L"d3d11.dll");
    if (!d3d11) return;
    using CreateFn = HRESULT(WINAPI*)(IDXGIAdapter*, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL*, UINT, UINT, ID3D11Device**,
                                      D3D_FEATURE_LEVEL*, ID3D11DeviceContext**);
    const auto create = reinterpret_cast<CreateFn>(reinterpret_cast<void*>(GetProcAddress(d3d11, "D3D11CreateDevice")));
    if (create) {
        const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
        ID3D11Device* device = nullptr;
        D3D_FEATURE_LEVEL got{};
        HRESULT hr = create(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, static_cast<UINT>(std::size(levels)), D3D11_SDK_VERSION, &device, &got, nullptr);
        if (hr == E_INVALIDARG) {   // Windows 7 style runtimes do not know level 11_1: ask again without it
            hr = create(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels + 1, static_cast<UINT>(std::size(levels) - 1), D3D11_SDK_VERSION, &device, &got, nullptr);
        }
        if (SUCCEEDED(hr) && device) {
            report.d3d11Hardware = true;
            switch (got) {
                case D3D_FEATURE_LEVEL_11_1: report.d3d11FeatureLevel = "11_1"; break;
                case D3D_FEATURE_LEVEL_11_0: report.d3d11FeatureLevel = "11_0"; break;
                case D3D_FEATURE_LEVEL_10_1: report.d3d11FeatureLevel = "10_1"; break;
                case D3D_FEATURE_LEVEL_10_0: report.d3d11FeatureLevel = "10_0"; break;
                default: report.d3d11FeatureLevel = "unknown"; break;
            }
            device->Release();
        }
    }
    FreeLibrary(d3d11);
}

#else

// The first line of a small sysfs file, or empty.
std::string ReadLine(const std::filesystem::path& file) {
    std::ifstream in(file);
    std::string line;
    std::getline(in, line);
    return line;
}

// AMD's processors with built-in graphics report a "vddnb" (north bridge) voltage; its separate cards do not. The amount of video
// memory cannot tell them apart, because the BIOS can set aside several GB for built-in graphics.
bool HasNorthBridgeVoltage(const std::filesystem::path& device) {
    std::error_code ec;
    for (const auto& hwmon : std::filesystem::directory_iterator(device / "hwmon", ec)) {
        if (ReadLine(hwmon.path() / "in1_label") == "vddnb") return true;
    }
    return false;
}

#endif

} // namespace

#ifdef _WIN32

GpuReport DetectGpus() {
    GpuReport report;

    IDXGIFactory1* factory = nullptr;
    if (SUCCEEDED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory))) && factory) {
        UINT i = 0;
        IDXGIAdapter1* adapter = nullptr;
        while (factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND) {
            DXGI_ADAPTER_DESC1 desc{};
            if (SUCCEEDED(adapter->GetDesc1(&desc))) {
                GpuAdapter a;
                a.name = WideToUtf8(desc.Description);
                a.vendor = VendorName(desc.VendorId);
                a.driverVersion = DriverVersion(adapter);
                a.dedicatedVideoMemoryBytes = desc.DedicatedVideoMemory;
                a.sharedSystemMemoryBytes = desc.SharedSystemMemory;
                // Skip Microsoft's own software/basic-render adapter as a "real" GPU (always present as a fallback entry, never the real GPU
                // a user cares about) - but keep it in the list: when it is the ONLY adapter, no graphics driver is installed.
                a.isSoftware = (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0 || (desc.VendorId == 0x1414 && desc.DeviceId == 0x8C);
                if (!a.isSoftware) {
                    bool umaKnown = false;
                    const bool shares = AdapterSharesSystemMemory(adapter, umaKnown);
                    a.isIntegrated = umaKnown ? shares : desc.DedicatedVideoMemory < kIntegratedThresholdBytes;
                }
                report.adapters.push_back(std::move(a));
            }
            adapter->Release();
            i++;
        }
        factory->Release();
    }

    // Real adapters first, the biggest dedicated memory first among them.
    std::stable_sort(report.adapters.begin(), report.adapters.end(), [](const GpuAdapter& a, const GpuAdapter& b) {
        if (a.isSoftware != b.isSoftware) return !a.isSoftware;
        return a.dedicatedVideoMemoryBytes > b.dedicatedVideoMemoryBytes;
    });
    report.hasRealAdapter = !report.adapters.empty() && !report.adapters.front().isSoftware;
    report.primaryIndex = report.hasRealAdapter ? 0 : -1;

    CheckDirect3D11(report);
    return report;
}

#else

// Linux: the display adapters the kernel lists under /sys/class/drm (card0, card1, ...). There is no Direct3D here.
GpuReport DetectGpus() {
    namespace fs = std::filesystem;
    GpuReport report;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator("/sys/class/drm", ec)) {
        const std::string card = entry.path().filename().string();
        if (card.rfind("card", 0) != 0 || card.find('-') != std::string::npos) continue;   // card0-HDMI-A-1 is a socket, not a card
        const fs::path device = entry.path() / "device";
        const std::string vendorId = ReadLine(device / "vendor");
        if (vendorId.empty()) continue;   // a virtual display, not a PCI graphics adapter
        GpuAdapter a;
        a.vendor = vendorId == "0x10de" ? "NVIDIA" : vendorId == "0x1002" ? "AMD" : vendorId == "0x8086" ? "Intel" : "Other";
        std::error_code linkError;
        const std::string driver = fs::read_symlink(device / "driver", linkError).filename().string();
        a.name = a.vendor + " graphics" + (driver.empty() ? std::string() : " (" + driver + ")");
        const std::string vram = ReadLine(device / "mem_info_vram_total");   // amdgpu only
        if (!vram.empty()) a.dedicatedVideoMemoryBytes = std::strtoull(vram.c_str(), nullptr, 10);
        const std::string address = fs::canonical(device, linkError).filename().string();
        if (a.vendor == "Intel") a.isIntegrated = address == "0000:00:02.0";   // where Intel's built-in graphics always sits
        else if (a.vendor == "AMD") a.isIntegrated = HasNorthBridgeVoltage(device);
        report.adapters.push_back(std::move(a));
    }
    std::stable_sort(report.adapters.begin(), report.adapters.end(), [](const GpuAdapter& a, const GpuAdapter& b) {
        if (a.isIntegrated != b.isIntegrated) return !a.isIntegrated;
        return a.dedicatedVideoMemoryBytes > b.dedicatedVideoMemoryBytes;
    });
    report.hasRealAdapter = !report.adapters.empty();
    report.primaryIndex = report.hasRealAdapter ? 0 : -1;
    return report;
}

#endif

GpuInfo DetectPrimaryGpu() {
    GpuInfo result;
    const GpuReport report = DetectGpus();
    if (report.primaryIndex < 0) return result;
    const GpuAdapter& best = report.adapters[static_cast<size_t>(report.primaryIndex)];
    result.name = best.name;
    result.dedicatedVideoMemoryBytes = best.dedicatedVideoMemoryBytes;
    result.isIntegrated = best.isIntegrated;
    result.method = best.isIntegrated ? "shares system memory" : "own video memory";
    result.detected = true;
    return result;
}

const OpenGlProbe& ProbeOpenGl() {
    static OpenGlProbe probe;
    static bool done = false;
    if (done) return probe;
    done = true;

    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);

    QOffscreenSurface surface;
    surface.setFormat(format);
    surface.create();
    QOpenGLContext context;
    context.setFormat(format);
    if (!context.create() || !surface.isValid() || !context.makeCurrent(&surface)) {
#ifdef _WIN32
        probe.reason = "this PC's graphics driver does not provide OpenGL 3.3 (the Windows basic display driver, a remote desktop session or a virtual machine "
                       "usually only has OpenGL 1.1)";
#else
        probe.reason = "this PC's graphics driver does not provide OpenGL 3.3 (a remote session or a virtual machine often does not)";
#endif
        // Look at what the default context is, for the diagnostic report.
        QOpenGLContext fallback;
        QOffscreenSurface fallbackSurface;
        fallbackSurface.create();
        if (fallback.create() && fallbackSurface.isValid() && fallback.makeCurrent(&fallbackSurface)) {
            QOpenGLFunctions* f = fallback.functions();
            probe.version = reinterpret_cast<const char*>(f->glGetString(GL_VERSION));
            probe.renderer = reinterpret_cast<const char*>(f->glGetString(GL_RENDERER));
            fallback.doneCurrent();
        }
        return probe;
    }
    probe.contextCreated = true;
    QOpenGLFunctions* f = context.functions();
    if (const auto* v = f->glGetString(GL_VERSION)) probe.version = reinterpret_cast<const char*>(v);
    if (const auto* r = f->glGetString(GL_RENDERER)) probe.renderer = reinterpret_cast<const char*>(r);
    const int version = context.format().majorVersion() * 10 + context.format().minorVersion();
    context.doneCurrent();

    // Windows' own software OpenGL, or Mesa's (llvmpipe / softpipe) on Linux.
    const bool genericSoftware = probe.renderer.find("GDI Generic") != std::string::npos || probe.renderer.find("llvmpipe") != std::string::npos ||
                                 probe.renderer.find("softpipe") != std::string::npos;
    if (version < 33) {
        probe.reason = "the graphics driver only offers OpenGL " + std::to_string(version / 10) + "." + std::to_string(version % 10) + ", and OpenGL 3.3 is needed";
    } else if (genericSoftware) {
        probe.reason = "no graphics driver is in use (only software OpenGL), which is far too slow for the GPU spectrum";
    } else {
        probe.usable = true;
    }
    return probe;
}

bool GpuRenderingUsable(int rendererBackend, std::string* reason) {
    if (rendererBackend == 1) {
        static const bool d3d11Hardware = DetectGpus().d3d11Hardware;   // worked out once: device creation is slow and can wake a sleeping card
        if (d3d11Hardware) return true;
        if (reason) *reason = "this PC has no Direct3D 11 graphics driver";
        return false;
    }
    const OpenGlProbe& probe = ProbeOpenGl();
    if (probe.usable) return true;
    if (reason) *reason = probe.reason;
    return false;
}

} // namespace hl2::gui
