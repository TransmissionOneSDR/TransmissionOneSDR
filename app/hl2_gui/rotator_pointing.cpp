#include "rotator_pointing.hpp"

#include <cmath>
#include <utility>

#include <QAbstractItemView>
#include <QContextMenuEvent>
#include <QMenu>
#include <QRegularExpression>
#include <QSettings>

#include "hl2/logbook/geo_math.hpp"
#include "hl2/logbook/heard_report.hpp"

namespace hl2::gui {

namespace {

RotatorMenuHooks& Hooks() {
    static RotatorMenuHooks hooks;
    return hooks;
}

class PointMenuFilter : public QObject {
public:
    PointMenuFilter(QAbstractItemView* table, std::function<PointSpec(int)> specForRow)
        : QObject(table), _table(table), _specForRow(std::move(specForRow)) {}

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() != QEvent::ContextMenu) return QObject::eventFilter(watched, event);
        auto* context = static_cast<QContextMenuEvent*>(event);
        const QModelIndex at = _table->indexAt(context->pos());
        if (!at.isValid()) return false;
        QMenu menu(_table);
        if (!AddPointAntennaActions(menu, _specForRow(at.row()))) return false;
        _table->setCurrentIndex(at);
        menu.exec(context->globalPos());
        return true;
    }

private:
    QAbstractItemView* _table;
    std::function<PointSpec(int)> _specForRow;
};

} // namespace

bool LooksLikeGrid(const QString& text) {
    static const QRegularExpression grid("^[A-R]{2}[0-9]{2}([A-X]{2}([0-9]{2})?)?$", QRegularExpression::CaseInsensitiveOption);
    return grid.match(text.trimmed()).hasMatch();
}

HomePosition RotatorHomeLocation() {
    if (const auto home = ReadHomeLocation()) return home;
    const QSettings settings;
    QString locator = settings.value("stats/homeLocator").toString().trimmed();
    if (locator.isEmpty()) locator = settings.value("wspr/myGrid").toString().trimmed();
    return hl2::logbook::MaidenheadCentre(locator.toStdString());
}

std::optional<ContactDistance> FindPointTarget(const PointSpec& spec, const HomePosition& home) {
    const QString grid = LooksLikeGrid(spec.grid) ? spec.grid : QString();
    return FindContactDistance(spec.call, spec.band, grid, home);
}

std::optional<TypedTarget> FindTypedTarget(const QString& text, const QString& band, const PlaceList& places,
                                           const HomePosition& home) {
    const QString typed = text.trimmed();
    if (typed.isEmpty() || !home) return std::nullopt;
    PointSpec spec;
    spec.band = band;
    if (LooksLikeGrid(typed)) {
        spec.grid = typed;
    } else {
        // Call signs have a digit in them; a name without one is tried as a town first.
        static const QRegularExpression digit("[0-9]");
        if (!typed.contains(digit)) {
            if (const auto town = places.Find(typed)) {
                ContactDistance d;
                d.km = hl2::logbook::HaversineKm(home->first, home->second, town->lat, town->lon);
                d.bearingDeg = hl2::logbook::InitialBearingDeg(home->first, home->second, town->lat, town->lon);
                return TypedTarget{d, town->name};
            }
        }
        spec.call = typed;
    }
    const auto found = FindPointTarget(spec, home);
    if (!found) return std::nullopt;
    return TypedTarget{*found, QString()};
}

PointSpec DecodeSender(const QString& message) {
    PointSpec spec;
    QStringList words = message.toUpper().split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
    if (words.size() < 2) return spec;
    static const QRegularExpression call("^<?([A-Z0-9/]{3,})>?$");
    auto isCall = [](const QString& w) {
        const auto m = call.match(w);
        if (!m.hasMatch() || LooksLikeGrid(w) || w == "RR73") return false;
        const QString c = m.captured(1);
        return c.contains(QRegularExpression("[0-9]")) && c.contains(QRegularExpression("[A-Z]"));
    };
    // "CQ K1ABC FN42" and "CQ DX K1ABC FN42": the call follows CQ. Otherwise the second call is the sender.
    int at = -1;
    if (words[0] == "CQ" || words[0] == "QRZ" || words[0] == "DE") {
        for (int i = 1; i < words.size() && at < 0; ++i)
            if (isCall(words[i])) at = i;
    } else if (isCall(words[1])) {
        at = 1;
    }
    if (at < 0) return spec;
    spec.call = words[at];
    spec.call.remove('<').remove('>');
    const QString last = words.last();
    if (at + 1 < words.size() && LooksLikeGrid(last) && last != "RR73") spec.grid = last;
    return spec;
}

void SetRotatorMenuHooks(RotatorMenuHooks hooks) { Hooks() = std::move(hooks); }

bool AddPointAntennaActions(QMenu& menu, const PointSpec& spec) {
    const RotatorMenuHooks hooks = Hooks();
    if (!hooks.connected || !hooks.goTo || !hooks.connected()) return false;
    const auto target = FindPointTarget(spec, RotatorHomeLocation());
    if (!target) return false;
    const int bearing = static_cast<int>(std::lround(target->bearingDeg)) % 360;
    const QString name = spec.call.isEmpty() ? spec.grid.toUpper() : spec.call.toUpper();
    const QString about = target->approximate ? QStringLiteral("about ") : QString();
    QAction* shortPath = menu.addAction(QStringLiteral("Point antenna at %1 (%2%3°)").arg(name, about).arg(bearing));
    QObject::connect(shortPath, &QAction::triggered, &menu, [goTo = hooks.goTo, bearing] { goTo(bearing); });
    QAction* longPath = menu.addAction(QStringLiteral("Point antenna long path (%1%2°)").arg(about).arg(LongPath(bearing)));
    QObject::connect(longPath, &QAction::triggered, &menu, [goTo = hooks.goTo, bearing] { goTo(LongPath(bearing)); });
    return true;
}

void AttachPointAntennaMenu(QAbstractItemView* table, std::function<PointSpec(int row)> specForRow) {
    table->viewport()->installEventFilter(new PointMenuFilter(table, std::move(specForRow)));
}

} // namespace hl2::gui
