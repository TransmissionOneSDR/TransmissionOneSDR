#include "auto_mode_badges.hpp"

#include <QFontMetrics>
#include <QPainter>

#include <algorithm>

namespace hl2::gui {
namespace {

constexpr int kRowGap = 4;
constexpr int kColumnGap = 6;
constexpr int kPadX = 8;
constexpr int kPadY = 3;
constexpr int kShadow = 2;
const QColor kShadowColour(0, 0, 0, 200); // the same soft shadow as the frequency readout's digits
constexpr int kRows = 2; // two high, as many columns as it takes: the readout is about that tall
constexpr int kNarrowRows = 4; // all in one column, where there is no room beside the readout

QFont BadgeFont(const QFont& base) {
    QFont font = base;
    font.setPixelSize(13);
    font.setBold(true);
    return font;
}

} // namespace

AutoModeBadges::AutoModeBadges(QWidget* parent) : QWidget(parent) {
    setObjectName("autoModeBadges");
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_NoSystemBackground);
    setAttribute(Qt::WA_TranslucentBackground);
    setStyleSheet("background: transparent;"); // as the frequency readout does over the spectrum
    hide();
}

void AutoModeBadges::Show(const std::vector<AutoModeBadge>& badges, int rightEdge, int middle, int leftLimit, qint64 nowMs) {
    _nowMs = nowMs;
    std::map<QString, Seen> seen;
    for (const AutoModeBadge& badge : badges) {
        const auto before = _seen.find(badge.key);
        if (before == _seen.end() || before->second.event != badge.event) seen[badge.key] = {badge.event, nowMs};
        else seen[badge.key] = before->second;
    }
    _seen = std::move(seen);
    _badges = badges;
    if (_badges.empty()) {
        hide();
        return;
    }

    const QFontMetrics metrics(BadgeFont(font()));
    const int rowHeight = metrics.height() + 2 * kPadY;
    const auto widthWith = [&](size_t perColumn) {
        int total = 0;
        for (size_t first = 0; first < _badges.size(); first += perColumn) {
            int column = 0;
            for (size_t k = first; k < std::min(first + perColumn, _badges.size()); ++k)
                column = std::max(column, metrics.horizontalAdvance(_badges[k].text) + 2 * kPadX);
            total += column + (first ? kColumnGap : 0);
        }
        return total;
    };
    _rows = rightEdge - widthWith(kRows) - kShadow >= leftLimit ? kRows : kNarrowRows;
    const int rows = std::min<int>(_rows, static_cast<int>(_badges.size()));
    const int width = widthWith(static_cast<size_t>(_rows));
    const int height = rows * rowHeight + (rows - 1) * kRowGap;
    setGeometry(std::max(leftLimit, rightEdge - width - kShadow), std::max(0, middle - height / 2), width + kShadow, height + kShadow);
    show();
    raise();
    update();
}

bool AutoModeBadges::Lit(const QString& key, qint64 nowMs) const {
    const auto found = _seen.find(key);
    if (found == _seen.end()) return false;
    const qint64 age = nowMs - found->second.flashFrom;
    return age >= 0 && age < kFlashMs && (age / kBlinkMs) % 2 == 0;
}

void AutoModeBadges::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setFont(BadgeFont(font()));
    const QFontMetrics metrics = painter.fontMetrics();
    const int rowHeight = metrics.height() + 2 * kPadY;
    const QColor accent(80, 235, 140);
    // Columns fill from the readout outwards, so the first badge stays beside the frequency.
    int right = this->width() - kShadow;
    const auto perColumn = static_cast<size_t>(_rows);
    for (size_t first = 0; first < _badges.size(); first += perColumn) {
        const size_t end = std::min(first + perColumn, _badges.size());
        int column = 0;
        for (size_t k = first; k < end; ++k) column = std::max(column, metrics.horizontalAdvance(_badges[k].text) + 2 * kPadX);
        for (size_t k = first; k < end; ++k) {
            const AutoModeBadge& badge = _badges[k];
            const QRectF box(right - column + 0.5, static_cast<int>(k - first) * (rowHeight + kRowGap) + 0.5, column - 1, rowHeight - 1);
            const bool lit = Lit(badge.key, _nowMs);
            const QColor edge = badge.working ? accent : QColor(150, 155, 165);
            // As solid as the frequency readout beside them: no card behind, opaque lines and letters over a soft shadow.
            const QRectF under = box.translated(kShadow, kShadow);
            painter.setBrush(Qt::NoBrush);
            if (lit) {
                painter.setPen(Qt::NoPen);
                painter.setBrush(kShadowColour);
                painter.drawRoundedRect(under, 5, 5);
                painter.setBrush(edge);
                painter.drawRoundedRect(box, 5, 5);
                painter.setPen(QColor(5, 12, 8));
            } else {
                painter.setPen(QPen(kShadowColour, 1.2));
                painter.drawRoundedRect(under, 5, 5);
                painter.drawText(under, Qt::AlignCenter, badge.text);
                painter.setPen(QPen(edge, 1.2));
                painter.drawRoundedRect(box, 5, 5);
            }
            painter.drawText(box, Qt::AlignCenter, badge.text);
        }
        right -= column + kColumnGap;
    }
}

} // namespace hl2::gui
