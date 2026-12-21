// The HUDs that stand in for whole windows (2026-11-26): the lists of Where I'm Heard, Slices, TX Log, Reminders and Events, Logbook Stats
// and the Live Translation captions, and the camera and web page views (Camera, YouTube Chat, PSK Reporter Map). Part of MainWindow,
// kept in a file of its own. Nothing here can key the transmitter.

#include <memory>

#include <QElapsedTimer>
#include "main_window.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

#include <QDateTime>
#include <QFileInfo>
#include <QMenu>
#include <QSettings>
#include <QTimeZone>
#include <QUrl>
#include <QUrlQuery>

#include "atr1000_window.hpp"
#include "camera_window.hpp"
#include "heard_window.hpp"
#include "logbook_window.hpp"
#include "psk_map_window.hpp"
#include "rx_spots_panel.hpp"
#include "reminder_service.hpp"
#include "reminders_window.hpp"
#include "table_data.hpp"
#include "translation_window.hpp"
#include "tx_log.hpp"
#include "youtube_chat_window.hpp"

namespace hl2::gui {

namespace {

constexpr int kCaptionLineChars = 80;   // a HUD list cuts a long cell short, so a caption is broken into lines of about this many characters

QString UtcTime(std::chrono::sys_seconds t) {
    return QDateTime::fromSecsSinceEpoch(static_cast<qint64>(t.time_since_epoch().count()), QTimeZone::UTC).toString("ddd d MMM HH:mm");
}

QStringList WrapCaption(const QString& text) {
    QStringList lines;
    QString line;
    for (const QString& word : text.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
        if (!line.isEmpty() && line.size() + word.size() + 1 > kCaptionLineChars) {
            lines << line;
            line.clear();
        }
        line += (line.isEmpty() ? QString() : QStringLiteral(" ")) + word;
    }
    if (!line.isEmpty()) lines << line;
    return lines;
}

// Puts one page of `all` into `data` (the mouse wheel moves through it).
void PageRows(HudListData& data, const HudListQuery& query, const std::vector<HudListRow>& all) {
    const int total = static_cast<int>(all.size());
    const int first = std::clamp(query.scroll, 0, std::max(0, total - std::max(query.maxRows, 0)));
    data.scroll = first;
    for (int i = first; i < total && static_cast<int>(data.rows.size()) < query.maxRows; ++i) data.rows.push_back(all[static_cast<size_t>(i)]);
}

// The wanted columns of one row, in the order the list shows them. `cells` and `keys` have one entry for every column of the kind.
HudListRow MakeRow(const std::vector<int>& columns, const QStringList& cells, const std::vector<double>& keys, int id, const QString& key,
                   const QString& tint = {}) {
    HudListRow row;
    row.id = id;
    row.key = key;
    row.tint = tint;
    for (int c : columns) {
        row.cells << cells.value(c);
        row.sortKeys.push_back(c < static_cast<int>(keys.size()) ? keys[static_cast<size_t>(c)] : std::numeric_limits<double>::quiet_NaN());
    }
    return row;
}

double NumberOrNan(const QString& text) {
    bool ok = false;
    QString digits = text;
    digits.remove(QChar(0xB0));   // a bearing's degree sign
    const double value = digits.toDouble(&ok);
    return ok ? value : std::numeric_limits<double>::quiet_NaN();
}

}  // namespace

HeardWindow* MainWindow::EnsureHeardWindow() {
    if (!_heardWindow) _heardWindow = std::make_unique<HeardWindow>(this);
    return _heardWindow.get();
}

// As the other places that can be the first to make the logbook: the DX Spots panels and the TCI spot feed are linked to its cluster.
void MainWindow::EnsureLogbookForHud() {
    if (_logbookWindow) return;
    _logbookWindow = std::make_unique<LogbookWindow>(this);
    WireTciSpotFeed();
    if (_rxSpotsPanel) _rxSpotsPanel->SetDxClusterPanel(_logbookWindow->GetDxClusterPanel());
    if (_rxSpotsPanel2) _rxSpotsPanel2->SetDxClusterPanel(_logbookWindow->GetDxClusterPanel());
}

void MainWindow::EnsureAtr1000Window() {
    if (!_atr1000Window) _atr1000Window = std::make_unique<Atr1000Window>(this);
}

HudListData MainWindow::WindowListHudData(const HudListQuery& query) {
    namespace td = tabledata;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    HudListData list;
    const int kind = query.kind;
    const std::vector<int> columns = td::ResolveColumns(kind, query.columns);
    const auto& all = td::ColumnsForKind(kind);
    for (int c : columns) {
        list.headers << all[static_cast<size_t>(c)].title;
        list.alignRight.push_back(all[static_cast<size_t>(c)].alignRight);
    }
    std::vector<HudListRow> rows;

    if (kind == 23) {   // Where I'm Heard: the lines the window is showing
        HeardWindow* heard = EnsureHeardWindow();
        heard->HudHeartbeat();   // keeps "Refresh every 5 minutes" and the countdown going while only the HUD is up
        list.footer = heard->StatusText();
        const int total = heard->RowCount();   // up to 1500 lines: only the page on show is read
        const int first = std::clamp(query.scroll, 0, std::max(0, total - std::max(query.maxRows, 0)));
        list.scroll = first;
        for (int i = first; i < total && static_cast<int>(list.rows.size()) < query.maxRows; ++i) {
            const QStringList cells = heard->RowCells(i);
            list.rows.push_back(MakeRow(columns, cells, {nan, nan, nan, nan, nan, NumberOrNan(cells.value(5)), NumberOrNan(cells.value(6)), NumberOrNan(cells.value(7))}, i,
                                        cells.join(QLatin1Char('|'))));
        }
        return list;
    } else if (kind == 24) {   // Slices
        const double mainHz = CurrentFrequencyMhz() * 1e6;
        for (int i = 0; i < kSliceCount; ++i) {
            const SliceState& s = _sliceStates[static_cast<size_t>(i)];
            if (!s.enabled) continue;
            const QString note = QString("%1 kHz %2 RX1").arg(std::abs(s.frequencyHz - mainHz) / 1000.0, 0, 'f', 1).arg(s.frequencyHz >= mainHz ? "above" : "below") + (s.muted ? ", muted" : "");
            const QStringList cells = {QString(QChar('A' + i)), QString::number(s.frequencyHz / 1e6, 'f', 6), SlicesWindow::ModeName(s.mode),
                                       QString("%1 Hz").arg(s.widthHz), note};
            rows.push_back(MakeRow(columns, cells, {nan, s.frequencyHz, nan, static_cast<double>(s.widthHz), nan}, i, QString::number(i)));
        }
        if (rows.empty()) list.footer = "No slices are on: right-click to add one";
        else list.footer = "Right-click a slice to mute it, swap it with RX1 or switch it off";
    } else if (kind == 25) {   // TX Log: the whole file is read again only when it has changed, and at most every fifteen seconds
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (now - _hudTxLogReadMs > 15000) {
            const QFileInfo file(TxLogPath());
            const qint64 stamp = file.exists() ? file.lastModified().toMSecsSinceEpoch() ^ file.size() : 0;
            if (_hudTxLogReadMs == 0 || stamp != _hudTxLogStamp) _hudTxLogRows = SummariseTxLog(LoadTxLog());
            _hudTxLogStamp = stamp;
            _hudTxLogReadMs = now;
        }
        for (int i = 0; i < static_cast<int>(_hudTxLogRows.size()); ++i) {
            const TxLogBandRow& r = _hudTxLogRows[static_cast<size_t>(i)];
            const QStringList cells = {QString::fromStdString(r.band), QString::number(r.samples), QString::number(r.avgWatts, 'f', 1),
                                       QString::number(r.maxWatts, 'f', 1), QString::number(r.avgSwr, 'f', 2), QString::number(r.maxSwr, 'f', 2),
                                       QDateTime::fromMSecsSinceEpoch(r.lastEpochMs, QTimeZone::UTC).toString("yyyy-MM-dd HH:mm")};
            rows.push_back(MakeRow(columns, cells, {nan, static_cast<double>(r.samples), r.avgWatts, r.maxWatts, r.avgSwr, r.maxSwr, static_cast<double>(r.lastEpochMs)}, i,
                                   cells.value(0), r.maxSwr >= 3.0 ? QString("#4a1c18") : QString()));
        }
        if (rows.empty()) list.footer = "Nothing logged yet";
    } else if (kind == 26) {   // Reminders and events: the contests and your own events still to come, soonest first
        EnsureReminders();
        const auto nowSecs = std::chrono::time_point_cast<std::chrono::seconds>(std::chrono::system_clock::now());
        std::vector<hl2::swl::CalendarEvent>& events = _hudReminderEvents;   // gathered and sorted every two seconds
        if (const qint64 nowMs = QDateTime::currentMSecsSinceEpoch(); nowMs - _hudRemindersReadMs > 2000) {
            _hudRemindersReadMs = nowMs;
            events.clear();
            auto collect = [&events, nowSecs](const std::vector<hl2::swl::CalendarEvent>& source) {
                for (const auto& event : source) {
                    hl2::swl::CalendarEvent next;
                    if (hl2::swl::NextOccurrence(event, nowSecs, next)) events.push_back(next);
                }
            };
            collect(_reminders->Contests());
            collect(_reminders->OwnEvents());
            std::stable_sort(events.begin(), events.end(), [](const auto& a, const auto& b) { return a.start < b.start; });
        }
        for (int i = 0; i < static_cast<int>(events.size()); ++i) {
            const auto& e = events[static_cast<size_t>(i)];
            const QStringList cells = {UtcTime(e.start), UtcTime(e.end), QString::fromStdString(e.category), QString::fromStdString(e.title)};
            rows.push_back(MakeRow(columns, cells, {static_cast<double>(e.start.time_since_epoch().count()), static_cast<double>(e.end.time_since_epoch().count()), nan, nan}, i,
                                   cells.value(0) + cells.value(3), e.start <= nowSecs ? QString("#1c3a24") : QString()));   // under way now: lit green
        }
        list.footer = rows.empty() ? QString("No contests or events to come") : QString("Times are UTC");
    } else if (kind == 27) {   // Logbook stats, worked out at most every fifteen seconds
        EnsureLogbookForHud();
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (now - _hudStatsReadMs > 15000 && _logbookWindow->Repo()) {
            _hudStatsReadMs = now;
            _hudStatsLines.clear();
            const std::string key = _logbookWindow->ActiveLogKey();
            const auto stats = _logbookWindow->Repo()->StatsDetailed(key);
            _hudStatsLines.push_back({"Log", key == "11m" ? "11m CB" : "Ham"});
            _hudStatsLines.push_back({"Total QSOs", QString::number(stats.basic.total)});
            _hudStatsLines.push_back({key == "11m" ? "Countries" : "Entities", QString::number(stats.basic.entities)});
            _hudStatsLines.push_back({"Today", QString::number(stats.todayCount)});
            _hudStatsLines.push_back({"QSL sent / received", QString("%1 / %2").arg(stats.qslSentCount).arg(stats.qslRcvdCount)});
            for (size_t i = 0; i < stats.byMode.size() && i < 6; ++i) {
                _hudStatsLines.push_back({"Mode " + QString::fromStdString(stats.byMode[i].mode.value_or("?")), QString::number(stats.byMode[i].count)});
            }
            for (size_t i = 0; i < stats.topEntities.size() && i < 6; ++i) {
                _hudStatsLines.push_back({QString::fromStdString(stats.topEntities[i].dxccName), QString::number(stats.topEntities[i].count)});
            }
        }
        for (int i = 0; i < static_cast<int>(_hudStatsLines.size()); ++i) {
            const auto& line = _hudStatsLines[static_cast<size_t>(i)];
            rows.push_back(MakeRow(columns, {line.first, line.second}, {nan, NumberOrNan(line.second)}, i, line.first));
        }
    } else if (kind == 28) {   // Live Translation captions, newest first
        EnsureTranslationWindow();
        const QStringList captions = _translationWindow->CaptionLines(200);   // the newest ones only
        for (int i = static_cast<int>(captions.size()) - 1; i >= 0 && static_cast<int>(rows.size()) < 200; --i) {
            const QString& line = captions[i];
            QString time, text = line;
            if (line.startsWith(QLatin1Char('['))) {
                const int end = line.indexOf(QLatin1Char(']'));
                if (end > 0) {
                    time = line.mid(1, end - 1);
                    text = line.mid(end + 1);
                }
            }
            const QStringList wrapped = WrapCaption(text);
            for (int part = 0; part < wrapped.size(); ++part) {
                rows.push_back(MakeRow(columns, {part == 0 ? time : QString(), wrapped[part]}, {}, i, QString("%1|%2|%3").arg(i).arg(part).arg(wrapped[part])));
            }
        }
        list.footer = _translationWindow->CaptionsOn() ? QString("Captions are on") : QString("Captions are off: right-click to start them");
    }
    PageRows(list, query, rows);
    return list;
}

QStringList MainWindow::WindowListHudActions(int kind) {
    if (kind == 23) return {EnsureHeardWindow()->RefreshText(), "Open window"};
    if (kind == 24) return {"Add slice", "Open window"};
    if (kind == 25) return {"Refresh", "Open window"};
    if (kind == 26) return {"Refresh contests", "Open window"};
    if (kind == 27) return {"Refresh", "Open window"};
    if (kind == 28) {
        EnsureTranslationWindow();
        return {_translationWindow->CaptionsOn() ? "Captions: on" : "Captions: off", "Open window"};
    }
    return {};
}

void MainWindow::RunWindowListHudAction(int kind, int index) {
    if (index == 1) {   // Open window: every one of these HUDs has it
        if (kind == 23) ShowHeardWindow();
        else if (kind == 24) ShowSlicesWindow();
        else if (kind == 25) ShowTxLogWindow();
        else if (kind == 26) ShowRemindersWindow();
        else if (kind == 27) {
            ShowLogbookWindow();
            if (_logbookWindow) _logbookWindow->ShowStatsWindow();
        } else if (kind == 28) ShowTranslationWindow();
        return;
    }
    if (index != 0) return;
    if (kind == 23) EnsureHeardWindow()->RefreshNow();
    else if (kind == 24) AddSlice(0.0);
    else if (kind == 25) _hudTxLogReadMs = 0;
    else if (kind == 26) {
        EnsureReminders();
        _reminders->RefreshContests(true);
    } else if (kind == 27) _hudStatsReadMs = 0;
    else if (kind == 28) {
        EnsureTranslationWindow();
        _translationWindow->ToggleCaptions();
    }
}

void MainWindow::WindowListHudRowMenu(int kind, int id, const QPoint& globalPos) {
    if (kind != 24 || id < 0 || id >= kSliceCount || !_sliceStates[static_cast<size_t>(id)].enabled) return;
    QMenu menu;
    const QString letter(QChar('A' + id));
    QAction* mute = menu.addAction(QString("Mute slice %1").arg(letter));
    mute->setCheckable(true);
    mute->setChecked(_sliceStates[static_cast<size_t>(id)].muted);
    QAction* swap = menu.addAction(QString("Swap slice %1 with RX1").arg(letter));
    swap->setEnabled(_session && !HudTransmitActive());   // it retunes RX1, and the transmit frequency with it
    QAction* off = menu.addAction(QString("Switch slice %1 off").arg(letter));
    QAction* chosen = menu.exec(globalPos);
    if (!_sliceStates[static_cast<size_t>(id)].enabled) return;   // switched off while the menu was open
    if (chosen == mute) {
        ToggleSliceMute(id);
    } else if (chosen == swap && !HudTransmitActive()) {
        SwapSliceWithMain(id);
    } else if (chosen == off) {
        SliceState s = _sliceStates[static_cast<size_t>(id)];
        s.enabled = false;
        EditSlice(id, s);
    }
}

HudViewHooks MainWindow::MakeHudViewHooks() {
    HudViewHooks hooks;
    hooks.camera = [this] {
        EnsureCameraWindow();
        _cameraWindow->HudHeartbeat();
        HudCameraState state;
        state.frame = _cameraWindow->CurrentFrame();
        state.running = _cameraWindow->IsRunning();
        state.mirrored = _cameraWindow->Mirrored();
        state.message = _cameraWindow->StatusText();
        return state;
    };
    hooks.cameraStartStop = [this] {
        EnsureCameraWindow();
        _cameraWindow->HudHeartbeat();
        _cameraWindow->ToggleStartStop();
    };
    hooks.cameraMirror = [this] {
        EnsureCameraWindow();
        _cameraWindow->ToggleMirror();
    };
    hooks.pageUrl = [](int kind) {
        QSettings settings;
        if (kind == 30) return YouTubeChatWindow::ChatUrl(settings.value("youtubeChat/lastVideoId").toString());
        const QString call = settings.value("heard/callsign", settings.value("dxcluster/hamCallsign").toString()).toString().trimmed().toUpper();
        return PskMapWindow::MapUrl(call);
    };
    hooks.openWindow = [this](int kind) {
        if (kind == 29) ShowCameraWindow();
        else if (kind == 30) ShowYouTubeChatWindow();
        else if (kind == 31) ShowPskMapWindow();
        else if (kind == 32) ShowCtLayoutWindow();
    };
    // The CT layout HUD copies the layout window's drawing; the window need not be on screen. The profile file is looked at
    // every two seconds, as the window does while it is shown.
    hooks.ctDrawing = [this, sinceLook = std::make_shared<QElapsedTimer>()]() -> const CtLayoutWidget* {
        EnsureCtLayoutWindow();
        if (!_ctLayoutWindow) return nullptr;
        if (!sinceLook->isValid() || sinceLook->elapsed() >= 2000) {
            sinceLook->start();
            _ctLayoutWindow->CheckForChanges();
        }
        return _ctLayoutWindow->Drawing();
    };
    hooks.ctTouchPage = [this](int page) {
        EnsureCtLayoutWindow();
        if (_ctLayoutWindow) _ctLayoutWindow->SelectTouchPage(page);
    };
    hooks.effectMeters = [this] { return EffectMeterSources(); };
    hooks.interfacePanel = [this](PanelStyle style, std::function<int()> receiver) { return InterfacePanelSources(style, std::move(receiver)); };
    return hooks;
}

}  // namespace hl2::gui
