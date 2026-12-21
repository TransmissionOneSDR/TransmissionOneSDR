#include "accessibility_names.hpp"

#include <QRegularExpression>

namespace hl2::gui {

namespace {

QString FirstSentence(const QString& text) {
    QString t = text.trimmed();
    if (t.isEmpty()) return {};
    t.replace(QRegularExpression("<[^>]*>"), " ");      // a tooltip may be rich text
    t.replace(QRegularExpression("\\s+"), " ");
    t = t.trimmed();
    // Up to the first full stop followed by a space (or the end), a line break or a colon.
    const QRegularExpression stop("[.!?:](\\s|$)");
    const auto match = stop.match(t);
    if (match.hasMatch()) t = t.left(match.capturedStart()).trimmed();
    if (t.size() > 70) {
        t = t.left(70);
        const int space = t.lastIndexOf(' ');
        if (space > 30) t = t.left(space);
    }
    return t.trimmed();
}

QString Humanise(const QString& objectName) {
    QString name = objectName;
    while (name.startsWith('_')) name.remove(0, 1);
    if (name.isEmpty()) return {};
    // Ignore the names Qt makes up (qt_scrollarea_viewport, QPushButton1 ...): they mean nothing to a listener.
    if (name.startsWith("qt_") || name.contains(QRegularExpression("^Q[A-Z]"))) return {};
    QString spaced;
    for (int i = 0; i < name.size(); ++i) {
        const QChar c = name[i];
        if ((c == '_' || c == '-') ) { spaced += ' '; continue; }
        if (c.isUpper() && i > 0 && name[i - 1].isLower()) spaced += ' ';
        spaced += c;
    }
    spaced = spaced.trimmed();
    if (spaced.isEmpty()) return {};
    spaced[0] = spaced[0].toUpper();
    return spaced;
}

} // namespace

QString SuggestAccessibleName(const QString& catalogText, const QString& toolTip, const QString& objectName, const QString& fallback) {
    if (const QString fromCatalog = FirstSentence(catalogText); !fromCatalog.isEmpty()) return fromCatalog;
    if (const QString fromTip = FirstSentence(toolTip); !fromTip.isEmpty()) return fromTip;
    if (const QString fromObject = Humanise(objectName); !fromObject.isEmpty()) return fromObject;
    return fallback;
}

} // namespace hl2::gui
