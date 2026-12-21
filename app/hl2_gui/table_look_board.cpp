#include "table_look_board.hpp"
#include "look_preview.hpp"

#include <QAbstractItemModel>
#include <QActionGroup>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QFontMetricsF>
#include <QLayout>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QSettings>
#include <QTableWidget>
#include <QTimer>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace hl2::gui {

namespace {
const QColor kBack(14, 15, 19), kCard(24, 24, 28), kEdge(60, 60, 68), kText(240, 240, 240), kDim(154, 154, 162), kAccent(0, 255, 120),
    kAmber(255, 176, 0), kRed(255, 60, 60), kTrack(52, 52, 58), kSelect(0, 90, 60);

QColor LevelColor(int level) { return level == 0 ? kAccent : level == 1 ? kAmber : kRed; }

QString CellText(const QTableWidget* table, int row, int column) {
    if (const auto* combo = qobject_cast<const QComboBox*>(table->cellWidget(row, column))) return combo->currentText();
    const QTableWidgetItem* item = table->item(row, column);
    return item ? item->text().trimmed() : QString();
}

double CellNumber(const QTableWidget* table, int row, int column, bool* ok) {
    return CellText(table, row, column).remove(QLatin1Char('+')).toDouble(ok);
}
}  // namespace

TableLookBoard::TableLookBoard(QTableWidget* table, TableLookSpec spec, QWidget* parent) : QWidget(parent), _table(table), _spec(std::move(spec)) {
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMinimumHeight(140);
    setToolTip("<qt>The same list as the table, drawn as a highlighted list or cards. Click a row to select it; double-click does what double-clicking the table does. Scroll with the mouse wheel. Right-click to change the Look (Classic table brings the table back).</qt>");
    _look = std::clamp(QSettings().value(_spec.settingsKey, 0).toInt(), 0, 2);
    if (QAbstractItemModel* model = _table->model()) {
        const auto schedule = [this] { Schedule(); };
        connect(model, &QAbstractItemModel::rowsInserted, this, schedule);
        connect(model, &QAbstractItemModel::rowsRemoved, this, schedule);
        connect(model, &QAbstractItemModel::dataChanged, this, schedule);
        connect(model, &QAbstractItemModel::modelReset, this, schedule);
        connect(model, &QAbstractItemModel::layoutChanged, this, schedule);
    }
    connect(_table, &QTableWidget::currentCellChanged, this, [this] { update(); });
    auto* tick = new QTimer(this);   // a repaint now and then: the rows are re-read when they are old, and a new row's edge fades out
    connect(tick, &QTimer::timeout, this, [this] { if (_look != 0 && isVisible()) update(); });
    tick->start(400);
}

void TableLookBoard::SetLook(int look) {
    look = std::clamp(look, 0, 2);
    if (look == _look) return;
    _look = look;
    _scroll = 0;
    _dirty = true;
    QSettings().setValue(_spec.settingsKey, look);
    if (lookChanged) lookChanged();
    update();
}

void TableLookBoard::AddLookMenu(QMenu& menu) {
    QMenu* sub = menu.addMenu("Look");
    auto* group = new QActionGroup(sub);
    const char* names[] = {"Classic table", "Highlighted list", "Cards"};
    for (int i = 0; i < 3; ++i) {
        QAction* a = sub->addAction(names[i], this, [this, i] { SetLook(i); });
        a->setCheckable(true);
        a->setChecked(i == _look);
        group->addAction(a);
    }
    AttachLookPreviews(sub, {LookSketch::TableClassic, LookSketch::TableList, LookSketch::TableCards});
}

void TableLookBoard::Schedule() {
    _dirty = true;
    if (_pending) return;
    _pending = true;
    QTimer::singleShot(80, this, [this] {
        _pending = false;
        if (_look != 0) update();
    });
}

void TableLookBoard::Collect() {
    if (!_dirty && _age.isValid() && _age.elapsed() < 1500) return;
    _dirty = false;
    _age.restart();
    _items.clear();
    double largest = 0.0;
    if (_spec.meter >= 0 && _spec.meterMax <= 0.0) {
        for (int r = 0; r < _table->rowCount(); ++r) {
            bool ok = false;
            const double v = CellNumber(_table, r, _spec.meter, &ok);
            if (ok) largest = std::max(largest, v);
        }
    }
    const double top = _spec.meterMax > 0.0 ? _spec.meterMax : std::max(1.0, largest);
    for (int r = 0; r < _table->rowCount(); ++r) {
        if (_table->isRowHidden(r)) continue;
        Item item;
        item.row = r;
        item.title = CellText(_table, r, _spec.title);
        if (_spec.skipEmptyTitle && item.title.isEmpty()) continue;
        if (_spec.numberRows) item.title = QString::number(r + 1) + QStringLiteral(":  ") + item.title;
        QStringList sub;
        for (int c : _spec.subtitle) {
            const QString t = CellText(_table, r, c);
            if (!t.isEmpty()) sub << t;
        }
        item.subtitle = sub.join(QStringLiteral("  -  "));
        item.key = item.title + QLatin1Char('|') + item.subtitle;
        for (int c : _spec.details) {
            const QString t = CellText(_table, r, c);
            if (t.isEmpty()) continue;
            const QTableWidgetItem* header = _table->horizontalHeaderItem(c);
            const QString name = header ? header->text().section(QLatin1Char('('), 0, 0).trimmed() : QString();
            item.details << (name.isEmpty() ? t : name + QStringLiteral("  ") + t);
        }
        if (_spec.meter >= 0) {
            bool ok = false;
            const double v = CellNumber(_table, r, _spec.meter, &ok);
            if (ok) {
                item.meter = std::clamp((v - _spec.meterMin) / std::max(1e-9, top - _spec.meterMin), 0.0, 1.0);
                item.meterText = CellText(_table, r, _spec.meter);
                if (_spec.levelColumn >= 0) {   // the colour follows another column, not how long the bar is
                    bool levelOk = false;
                    const double level = CellNumber(_table, r, _spec.levelColumn, &levelOk);
                    item.meterLevel = !levelOk ? 0 : level >= _spec.levelBad ? 2 : level >= _spec.levelWarn ? 1 : 0;
                    _items.push_back(std::move(item));
                    continue;
                }
                item.meterLevel = _spec.meterHighIsGood ? (item.meter >= 0.35 ? 0 : item.meter >= 0.15 ? 1 : 2)
                                                        : (item.meter >= _spec.badFraction ? 2 : item.meter >= _spec.warnFraction ? 1 : 0);
            }
        }
        _items.push_back(std::move(item));
    }
    if (_spec.flashNew) {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        for (const Item& item : _items) {
            if (_seen.contains(item.key)) continue;
            _seen.insert(item.key);
            if (_primed) _flash.insert(item.key, now + 4000);
        }
        if (!_items.empty()) _primed = true;
    }
}

void TableLookBoard::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    Draw(p);
}

void TableLookBoard::Draw(QPainter& p) {
    Collect();
    _hits.clear();
    p.fillRect(rect(), kBack);
    const QFont base = font();
    const auto text = [&](const QRectF& box, int flags, const QString& s, const QColor& color, double scale, bool bold = false) {
        QFont f = base;
        f.setPointSizeF(base.pointSizeF() * scale);
        f.setBold(bold);
        p.setFont(f);
        p.setPen(color);
        p.drawText(box, flags, QFontMetricsF(f).elidedText(s, Qt::ElideRight, box.width()));
    };
    if (_items.empty()) {
        text(rect().adjusted(12, 12, -12, -12), Qt::AlignCenter, _spec.emptyText, kDim, 1.0);
        return;
    }
    const int current = _table->currentRow();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const auto bar = [&](const QRectF& box, const Item& item) {
        p.setPen(Qt::NoPen);
        p.setBrush(kTrack);
        p.drawRoundedRect(box, box.height() / 2, box.height() / 2);
        p.setBrush(LevelColor(item.meterLevel));
        p.drawRoundedRect(QRectF(box.left(), box.top(), std::max(box.height(), box.width() * item.meter), box.height()), box.height() / 2, box.height() / 2);
    };
    if (_look == 1) {   // highlighted list
        const double rowH = std::max(46.0, QFontMetricsF(base).height() * 2.8);
        const int fit = std::max(1, static_cast<int>((height() - 8) / (rowH + 4)));
        _scroll = std::clamp(_scroll, 0, std::max(0, static_cast<int>(_items.size()) - fit));
        double y = 4;
        for (int i = _scroll; i < static_cast<int>(_items.size()) && y + rowH <= height(); ++i) {
            const Item& item = _items[static_cast<size_t>(i)];
            const QRectF r(6, y, width() - 12, rowH);
            const bool selected = item.row == current;
            const bool flashing = _flash.value(item.key, 0) > now;
            p.setPen(QPen(selected ? kAccent : flashing ? kAmber : kEdge, selected ? 1.8 : flashing ? 2.2 : 1.0));
            p.setBrush(selected ? kSelect : kCard);
            p.drawRoundedRect(r, 7, 7);
            const double meterW = item.meter >= 0 ? std::min(140.0, r.width() * 0.22) : 0.0;
            const double leftW = r.width() - meterW - 28;
            text(QRectF(r.left() + 12, r.top() + 4, leftW * 0.46, rowH * 0.5), Qt::AlignLeft | Qt::AlignVCenter, item.title, kText, 1.25, true);
            text(QRectF(r.left() + 12, r.top() + rowH * 0.5, leftW * 0.46, rowH * 0.42), Qt::AlignLeft | Qt::AlignVCenter, item.subtitle, kDim, 0.9);
            text(QRectF(r.left() + 12 + leftW * 0.48, r.top() + 4, leftW * 0.52, rowH - 8), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextWordWrap,
                 item.details.join(QStringLiteral("    ")), kDim, 1.0);
            if (item.meter >= 0) {
                bar(QRectF(r.right() - meterW - 10, r.top() + rowH * 0.58, meterW, 7), item);
                text(QRectF(r.right() - meterW - 10, r.top() + 4, meterW, rowH * 0.45), Qt::AlignRight | Qt::AlignVCenter, item.meterText, LevelColor(item.meterLevel), 1.05, true);
            }
            _hits.push_back({r, item.row});
            y += rowH + 4;
        }
    } else {   // cards
        const double cardW = std::clamp(width() / std::max(1.0, std::floor(width() / 230.0)) - 10, 160.0, 400.0);
        const int columns = std::max(1, static_cast<int>((width() - 6) / (cardW + 8)));
        const double cardH = std::max(92.0, QFontMetricsF(base).height() * 5.4);
        const int rowsFit = std::max(1, static_cast<int>((height() - 6) / (cardH + 8)));
        const int totalRows = (static_cast<int>(_items.size()) + columns - 1) / columns;
        _scroll = std::clamp(_scroll, 0, std::max(0, totalRows - rowsFit));
        const double left = (width() - columns * (cardW + 8) + 8) / 2.0;
        for (int i = _scroll * columns; i < static_cast<int>(_items.size()); ++i) {
            const int cell = i - _scroll * columns;
            const double x = left + (cell % columns) * (cardW + 8), y = 6 + (cell / columns) * (cardH + 8);
            if (y + cardH > height()) break;
            const Item& item = _items[static_cast<size_t>(i)];
            const QRectF r(x, y, cardW, cardH);
            const bool selected = item.row == current;
            const bool flashing = _flash.value(item.key, 0) > now;
            p.setPen(QPen(selected ? kAccent : flashing ? kAmber : (item.meter >= 0 ? LevelColor(item.meterLevel) : kEdge), selected ? 2.0 : flashing ? 2.6 : 1.2));
            p.setBrush(selected ? kSelect : kCard);
            p.drawRoundedRect(r, 9, 9);
            text(QRectF(r.left() + 10, r.top() + 6, r.width() - 20 - (item.meter >= 0 ? 60 : 0), cardH * 0.3), Qt::AlignLeft | Qt::AlignVCenter, item.title, kText, 1.3, true);
            if (item.meter >= 0) text(QRectF(r.right() - 70, r.top() + 6, 60, cardH * 0.3), Qt::AlignRight | Qt::AlignVCenter, item.meterText, LevelColor(item.meterLevel), 1.1, true);
            text(QRectF(r.left() + 10, r.top() + cardH * 0.34, r.width() - 20, cardH * 0.22), Qt::AlignLeft | Qt::AlignVCenter, item.subtitle, kDim, 0.9);
            text(QRectF(r.left() + 10, r.top() + cardH * 0.56, r.width() - 20, cardH * 0.3), Qt::AlignLeft | Qt::AlignVCenter, item.details.join(QStringLiteral("   ")), kDim, 0.95);
            if (item.meter >= 0) bar(QRectF(r.left() + 10, r.bottom() - 12, r.width() - 20, 6), item);
            _hits.push_back({r, item.row});
        }
    }
}

int TableLookBoard::HitAt(const QPointF& at) const {
    for (const auto& [r, row] : _hits) if (r.contains(at)) return row;
    return -1;
}

void TableLookBoard::wheelEvent(QWheelEvent* event) {
    _wheelAcc += event->angleDelta().y();
    const int steps = _wheelAcc / 120;
    _wheelAcc -= steps * 120;
    if (steps != 0) {
        _scroll = std::max(0, _scroll - steps);
        update();
    }
    event->accept();
}

void TableLookBoard::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) return;
    const int row = HitAt(event->position());
    if (row < 0) return;
    _table->setCurrentCell(row, 0);
    if (_spec.clickEmits) emit _table->cellClicked(row, 0);
}

void TableLookBoard::mouseDoubleClickEvent(QMouseEvent* event) {
    const int row = HitAt(event->position());
    if (row < 0) return;
    _table->setCurrentCell(row, 0);
    emit _table->cellDoubleClicked(row, 0);
}

TableLookBoard* AttachTableLooks(QTableWidget* table, QLayout* layout, TableLookSpec spec) {
    auto* board = new TableLookBoard(table, std::move(spec), table->parentWidget());
    const int index = layout->indexOf(table);
    if (auto* box = qobject_cast<QBoxLayout*>(layout)) {
        box->insertWidget(index < 0 ? box->count() : index + 1, board, 1);
    } else {
        layout->addWidget(board);
    }
    const auto apply = [table, board] {
        const bool classic = board->Look() == 0;
        table->setVisible(classic);
        board->setVisible(!classic);
    };
    board->lookChanged = apply;
    apply();
    return board;
}

} // namespace hl2::gui
