#pragma once

// The DX spot list in three layouts (8 December 2026), for the DX Spots window and HUD: a highlighted list that fades with age, a band map,
// and cards for the stations still worth chasing. "Classic" is not drawn here: it is the table as it was.

#include <functional>
#include <vector>

#include <QColor>
#include <QRectF>
#include <QString>
#include <QWidget>

class QMenu;

namespace hl2::gui {

enum class DxLook { Classic = 0, Highlighted = 1, BandMap = 2, Cards = 3 };

struct DxEntry {
    QString call;
    double freqKhz = 0.0;
    QString mode;
    QString country;
    int ageMinutes = 0;
    bool newCountry = false;   // not in the logbook on this band
    bool newStation = false;   // the country is, this call is not
    bool worked = false;
};

struct DxData {
    std::vector<DxEntry> spots;   // newest first
    double tunedKhz = 0.0;        // 0 = unknown
    QString band;
    QString filter;               // the logbook filter narrowing the list, empty = none
};

struct DxHooks {
    std::function<DxData(int rx)> data;
    std::function<void(int rx, const DxEntry& spot)> tune;
    std::function<bool()> speaking;
    std::function<void()> toggleSpeaking;
};

[[nodiscard]] DxLook SavedDxLook();

/// The spot colours the operator can change (right-click > Spot colours), saved for the DX Spots window and HUD alike.
enum class DxColour { NewCountry = 0, NewStation, Spot, Older, Tuned };
[[nodiscard]] QColor SavedDxColour(DxColour which);
/// An invalid colour goes back to the built-in one.
void SetDxColour(DxColour which, const QColor& colour);
[[nodiscard]] bool DxColourChosen(DxColour which);
/// "Speak new spots" (HUD only) and the "Spot layout" submenu. `changed` runs after a different layout has been saved.
void AddDxLookMenu(QMenu& menu, std::function<void()> changed, bool withSpeak);
void SetDxLookHandler(std::function<void()> handler);
void SetDxBoardHooks(DxHooks hooks);

struct DxHit {
    QRectF rect;   // in design coordinates
    int spot = -1; // index into DxData::spots; -1 and -2 are the RX1 and RX2 tabs
};
constexpr int kDxHitRx1 = -1, kDxHitRx2 = -2;
/// Draws a layout 420 design units wide and returns what can be clicked. `rx` above 0 draws the RX1 / RX2 tabs with that one lit.
std::vector<DxHit> PaintDxBoard(QPainter& painter, const QSize& size, DxLook look, const DxData& data, int rx, int scrollRows);

class DxBoard : public QWidget {
public:
    /// rx 1 or 2 fixes the receiver (a tab of the window). rx 0 is the HUD's: it has its own tabs and tunes on a single click.
    explicit DxBoard(int rx, QWidget* parent = nullptr);

protected:
    void paintEvent(QPaintEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    [[nodiscard]] int Receiver() const;
    [[nodiscard]] const DxHit* HitAt(const QPointF& position) const;
    void Fetch();
    void Tune(int spot);

    int _fixedRx;
    int _scrollRows = 0;
    int _pressed = -100;
    DxData _data;
    std::vector<DxHit> _hits;
};

} // namespace hl2::gui
