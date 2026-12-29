#pragma once

#include <vector>

#include <QPainter>
#include <QTimer>
#include <QWidget>

#include "spectrum_spot.hpp"

namespace hl2::gui {

/// Draws the spot names of any spectrum behind a HUD panel again on top of it, so a panel never hides a spot (user,
/// 2026-12-14). It is a child of the HUD window, so it stays with that window and covers nothing else, and the mouse
/// goes straight through it to the panel.
class HudSpotLayer : public QWidget {
public:
    explicit HudSpotLayer(QWidget* hud) : QWidget(hud) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        auto* timer = new QTimer(this);
        connect(timer, &QTimer::timeout, this, [this] { Follow(); });
        timer->start(66);
        hide();
    }

    /// On for a HUD, off for the same window shown as an ordinary one.
    void SetOn(bool on) {
        _on = on;
        if (!on) hide();
    }

    /// Looks for spots behind the panel now: covers the panel and repaints while there are any.
    void Follow() {
        QWidget* hud = parentWidget();
        if (!_on || !hud || !hud->isVisible()) return;
        if (!Covering()) {
            if (isVisible()) hide();
            return;
        }
        if (geometry() != hud->rect()) setGeometry(hud->rect());
        show();
        raise();
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        for (const SpotSource* source : SpotSource::All()) {
            const QWidget* spectrum = source->SpotWidget();
            if (!spectrum->isVisible() || source->PaintedSpots().empty()) continue;
            painter.save();
            painter.translate(mapFromGlobal(spectrum->mapToGlobal(QPoint(0, 0))));
            painter.setClipRect(spectrum->rect());
            painter.setFont(source->SpotFont());
            for (const FollowedSpot& s : source->PaintedSpots()) {
                if (s.signalY > s.lineTopY) PaintSpotLine(painter, s.x, s.lineTopY, s.signalY);
            }
            for (const FollowedSpot& s : source->PaintedSpots()) {
                painter.setPen(NewSpotColour(QColor(0, 0, 0, 200), s.newUntilMs));   // a shadow, to stay readable over whatever the panel shows
                painter.drawText(s.textX + 1, s.baselineY + 1, s.label);
                painter.setPen(NewSpotColour(s.colour, s.newUntilMs));
                painter.drawText(s.textX, s.baselineY, s.label);
            }
            painter.restore();
        }
    }

private:
    [[nodiscard]] bool Covering() const {
        const QWidget* hud = parentWidget();
        const QRect panel(hud->mapToGlobal(QPoint(0, 0)), hud->size());
        for (const SpotSource* source : SpotSource::All()) {
            const QWidget* spectrum = source->SpotWidget();
            if (!spectrum->isVisible()) continue;
            const QPoint origin = spectrum->mapToGlobal(QPoint(0, 0));
            const QFontMetrics fm(source->SpotFont());
            for (const FollowedSpot& s : source->PaintedSpots()) {
                const QRect name(origin.x() + s.textX, origin.y() + s.baselineY - fm.ascent(), s.textWidth, fm.height());
                const QRect line(origin.x() + s.x, origin.y() + s.lineTopY, 2, std::max(0, s.signalY - s.lineTopY));
                if (panel.intersects(name) || panel.intersects(line)) return true;
            }
        }
        return false;
    }

    bool _on = false;
};

} // namespace hl2::gui
