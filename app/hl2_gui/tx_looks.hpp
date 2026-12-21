#pragma once

// The four looks of the TX spectrum (8 December 2026), chosen by right-click. Everything is painted inside the spectrum widget, so the
// TX Meters window, the floating panel and the HUD all show the same thing, with a see-through background on a HUD.

#include <optional>
#include <vector>

#include <QImage>
#include <QRect>
#include <QString>

#include "tx_outline.hpp"

class QPainter;

namespace hl2::gui {

enum class TxLook { Instrument = 0, Waterfall = 1, Analyser = 2, Clean = 3 };

struct TxReadings {
    double micDb = -30.0;
    double alcDb = -30.0;
    double swr = 1.0;
    QString pureSignal;
};

/// The waterfall of your own signal. Rows are kept over the whole data range, so zooming the spectrum zooms it too, and the floor is
/// transparent so that a HUD stays see-through.
class TxWaterfall {
public:
    static constexpr int kColumns = 512;
    static constexpr int kRows = 160;
    void Push(const std::vector<float>& db, float floorDb, float topDb);
    /// `dataRect` is where the data's whole range falls; it may reach past `area`, which clips it.
    void Paint(QPainter& painter, const QRect& area, const QRectF& dataRect) const;

private:
    QImage _image;
    int _head = 0;
};

/// "TX 2700 Hz | Mic -12 dB | ALC -3 dB | SWR 1.30 | PureSignal Off". Mic, ALC and SWR only while transmitting.
[[nodiscard]] QString TxReadingsText(const TxReadings& readings, double widthHz, bool transmitting);
void PaintTxReadings(QPainter& painter, const QRect& area, const QString& text);
/// dB figures down the right-hand side of the trace.
void PaintTxDbScale(QPainter& painter, const QRect& trace, float minDb, float maxDb);
/// Audio frequency figures, measured from the carrier.
void PaintTxHzScale(QPainter& painter, const QRect& row, double viewLoOffsetHz, double viewHiOffsetHz, int side);
void PaintTxEdgeHandle(QPainter& painter, int x, const QRect& trace);
/// Audio analyser: bars across the transmit passband, with caps at the highest level of the over.
void PaintTxBars(QPainter& painter, const QRect& area, const std::vector<float>& db, double dataLoOffsetHz, double dataHiOffsetHz,
                 double lowOffsetHz, double highOffsetHz, const TxTrace& outline, float minDb, float maxDb);
/// The Mic, ALC and SWR bars beside the analyser.
void PaintTxSideMeters(QPainter& painter, const QRect& area, const TxReadings& readings, bool transmitting);

} // namespace hl2::gui
