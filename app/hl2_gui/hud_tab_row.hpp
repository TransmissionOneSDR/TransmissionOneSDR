#pragma once

#include <algorithm>
#include <functional>
#include <utility>
#include <vector>

#include <QEvent>
#include <QFontMetrics>
#include <QPushButton>
#include <QResizeEvent>
#include <QWidget>

namespace hl2::gui {

// A centred row of tab buttons on a HUD (the live map's titles, 2026-12-01). A HUD with large text can be narrower than its tabs at
// that size; an ordinary layout then cuts the buttons down and leaves the text too big, so the titles are clipped. Here every tab is
// drawn at the same text size, the largest (up to the HUD's own) at which the whole row fits, and each is as wide as its title needs.
class HudTabRow : public QWidget {
public:
    static constexpr int kSpacing = 3;
    static constexpr int kPadding = 20;          // room each side of the text, in total
    static constexpr double kSmallestPoints = 6.0;

    using QWidget::QWidget;

    // setDrawPoints tells the button the text size to paint with. It must not change the button's size hint.
    void Add(QPushButton* button, std::function<void(double)> setDrawPoints) {
        button->setParent(this);
        button->installEventFilter(this);
        _tabs.push_back({button, std::move(setDrawPoints)});
        updateGeometry();
        Arrange();
    }
    void SetTabFont(const QFont& font) {
        _font = font;
        updateGeometry();
        Arrange();
    }

    QSize sizeHint() const override {
        return QSize(RowWidth(_font), QFontMetrics(_font).height() + 8);
    }
    QSize minimumSizeHint() const override {
        return QSize(20 * static_cast<int>(_tabs.size()), sizeHint().height());
    }

protected:
    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        Arrange();
    }
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::ShowToParent || event->type() == QEvent::HideToParent) Arrange();
        return QWidget::eventFilter(watched, event);
    }

private:
    struct Tab {
        QPushButton* button;
        std::function<void(double)> setDrawPoints;
    };

    static int TabWidth(const QFont& font, const QString& text) { return QFontMetrics(font).horizontalAdvance(text) + kPadding; }
    int RowWidth(const QFont& font) const {
        int total = 0;
        for (const Tab& tab : _tabs) {
            if (!tab.button->isHidden()) total += TabWidth(font, tab.button->text()) + (total > 0 ? kSpacing : 0);
        }
        return total;
    }

    void Arrange() {
        QFont font = _font;
        while (font.pointSizeF() > kSmallestPoints && RowWidth(font) > width()) font.setPointSizeF(std::max(kSmallestPoints, font.pointSizeF() - 0.5));
        const int full = RowWidth(font);
        // Still too wide at the smallest size: the tabs share what there is, and each button trims its own title.
        const double squeeze = full > width() && full > 0 ? static_cast<double>(width()) / full : 1.0;
        int x = std::max(0, (width() - full) / 2);
        for (const Tab& tab : _tabs) {
            if (tab.button->isHidden()) continue;
            const int w = static_cast<int>(TabWidth(font, tab.button->text()) * squeeze);
            tab.setDrawPoints(font.pointSizeF());
            tab.button->setGeometry(x, 0, w, height());
            x += w + static_cast<int>(kSpacing * squeeze);
        }
    }

    QFont _font;
    std::vector<Tab> _tabs;
};

} // namespace hl2::gui
