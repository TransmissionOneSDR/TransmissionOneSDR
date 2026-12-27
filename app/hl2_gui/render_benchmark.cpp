#include "render_benchmark.hpp"

#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

#include <QElapsedTimer>
#include <QGuiApplication>
#include <QImage>
#include <QScreen>
#include <QThread>

#include "spectrum_widget.hpp"
#include "waterfall_widget.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace hl2::gui {

HardwareProfile DetectHardwareProfile() {
    HardwareProfile hw;
    hw.logicalCores = std::max(1, QThread::idealThreadCount());
#ifdef _WIN32
    MEMORYSTATUSEX mem{};
    mem.dwLength = sizeof(mem);
    if (GlobalMemoryStatusEx(&mem)) hw.ramGb = static_cast<double>(mem.ullTotalPhys) / (1024.0 * 1024.0 * 1024.0);
#else
    const long pages = sysconf(_SC_PHYS_PAGES);
    const long pageSize = sysconf(_SC_PAGESIZE);
    if (pages > 0 && pageSize > 0) hw.ramGb = static_cast<double>(pages) * static_cast<double>(pageSize) / (1024.0 * 1024.0 * 1024.0);
#endif
    if (const QScreen* screen = QGuiApplication::primaryScreen()) {
        hw.screenRefreshHz = screen->refreshRate() > 1.0 ? screen->refreshRate() : 60.0;
        hw.displayScale = screen->devicePixelRatio();
    }
    return hw;
}

namespace {
double Median(std::vector<double> v) {
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    return v[v.size() / 2];
}
}

RenderMeasurement MeasureRenderCost(int spectrumWidthPx, int spectrumHeightPx, int waterfallWidthPx, int waterfallHeightPx) {
    RenderMeasurement m;
    if (!qApp) return m;
    spectrumWidthPx = std::clamp(spectrumWidthPx, 400, 7680);
    spectrumHeightPx = std::clamp(spectrumHeightPx, 120, 4320);
    waterfallWidthPx = std::clamp(waterfallWidthPx, 400, 7680);
    waterfallHeightPx = std::clamp(waterfallHeightPx, 60, 4320);

    std::mt19937 rng(11);
    std::vector<float> row(1280);
    auto fillRow = [&](int t) {   // a noisy floor with a few signals, like a real band
        for (size_t i = 0; i < row.size(); ++i) {
            double db = -112.0 + std::normal_distribution<double>(0.0, 4.0)(rng);
            db += 35.0 * std::exp(-std::pow((static_cast<double>(i) - 350.0 - t % 7) / 5.0, 2.0));
            db += 25.0 * std::exp(-std::pow((static_cast<double>(i) - 800.0) / 3.0, 2.0));
            row[i] = static_cast<float>(db);
        }
    };

    constexpr int kWarmup = 3;
    constexpr int kRuns = 11;
    std::vector<double> specTimes, wfTimes;
    {
        SpectrumWidget spectrum;
        spectrum.resize(spectrumWidthPx, spectrumHeightPx);
        spectrum.SetFrequencyRange(7.0e6, 7.2e6, 7.1e6);
        const qreal dpr = spectrum.devicePixelRatioF();
        QImage target(QSize(static_cast<int>(std::ceil(spectrumWidthPx * dpr)), static_cast<int>(std::ceil(spectrumHeightPx * dpr))), QImage::Format_ARGB32_Premultiplied);
        target.setDevicePixelRatio(dpr);
        for (int i = 0; i < kWarmup + kRuns; ++i) {
            fillRow(i);
            spectrum.SetPixels(row);
            QElapsedTimer t;
            t.start();
            spectrum.render(&target);
            if (i >= kWarmup) specTimes.push_back(t.nsecsElapsed() / 1e6);
        }
    }
    {
        WaterfallWidget waterfall;
        waterfall.resize(waterfallWidthPx, waterfallHeightPx);
        for (int i = 0; i < 220; ++i) { fillRow(i); waterfall.PushRow(row); }
        const qreal dpr = waterfall.devicePixelRatioF();
        QImage target(QSize(static_cast<int>(std::ceil(waterfallWidthPx * dpr)), static_cast<int>(std::ceil(waterfallHeightPx * dpr))), QImage::Format_ARGB32_Premultiplied);
        target.setDevicePixelRatio(dpr);
        for (int i = 0; i < kWarmup + kRuns; ++i) {
            fillRow(i);
            waterfall.PushRow(row);
            QElapsedTimer t;
            t.start();
            waterfall.render(&target);
            if (i >= kWarmup) wfTimes.push_back(t.nsecsElapsed() / 1e6);
        }
    }
    m.spectrumMs = Median(specTimes);
    m.waterfallMs = Median(wfTimes);
    m.spectrumWidthPx = spectrumWidthPx;
    m.spectrumHeightPx = spectrumHeightPx;
    m.valid = m.spectrumMs > 0.0;
    return m;
}

} // namespace hl2::gui
