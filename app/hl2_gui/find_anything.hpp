#pragma once

// Find anything, Ctrl+K (2026-11-29): one box that opens a window or shows a settings page, section or single setting.
// It only opens and points: nothing it finds switches a setting, presses a button or transmits.

#include <functional>
#include <vector>

#include <QDialog>
#include <QString>

class QAction;
class QLabel;
class QLineEdit;
class QListWidget;
class QMenuBar;

namespace hl2::gui {

enum class FindKind { Window = 0, SettingsSection = 1, Setting = 2 };

struct FindEntry {
    QString title;
    QString where;                 // "View > Audio and Voice", "Settings > Receive > RX"
    FindKind kind = FindKind::Window;
    std::function<void()> open;
};

/// The entries that match every word of `query` (in the title or in where it is, with at least one in the title),
/// best first, at most `limit`.
/// An empty query gives the windows, in the order they were given.
std::vector<int> RankFindEntries(const std::vector<FindEntry>& entries, const QString& query, int limit = 60);

/// The menu entries that open a window or a dialog: the View menu (without its switches and without the entries that act
/// at once), the Help menu, and the File entries that ask something first ("...").
std::vector<FindEntry> MenuFindEntries(const QMenuBar* bar);

class FindAnythingDialog final : public QDialog {
public:
    FindAnythingDialog(std::vector<FindEntry> entries, QWidget* parent);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;   // Up / Down in the box move through the list

private:
    void Refill();
    void OpenCurrent();

    std::vector<FindEntry> _entries;
    QLineEdit* _edit = nullptr;
    QListWidget* _list = nullptr;
    QLabel* _status = nullptr;
};

} // namespace hl2::gui
