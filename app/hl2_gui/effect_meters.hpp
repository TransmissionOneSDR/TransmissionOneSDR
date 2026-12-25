#pragma once

#include <functional>
#include <vector>

#include <QColor>
#include <QFont>
#include <QString>
#include <QWidget>

class QComboBox;
class QMenu;
class QPainter;
class QRect;

/// Live meters for the microphone level and what the sound effects are doing: noise taken out, de-esser cut, reverb added. Three looks, chosen
/// in the window itself (user, 2026-12-13: "go with all 3 designs so user can choose"). The same meters go on a HUD
/// (2026-12-14), and the window and the HUD share the choices.
namespace hl2::gui {

enum class EffectMeterLook { Bars = 0, Leds = 1, Dials = 2 };

struct EffectReading {
    QString label;
    QString text;        // the figure, already written out
    float fraction = 0;  // 0..1 of the scale
    QColor colour;
};

/// Draws the readings into `area` in the chosen look, in the painter's font, on the dark panel the app's meters use (`panel` false =
/// no panel). `outline` puts a dark edge round the letters.
void PaintEffectMeters(QPainter& painter, const QRect& area, const std::vector<EffectReading>& readings, EffectMeterLook look, bool panel = true,
                       bool outline = false);

/// The size the readings need in that look.
[[nodiscard]] QSize EffectMetersSize(int count, EffectMeterLook look);

struct EffectMeterSource {
    QString label;
    std::function<float()> read;   // in its own unit, 0 when the effect is doing nothing
    float full = 1;                // the value that fills the scale
    QString format;                // "-%1 dB" or "%1%"
    QColor colour;
    float low = 0;                 // the value at the foot of the scale; below zero for a level, which reads "-" there
};

/// The HUD item's usual height: at this height the meters are drawn at their own size.
inline constexpr int kEffectMetersHudHeight = 170;

/// Forgets the choices held in memory, so they are read from the saved settings again.
void ReloadEffectMeterChoices();

/// The meters themselves, moving. In the window they are drawn at their own size; on a HUD they grow and shrink with it.
class EffectMetersView : public QWidget {
public:
    EffectMetersView(std::vector<EffectMeterSource> sources, bool onHud, QWidget* parent = nullptr);

    /// The right-click entries: the style, which meters are shown and, on a HUD, the dark background.
    void FillMenu(QMenu& menu);
    [[nodiscard]] EffectMeterLook Look() const;
    void SetLook(EffectMeterLook look);
    /// The meters ticked, by name. At least one always stays.
    [[nodiscard]] std::vector<QString> Shown() const;
    void SetShown(const QString& label, bool shown);
    [[nodiscard]] QSize NaturalSize() const;

    /// A HUD's font and text outline, and the height it gives the item. The view then takes only as much of that height as the
    /// meters shown need, and calls `refit` when that changes.
    void SetHudStyle(const QFont& font, bool outline, int heightPx);
    void SetRefitHandler(std::function<void()> refit) { _refit = std::move(refit); }

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void Tick();
    void FitHeight();

    std::function<void()> _refit;
    QFont _hudFont;
    bool _outline = false;
    int _hudHeight = 0;   // 0 until a HUD has said
    std::vector<EffectMeterSource> _sources;
    std::vector<float> _values;   // falls back gently, so a brief cut can be seen
    bool _onHud;
};

class EffectMetersWindow : public QWidget {
public:
    EffectMetersWindow(std::vector<EffectMeterSource> sources, QWidget* parent = nullptr);

    /// Entries the main window adds below the meters' own ("Change to a HUD...").
    std::function<void(QMenu&)> extraMenu;

protected:
    void contextMenuEvent(QContextMenuEvent* event) override;

private:
    void Follow();   // a choice made here, or on the HUD: match the style box and the size

    EffectMetersView* _view = nullptr;
    QComboBox* _style = nullptr;
    QSize _size;
};

} // namespace hl2::gui
