#pragma once

#include <QColor>
#include <QVariantMap>
#include <QWidget>

#include <functional>

class QMenu;
class QTimer;

namespace hl2::gui {

/// What the meter shows: zero watts rests both needles.
struct CrossNeedlePower {
    double forwardW = 0.0;
    double swr = 1.0;
};

/// Where the figures come from, for the window and the HUD alike.
void SetCrossNeedleSource(std::function<CrossNeedlePower()> source);

/// View > Cross-needle Power and SWR: forward power on one needle, reflected on the other, SWR read where they cross. On a HUD it has no face
/// unless asked for. The window and the HUD keep their own looks and colours.
class CrossNeedleMeter : public QWidget {
public:
    enum class Colour { Face = 0, Lettering, Curves, ForwardNeedle, ReflectedNeedle, Bar, BarText };

    explicit CrossNeedleMeter(QWidget* parent = nullptr, bool hud = false);

    /// The range (20 / 200 / 2000 W) follows the power and drops back after three quiet seconds, unless one has been chosen.
    void SetReading(double forwardW, double swr);
    [[nodiscard]] double Range() const { return _rangeW; }

    /// Reads the saved options again. Painting uses a copy kept in memory, made when the meter is built, shown or changed from its own menu:
    /// call this if the saved options were changed some other way.
    void LoadLook();

    /// The right-click choices: range, what is drawn, and colours.
    void FillMenu(QMenu& menu);
    std::function<void(QMenu&)> extraMenu;

    [[nodiscard]] QColor ColourNow(Colour which) const;
    /// An invalid colour goes back to the built-in one.
    void SetColour(Colour which, const QColor& colour);

protected:
    void paintEvent(QPaintEvent*) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;

private:
    [[nodiscard]] QString Key(const char* name) const;
    [[nodiscard]] bool Option(const char* name, bool otherwise) const;
    QVariantMap _look;

    bool _hud;
    QTimer* _timer = nullptr;
    double _forwardW = 0.0;
    double _reflectedW = 0.0;
    double _rangeW = 20.0;
    qint64 _rangeNeededMs = 0;
};

} // namespace hl2::gui
