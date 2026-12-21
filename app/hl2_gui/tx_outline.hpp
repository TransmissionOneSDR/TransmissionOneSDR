#pragma once

// The TX spectrum's voice outline, saved comparison and mouse readout (4 December 2026): the highest level seen at every audio
// frequency during an over, which stays on screen after unkeying, and one earlier outline kept to lay over it while the transmit audio
// is adjusted. The window and the HUD show the same spectrum, so both get all of it. Nothing here needs the spectrum widget itself.

#include <functional>
#include <optional>
#include <vector>

#include <QByteArray>
#include <QPoint>
#include <QSettings>
#include <QSize>
#include <QString>
#include <QtGlobal>

class QAction;
class QMenu;
class QPainter;

namespace hl2::gui {

/// Which side of the carrier a passband is on: +1 above (USB), -1 below (LSB), 0 both sides (AM, FM, DSB).
[[nodiscard]] int TxSideOf(double lowOffsetHz, double highOffsetHz);

/// A level trace laid out by offset from the carrier.
struct TxTrace {
    std::vector<float> db;          // evenly spaced from loOffsetHz to hiOffsetHz
    double loOffsetHz = 0.0;
    double hiOffsetHz = 0.0;
    int side = 0;                   // TxSideOf at the time it was taken

    [[nodiscard]] bool Empty() const { return db.empty() || !(hiOffsetHz > loOffsetHz); }
    /// The level at an offset from the carrier. viewSide is the side in use now: a trace taken on the other sideband is mirrored, so
    /// that the same audio frequencies line up. Nothing outside the trace.
    [[nodiscard]] std::optional<float> LevelAt(double offsetHz, int viewSide) const;
    [[nodiscard]] QByteArray Serialize() const;
    /// An empty trace when the bytes are not a whole saved trace.
    [[nodiscard]] static TxTrace Parse(const QByteArray& bytes);
};

/// Collects the outline of the current (or last) over.
class TxVoiceOutline {
public:
    static constexpr qint64 kSettleMs = 400;     // the first moments after keying are left out (the analyser still holds the last over)
    static constexpr qint64 kSameOverMs = 3000;  // keying again this soon (VOX, a pause) carries on the same outline

    void SetKeyed(bool keyed, qint64 nowMs);
    /// One live frame. Ignored unless keyed and settled.
    void Add(const std::vector<float>& db, double loOffsetHz, double hiOffsetHz, int side, qint64 nowMs);
    void Clear();
    [[nodiscard]] const TxTrace& Trace() const { return _trace; }

private:
    bool _keyed = false;
    bool _newOver = true;
    qint64 _keyedAt = 0;
    qint64 _unkeyedAt = -1;
    TxTrace _trace;
};

/// The right-click choices of the TX spectrum, kept under txSpectrum/*.
struct TxViewOptions {
    bool keepOutline = true;
    bool fillOutline = true;
    bool showLive = true;
    bool showReadout = true;
    bool showKey = true;       // the "ON AIR" line and the colour key
    [[nodiscard]] static TxViewOptions Load(const QSettings& settings);
    void Save(QSettings& settings) const;
};

struct TxMenuState {
    TxViewOptions options;
    int widthStyle = 1;
    int look = 0;   // TxLook
    bool haveOutline = false;
    bool haveSaved = false;
    bool zoomed = false;
};

struct TxMenuHooks {
    std::function<void(const TxViewOptions&)> options;
    std::function<void(int)> widthStyle;
    std::function<void(int)> look;
    std::function<void()> save;
    std::function<void()> removeSaved;
    std::function<void()> clear;
    std::function<void()> resetZoom;
};

/// Puts the TX spectrum's choices into `menu`, in front of `before` (null = at the end).
void InsertTxSpectrumChoices(QMenu& menu, QAction* before, const TxMenuState& state, const TxMenuHooks& hooks);

enum class TxState { Idle, OnAir, Tune };

/// What is drawn over the TX trace. The painter's origin is the top left of the trace area.
struct TxOverlay {
    QSize area;
    double viewLoOffsetHz = 0.0;
    double viewHiOffsetHz = 0.0;
    float minDb = -80.0f;
    float maxDb = 20.0f;
    int side = 0;
    TxState state = TxState::Idle;
    const TxTrace* outline = nullptr;
    const TxTrace* saved = nullptr;
    TxViewOptions options;
    std::optional<QPoint> pointer;       // in trace-area coordinates
    std::optional<float> liveDb;         // the live level under the pointer
};

void PaintTxOverlay(QPainter& painter, const TxOverlay& overlay);

/// The readout's frequency line, e.g. "2,350 Hz". On a single sideband the far side of the carrier reads as negative.
[[nodiscard]] QString TxAudioHzText(double offsetHz, int side);
/// The lines of the mouse readout at the overlay's pointer; empty without a pointer or with the readout off.
[[nodiscard]] QStringList TxReadoutLines(const TxOverlay& overlay);

} // namespace hl2::gui
