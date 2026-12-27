#include "system_monitor_window.hpp"
#include "window_placement.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <netioapi.h>
#else
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#endif

#include <QContextMenuEvent>
#include <QHideEvent>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QSettings>
#include <QShowEvent>
#include <QTimer>
#include <QVBoxLayout>

namespace hl2::gui {
namespace {

constexpr std::size_t kHistory = 120;
constexpr int kGraphHeight = 56;
const QColor kFirst(80, 220, 255), kSecond(255, 180, 60), kInk(235, 244, 255), kDim(160, 174, 190);

#ifdef _WIN32
std::uint64_t Ticks(const FILETIME& t) { return (static_cast<std::uint64_t>(t.dwHighDateTime) << 32) | t.dwLowDateTime; }
#endif

std::function<RadioTraffic()>& RadioSource() {
    static std::function<RadioTraffic()> source;
    return source;
}

void Keep(std::deque<double>& values, double value) {
    values.push_back(value);
    while (values.size() > kHistory) values.pop_front();
}

} // namespace

void SetSystemMonitorRadioSource(std::function<RadioTraffic()> source) { RadioSource() = std::move(source); }

SystemMonitorView::SystemMonitorView(QWidget* parent) : QWidget(parent), _parts(SavedParts()) {
    setMinimumWidth(130);
    setToolTip("<qt>How busy the processor is (this program, and the whole PC), all traffic on the PC's network adapters, and the receive "
               "packets from the radio: lost ones are short gaps in what you hear. Graphs hold the last two minutes. Right-click to choose "
               "what is shown.</qt>");
    _timer = new QTimer(this);
    _timer->setInterval(1000);
    connect(_timer, &QTimer::timeout, this, [this] { Tick(); });
}

SystemMonitorView::Parts SystemMonitorView::SavedParts() {
    const QSettings s;
    Parts p;
    p.cpu = s.value("systemMonitor/cpu", true).toBool();
    p.network = s.value("systemMonitor/network", true).toBool();
    p.radio = s.value("systemMonitor/radio", true).toBool();
    p.graphs = s.value("systemMonitor/graphs", true).toBool();
    if (!p.cpu && !p.network && !p.radio) p.cpu = true;   // never an empty box with nothing to right-click
    return p;
}

int SystemMonitorView::RowHeight() const { return fontMetrics().height() + 2; }

int SystemMonitorView::PreferredHeight() const {
    const int graph = _parts.graphs ? kGraphHeight : 0;
    int height = 4;
    if (_parts.cpu) height += 3 * RowHeight() + graph + 4;
    if (_parts.network) height += 3 * RowHeight() + graph + 4;
    if (_parts.radio) height += 3 * RowHeight() + 4;
    return height;
}

void SystemMonitorView::FillMenu(QMenu& menu) {
    const auto add = [this, &menu](const QString& text, const char* key, bool on) {
        QAction* action = menu.addAction(text);
        action->setCheckable(true);
        action->setChecked(on);
        connect(action, &QAction::triggered, this, [this, key](bool checked) {
            QSettings().setValue(QString("systemMonitor/") + key, checked);
            Apply();
        });
    };
    add("Show the processor", "cpu", _parts.cpu);
    add("Show the network", "network", _parts.network);
    add("Show the radio link", "radio", _parts.radio);
    add("Show graphs", "graphs", _parts.graphs);
}

void SystemMonitorView::Apply() {
    const Parts parts = SavedParts();
    if (parts == _parts) return;
    _parts = parts;
    updateGeometry();
    update();
    if (layoutChanged) layoutChanged();
}

void SystemMonitorView::contextMenuEvent(QContextMenuEvent* event) {
    QMenu menu(this);
    FillMenu(menu);
    if (extraMenu) extraMenu(menu);
    menu.exec(event->globalPos());
}

void SystemMonitorView::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    _last = Read();
    _since.restart();
    _read = false;
    Apply();
    _timer->start();
}

void SystemMonitorView::hideEvent(QHideEvent* event) {
    _timer->stop();
    QWidget::hideEvent(event);
}

#ifdef _WIN32
SystemMonitorView::Reading SystemMonitorView::Read() {
    Reading r;
    FILETIME created{}, exited{}, kernel{}, user{};
    if (GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) r.cpu.processBusy = Ticks(kernel) + Ticks(user);
    FILETIME idle{};
    if (GetSystemTimes(&idle, &kernel, &user)) {
        r.cpu.systemIdle = Ticks(idle);
        r.cpu.systemTotal = Ticks(kernel) + Ticks(user);
    }
    // Real adapters only: virtual ones (VPN, Hyper-V) carry the same bytes a second time.
    MIB_IF_TABLE2* table = nullptr;
    if (GetIfTable2(&table) == NO_ERROR) {
        for (ULONG i = 0; i < table->NumEntries; ++i) {
            const MIB_IF_ROW2& row = table->Table[i];
            if (!row.InterfaceAndOperStatusFlags.HardwareInterface || row.InterfaceAndOperStatusFlags.FilterInterface) continue;
            r.netIn += row.InOctets;
            r.netOut += row.OutOctets;
        }
        FreeMibTable(table);
    }
    if (RadioSource()) r.radio = RadioSource()();
    return r;
}
#else
SystemMonitorView::Reading SystemMonitorView::Read() {
    Reading r;
    // Processor times, all in the same clock ticks: this program from /proc/self/stat, the whole machine from /proc/stat.
    std::ifstream self("/proc/self/stat");
    std::string line;
    if (std::getline(self, line)) {
        std::istringstream in(line.substr(line.rfind(')') + 1));   // the name in brackets may contain spaces
        std::string skipped;
        for (int i = 0; i < 11; ++i) in >> skipped;
        std::uint64_t user = 0, system = 0;
        if (in >> user >> system) r.cpu.processBusy = user + system;
    }
    std::ifstream stat("/proc/stat");
    std::string label;
    if (stat >> label && label == "cpu") {
        std::uint64_t value = 0;
        for (int i = 0; i < 8 && (stat >> value); ++i) {
            r.cpu.systemTotal += value;
            if (i == 3 || i == 4) r.cpu.systemIdle += value;   // idle and waiting for disc
        }
    }
    // Real adapters only: virtual ones have no device behind them.
    std::ifstream net("/proc/net/dev");
    while (std::getline(net, line)) {
        const auto colon = line.find(':');
        if (colon == std::string::npos) continue;
        std::string name = line.substr(0, colon);
        name.erase(0, name.find_first_not_of(' '));
        if (!std::filesystem::exists("/sys/class/net/" + name + "/device")) continue;
        std::istringstream in(line.substr(colon + 1));
        std::uint64_t values[9] = {};
        for (auto& v : values) in >> v;
        r.netIn += values[0];
        r.netOut += values[8];
    }
    if (RadioSource()) r.radio = RadioSource()();
    return r;
}
#endif

void SystemMonitorView::Tick() {
    const Reading now = Read();
    const double seconds = _since.restart() / 1000.0;
    const CpuPercent cpu = CpuBetween(_last.cpu, now.cpu);
    Keep(_cpuApp, cpu.app);
    Keep(_cpuWhole, cpu.whole);
    Keep(_down, RatePerSecond(_last.netIn, now.netIn, seconds) * 8.0 / 1e6);
    Keep(_up, RatePerSecond(_last.netOut, now.netOut, seconds) * 8.0 / 1e6);
    _packetRate = RatePerSecond(_last.radio.packets, now.radio.packets, seconds);
    _last = now;
    _read = true;
    Apply();   // the choice may have been changed on the other copy
    update();
}

void SystemMonitorView::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (!_hud) p.fillRect(rect(), QColor(14, 18, 24));

    const int row = RowHeight();
    const double left = 6, width = this->width() - 12;
    double y = 2;
    const auto text = [&](const QRectF& r, int flags, const QString& s, const QColor& colour) {
        const QString shown = p.fontMetrics().elidedText(s, Qt::ElideRight, static_cast<int>(r.width()));
        p.setPen(QColor(0, 0, 0, 190));
        p.drawText(r.translated(1, 1), flags, shown);
        p.setPen(colour);
        p.drawText(r, flags, shown);
    };
    // A name on the left, its figure on the right: two rows fit however narrow the window is.
    const auto figure = [&](const QString& name, const QString& value, const QColor& colour) {
        const double valueWidth = p.fontMetrics().horizontalAdvance(value) + 2;
        text(QRectF(left, y, std::max(0.0, width - valueWidth - 4), row), Qt::AlignLeft | Qt::AlignVCenter, name, colour);
        text(QRectF(left + width - valueWidth, y, valueWidth, row), Qt::AlignRight | Qt::AlignVCenter, value, colour);
        y += row;
    };
    const auto heading = [&](const QString& name, const QString& right) {
        QFont bold = font();
        bold.setBold(true);
        p.setFont(bold);
        figure(name, right, kInk);
        p.setFont(font());
    };

    const int graphs = _parts.graphs ? int(_parts.cpu) + int(_parts.network) : 0;
    const int textHeight = PreferredHeight() - (_parts.graphs ? (int(_parts.cpu) + int(_parts.network)) * kGraphHeight : 0);
    const double graphHeight = graphs > 0 ? std::max(20.0, static_cast<double>(height() - textHeight) / graphs) : 0.0;

    const auto graph = [&](const std::deque<double>& a, const std::deque<double>& b, double top) {
        const QRectF area(left, y + 2, width, graphHeight - 4);
        p.setPen(QColor(120, 135, 155, 70));
        for (int i = 0; i <= 2; ++i) p.drawLine(QPointF(area.left(), area.top() + area.height() * i / 2.0), QPointF(area.right(), area.top() + area.height() * i / 2.0));
        const auto line = [&](const std::deque<double>& values, const QColor& colour) {
            if (values.size() < 2) return;
            QPainterPath path;
            for (std::size_t i = 0; i < values.size(); ++i) {
                const double x = area.right() - area.width() * static_cast<double>(values.size() - 1 - i) / (kHistory - 1);
                const double at = area.bottom() - area.height() * values[i] / top;
                if (i == 0) path.moveTo(x, at); else path.lineTo(x, at);
            }
            p.setPen(QPen(colour, 1.6));
            p.setBrush(Qt::NoBrush);
            p.drawPath(path);
        };
        line(b, kSecond);
        line(a, kFirst);
        y += graphHeight;
    };
    const auto topOf = [](const std::deque<double>& a, const std::deque<double>& b, double least) {
        for (double v : a) least = std::max(least, v);
        for (double v : b) least = std::max(least, v);
        return least;
    };
    const auto latest = [&](const std::deque<double>& values, int decimals, const QString& unit) {
        return !_read || values.empty() ? QString("...") : QString("%1 %2").arg(values.back(), 0, 'f', decimals).arg(unit);
    };

    if (_parts.cpu) {
        const double top = topOf(_cpuApp, _cpuWhole, 25.0);
        heading("CPU", _parts.graphs ? QString("top %1 %").arg(top, 0, 'f', 0) : QString());
        figure("This program", latest(_cpuApp, 1, "%"), kFirst);
        figure("Whole PC", latest(_cpuWhole, 0, "%"), kSecond);
        if (_parts.graphs) graph(_cpuApp, _cpuWhole, top);
        y += 4;
    }
    if (_parts.network) {
        const double top = topOf(_down, _up, 1.0);
        heading("Network", _parts.graphs ? QString("top %1").arg(top, 0, 'f', top < 10 ? 1 : 0) : QString());
        figure("Down", latest(_down, 2, "Mbit/s"), kFirst);
        figure("Up", latest(_up, 2, "Mbit/s"), kSecond);
        if (_parts.graphs) graph(_down, _up, top);
        y += 4;
    }
    if (_parts.radio) {
        const bool connected = _read && _last.radio.connected;
        heading("Radio", connected ? QString() : _read ? QString("off") : QString("..."));
        figure("Packets/s", connected ? QString::number(_packetRate, 'f', 0) : QString("-"), kDim);
        figure("Lost", connected ? QString::number(_last.radio.lost) : QString("-"), connected && _last.radio.lost > 0 ? kSecond : kDim);
    }
}

SystemMonitorWindow::SystemMonitorWindow(QWidget* parent) : QWidget(parent, Qt::Window) {
    setWindowTitle("Transmission One SDR CPU and Network Monitor");
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    _view = new SystemMonitorView(this);
    layout->addWidget(_view);
    // Never so short that a chosen part is cut off; the graphs take up any extra height.
    const auto fit = [this] {
        const int least = _view->PreferredHeight() - 30;
        _view->setMinimumHeight(least);
        return least + 30;
    };
    resize(240, fit());
    _view->layoutChanged = [this, fit] {
        const int height = fit();
        this->layout()->activate();
        resize(width(), height);
    };
    const QByteArray geometry = QSettings().value("systemMonitor/geometry").toByteArray();
    if (!geometry.isEmpty()) restoreGeometry(geometry);
    hl2::gui::KeepOnAScreen(this);
}

void SystemMonitorWindow::hideEvent(QHideEvent* event) {
    QSettings().setValue("systemMonitor/geometry", saveGeometry());
    QWidget::hideEvent(event);
}

} // namespace hl2::gui
