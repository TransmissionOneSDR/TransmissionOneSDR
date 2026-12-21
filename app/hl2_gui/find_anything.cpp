#include "find_anything.hpp"

#include <algorithm>
#include <tuple>

#include <QAction>
#include <QCoreApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QPointer>
#include <QRegularExpression>
#include <QTimer>
#include <QVBoxLayout>

#include "view_menu_layout.hpp"

namespace hl2::gui {

namespace {

// How well `query` matches: lower is better, -1 is no match.
int Score(const FindEntry& entry, const QString& query, const QStringList& words) {
    const QString title = entry.title.toLower();
    const QString all = title + ' ' + entry.where.toLower();
    for (const QString& word : words) {
        if (!all.contains(word)) return -1;
    }
    // Where something is can narrow a search, but cannot be all of the match: or everything in a section would answer to its name.
    if (std::none_of(words.begin(), words.end(), [&](const QString& word) { return title.contains(word); })) return -1;
    if (title == query) return 0;
    if (title.startsWith(query)) return 1;
    static const QRegularExpression apart(QStringLiteral("[^a-z0-9]+"));
    const QStringList titleWords = title.split(apart, Qt::SkipEmptyParts);
    const bool startsWords = std::all_of(words.begin(), words.end(), [&](const QString& word) {
        return std::any_of(titleWords.begin(), titleWords.end(), [&](const QString& t) { return t.startsWith(word); });
    });
    if (startsWords) return 2;
    if (std::all_of(words.begin(), words.end(), [&](const QString& word) { return title.contains(word); })) return 3;
    return 4;   // some of the words are only in where it is
}

QString PlainText(const QAction* action) {
    QString text = action->text();
    text.remove('&');
    return text;
}

FindEntry ForAction(QAction* action, const QString& where) {
    QString title = PlainText(action);
    if (title.endsWith(QStringLiteral("..."))) title.chop(3);
    return {title, where, FindKind::Window, [guard = QPointer<QAction>(action)] {
                if (guard && guard->isEnabled()) guard->trigger();
            }};
}

// Only entries that open something: never a switch, a submenu or a divider.
bool Opens(const QAction* action) {
    return !action->isSeparator() && !action->isCheckable() && !action->menu() && action->isVisible() && action->isEnabled();
}

// View entries that do something at once (they retune, speak or change the HUDs) rather than open a window.
bool ActsAtOnce(const QString& text) {
    return text == "Undo HUD Change" || text == "Announce frequency and signal" || text.startsWith("Zero beat");
}

} // namespace

std::vector<int> RankFindEntries(const std::vector<FindEntry>& entries, const QString& query, int limit) {
    const QString needle = query.simplified().toLower();
    std::vector<int> result;
    if (needle.isEmpty()) {
        for (int i = 0; i < static_cast<int>(entries.size()) && static_cast<int>(result.size()) < limit; ++i) {
            if (entries[static_cast<std::size_t>(i)].kind == FindKind::Window) result.push_back(i);
        }
        return result;
    }
    const QStringList words = needle.split(' ', Qt::SkipEmptyParts);
    std::vector<std::tuple<int, int, int, int>> found;   // score, kind, title length, index
    for (int i = 0; i < static_cast<int>(entries.size()); ++i) {
        const FindEntry& entry = entries[static_cast<std::size_t>(i)];
        const int score = Score(entry, needle, words);
        if (score >= 0) found.emplace_back(score, static_cast<int>(entry.kind), static_cast<int>(entry.title.size()), i);
    }
    std::sort(found.begin(), found.end());
    for (const auto& f : found) {
        if (static_cast<int>(result.size()) >= limit) break;
        result.push_back(std::get<3>(f));
    }
    return result;
}

std::vector<FindEntry> MenuFindEntries(const QMenuBar* bar) {
    std::vector<FindEntry> entries;
    for (const QAction* top : bar->actions()) {
        const QString name = PlainText(top);
        const QMenu* menu = top->menu();
        if (!menu) continue;
        if (name == "View") {
            for (QAction* action : ViewMenuEntries(menu)) {
                if (!Opens(action) || ActsAtOnce(PlainText(action))) continue;
                QString where = "View";
                for (const ViewMenuEntry& group : ViewMenuLayout()) {
                    if (group.items.contains(PlainText(action))) where += " > " + group.name;
                }
                entries.push_back(ForAction(action, where));
            }
        } else if (name == "Help" || name == "File" || name == "Tools") {
            for (QAction* action : menu->actions()) {
                if (!Opens(action) || action->objectName() == "findAnythingAction" || ActsAtOnce(PlainText(action))) continue;
                if (name != "Help" && !PlainText(action).endsWith(QStringLiteral("..."))) continue;
                entries.push_back(ForAction(action, name));
            }
        }
    }
    return entries;
}

FindAnythingDialog::FindAnythingDialog(std::vector<FindEntry> entries, QWidget* parent) : QDialog(parent), _entries(std::move(entries)) {
    setObjectName("findAnythingDialog");
    setWindowTitle("Find anything");
    setAttribute(Qt::WA_DeleteOnClose);
    auto* layout = new QVBoxLayout(this);

    _edit = new QLineEdit(this);
    _edit->setPlaceholderText("Type a window or setting, for example rotator, logbook or noise");
    _edit->setClearButtonEnabled(true);
    _edit->setAccessibleName("Find anything");
    _edit->setToolTip("<qt>Type one or more words. Up and Down move through the list, Enter opens the one picked, Esc closes.</qt>");
    _edit->installEventFilter(this);
    layout->addWidget(_edit);

    _list = new QListWidget(this);
    _list->setToolTip("<qt>Click an entry to open it. A setting is shown and highlighted, not changed.</qt>");
    layout->addWidget(_list, 1);

    _status = new QLabel(this);
    _status->setObjectName("captionLabel");
    layout->addWidget(_status);

    connect(_edit, &QLineEdit::textChanged, this, [this] { Refill(); });
    connect(_edit, &QLineEdit::returnPressed, this, [this] { OpenCurrent(); });
    connect(_list, &QListWidget::itemClicked, this, [this] { OpenCurrent(); });
    connect(_list, &QListWidget::itemActivated, this, [this] { OpenCurrent(); });

    resize(720, 560);
    Refill();
    _edit->setFocus();
}

bool FindAnythingDialog::eventFilter(QObject* watched, QEvent* event) {
    if (watched == _edit && event->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent*>(event)->key();
        if (key == Qt::Key_Down || key == Qt::Key_Up) {
            if (_list->count() > 0) {
                const int row = std::clamp(_list->currentRow() + (key == Qt::Key_Down ? 1 : -1), 0, _list->count() - 1);
                _list->setCurrentRow(row);
            }
            return true;
        }
    }
    return QDialog::eventFilter(watched, event);
}

void FindAnythingDialog::Refill() {
    _list->clear();
    const bool empty = _edit->text().trimmed().isEmpty();
    const std::vector<int> found = RankFindEntries(_entries, _edit->text(), empty ? 200 : 60);
    for (const int index : found) {
        const FindEntry& entry = _entries[static_cast<std::size_t>(index)];
        auto* item = new QListWidgetItem(entry.title + QString::fromUtf8("    \xE2\x80\x94    ") + entry.where, _list);
        item->setData(Qt::UserRole, index);
    }
    if (_list->count() > 0) _list->setCurrentRow(0);
    if (found.empty()) _status->setText("Nothing found. Try one shorter word.");
    else if (empty) _status->setText("All windows. Type to search settings as well.");
    else _status->setText(found.size() == 60 ? QStringLiteral("The best 60 matches. Type more to narrow them.") : QString("%1 found").arg(found.size()));
}

void FindAnythingDialog::OpenCurrent() {
    const QListWidgetItem* item = _list->currentItem();
    if (!item || isHidden()) return;   // a click and an activation can both arrive: open once
    const auto open = _entries[static_cast<std::size_t>(item->data(Qt::UserRole).toInt())].open;
    QWidget* owner = parentWidget();
    close();   // first, so that what opens gets the keyboard
    if (open) QTimer::singleShot(0, owner ? static_cast<QObject*>(owner) : QCoreApplication::instance(), open);
}

} // namespace hl2::gui
