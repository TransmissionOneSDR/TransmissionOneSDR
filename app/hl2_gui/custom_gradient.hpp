#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

#include <QColor>
#include <QCoreApplication>
#include <QSettings>
#include <QString>
#include <QUuid>
#include <QVector>

// Custom gradient library, 2026-08-15 (user: "we might be better to just
// use the versions from my other c+ app and bin the ones we made in this
// app" - after an earlier same-session attempt at a simpler fixed-4-stop
// picker didn't land right, the user pointed at a REAL prior implementation
// to port from. This is a faithful port of that data model and
// interpolation algorithm (arbitrary stop count, each stop independently
// positioned 0.0-1.0, the two endpoint stops position-locked but
// color-editable) - NOT the earlier fixed-4-stop/fixed-breakpoint
// approach, which is removed entirely.
namespace hl2::gui {

// One color stop. Offset 0.0 (top/peak/loudest) to 1.0 (bottom/floor/
// quietest). The two endpoint stops (Offset 0.0/1.0) are position-locked
// by the editor UI - only their color is ever editable - see
// GradientStripWidget's own remarks for why (a real out-of-range
// fallback-direction bug in the interpolation otherwise becomes reachable).
struct GradientStop {
    double offset = 0.0;
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
};

// A user-defined named gradient - the "real gradient editor" feature.
// One shared library (CustomGradientLibrary::Instance()), referenced by Id
// from wherever a spectrum/meter widget currently has one selected -
// editing a gradient's stops is visible everywhere it's currently in use
// via that "persistent reference by Id, not a copy" design.
struct CustomGradient {
    QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QString name = QStringLiteral("New Gradient");
    std::vector<GradientStop> stops = {
        GradientStop{0.0, 0xE0, 0x52, 0x4B},
        GradientStop{1.0, 0x24, 0x3A, 0x6B},
    };
};

// General piecewise-linear stop interpolation - works across ANY number of
// stops (not fixed at 4), sorted by Offset. Out-of-range fraction (below
// the first stop or above the last) clamps to the nearest end stop's color
// rather than extrapolating.
inline QColor LerpGradientStops(const std::vector<GradientStop>& sortedStops, double fraction) {
    if (sortedStops.empty()) return QColor(0, 0, 0);
    fraction = std::clamp(fraction, 0.0, 1.0);

    for (size_t i = 0; i + 1 < sortedStops.size(); ++i) {
        const auto& a = sortedStops[i];
        const auto& b = sortedStops[i + 1];
        if (fraction < a.offset || fraction > b.offset) continue;
        double t = b.offset > a.offset ? (fraction - a.offset) / (b.offset - a.offset) : 0.0;
        return QColor(
            static_cast<int>(std::round(a.r + t * (b.r - a.r))),
            static_cast<int>(std::round(a.g + t * (b.g - a.g))),
            static_cast<int>(std::round(a.b + t * (b.b - a.b)))
        );
    }
    const auto& last = sortedStops.back();
    return QColor(last.r, last.g, last.b);
}

// Built-in spectrum-fill preset stops, 2026-09-04 (user: "the gradient fill
// for the spectrum looks ok but can we have it use more different
// colours") - the 4 built-in presets (Classic Green/Blue/Fire/Purple) used
// to each be a single flat color, lightened/darkened for a top/bottom fade
// (a single hue, just two brightness levels). Real multi-stop, multi-hue
// gradients instead - offset 0.0 is each column's own peak/top, 1.0 its
// own floor/bottom (matches CustomGradient's own offset convention above),
// so every render path can feed these into the EXACT SAME LerpGradientStops/
// per-column-stretch machinery already used for user-defined library
// gradients, rather than a second, parallel single-color code path.
inline std::vector<GradientStop> BuiltinSpectrumGradientStops(const QString& presetName) {
    if (presetName == "Blue") {
        return {
            GradientStop{0.0, 0x9E, 0xD8, 0xFF},  // pale cyan-blue (peak)
            GradientStop{0.5, 0x00, 0x64, 0xFF},  // blue
            GradientStop{1.0, 0x00, 0x14, 0x50},  // dark navy (floor)
        };
    } else if (presetName == "Fire") {
        return {
            GradientStop{0.0, 0xFF, 0xF0, 0x90},  // pale yellow-white (peak)
            GradientStop{0.5, 0xFF, 0x8C, 0x00},  // orange
            GradientStop{1.0, 0x70, 0x14, 0x00},  // dark red (floor)
        };
    } else if (presetName == "Purple") {
        return {
            GradientStop{0.0, 0xE6, 0xA0, 0xFF},  // pale pink-lavender (peak)
            GradientStop{0.5, 0xB4, 0x00, 0xFF},  // purple
            GradientStop{1.0, 0x30, 0x00, 0x50},  // dark indigo (floor)
        };
    }
    // Classic Green (default/fallback)
    return {
        GradientStop{0.0, 0xB4, 0xFF, 0x60},  // pale yellow-green (peak)
        GradientStop{0.5, 0x00, 0xDC, 0x00},  // green
        GradientStop{1.0, 0x00, 0x3C, 0x00},  // dark green (floor)
    };
}

// Built-in spectrum-BACKGROUND preset stops, 2026-09-04 (user: "the
// spectrum background... ideally i would want a custom gradient the same
// as the others") - same reasoning as BuiltinSpectrumGradientStops just
// above, for the widget's own backdrop instead of its fill. Offset 0.0 is
// the top of the widget, 1.0 the bottom (SpectrumWidget::PaintBackground's
// own convention - unrelated to the fill's own "0.0 = peak" convention,
// since a background has no signal-level axis to peg to).
inline std::vector<GradientStop> BuiltinSpectrumBgGradientStops(const QString& presetName) {
    if (presetName == "Dark Blue") {
        return {
            GradientStop{0.0, 0x14, 0x28, 0x50},
            GradientStop{1.0, 0x0A, 0x14, 0x28},
        };
    } else if (presetName == "Dark Green") {
        return {
            GradientStop{0.0, 0x1E, 0x3C, 0x1E},
            GradientStop{1.0, 0x0F, 0x1E, 0x0F},
        };
    }
    // Black (default/fallback) - real bug found 2026-09-04 (user: "the
    // background gradients are not working on the fresh install"): this
    // used to be two IDENTICAL black stops, i.e. genuinely flat, not a
    // gradient at all - since "Black" is also the fresh-install default
    // (see settings_window.cpp's BuildGuiTab, QSettings default "Black"),
    // every new install showed a solid black background with zero visible
    // gradient, even though the render path itself was working correctly.
    // Now a real subtle gradient, same "lighter at top (offset 0.0),
    // darker at bottom (offset 1.0)" convention as Dark Blue/Dark Green
    // just above.
    return {
        GradientStop{0.0, 0x14, 0x14, 0x18},
        GradientStop{1.0, 0x00, 0x00, 0x00},
    };
}

// Sorted-copy convenience for callers that can't guarantee stop order
// themselves (the editor keeps stops sorted after every add/move, but
// render-path callers reading a gradient by Id shouldn't have to assume that).
inline QColor LerpGradientStopsUnsorted(std::vector<GradientStop> stops, double fraction) {
    std::sort(stops.begin(), stops.end(), [](const GradientStop& a, const GradientStop& b) { return a.offset < b.offset; });
    return LerpGradientStops(stops, fraction);
}

// Shared, process-wide gradient library - every consumer (spectrum fill x2,
// meters, the editor dialog) reads/writes the SAME in-memory instance, no
// deep-copy-per-window-session complexity (this codebase's own established
// "direct manipulation, live-apply, no separate Cancel path" convention
// throughout every other settings control - see feedback_dashboard_rebuild_
// workflow-adjacent standing rule "all tabs in gui settings make the
// changes live and save them automatically" - simpler than a cancel-safe
// deep-copy-on-dialog-open pattern, deliberately not used here).
class CustomGradientLibrary {
public:
    static CustomGradientLibrary& Instance() {
        static CustomGradientLibrary instance;
        return instance;
    }

    [[nodiscard]] const QVector<CustomGradient>& Gradients() const { return _gradients; }

    [[nodiscard]] const CustomGradient* FindById(const QString& id) const {
        for (const auto& g : _gradients) {
            if (g.id == id) return &g;
        }
        return nullptr;
    }

    CustomGradient& Add() {
        CustomGradient g;
        g.name = QStringLiteral("Gradient %1").arg(_gradients.size() + 1);
        _gradients.push_back(g);
        Save();
        return _gradients.back();
    }

    void Remove(const QString& id) {
        _gradients.erase(std::remove_if(_gradients.begin(), _gradients.end(),
            [&id](const CustomGradient& g) { return g.id == id; }), _gradients.end());
        Save();
    }

    // Non-const access for the editor dialog to mutate a gradient's stops/
    // name in place - caller must call Save() after mutating.
    CustomGradient* FindByIdMutable(const QString& id) {
        for (auto& g : _gradients) {
            if (g.id == id) return &g;
        }
        return nullptr;
    }

    void Load() {
        _gradients.clear();
        QSettings settings;
        int count = std::min(settings.beginReadArray("customGradients"), 500);   // the stored sizes are untrusted (damaged/imported file): bound them
        for (int i = 0; i < count; ++i) {
            settings.setArrayIndex(i);
            CustomGradient g;
            g.id = settings.value("id").toString();
            g.name = settings.value("name").toString();
            g.stops.clear();
            int stopCount = std::min(settings.beginReadArray("stops"), 256);
            for (int s = 0; s < stopCount; ++s) {
                settings.setArrayIndex(s);
                GradientStop stop;
                stop.offset = settings.value("offset").toDouble();
                stop.r = static_cast<uint8_t>(settings.value("r").toInt());
                stop.g = static_cast<uint8_t>(settings.value("g").toInt());
                stop.b = static_cast<uint8_t>(settings.value("b").toInt());
                g.stops.push_back(stop);
            }
            settings.endArray();
            if (g.stops.empty()) continue; // corrupt/incomplete entry, skip rather than crash
            _gradients.push_back(g);
        }
        settings.endArray();
    }

    void Save() {
        QSettings settings;
        settings.beginWriteArray("customGradients");
        for (int i = 0; i < _gradients.size(); ++i) {
            settings.setArrayIndex(i);
            const auto& g = _gradients[i];
            settings.setValue("id", g.id);
            settings.setValue("name", g.name);
            settings.beginWriteArray("stops");
            for (size_t s = 0; s < g.stops.size(); ++s) {
                settings.setArrayIndex(static_cast<int>(s));
                settings.setValue("offset", g.stops[s].offset);
                settings.setValue("r", g.stops[s].r);
                settings.setValue("g", g.stops[s].g);
                settings.setValue("b", g.stops[s].b);
            }
            settings.endArray();
        }
        settings.endArray();
    }

private:
    CustomGradientLibrary() { Load(); }
    QVector<CustomGradient> _gradients;
};

// Stops of the library gradient selected for the spectrum TRACE LINE (Settings > Display > Trace Color), sorted by
// offset (0.0 = peak/strongest .. 1.0 = floor), or empty when a plain colour preset is selected instead. The
// selection travels in the qApp property SpectrumTraceGradientSelectedId, like the other gradient boxes.
// `isRx2` (2026-09-22, RX2 own colour tabs): RX2 reads its own SpectrumTraceGradientSelectedIdRx2 first and only
// falls back to the shared RX1 property when its own is unset - same "follows RX1 until set" convention
// NotchOverlay::paintEvent's own prop() lambda already established for the notch/passband colours.
// `isTx` (2026-10-22, TX spectrum own colours): the TX spectrum reads SpectrumTraceGradientSelectedIdTx first, then RX1's.
inline std::vector<GradientStop> SelectedTraceGradientStops(bool isRx2 = false, bool isTx = false) {
    QString id;
    if (isTx && QCoreApplication::instance()) id = QCoreApplication::instance()->property("SpectrumTraceGradientSelectedIdTx").toString();
    if (!id.isEmpty()) isRx2 = false;
    if (isRx2 && QCoreApplication::instance()) id = QCoreApplication::instance()->property("SpectrumTraceGradientSelectedIdRx2").toString();
    if (id.isEmpty() && QCoreApplication::instance()) id = QCoreApplication::instance()->property("SpectrumTraceGradientSelectedId").toString();
    if (id.isEmpty()) return {};
    const CustomGradient* gradient = CustomGradientLibrary::Instance().FindById(id);
    if (!gradient || gradient->stops.size() < 2) return {};
    auto stops = gradient->stops;
    std::sort(stops.begin(), stops.end(), [](const GradientStop& a, const GradientStop& b) { return a.offset < b.offset; });
    return stops;
}

} // namespace hl2::gui
