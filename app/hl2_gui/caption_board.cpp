#include "caption_board.hpp"

#include <algorithm>
#include <numeric>

#include <QActionGroup>
#include <QDateTime>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QSettings>
#include <QStringList>
#include <QTimer>

#include "caption_feed.hpp"

namespace hl2::gui {

namespace {
constexpr int kPadding = 10;
constexpr int kFadeMs = 2000;         // a caption fades out over its last two seconds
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
} // namespace

CaptionBoard::CaptionBoard(QWidget* parent) : QWidget(parent) {
    setMinimumHeight(60);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setToolTip("<qt>The live captions. Right-click for the look (plain text, speaker bubbles, karaoke), how many lines, how long each stays, the text size and the backing.</qt>");
    _timer = new QTimer(this);
    _timer->setInterval(250);
    connect(_timer, &QTimer::timeout, this, [this] { Tick(); });
    _timer->start();
    connect(&CaptionFeed::Instance(), &CaptionFeed::Caption, this, [this](const QString& text, const QString& original, bool uncertain) { AddCaption(text, original, uncertain); });
    ReloadSettings();
}

void CaptionBoard::ReloadSettings() {
    const QSettings settings;
    _maxLines = std::clamp(settings.value("captionHud/lines", 4).toInt(), 1, 8);
    _seconds = std::clamp(settings.value("captionHud/seconds", 20).toInt(), 3, 120);
    _sizePercent = std::clamp(settings.value("captionHud/size", 120).toInt(), 60, 300);
    _backingPercent = std::clamp(settings.value("captionHud/backing", 45).toInt(), 0, 80);
    _showOriginal = settings.value("captionHud/showOriginal", false).toBool();
    _look = std::clamp(settings.value("captionHud/look", 0).toInt(), 0, 2);
    if (_timer) _timer->setInterval(_look == 2 ? 100 : 250);
    while (static_cast<int>(_lines.size()) > _maxLines) _lines.pop_front();
    Trim();
    update();
}

qint64 CaptionBoard::Now() const { return _testClock ? _testClock : QDateTime::currentMSecsSinceEpoch(); }

void CaptionBoard::ShowSample() {
    AddCaption("This is how a translated caption looks.", "To jest przykladowy napis.", false);
}

void CaptionBoard::AddCaption(const QString& text, const QString& original, bool uncertain) {
    if (text.trimmed().isEmpty()) return;
    const qint64 now = Now();
    bool right = false;
    if (!_lines.empty()) right = now - _lines.back().addedMs > kNewTurnMs ? !_lines.back().right : _lines.back().right;
    _lines.push_back({text.trimmed(), original.trimmed(), uncertain, now, right});
    while (static_cast<int>(_lines.size()) > _maxLines) _lines.pop_front();
    Trim();
    update();
}

QFont CaptionBoard::TextFont() const {
    QFont font = QGuiApplication::font();
    font.setPointSizeF(std::max(6.0, 9.0 * _sizePercent / 100.0));
    font.setWeight(QFont::Normal);
    return font;
}

void CaptionBoard::Tick() {
    if (++_tick % 4 == 0) ReloadSettings();   // about once a second: a change made in another window or on a HUD
    const qint64 now = Now();
    while (!_lines.empty() && now - _lines.front().addedMs > static_cast<qint64>(_seconds) * 1000) _lines.pop_front();
    if (isVisible() && !_lines.empty()) update();   // the fade and the karaoke
}

int CaptionBoard::BlockHeight() const {
    const QFont font = TextFont();
    const QFontMetrics fm(font);
    const int w = width();
    int height = kPadding;
    for (const Line& line : _lines) {
        if (_look == 1) {
            const int inner = static_cast<int>(w * 0.78) - 2 * kBubblePad;
            height += fm.boundingRect(QRect(0, 0, inner, 4000), Qt::TextWordWrap | Qt::AlignLeft, line.text).height() + 2 * kBubblePad + kBubbleGap;
            if (_showOriginal && !line.original.isEmpty()) height += fm.boundingRect(QRect(0, 0, inner, 4000), Qt::TextWordWrap | Qt::AlignLeft, line.original).height() + 2;
        } else if (_look == 2) {
            height += WrapWords(line.text, fm, w - 2 * kPadding).size() * fm.lineSpacing() + 4;
            if (_showOriginal && !line.original.isEmpty()) height += fm.boundingRect(QRect(0, 0, w - 2 * kPadding, 4000), Qt::TextWordWrap | Qt::AlignHCenter, line.original).height() + 2;
        } else {
            height += fm.boundingRect(QRect(0, 0, w - 2 * kPadding, 4000), Qt::TextWordWrap | Qt::AlignHCenter, line.text).height() + 4;
            if (_showOriginal && !line.original.isEmpty()) height += fm.boundingRect(QRect(0, 0, w - 2 * kPadding, 4000), Qt::TextWordWrap | Qt::AlignHCenter, line.original).height() + 2;
        }
    }
    return height + kPadding;
}

// Too tall for the board: the oldest lines go first, so the newest is never cut off.
void CaptionBoard::Trim() {
    while (_lines.size() > 1 && BlockHeight() > height()) _lines.pop_front();
}

void CaptionBoard::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    Trim();
}

void CaptionBoard::paintEvent(QPaintEvent* /*event*/) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    if (!_hud) p.fillRect(rect(), QColor(14, 15, 19));
    const QFont font = TextFont();
    if (_lines.empty()) {
        if (!_hud) {
            p.setFont(font);
            p.setPen(QColor(154, 154, 162));
            p.drawText(rect().adjusted(16, 16, -16, -16), Qt::AlignCenter | Qt::TextWordWrap,
                       "Waiting for captions. Switch live captions on in View > Live Translation.");
        }
        return;
    }
    const int block = BlockHeight();
    if (_backingPercent > 0 && _look != 1 && _hud) {   // a HUD has no panel, so the text gets its own backing (bubbles have theirs)
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, _backingPercent * 255 / 100));
        p.drawRoundedRect(QRectF(0, 0, width(), std::min(height(), block)), 8, 8);
    }
    QFont small = font;
    small.setWeight(QFont::Normal);
    const QFontMetrics fm(font);
    const QFontMetrics fmSmall(small);
    const qint64 now = Now();
    const int textWidth = width() - 2 * kPadding;
    int y = _hud ? kPadding : std::max(kPadding, height() - block + kPadding);   // the window keeps the newest line at the bottom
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

// The options as menu items. Every choice is saved under the same `captionHud/*` keys the HUD reads.
void CaptionBoard::AddOptionsMenu(QMenu& menu) {
    const auto save = [this](const char* key, const QVariant& value) {
        QSettings().setValue(key, value);
        ReloadSettings();
    };
    QMenu* look = menu.addMenu("Caption look");
    auto* lookGroup = new QActionGroup(look);
    const char* looks[] = {"Plain text", "Speaker bubbles", "Karaoke (words light up)"};
    for (int i = 0; i < 3; ++i) {
        QAction* a = look->addAction(looks[i], this, [save, i] { save("captionHud/look", i); });
        a->setCheckable(true);
        a->setChecked(i == _look);
        lookGroup->addAction(a);
    }
    const auto choices = [&](const QString& title, const char* key, std::initializer_list<int> values, const QString& suffix, int current) {
        QMenu* sub = menu.addMenu(title);
        auto* group = new QActionGroup(sub);
        for (const int v : values) {
            QAction* a = sub->addAction(QString::number(v) + suffix, this, [save, key, v] { save(key, v); });
            a->setCheckable(true);
            a->setChecked(v == current);
            group->addAction(a);
        }
    };
    choices("Captions shown at once", "captionHud/lines", {1, 2, 3, 4, 5, 6, 8}, QString(), _maxLines);
    choices("Each caption stays for", "captionHud/seconds", {6, 10, 20, 30, 60, 120}, " s", _seconds);
    choices("Caption text size", "captionHud/size", {80, 100, 120, 150, 200, 250, 300}, " %", _sizePercent);
    choices("Caption backing (HUD)", "captionHud/backing", {0, 25, 45, 60, 80}, " %", _backingPercent);
    QAction* original = menu.addAction("Also show what was actually said", this, [this, save] { save("captionHud/showOriginal", !_showOriginal); });
    original->setCheckable(true);
    original->setChecked(_showOriginal);
    menu.addAction("Show a test caption", this, [this] { ShowSample(); });
}

} // namespace hl2::gui
