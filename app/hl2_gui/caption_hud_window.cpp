#include "caption_hud_window.hpp"
#include "hud_suspend.hpp"

#include <algorithm>
#include <numeric>

#include <QDateTime>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QPainter>
#include <QPainterPath>
#include <QStringList>
#include <QSettings>
#include <QTimer>

namespace hl2::gui {

namespace {
constexpr int kPadding = 10;
constexpr int kFadeMs = 2000;   // a caption fades out over its last two seconds
constexpr qint64 kNewTurnMs = 3000;   // bubbles: a gap this long between captions starts a bubble on the other side
constexpr int kBubblePad = 7;
constexpr int kBubbleGap = 6;
constexpr int kWordMs = 280;          // karaoke: one word lights up this often

// The words of `text` broken into lines no wider than `width`.
QList<QStringList> WrapWords(const QString& text, const QFontMetrics& fm, int width) {
    QList<QStringList> lines;
    QStringList current;
    int used = 0;
    const int space = fm.horizontalAdvance(' ');
    QStringList words;
    for (const QString& word : text.split(' ', Qt::SkipEmptyParts)) {
        if (fm.horizontalAdvance(word) <= width) { words << word; continue; }
        QString piece;   // a word wider than the whole line is cut into pieces that fit
        for (const QChar c : word) {
            if (!piece.isEmpty() && fm.horizontalAdvance(piece + c) > width) { words << piece; piece.clear(); }
            piece += c;
        }
        if (!piece.isEmpty()) words << piece;
    }
    for (const QString& word : words) {
        const int w = fm.horizontalAdvance(word);
        if (!current.isEmpty() && used + space + w > width) {
            lines.append(current);
            current.clear();
            used = 0;
        }
        used += (current.isEmpty() ? 0 : space) + w;
        current.append(word);
    }
    if (!current.isEmpty()) lines.append(current);
    return lines;
}
}

CaptionHudWindow::CaptionHudWindow(std::function<QWidget*()> anchor, QWidget* parent) : QWidget(parent), _anchor(std::move(anchor)) {
    setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowTransparentForInput);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    _timer = new QTimer(this);
    _timer->setInterval(250);   // karaoke asks for faster (ApplySettings)
    connect(_timer, &QTimer::timeout, this, [this] { Tick(); });
    _timer->start();
    if (qEnvironmentVariableIsSet("HL2_CAPTION_PREVIEW")) {   // developer aid: a sample caption every few seconds, nothing saved
        auto* sample = new QTimer(this);
        connect(sample, &QTimer::timeout, this, [this] { ShowSample(); });
        sample->start(3000);
    }
    ApplySettings();
}

void CaptionHudWindow::ApplySettings() {
    const QSettings settings;
    _enabled = settings.value("captionHud/enabled", false).toBool();
    if (qEnvironmentVariableIsSet("HL2_CAPTION_PREVIEW")) _enabled = true;
    _maxLines = std::clamp(settings.value("captionHud/lines", 2).toInt(), 1, 6);
    _seconds = std::clamp(settings.value("captionHud/seconds", 12).toInt(), 3, 120);
    _sizePercent = std::clamp(settings.value("captionHud/size", 120).toInt(), 60, 300);
    _atTop = settings.value("captionHud/atTop", false).toBool();
    _backingPercent = std::clamp(settings.value("captionHud/backing", 45).toInt(), 0, 80);
    _showOriginal = settings.value("captionHud/showOriginal", false).toBool();
    _look = std::clamp(settings.value("captionHud/look", 0).toInt(), 0, 2);
    if (_timer) _timer->setInterval(_look == 2 ? 100 : 250);
    while (static_cast<int>(_lines.size()) > _maxLines) _lines.pop_front();
    UpdateGeometryAndVisibility();
    update();
}

qint64 CaptionHudWindow::Now() const { return _testClock ? _testClock : QDateTime::currentMSecsSinceEpoch(); }

bool CaptionHudWindow::Active() const { return _enabled || QDateTime::currentMSecsSinceEpoch() < _sampleUntilMs; }

void CaptionHudWindow::ShowSample() {
    _sampleUntilMs = QDateTime::currentMSecsSinceEpoch() + static_cast<qint64>(_seconds) * 1000;   // not saved: the overlay stays switched off
    AddCaption("This is how a translated caption looks over the waterfall.", "To jest przykladowy napis.", false);
}

void CaptionHudWindow::AddCaption(const QString& text, const QString& original, bool uncertain) {
    if (!Active() || text.trimmed().isEmpty()) return;
    const qint64 now = Now();
    bool right = false;
    if (!_lines.empty()) right = now - _lines.back().addedMs > kNewTurnMs ? !_lines.back().right : _lines.back().right;
    _lines.push_back({text.trimmed(), original.trimmed(), uncertain, now, right});
    while (static_cast<int>(_lines.size()) > _maxLines) _lines.pop_front();
    UpdateGeometryAndVisibility();
    update();
}

QFont CaptionHudWindow::TextFont() const {
    QFont font = QGuiApplication::font();
    font.setPointSizeF(std::max(6.0, 9.0 * _sizePercent / 100.0));   // the same base size as every HUD text (a floor so the smallest setting stays readable)
    font.setWeight(QFont::Normal);
    return font;
}

void CaptionHudWindow::Tick() {
    const qint64 now = Now();
    bool changed = false;
    while (!_lines.empty() && now - _lines.front().addedMs > static_cast<qint64>(_seconds) * 1000) {
        _lines.pop_front();
        changed = true;
    }
    UpdateGeometryAndVisibility();
    if (isVisible()) {
        update();   // the fade
        if (QGuiApplication::applicationState() == Qt::ApplicationActive && (++_raiseTicks % 8) == 0) raise();
    }
    Q_UNUSED(changed);
}

// The block of subtitles sits in the lower (or upper) part of the spectrum area, centred, as wide as 80 % of it.
void CaptionHudWindow::UpdateGeometryAndVisibility() {
    QWidget* anchor = _anchor ? _anchor() : nullptr;
    const bool wanted = Active() && !HudsSuspended() && !_lines.empty() && anchor && anchor->isVisible() && anchor->width() > 200;
    if (!wanted) {
        if (isVisible()) hide();
        return;
    }
    const int width = static_cast<int>(anchor->width() * 0.8);
    const QFont font = TextFont();
    QFont small = font;
    small.setPointSizeF(font.pointSizeF());   // the original-language line is the same size, only paler
    const QFontMetrics fm(font);
    const QFontMetrics fmSmall(small);
    const auto blockHeight = [&] {
    int height = kPadding;
    for (const Line& line : _lines) {
        if (_look == 1) {
            const int inner = static_cast<int>(width * 0.78) - 2 * kBubblePad;
            height += fm.boundingRect(QRect(0, 0, inner, 4000), Qt::TextWordWrap | Qt::AlignLeft, line.text).height() + 2 * kBubblePad + kBubbleGap;
            if (_showOriginal && !line.original.isEmpty()) height += fmSmall.boundingRect(QRect(0, 0, inner, 4000), Qt::TextWordWrap | Qt::AlignLeft, line.original).height() + 2;
        } else if (_look == 2) {
            height += WrapWords(line.text, fm, width - 2 * kPadding).size() * fm.lineSpacing() + 4;
            if (_showOriginal && !line.original.isEmpty()) height += fmSmall.boundingRect(QRect(0, 0, width - 2 * kPadding, 4000), Qt::TextWordWrap | Qt::AlignHCenter, line.original).height() + 2;
        } else {
            height += fm.boundingRect(QRect(0, 0, width - 2 * kPadding, 4000), Qt::TextWordWrap | Qt::AlignHCenter, line.text).height() + 4;
            if (_showOriginal && !line.original.isEmpty()) {
                height += fmSmall.boundingRect(QRect(0, 0, width - 2 * kPadding, 4000), Qt::TextWordWrap | Qt::AlignHCenter, line.original).height() + 2;
            }
        }
    }
    return height + kPadding;
    };
    const int room = std::max(60, anchor->height() - 20);
    int height = blockHeight();
    while (height > room && _lines.size() > 1) {   // too tall for the area: the oldest lines go first, so the newest is never cut off
        _lines.pop_front();
        height = blockHeight();
    }
    height = std::min(height, std::max(60, anchor->height() - 20));
    const QPoint origin = anchor->mapToGlobal(QPoint(0, 0));
    const int x = origin.x() + (anchor->width() - width) / 2;
    const int margin = _atTop ? std::max(12, anchor->height() / 14) : std::max(48, anchor->height() / 7);   // the bottom keeps clear of the zoom / pan controls under the waterfall
    const int y = _atTop ? origin.y() + margin : origin.y() + anchor->height() - height - margin;
    if (size() != QSize(width, height)) resize(width, height);
    if (pos() != QPoint(x, y)) move(x, y);
    if (!isVisible()) show();
}

void CaptionHudWindow::paintEvent(QPaintEvent* /*event*/) {
    if (_lines.empty()) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    if (_backingPercent > 0 && _look != 1) {   // bubbles have their own backing
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, _backingPercent * 255 / 100));
        p.drawRoundedRect(rect(), 8, 8);
    }
    const QFont font = TextFont();
    QFont small = font;
    small.setPointSizeF(font.pointSizeF());   // the original-language line is the same size, only paler
    small.setWeight(QFont::Normal);
    const QFontMetrics fm(font);
    const QFontMetrics fmSmall(small);
    const qint64 now = Now();
    const int textWidth = width() - 2 * kPadding;
    int y = kPadding;
    // Plain text, no outline (the backing panel is what keeps it readable).
    auto drawLine = [&](const QRect& box, int flags, const QString& text, const QFont& f, const QColor& color, double alpha) {
        p.setFont(f);
        p.setOpacity(alpha);
        p.setPen(color);
        p.drawText(box, flags, text);
    };
    for (const Line& line : _lines) {
        const qint64 remaining = static_cast<qint64>(_seconds) * 1000 - (now - line.addedMs);
        const double alpha = remaining >= kFadeMs ? 1.0 : std::clamp(static_cast<double>(remaining) / kFadeMs, 0.0, 1.0);
        if (_look == 1) {   // speaker bubbles
            const int inner = static_cast<int>(width() * 0.78) - 2 * kBubblePad;
            const int flags = Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop;
            const QRect textBox = fm.boundingRect(QRect(0, 0, inner, 4000), flags, line.text);
            int h = textBox.height();
            int w = textBox.width();
            QRect originalBox;
            if (_showOriginal && !line.original.isEmpty()) {
                originalBox = fmSmall.boundingRect(QRect(0, 0, inner, 4000), flags, line.original);
                h += originalBox.height() + 2;
                w = std::max(w, originalBox.width());
            }
            const int bubbleW = w + 2 * kBubblePad + 4, bubbleH = h + 2 * kBubblePad;
            const int x = line.right ? width() - kPadding - bubbleW : kPadding;
            QPainterPath path;
            path.addRoundedRect(QRectF(x, y, bubbleW, bubbleH), 10, 10);
            p.setOpacity(alpha);
            p.setPen(Qt::NoPen);
            p.setBrush(line.right ? QColor(48, 48, 52, 225) : QColor(31, 58, 95, 225));
            p.drawPath(path);
            QFont f = font;
            f.setItalic(line.uncertain);
            drawLine(QRect(x + kBubblePad + 2, y + kBubblePad, w + 2, textBox.height()), flags, line.text, f, QColor(255, 255, 255), alpha);
            if (!originalBox.isEmpty()) drawLine(QRect(x + kBubblePad + 2, y + kBubblePad + textBox.height() + 2, w + 2, originalBox.height()), flags, line.original, small, QColor(170, 200, 235), alpha);
            y += bubbleH + kBubbleGap;
            continue;
        }
        if (_look == 2) {   // karaoke: the newest words light up one by one
            const QList<QStringList> wrapped = WrapWords(line.text, fm, textWidth);
            const int total = std::accumulate(wrapped.begin(), wrapped.end(), 0, [](int n, const QStringList& l) { return n + static_cast<int>(l.size()); });
            const int lit = static_cast<int>(std::min<qint64>(total, (now - line.addedMs) / kWordMs + 1));
            const int space = fm.horizontalAdvance(' ');
            int index = 0;
            for (const QStringList& words : wrapped) {
                int rowWidth = 0;
                for (const QString& word : words) rowWidth += fm.horizontalAdvance(word);
                rowWidth += space * (static_cast<int>(words.size()) - 1);
                int x = kPadding + (textWidth - rowWidth) / 2;
                for (const QString& word : words) {
                    const bool done = lit >= total;
                    QColor color(255, 255, 255);
                    double a = alpha;
                    if (!done && index >= lit) a *= 0.35;
                    else if (!done && index == lit - 1) color = QColor(0, 255, 120);
                    else if (!done) color = QColor(190, 195, 205);
                    QFont f = font;
                    f.setItalic(line.uncertain);
                    drawLine(QRect(x, y, fm.horizontalAdvance(word) + 2, fm.lineSpacing()), Qt::AlignLeft | Qt::AlignTop, word, f, color, a);
                    x += fm.horizontalAdvance(word) + space;
                    ++index;
                }
                y += fm.lineSpacing();
            }
            y += 4;
            if (_showOriginal && !line.original.isEmpty()) {
                const int flags2 = Qt::TextWordWrap | Qt::AlignHCenter | Qt::AlignTop;
                const int h2 = fmSmall.boundingRect(QRect(0, 0, textWidth, 4000), flags2, line.original).height();
                drawLine(QRect(kPadding, y, textWidth, h2), flags2, line.original, small, QColor(170, 200, 235), alpha);
                y += h2 + 2;
            }
            continue;
        }
        const int flags = Qt::TextWordWrap | Qt::AlignHCenter | Qt::AlignTop;
        const int h = fm.boundingRect(QRect(0, 0, textWidth, 4000), flags, line.text).height();
        QFont f = font;
        f.setItalic(line.uncertain);
        drawLine(QRect(kPadding, y, textWidth, h), flags, line.text, f, line.uncertain ? QColor(205, 210, 220) : QColor(255, 255, 255), alpha);
        y += h + 4;
        if (_showOriginal && !line.original.isEmpty()) {
            const int h2 = fmSmall.boundingRect(QRect(0, 0, textWidth, 4000), flags, line.original).height();
            drawLine(QRect(kPadding, y, textWidth, h2), flags, line.original, small, QColor(170, 200, 235), alpha);
            y += h2 + 2;
        }
    }
}

} // namespace hl2::gui
