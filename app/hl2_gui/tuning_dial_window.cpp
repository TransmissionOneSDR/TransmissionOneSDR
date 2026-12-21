#include "tuning_dial_window.hpp"
#include "theme.hpp"
#include "world_clock.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

#include <QActionGroup>
#include <QButtonGroup>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QFont>
#include <QFontMetricsF>
#include <QGridLayout>
#include <QHideEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygonF>
#include <QPushButton>
#include <QSettings>
#include <QShowEvent>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>

#include "window_placement.hpp"

namespace hl2::gui {

namespace {
constexpr std::array<long long, 4> kStepsHz{10, 100, 1000, 5000};   // the same steps as the CT's RX1 and RX2 screens
constexpr long long kMinTuneHz = 100'000;
constexpr long long kMaxTuneHz = 54'000'000;
// S9 is -73 dBm and one S-unit is 6 dB (the HF convention). The ring runs from S0 to S9+60.
constexpr double kS0Dbm = -127.0;
constexpr double kS9Dbm = -73.0;
constexpr double kTopDbm = -13.0;
constexpr double kDragDegreesPerClick = 12.0;
constexpr int kDragStartPixels = 6;
constexpr int kRefreshMs = 100;

QString FrequencyText(long long hz) {
    return QStringLiteral("%1.%2.%3").arg(hz / 1'000'000).arg(hz / 1000 % 1000, 3, 10, QChar('0')).arg(hz % 1000, 3, 10, QChar('0'));
}

QString StepText(long long hz) { return hz >= 1000 ? QStringLiteral("%1 kHz").arg(hz / 1000) : QStringLiteral("%1 Hz").arg(hz); }

QString WidthText(int hz) {
    if (hz <= 0) return {};
    if (hz < 1000) return QStringLiteral("%1 Hz").arg(hz);
    QString text = QString::number(hz / 1000.0, 'f', 3);
    while (text.endsWith('0') && !text.endsWith(QStringLiteral(".0"))) text.chop(1);
    return text + 'k';
}

constexpr std::array<int, 3> kFilterStepsHz{10, 50, 100};
constexpr int kMinFilterHz = 100;
constexpr int kMaxFilterHz = 10'000;
constexpr int kRotatorDegreesPerClick = 5;
constexpr long long kRotatorPickExpiresMs = 15'000;   // a bearing left alone is dropped, so a later stray click cannot use it
constexpr long long kRotatorAskedMs = 4'000;          // a click right after a request still means "stop"
constexpr long long kRotatorMovingMs = 2'500;
constexpr int kRotatorMovedDegrees = 2;
constexpr long long kRotatorNoteMs = 5'000;

struct ViewInfo {
    const char* screen;   // the CT plugin's name for it, in DialView order
    const char* button;
    const char* tip;
};
constexpr std::array<ViewInfo, kDialViewCount> kViews{{
    {"rx1", "RX1", "RX1: frequency, mode, filter width and signal. Turn to tune RX1; click the dial for the tuning step."},
    {"volume", "Volume", "Receive volume. Turn to change it; click the dial to switch between RX1 and RX2."},
    {"rx2", "RX2", "RX2: frequency, mode and signal. Turn to tune RX2 while it is on; click the dial for the tuning step."},
    {"filter", "Filter", "RX1 filter width. Turn to change it; click the dial for the step (10, 50 or 100 Hz)."},
    {"squelch", "Squelch", "RX1 squelch. Turn to change the level; click the dial to switch it on or off."},
    {"agc", "AGC", "RX1 AGC speed. Turn through Off, Long, Slow, Medium and Fast."},
    {"noise", "Noise", "RX1 noise tools. Turn to pick NR, NB1, NB2 or Notch; click the dial to switch it."},
    {"spots", "DX spots", "DX spots, newest first. Turn to move through them; click the dial to tune RX1 to the one shown."},
    {"decodes", "Decodes", "Digital-mode decodes, newest first. Turn to move back through them."},
    {"tx", "TX meters", "Forward power, SWR and microphone level while transmitting. Display only."},
    {"status", "Status", "RX1 band, mode and filter, with RX2 underneath. Display only."},
    {"clock", "Clock", "UTC clock with the transmit cycle. Click the dial for FT8, FT4 or one minute."},
    {"ps", "PureSignal", "PureSignal state. Display only."},
    {"amp", "Amplifier", "Amplifier band, operate or standby and supply readings. Display only."},
    {"antenna", "Antenna", "Antenna switch port in use. Display only."},
    {"rotator", "Rotator", "Antenna rotator. Turn to pick a bearing (nothing moves); click the dial to go there, or to stop."},
    {"keyer", "Voice keyer", "Which voice keyer message is being sent. Display only."},
    {"worldclock", "World clock", "The time in one of your places. Turn to move through them; click the dial to go back to the first."},
}};
constexpr std::array<std::pair<const char*, const char*>, 5> kAgc{
    {{"off", "Off"}, {"long", "Long"}, {"slow", "Slow"}, {"med", "Medium"}, {"fast", "Fast"}}};
constexpr std::array<const char*, 4> kNoise{"NR", "NB1", "NB2", "Notch"};
constexpr std::array<std::pair<const char*, double>, 3> kCycles{{{"FT8", 15.0}, {"FT4", 7.5}, {"1 min", 60.0}}};

QString BandText(long long hz) {
    struct Band { const char* name; long long low, high; };
    static constexpr std::array<Band, 11> bands{{{"160 m", 1'800'000, 2'000'000}, {"80 m", 3'500'000, 4'000'000},
        {"60 m", 5'250'000, 5'450'000}, {"40 m", 7'000'000, 7'300'000}, {"30 m", 10'100'000, 10'150'000},
        {"20 m", 14'000'000, 14'350'000}, {"17 m", 18'068'000, 18'168'000}, {"15 m", 21'000'000, 21'450'000},
        {"12 m", 24'890'000, 24'990'000}, {"10 m", 28'000'000, 29'700'000}, {"6 m", 50'000'000, 54'000'000}}};
    for (const auto& band : bands) {
        if (hz >= band.low && hz <= band.high) return QString::fromLatin1(band.name);
    }
    return QStringLiteral("%1 MHz").arg(hz / 1'000'000.0, 0, 'f', 3);
}

QString Degrees(int degrees) { return QStringLiteral("%1\u00B0").arg(degrees, 3, 10, QChar('0')); }

int SpotAt(const std::vector<DialSpot>& spots, const QString& call) {
    for (size_t i = 0; i < spots.size(); ++i) {
        if (spots[i].call == call) return static_cast<int>(i);
    }
    return 0;
}

double TxScale(double peakWatts) {
    for (double scale : {5.0, 10.0, 25.0, 50.0, 100.0, 200.0}) {
        if (peakWatts <= scale) return scale;
    }
    return 500.0;
}

// Every screen but RX1, Volume and RX2.
DialFace BuildOtherFace(const DialRadioState& state, DialView view, const DialPick& pick) {
    DialFace face;
    const auto show = [&face](const QString& header, const QString& main, const QString& middle = {}, const QString& footer = {},
                              bool live = true) {
        face.header = header;
        face.main = main;
        face.middle = middle;
        face.footer = footer;
        face.live = live;
        return face;
    };
    const auto offline = [&show](const char* title) {
        return show(QString::fromLatin1(title), QStringLiteral("T1"), QStringLiteral("not connected"), {}, false);
    };

    switch (view) {
        case DialView::Filter: {
            if (!state.connected) return offline("FILTER");
            if (state.filterWidthHz <= 0) return show(QStringLiteral("RX1 FILTER"), QStringLiteral("n/a"), {}, {}, false);
            face.ring = std::clamp(state.filterWidthHz / 6000.0, 0.0, 1.0);
            return show(QStringLiteral("RX1 FILTER  %1").arg(state.mode[0]).trimmed(), WidthText(state.filterWidthHz), {},
                        QStringLiteral("step %1 Hz").arg(pick.filterStepHz));
        }
        case DialView::Squelch: {
            if (!state.connected) return offline("SQUELCH");
            if (state.squelchPercent < 0) return show(QStringLiteral("SQUELCH"), QStringLiteral("..."), {}, {}, false);
            face.ring = std::clamp(state.squelchPercent / 100.0, 0.0, 1.0);
            return show(QStringLiteral("RX1 SQUELCH"), QStringLiteral("%1%").arg(state.squelchPercent),
                        state.squelchOn ? QStringLiteral("on") : QStringLiteral("off"), QStringLiteral("click to switch"), state.squelchOn);
        }
        case DialView::Agc: {
            if (!state.connected) return offline("AGC");
            for (const auto& [wire, name] : kAgc) {
                if (state.agc == QLatin1String(wire)) {
                    return show(QStringLiteral("RX1 AGC"), QString::fromLatin1(name), {}, QStringLiteral("turn to change"));
                }
            }
            return show(QStringLiteral("RX1 AGC"), state.agc.isEmpty() ? QStringLiteral("...") : state.agc, {}, {}, false);
        }
        case DialView::Noise: {
            if (!state.connected) return offline("NOISE");
            const int chosen = std::clamp(pick.noise, 0, 3);
            QStringList all;
            for (size_t i = 0; i < kNoise.size(); ++i) {
                if (state.noise[i]) all << QString::fromLatin1(kNoise[i]);
            }
            const bool on = state.noise[static_cast<size_t>(chosen)];
            return show(QStringLiteral("RX1 NOISE"), QString::fromLatin1(kNoise[static_cast<size_t>(chosen)]),
                        on ? QStringLiteral("on") : QStringLiteral("off"),
                        all.isEmpty() ? QStringLiteral("all off") : all.join(' '), on);
        }
        case DialView::Spots: {
            if (state.spots.empty()) return show(QStringLiteral("DX SPOTS"), QStringLiteral("none"), {}, {}, false);
            const int index = SpotAt(state.spots, pick.spotCall);
            const DialSpot& spot = state.spots[static_cast<size_t>(index)];
            return show(QStringLiteral("SPOT %1/%2  %3").arg(index + 1).arg(state.spots.size()).arg(spot.mode).trimmed(), spot.call,
                        FrequencyText(spot.hz), QStringLiteral("click to tune"));
        }
        case DialView::Decodes: {
            if (state.decodes.empty()) return show(QStringLiteral("DECODES"), QStringLiteral("none"), {}, {}, false);
            const int index = std::clamp(pick.decode, 0, static_cast<int>(state.decodes.size()) - 1);
            const DialDecode& item = state.decodes[static_cast<size_t>(index)];
            const QString time = QDateTime::fromSecsSinceEpoch(item.utcSeconds).toUTC().toString(QStringLiteral("HH:mm:ss"));
            const int snr = static_cast<int>(std::lround(item.snrDb));
            return show(QStringLiteral("DECODE %1/%2  %3").arg(index + 1).arg(state.decodes.size()).arg(item.mode).trimmed(),
                        item.call.isEmpty() ? QStringLiteral("-") : item.call, item.message.left(22),
                        QStringLiteral("%1%2 dB  %3").arg(snr > 0 ? QStringLiteral("+") : QString()).arg(snr).arg(time));
        }
        case DialView::TxMeters: {
            if (!state.connected) return offline("TRANSMIT");
            if (!state.transmitting) {
                return show(QStringLiteral("TRANSMIT"), QStringLiteral("off"), QStringLiteral("receiving"),
                            QStringLiteral("meters show on transmit"), false);
            }
            face.transmit = true;
            face.ring = std::clamp(state.txWatts / TxScale(std::max(pick.txPeakWatts, state.txWatts)), 0.0, 1.0);
            return show(QStringLiteral("TX"), QStringLiteral("%1 W").arg(state.txWatts, 0, 'f', 1),
                        QStringLiteral("SWR %1").arg(state.txSwr, 0, 'f', 1),
                        state.txMicDb > -99.0 ? QStringLiteral("Mic %1 dB").arg(state.txMicDb, 0, 'f', 0) : QString(), false);
        }
        case DialView::Status: {
            if (!state.connected || state.frequencyHz[0] <= 0) return offline("STATUS");
            face.transmit = state.transmitting;
            const QString rx2 = state.rx2On && state.frequencyHz[1] > 0
                                    ? QStringLiteral("RX2 %1 %2").arg(BandText(state.frequencyHz[1]), state.mode[1]).trimmed()
                                    : QStringLiteral("RX2 off");
            return show(state.transmitting ? QStringLiteral("TX") : QStringLiteral("RX1"), BandText(state.frequencyHz[0]),
                        QStringLiteral("%1  %2").arg(state.mode[0], WidthText(state.filterWidthHz)).trimmed(), rx2, !state.transmitting);
        }
        case DialView::Clock: {
            const auto& [name, seconds] = kCycles[static_cast<size_t>(std::clamp(pick.clockCycle, 0, 2))];
            const QDateTime utc = QDateTime::fromMSecsSinceEpoch(state.utcMs).toUTC();
            const double past = static_cast<double>(state.utcMs % 3'600'000) / 1000.0;
            const double inCycle = std::fmod(past, seconds);
            const bool minute = seconds >= 60.0;
            const bool even = static_cast<long long>(past / seconds) % 2 == 0;
            face.ring = inCycle / seconds;
            return show(QStringLiteral("UTC"), utc.toString(QStringLiteral("HH:mm:ss")),
                        minute ? QString() : QStringLiteral("%1 %2 slot").arg(QString::fromLatin1(name), even ? "even" : "odd"),
                        minute ? QStringLiteral("click for FT8") : QStringLiteral("%1 of %2 s").arg(inCycle, 0, 'f', 1).arg(seconds));
        }
        case DialView::PureSignal: {
            QString text = QString(state.pureSignal).remove(QStringLiteral("PureSignal")).trimmed();
            if (text.isEmpty()) text = QStringLiteral("...");
            face.transmit = text.startsWith(QStringLiteral("OVER"), Qt::CaseInsensitive);
            return show(QStringLiteral("PURESIGNAL"), text, {}, QStringLiteral("display only"),
                        text.startsWith(QStringLiteral("corrected"), Qt::CaseInsensitive));
        }
        case DialView::Amplifier: {
            const auto& amp = state.amp;
            if (!amp.connected) {
                return show(QStringLiteral("AMPLIFIER"), QStringLiteral("off"), QStringLiteral("not connected"),
                            QStringLiteral("connect it in T1"), false);
            }
            static constexpr std::array<const char*, 9> bands{"160 m", "80 m", "40 m", "30 m", "20 m", "17 m", "15 m", "12 m", "10 m"};
            const QString band = amp.band >= 1 && amp.band <= 9 ? QString::fromLatin1(bands[static_cast<size_t>(amp.band - 1)])
                                                                : QStringLiteral("?");
            const QStringList supply = amp.supply.split(QStringLiteral("    "), Qt::SkipEmptyParts);
            return show(QStringLiteral("AMP  %1").arg(band), amp.operate ? QStringLiteral("OPERATE") : QStringLiteral("STANDBY"),
                        supply.size() >= 2 ? supply[0].trimmed() + QStringLiteral("  ") + supply[1].trimmed() : amp.supply.trimmed(),
                        amp.transmitting ? QStringLiteral("transmitting")
                        : amp.gain > 0   ? QStringLiteral("gain %1").arg(amp.gain)
                                         : QString(),
                        amp.operate);
        }
        case DialView::Antenna: {
            const auto& antenna = state.antenna;
            if (!antenna.connected) {
                return show(QStringLiteral("ANTENNA"), QStringLiteral("off"), QStringLiteral("not connected"),
                            QStringLiteral("connect it in T1"), false);
            }
            const auto found = std::find(antenna.active.begin(), antenna.active.end(), true);
            const int port = found == antenna.active.end() ? -1 : static_cast<int>(found - antenna.active.begin());
            return show(antenna.autoMode ? QStringLiteral("ANTENNA  AUTO") : QStringLiteral("ANTENNA  MANUAL"),
                        port >= 0 ? QStringLiteral("Port %1").arg(port + 1) : QStringLiteral("none"),
                        port >= 0 && port < antenna.labels.size() ? antenna.labels[port].trimmed() : QString(),
                        QStringLiteral("%1 ports").arg(antenna.labels.size()), port >= 0);
        }
        case DialView::Rotator: {
            const auto& rotator = state.rotator;
            if (!rotator.connected) {
                return show(QStringLiteral("ROTATOR"), QStringLiteral("off"), QStringLiteral("not connected"),
                            QStringLiteral("connect it in T1"), false);
            }
            const QString middle = !pick.rotatorNote.isEmpty() ? pick.rotatorNote
                                   : pick.rotatorPicked >= 0   ? QStringLiteral("go to %1").arg(Degrees(pick.rotatorPicked))
                                   : pick.rotatorMoving && rotator.hasTarget ? QStringLiteral("to %1").arg(Degrees(rotator.targetDeg))
                                                                             : QString();
            face.compass = true;
            face.azimuthDeg = rotator.azimuthKnown ? rotator.azimuthDeg : -1;
            face.wantedDeg = pick.rotatorPicked >= 0                       ? pick.rotatorPicked
                             : pick.rotatorMoving && rotator.hasTarget     ? rotator.targetDeg
                                                                           : -1;
            return show(rotator.demo ? QStringLiteral("ROTATOR DEMO") : QStringLiteral("ROTATOR"),
                        rotator.azimuthKnown ? Degrees(rotator.azimuthDeg) : QStringLiteral("?"), middle,
                        pick.rotatorMoving        ? QStringLiteral("click to stop")
                        : pick.rotatorPicked >= 0 ? QStringLiteral("click to move")
                                                  : QStringLiteral("turn to pick"));
        }
        case DialView::Keyer: {
            if (state.keyerPlaying >= 0) {
                face.transmit = true;
                return show(QStringLiteral("TX VOICE KEYER"), QStringLiteral("PLAYING"),
                            state.keyerName.isEmpty() ? QStringLiteral("message %1").arg(state.keyerPlaying + 1) : state.keyerName, {}, false);
            }
            return show(QStringLiteral("VOICE KEYER"), QStringLiteral("idle"), {},
                        state.keyerCount == 0 ? QStringLiteral("no messages") : QStringLiteral("%1 messages").arg(state.keyerCount), false);
        }
        case DialView::WorldClock: {
            const auto places = LoadWorldPlaces();
            const int count = static_cast<int>(places.size());
            const auto at = static_cast<size_t>(((pick.worldPlace % count) + count) % count);
            return WorldClockFace(places[at], QDateTime::fromMSecsSinceEpoch(state.utcMs).toUTC());
        }
        default: return face;
    }
}
} // namespace

QString DialSignalText(double dbm) {
    if (dbm > kS9Dbm) return QStringLiteral("Signal S9+%1 dB").arg(static_cast<int>(std::lround(dbm - kS9Dbm)));
    return QStringLiteral("Signal S%1").arg(std::clamp(static_cast<int>(std::floor((dbm - kS0Dbm) / 6.0)), 0, 9));
}

double DialSignalFraction(double dbm) { return std::clamp((dbm - kS0Dbm) / (kTopDbm - kS0Dbm), 0.0, 1.0); }

long long DialTunedHz(long long fromHz, long long deltaHz) {
    return std::clamp(fromHz + deltaHz, std::min(fromHz, kMinTuneHz), std::max(fromHz, kMaxTuneHz));
}

DialFace BuildDialFace(const DialRadioState& state, DialView view, int volumeReceiver, long long stepHz, const DialPick& pick) {
    if (view != DialView::Rx1 && view != DialView::Volume && view != DialView::Rx2) return BuildOtherFace(state, view, pick);
    DialFace face;
    if (view == DialView::Volume) {   // works whether or not the radio is connected, like T1's own volume sliders
        const int rx = state.rx2On && volumeReceiver == 1 ? 1 : 0;
        const int volume = std::clamp(state.volumePercent[static_cast<size_t>(rx)], 0, 100);
        face.header = QStringLiteral("RX%1 VOLUME").arg(rx + 1);
        face.main = QStringLiteral("%1%").arg(volume);
        face.footer = state.rx2On ? QStringLiteral("click for RX%1").arg(2 - rx) : QStringLiteral("RX2 is off");
        face.ring = volume / 100.0;
        face.live = true;
        return face;
    }

    const size_t rx = view == DialView::Rx2 ? 1 : 0;
    const QString name = rx == 1 ? QStringLiteral("RX2") : QStringLiteral("RX1");
    if (!state.connected) {
        face.header = name;
        face.main = QStringLiteral("T1");
        face.middle = QStringLiteral("not connected");
        return face;
    }
    if (rx == 1 && !state.rx2On) {
        face.header = name;
        face.main = QStringLiteral("off");
        face.footer = QStringLiteral("switch RX2 on first");
        return face;
    }
    face.main = FrequencyText(state.frequencyHz[rx]);
    face.hz = state.frequencyHz[rx];
    face.stepHz = stepHz;
    if (state.transmitting) {
        face.header = QStringLiteral("TX");
        face.transmit = true;
        if (rx == 0 && state.haveTxMeters) {
            face.middle = QStringLiteral("%1 W  SWR %2").arg(state.txWatts, 0, 'f', 1).arg(state.txSwr, 0, 'f', 1);
        }
        face.footer = QStringLiteral("dial locked");
        return face;
    }
    face.header = QStringLiteral("%1  %2  %3").arg(name, state.mode[rx], rx == 0 ? WidthText(state.filterWidthHz) : QString()).trimmed();
    face.middle = DialSignalText(state.signalDbm[rx]);
    face.footer = QStringLiteral("step %1").arg(StepText(stepHz));
    face.ring = DialSignalFraction(state.signalDbm[rx]);
    face.redFrom = DialSignalFraction(kS9Dbm);
    face.live = true;
    return face;
}

QString DialViewName(DialView view) {
    return QString::fromLatin1(kViews[static_cast<size_t>(std::clamp(static_cast<int>(view), 0, kDialViewCount - 1))].button);
}

namespace {
DialHost& AloneHost() {
    static DialHost host;
    return host;
}
}  // namespace

void SetDialAloneHost(DialHost host) { AloneHost() = std::move(host); }
const DialHost& DialAloneHost() { return AloneHost(); }

void DialScreenWidget::SetLookKey(const QString& key) {
    _lookKey = key;
    QSettings settings;
    if (!settings.contains(key)) settings.setValue(key, static_cast<int>(_look));
    SyncLook();
}

QRectF DialScreenWidget::LookSpot() const {
    const double side = std::min(width(), height());
    return LookSpotIn({(width() - side) / 2.0, (height() - side) / 2.0, side, side});
}

void DialScreenWidget::SyncLook() {
    const auto look = static_cast<DialLook>(std::clamp(QSettings().value(_lookKey, 0).toInt(), 0, kDialLookCount - 1));
    if (look == _look) return;
    _look = look;
    update();
}

DialScreenWidget::DialScreenWidget(QWidget* parent) : QWidget(parent) {
    setMinimumSize(240, 240);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setFocusPolicy(Qt::StrongFocus);
    setCursor(Qt::PointingHandCursor);
    _look = static_cast<DialLook>(std::clamp(QSettings().value("dialWindow/look", 0).toInt(), 0, kDialLookCount - 1));
}

void DialScreenWidget::SetLook(DialLook look) {
    if (look == _look) return;
    _look = look;
    QSettings().setValue(_lookKey, static_cast<int>(look));
    update();
}

void DialScreenWidget::contextMenuEvent(QContextMenuEvent* event) {
    QMenu menu(this);
    QMenu* sub = menu.addMenu(QStringLiteral("Dial look"));
    auto* group = new QActionGroup(sub);
    for (int i = 0; i < kDialLookCount; ++i) {
        const auto look = static_cast<DialLook>(i);
        QAction* action = sub->addAction(QString::fromLatin1(DialLookName(look)));
        action->setCheckable(true);
        action->setChecked(look == _look);
        group->addAction(action);
        connect(action, &QAction::triggered, this, [this, look] { SetLook(look); });
    }
    if (extraMenu) extraMenu(menu);
    menu.exec(event->globalPos());
}

void DialScreenWidget::SetFace(const DialFace& face) {
    _face = face;
    setAccessibleDescription(QStringList{face.header, face.main, face.middle, face.footer}.join(' ').simplified());
    update();
}

namespace {

const QColor kLookRed(255, 60, 60), kLookTrack(60, 60, 60), kLookDim(154, 154, 162);
const QColor kDialFill(0x15, 0x17, 0x1b), kDialRim(0x3a, 0x3d, 0x44);   // the panels' card colour, and a quiet edge

// The floating panels' accent, which is RX1's (user, 2026-12-16: the dial takes the same colour and style as the panels).
QColor DialAccent() { return AccentLightColor(PanelAccentPresetName()); }

// Text centred on `centre`, shrunk if it is wider than `maxWidth`.
void LookText(QPainter& p, const QString& text, const QPointF& centre, double pixels, const QColor& color, double maxWidth, bool bold = false) {
    if (text.isEmpty()) return;
    QFont font = p.font();
    font.setBold(bold);
    font.setPixelSize(std::max(8, static_cast<int>(pixels)));
    const double width = QFontMetricsF(font).horizontalAdvance(text);
    if (width > maxWidth && width > 0.0) font.setPixelSize(std::max(8, static_cast<int>(pixels * maxWidth / width)));
    const double tall = QFontMetricsF(font).height();
    p.setFont(font);
    p.setPen(color);
    p.drawText(QRectF(centre.x() - maxWidth / 2.0, centre.y() - tall / 2.0, maxWidth, tall), Qt::AlignCenter,
               QFontMetricsF(font).elidedText(text, Qt::ElideRight, maxWidth));   // at the smallest size, shorten rather than clip
}

// Degrees anticlockwise from 3 o'clock, like Qt's arcs.
QPointF OnCircle(const QPointF& centre, double radius, double degrees) {
    const double radians = degrees * std::numbers::pi / 180.0;
    return {centre.x() + radius * std::cos(radians), centre.y() - radius * std::sin(radians)};
}

// "14.205.000" -> "14.205" and ".000"
std::pair<QString, QString> SplitFrequency(const QString& text) {
    const qsizetype dot = text.lastIndexOf('.');
    if (dot <= 0) return {text, {}};
    return {text.left(dot), text.mid(dot)};
}

int PositiveMod(long long value, int modulus) { return static_cast<int>(((value % modulus) + modulus) % modulus); }

// The five looks drawn for the on-screen dial. Positions and sizes are fractions of the dial, as in the classic face.
void PaintDialLook(QPainter& p, const QRectF& circle, const DialFace& face, DialLook look) {
    const double side = circle.width();
    const QPointF centre = circle.center();
    const auto at = [&](double x, double y) { return QPointF(circle.left() + side * x, circle.top() + side * y); };
    const QColor headerColor = face.transmit ? kLookRed : kLookDim;
    const QColor mainColor = face.transmit ? kLookRed : (face.live ? DialAccent() : QColor(Qt::white));
    const bool frequency = face.hz >= 0;
    const long long clicks = frequency && face.stepHz > 0 ? face.hz / face.stepHz : 0;
    const auto ringColor = [&](double f) { return f <= face.redFrom ? DialAccent() : kLookRed; };
    // The signal ring, clockwise from lower left over the top to lower right (240 degrees).
    const auto ringArc = [&](double radiusFraction, double stroke) {
        const double r = side * radiusFraction;
        const QRectF box(centre.x() - r, centre.y() - r, 2 * r, 2 * r);
        const auto part = [&](double from, double to, const QColor& color) {
            if (to <= from) return;
            p.setPen(QPen(color, stroke, Qt::SolidLine, Qt::FlatCap));
            p.drawArc(box, 210 * 16 + static_cast<int>(from * -240.0 * 16.0), static_cast<int>((to - from) * -240.0 * 16.0));
        };
        part(0.0, 1.0, kLookTrack);
        part(0.0, std::min(face.ring, face.redFrom), DialAccent());
        part(face.redFrom, face.ring, kLookRed);
    };
    // A thin straight bar for the ring value: green up to the red mark, red past it.
    const auto barAt = [&](double y, double stroke) {
        const double left = circle.left() + side * 0.19, width = side * 0.62, yy = circle.top() + side * y;
        const auto part = [&](double from, double to, const QColor& color) {
            if (to <= from) return;
            p.setPen(QPen(color, stroke, Qt::SolidLine, Qt::FlatCap));
            p.drawLine(QPointF(left + width * from, yy), QPointF(left + width * to, yy));
        };
        part(0.0, 1.0, kLookTrack);
        part(0.0, std::min(face.ring, face.redFrom), DialAccent());
        part(face.redFrom, std::min(face.ring, 1.0), kLookRed);
    };
    p.setBrush(Qt::NoBrush);

    switch (look) {
        case DialLook::Tape: {
            if (face.ring >= 0.0) ringArc(0.5 - 0.05, side / 70.0);
            LookText(p, face.header, at(0.5, 0.21), side * 0.07, headerColor, side * 0.6);
            LookText(p, face.main, at(0.5, 0.37), side * 0.14, mainColor, side * 0.72);
            const double lineY = 0.53;
            if (frequency) {
                // A strip of marks that slides with the tuning: a mark's value is the step count under it.
                p.setPen(QPen(QColor(70, 70, 76), 1));
                p.drawLine(at(0.17, lineY), at(0.83, lineY));
                constexpr int kHalf = 14;
                const double spacing = side * 0.66 / (2 * kHalf);
                for (int i = -kHalf; i <= kHalf; ++i) {
                    const bool major = PositiveMod(clicks + i, 5) == 0;
                    const double x = centre.x() + i * spacing;
                    p.setPen(QPen(major ? QColor(Qt::white) : kLookDim, major ? 2 : 1));
                    p.drawLine(QPointF(x, circle.top() + side * lineY), QPointF(x, circle.top() + side * (lineY + (major ? 0.07 : 0.035))));
                }
                p.setPen(Qt::NoPen);
                p.setBrush(DialAccent());
                const QPointF tip = at(0.5, lineY - 0.005);
                p.drawPolygon(QPolygonF{tip, QPointF(tip.x() - side * 0.025, tip.y() - side * 0.045), QPointF(tip.x() + side * 0.025, tip.y() - side * 0.045)});
                p.setBrush(Qt::NoBrush);
            } else if (face.ring >= 0.0) {
                barAt(lineY + 0.02, side / 60.0);
            }
            LookText(p, face.middle, at(0.5, 0.72), side * 0.07, DialAccent(), side * 0.6);
            LookText(p, face.footer, at(0.5, 0.84), side * 0.062, QColor(Qt::white), side * 0.42);
            break;
        }
        case DialLook::Segments: {
            if (face.ring >= 0.0) {
                constexpr int kSegments = 30;
                p.setBrush(Qt::NoBrush);
                for (int i = 0; i < kSegments; ++i) {
                    const double f = i / static_cast<double>(kSegments - 1);
                    const double angle = 210.0 - 240.0 * f;
                    p.setPen(QPen(f <= face.ring ? ringColor(f) : kLookTrack, std::max(2.0, side / 55.0), Qt::SolidLine, Qt::FlatCap));
                    p.drawLine(OnCircle(centre, side * 0.46, angle), OnCircle(centre, side * 0.37, angle));
                }
            }
            const double inner = 0.31;
            p.setPen(QPen(QColor(51, 51, 51), 2));
            p.drawEllipse(centre, side * inner, side * inner);
            if (frequency && face.stepHz > 0) {
                p.setPen(Qt::NoPen);
                p.setBrush(DialAccent());
                p.drawEllipse(OnCircle(centre, side * inner, 90.0 - PositiveMod(clicks, 40) * 9.0), side * 0.016, side * 0.016);
                p.setBrush(Qt::NoBrush);
            }
            LookText(p, face.header, at(0.5, 0.335), side * 0.058, headerColor, side * 0.34);
            if (frequency) {
                const auto [big, small] = SplitFrequency(face.main);
                LookText(p, big, at(0.5, 0.45), side * 0.135, mainColor, side * 0.5);
                LookText(p, small, at(0.5, 0.56), side * 0.085, kLookDim, side * 0.3);
            } else {
                LookText(p, face.main, at(0.5, 0.48), side * 0.13, mainColor, side * 0.5);
            }
            LookText(p, face.middle, at(0.5, 0.66), side * 0.06, DialAccent(), side * 0.46);
            LookText(p, face.footer, at(0.5, 0.75), side * 0.052, kLookDim, side * 0.36);
            break;
        }
        case DialLook::Needle: {
            const QPointF pivot = at(0.5, 0.62);
            const double radius = side * 0.34;
            const QRectF box(pivot.x() - radius, pivot.y() - radius, 2 * radius, 2 * radius);
            const auto scaleAngle = [](double f) { return 160.0 - 140.0 * f; };   // 160 degrees at the left, 20 at the right
            p.setPen(QPen(QColor(85, 85, 85), 1.5));
            p.drawArc(box, 20 * 16, 140 * 16);
            if (face.ring >= 0.0) {
                struct Mark { double f; const char* label; };
                static constexpr std::array<Mark, 7> kSMarks{{{0.053, "1"}, {0.158, "3"}, {0.263, "5"}, {0.474, "9"}, {0.649, "+20"}, {0.825, "+40"}, {1.0, "+60"}}};
                static constexpr std::array<Mark, 5> kPlain{{{0.0, ""}, {0.25, ""}, {0.5, ""}, {0.75, ""}, {1.0, ""}}};
                const auto drawMark = [&](const Mark& mark, bool nearS9) {
                    const double angle = scaleAngle(mark.f);
                    const bool hot = mark.f >= face.redFrom - 0.001;
                    p.setPen(QPen(hot ? kLookRed : QColor(Qt::white), 2));
                    p.drawLine(OnCircle(pivot, radius, angle), OnCircle(pivot, radius * (nearS9 ? 0.82 : 0.9), angle));
                    if (mark.label[0] != '\0') LookText(p, QString::fromLatin1(mark.label), OnCircle(pivot, radius * 0.68, angle), side * 0.05, hot ? kLookRed : kLookDim, side * 0.12);
                };
                if (frequency) {
                    for (const Mark& mark : kSMarks) drawMark(mark, mark.f == 0.474);
                } else {
                    for (const Mark& mark : kPlain) drawMark(mark, false);
                }
                const QPointF tip = OnCircle(pivot, radius * 0.92, scaleAngle(std::clamp(face.ring, 0.0, 1.0)));
                p.setPen(QPen(DialAccent(), side / 70.0, Qt::SolidLine, Qt::RoundCap));
                p.drawLine(pivot, tip);
            }
            p.setPen(Qt::NoPen);
            p.setBrush(DialAccent());
            p.drawEllipse(pivot, side * 0.02, side * 0.02);
            p.setBrush(Qt::NoBrush);
            LookText(p, face.header, at(0.5, 0.135), side * 0.062, headerColor, side * 0.46);
            LookText(p, face.footer, at(0.5, 0.215), side * 0.05, kLookDim, side * 0.34);
            LookText(p, face.main, at(0.5, 0.755), side * 0.105, mainColor, side * 0.52);
            LookText(p, face.middle, at(0.5, 0.875), side * 0.055, DialAccent(), side * 0.42);
            break;
        }
        case DialLook::Bezel: {
            // Sixty marks round the rim that turn with the tuning, so the rim itself feels like the knob.
            const double turned = frequency ? -PositiveMod(clicks, 60) * 6.0 : 0.0;
            for (int i = 0; i < 60; ++i) {
                const double angle = 90.0 - i * 6.0 + turned;
                const bool major = i % 5 == 0;
                p.setPen(QPen(major ? QColor(Qt::white) : QColor(102, 102, 102), major ? 2 : 1));
                p.drawLine(OnCircle(centre, side * 0.455, angle), OnCircle(centre, side * (major ? 0.38 : 0.415), angle));
            }
            p.setPen(Qt::NoPen);
            p.setBrush(DialAccent());
            const QPointF tip = at(0.5, 0.075);
            p.drawPolygon(QPolygonF{tip, QPointF(tip.x() - side * 0.025, tip.y() - side * 0.045), QPointF(tip.x() + side * 0.025, tip.y() - side * 0.045)});
            p.setBrush(Qt::NoBrush);
            if (face.ring >= 0.0) ringArc(0.345, side / 80.0);
            LookText(p, face.header, at(0.5, 0.29), side * 0.06, headerColor, side * 0.36);
            if (frequency) {
                const qsizetype dot = face.main.indexOf('.');
                LookText(p, dot > 0 ? face.main.left(dot) : QString(), at(0.5, 0.375), side * 0.075, kLookDim, side * 0.3);
                LookText(p, dot > 0 ? face.main.mid(dot + 1) : face.main, at(0.5, 0.5), side * 0.14, mainColor, side * 0.52, true);
            } else {
                LookText(p, face.main, at(0.5, 0.45), side * 0.13, mainColor, side * 0.52, true);
            }
            LookText(p, face.middle, at(0.5, 0.64), side * 0.058, DialAccent(), side * 0.46);
            LookText(p, face.footer, at(0.5, 0.74), side * 0.052, kLookDim, side * 0.36);
            break;
        }
        case DialLook::Minimal:
        case DialLook::Classic: {
            LookText(p, face.header, at(0.5, 0.29), side * 0.07, face.transmit ? kLookRed : DialAccent(), side * 0.6);
            LookText(p, face.main, at(0.5, 0.44), side * 0.15, mainColor, side * 0.8, true);
            if (face.ring >= 0.0) {
                barAt(0.55, side / 80.0);
            }
            LookText(p, face.middle, at(0.5, 0.66), side * 0.07, DialAccent(), side * 0.62);
            LookText(p, face.footer, at(0.5, 0.77), side * 0.058, kLookDim, side * 0.4);
            break;
        }
    }
}

} // namespace

const char* DialLookName(DialLook look) {
    switch (look) {
        case DialLook::Classic: return "Classic";
        case DialLook::Tape: return "Tape";
        case DialLook::Segments: return "Segments";
        case DialLook::Needle: return "Needle";
        case DialLook::Bezel: return "Bezel";
        case DialLook::Minimal: return "Minimal";
    }
    return "Classic";
}

void PaintDialFace(QPainter& painter, const QRectF& circle, const DialFace& face, bool seeThrough, DialLook look) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const double side = circle.width();

    painter.setPen(QPen(kDialRim, side / 40.0));
    painter.setBrush(seeThrough ? QBrush(Qt::NoBrush) : PanelGradientBrush(circle, kDialFill));
    painter.drawEllipse(circle.adjusted(side / 80.0, side / 80.0, -side / 80.0, -side / 80.0));

    if (look == DialLook::Needle && !face.zone.isEmpty()) {
        PaintClockHands(painter, circle, face);   // a world clock: the needle look is a clock face
        painter.restore();
        return;
    }
    if (look != DialLook::Classic && !face.compass) {
        PaintDialLook(painter, circle, face, look);
        painter.restore();
        return;
    }
    if (face.compass) {
        const double dot = side / 24.0;
        const double radius = side / 2.0 - side / 40.0 - dot;
        const QPointF centre = circle.center();
        const auto at = [&](int degrees, double distance) {
            const double radians = degrees * std::numbers::pi / 180.0;
            return QPointF(centre.x() + std::sin(radians) * distance, centre.y() - std::cos(radians) * distance);
        };
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(QColor(60, 60, 60), 3));
        painter.drawEllipse(centre, radius, radius);
        for (int quarter = 0; quarter < 4; ++quarter) {
            painter.setPen(QPen(quarter == 0 ? QColor(Qt::white) : QColor(60, 60, 60), quarter == 0 ? 4 : 2));
            painter.drawLine(at(quarter * 90, radius - (quarter == 0 ? dot * 2.2 : dot)), at(quarter * 90, radius));
        }
        painter.setPen(Qt::NoPen);
        if (face.wantedDeg >= 0) {
            painter.setBrush(DialAccent());
            painter.drawEllipse(at(face.wantedDeg, radius), dot * 0.75, dot * 0.75);
        }
        if (face.azimuthDeg >= 0) {
            painter.setBrush(DialAccent());
            painter.drawEllipse(at(face.azimuthDeg, radius), dot, dot);
        }
    } else if (face.ring >= 0.0) {
        const double stroke = side / 24.0;
        const double inset = side / 40.0 + stroke * 0.75;
        const QRectF arc = circle.adjusted(inset, inset, -inset, -inset);
        // Clockwise from lower left, over the top, to lower right. Qt measures anticlockwise from 3 o'clock, in 1/16 degree.
        constexpr int kStart = 210 * 16;
        constexpr double kSweep = -240.0 * 16.0;
        const auto drawPart = [&](double from, double to, const QColor& color) {
            if (to <= from) return;
            painter.setPen(QPen(color, stroke, Qt::SolidLine, Qt::FlatCap));
            painter.drawArc(arc, kStart + static_cast<int>(from * kSweep), static_cast<int>((to - from) * kSweep));
        };
        drawPart(0.0, 1.0, QColor(60, 60, 60));
        drawPart(0.0, std::min(face.ring, face.redFrom), DialAccent());
        drawPart(face.redFrom, face.ring, QColor(255, 60, 60));
    }

    // top, height and text size are fractions of the dial, matching the CT screen.
    const auto line = [&](const QString& text, double top, double tall, double size, const QColor& color, double widest) {
        if (text.isEmpty()) return;
        QFont font = painter.font();
        font.setPixelSize(std::max(8, static_cast<int>(side * size)));
        const double wide = QFontMetricsF(font).horizontalAdvance(text);   // too long for the round screen: smaller, never clipped
        if (wide > side * widest && wide > 0.0) font.setPixelSize(std::max(8, static_cast<int>(side * size * side * widest / wide)));
        painter.setFont(font);
        painter.setPen(color);
        painter.drawText(QRectF(circle.left(), circle.top() + side * top, side, side * tall), Qt::AlignCenter, text);
    };
    const QColor red(255, 60, 60);
    line(face.header, 0.18, 0.13, 0.078, face.transmit ? red : QColor(Qt::white), 0.66);
    line(face.main, 0.34, 0.22, 0.135, face.transmit ? red : (face.live ? DialAccent() : QColor(Qt::white)), 0.74);
    line(face.middle, 0.58, 0.13, 0.082, DialAccent(), 0.74);
    line(face.footer, 0.73, 0.13, 0.068, QColor(Qt::white), 0.6);
    painter.restore();
}

QRectF LookSpotIn(const QRectF& circle) {
    const double side = circle.width();
    const QPointF centre(circle.center().x(), circle.top() + side * 0.932);
    const double reach = side * 0.085;   // generous, for a finger
    return {centre.x() - reach, centre.y() - reach, 2 * reach, 2 * reach};
}

void PaintLookSpot(QPainter& painter, const QRectF& circle) {
    const QPointF spot = LookSpotIn(circle).center();
    const double side = circle.width();
    const double r = side * 0.027;
    painter.save();
    painter.setPen(QPen(QColor(154, 154, 162), std::max(1.0, side / 200.0)));
    painter.setBrush(kDialFill);
    painter.drawEllipse(spot, r, r);
    painter.setBrush(QColor(154, 154, 162));
    painter.drawPie(QRectF(spot.x() - r, spot.y() - r, 2 * r, 2 * r), 90 * 16, 180 * 16);
    painter.restore();
}

void DialScreenWidget::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const double side = std::min(width(), height());
    const QRectF circle((width() - side) / 2.0, (height() - side) / 2.0, side, side);
    PaintDialFace(painter, circle, _face, false, _look);

    PaintLookSpot(painter, circle);

    if (hasFocus()) {
        painter.setPen(QPen(DialAccent(), 2, Qt::DotLine));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(circle.adjusted(1, 1, -1, -1));
    }
}

void DialScreenWidget::Turn(int clicks) {
    if (clicks != 0 && turned) turned(clicks);
}

void DialScreenWidget::wheelEvent(QWheelEvent* event) {
    // One notch is 120; touchpads send smaller pieces, which are added up.
    _wheelRemainder += event->angleDelta().y();
    const int clicks = _wheelRemainder / 120;
    _wheelRemainder -= clicks * 120;
    Turn(clicks);
    event->accept();
}

double DialScreenWidget::AngleOf(const QPointF& point) const {
    // Degrees, growing clockwise (the screen's y axis points down).
    return std::atan2(point.y() - height() / 2.0, point.x() - width() / 2.0) * 180.0 / std::numbers::pi;
}

void DialScreenWidget::mousePressEvent(QMouseEvent* event) {
    if (leaveCtrlPresses && (event->modifiers() & Qt::ControlModifier)) {
        event->ignore();
        return;
    }
    // Pressing the wheel anywhere, or tapping the look spot: the next look. It is not a tap on the dial.
    if (event->button() == Qt::MiddleButton || (event->button() == Qt::LeftButton && LookSpot().contains(event->position()))) {
        SetLook(static_cast<DialLook>((static_cast<int>(_look) + 1) % kDialLookCount));
        return;
    }
    if (event->button() != Qt::LeftButton) return QWidget::mousePressEvent(event);
    _pressed = true;
    _dragged = false;
    _pressedAt = event->position().toPoint();
    _lastAngle = AngleOf(event->position());
    _dragDegrees = 0.0;
}

void DialScreenWidget::mouseMoveEvent(QMouseEvent* event) {
    if (!_pressed) return;
    if (!_dragged && (event->position().toPoint() - _pressedAt).manhattanLength() < kDragStartPixels) return;
    _dragged = true;
    const double angle = AngleOf(event->position());
    _dragDegrees += std::remainder(angle - _lastAngle, 360.0);
    _lastAngle = angle;
    const int clicks = static_cast<int>(_dragDegrees / kDragDegreesPerClick);
    _dragDegrees -= clicks * kDragDegreesPerClick;
    Turn(clicks);
}

void DialScreenWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || !_pressed) return QWidget::mouseReleaseEvent(event);
    _pressed = false;
    if (!_dragged && rect().contains(event->position().toPoint()) && tapped) tapped();
}

void DialScreenWidget::keyPressEvent(QKeyEvent* event) {
    switch (event->key()) {
        case Qt::Key_Up:
        case Qt::Key_Right: return Turn(1);
        case Qt::Key_Down:
        case Qt::Key_Left: return Turn(-1);
        case Qt::Key_Return:
        case Qt::Key_Enter:
            if (tapped) tapped();
            return;
        default: QWidget::keyPressEvent(event);
    }
}

namespace {
constexpr int kUsualWidth = 420, kUsualHeight = 620;   // the window's size before anyone changes it
}

TuningDialWindow::TuningDialWindow(DialHost host, QWidget* parent, std::optional<DialView> alone)
    : QMainWindow(parent), _host(std::move(host)), _alone(alone.has_value()),
      _aloneView(alone ? static_cast<int>(*alone) : 0) {
    setWindowTitle(QStringLiteral("Tuning Dial"));
    QSettings settings;
    _step = std::clamp(settings.value(Key("step"), settings.value("dialWindow/step", 1)).toInt(), 0, static_cast<int>(kStepsHz.size()) - 1);

    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);
    _screen = new DialScreenWidget(central);
    _screen->setAccessibleName(QStringLiteral("Tuning dial"));
    _screen->setToolTip(QStringLiteral("Turn with the mouse wheel, by dragging round the dial, or with the arrow keys.\n"
                                       "Click (or press Enter) to tap the dial; each screen's button says what that does.\n"
                                       "While a T1 screen is on the Loupedeck CT's dial, this shows the same one.\n"
                                       "Tap the small round spot at the foot of the dial (or press the mouse wheel) for the next look; right-click to choose it (Classic, Tape, Segments, Needle, Bezel or Minimal),\n"
                                       "or to show the screen you are on as a round dial of its own (a HUD you can drag anywhere).\n"
                                       "Right-click the dial or the buttons to choose how many rows and columns the buttons take."));
    _screen->turned = [this](int clicks) { Turn(clicks); };
    _screen->tapped = [this] { Tap(); };
    _screen->extraMenu = [this](QMenu& menu) {
        if (_alone) return;
        AddLayoutMenus(menu);
        if (!_host.showAlone) return;
        menu.addSeparator();
        for (int rx = 1; rx <= 2; ++rx) {
            menu.addAction(QStringLiteral("Show the %1 dial on its own, over RX%2").arg(DialViewName(_view)).arg(rx), this,
                           [this, rx] { _host.showAlone(_view, rx); });
        }
    };
    layout->addWidget(_screen, 1);

    _buttonGrid = new QGridLayout;
    auto* group = new QButtonGroup(this);
    for (int i = 0; i < kDialViewCount; ++i) {
        const auto index = static_cast<size_t>(i);
        auto* button = new QPushButton(QString::fromLatin1(kViews[index].button), central);
        button->setCheckable(true);
        button->setFocusPolicy(Qt::TabFocus);
        button->setToolTip(QString::fromLatin1(kViews[index].tip) + QStringLiteral("\nRight-click for the number of rows and columns."));
        group->addButton(button);
        connect(button, &QPushButton::clicked, this, [this, i] { SelectView(static_cast<DialView>(i)); });
        _viewButtons[index] = button;
    }
    _columns = std::clamp(settings.value("dialWindow/columns", 4).toInt(), 1, kDialViewCount);
    PlaceButtons();
    layout->addLayout(_buttonGrid);
    setCentralWidget(central);
    // The buttons pass the right button on to the widget behind them.
    central->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(central, &QWidget::customContextMenuRequested, this, [this, central](const QPoint& at) {
        QMenu menu(central);
        AddLayoutMenus(menu);
        menu.exec(central->mapToGlobal(at));
    });

    _refresh = new QTimer(this);
    _refresh->setInterval(kRefreshMs);
    connect(_refresh, &QTimer::timeout, this, [this] { Refresh(); });

    if (!_alone) {
        MarkAsPanel(this);   // the thin border and title bar of the other floating panels
        ReapplyPanelTheme(this);
        resize(kUsualWidth, kUsualHeight);
    }
    _filterStep = std::clamp(settings.value(Key("filterStep"), settings.value("dialWindow/filterStep", 1)).toInt(), 0, 2);
    _pick.clockCycle = std::clamp(settings.value(Key("clockCycle"), settings.value("dialWindow/clockCycle", 0)).toInt(), 0, 2);
    if (!_alone) {
        SelectView(static_cast<DialView>(std::clamp(settings.value("dialWindow/view", 0).toInt(), 0, kDialViewCount - 1)));
        RememberPlacement(this, "dialWindow/geometry");
        return;
    }
    setWindowFlags(Qt::Widget);
    _screen->SetLookKey(QStringLiteral("dialWindow/lookAlone/%1").arg(static_cast<int>(*alone)));
    setAttribute(Qt::WA_TranslucentBackground);
    central->setObjectName(QStringLiteral("dialAlone"));
    setStyleSheet(QStringLiteral("QMainWindow, QWidget#dialAlone { background: transparent; }"));
    for (QPushButton* button : _viewButtons) button->hide();
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    _screen->setMinimumSize(40, 40);   // the HUD decides the size
    _screen->leaveCtrlPresses = true;
    // The right button belongs to the HUD around the dial.
    for (QWidget* part : {static_cast<QWidget*>(this), central, static_cast<QWidget*>(_screen)}) part->setContextMenuPolicy(Qt::NoContextMenu);
    _screen->setToolTip(QStringLiteral("Turn with the mouse wheel or by dragging round the dial; click to tap it. Ctrl + drag moves it.\n"
                                       "It does what this screen does in View > Tuning Dial. For the next look, tap the small round spot at the foot of the dial\n"
                                       "or press the mouse wheel. Each dial keeps its own look."));
    SelectView(*alone);
}

void TuningDialWindow::PlaceButtons() {
    for (int i = 0; i < kDialViewCount; ++i) {
        QPushButton* button = _viewButtons[static_cast<size_t>(i)];
        _buttonGrid->removeWidget(button);
        _buttonGrid->addWidget(button, i / _columns, i % _columns);
    }
}

void TuningDialWindow::SetButtonColumns(int columns) {
    // A window that is only as wide (or tall) as the old layout forced it to be goes back to its usual size.
    const bool heldWide = isWindow() && width() <= minimumSizeHint().width() + 2;
    const bool heldTall = isWindow() && height() <= minimumSizeHint().height() + 2;
    _columns = std::clamp(columns, 1, kDialViewCount);
    QSettings().setValue("dialWindow/columns", _columns);
    PlaceButtons();
    if (!isWindow()) return;
    _buttonGrid->invalidate();
    centralWidget()->layout()->activate();
    layout()->activate();   // the window's smallest size now follows the new layout
    if (heldWide || heldTall) resize(heldWide ? kUsualWidth : width(), heldTall ? kUsualHeight : height());
}

void TuningDialWindow::AddLayoutMenus(QMenu& menu) {
    // Only the column counts that give a different number of rows: with 18 buttons, 7 columns is no shorter than 6.
    std::vector<int> choices;
    for (int columns = 1; columns <= kDialViewCount; ++columns) {
        const auto rows = [](int c) { return (kDialViewCount + c - 1) / c; };
        if (columns == 1 || rows(columns) != rows(columns - 1)) choices.push_back(columns);
    }
    const auto add = [this](QMenu* sub, int columns, int shown) {
        QAction* action = sub->addAction(QString::number(shown));
        action->setCheckable(true);
        action->setChecked(columns == _columns);
        connect(action, &QAction::triggered, this, [this, columns] { SetButtonColumns(columns); });
    };
    QMenu* rows = menu.addMenu(QStringLiteral("Button rows"));
    for (auto it = choices.rbegin(); it != choices.rend(); ++it) add(rows, *it, (kDialViewCount + *it - 1) / *it);
    QMenu* columns = menu.addMenu(QStringLiteral("Button columns"));
    for (const int choice : choices) add(columns, choice, choice);
}

QString TuningDialWindow::Key(const char* name) const {
    return _alone ? QStringLiteral("dialWindow/alone/%1/%2").arg(_aloneView).arg(QLatin1String(name))
                  : QStringLiteral("dialWindow/%1").arg(QLatin1String(name));
}

void TuningDialWindow::SelectView(DialView view) {
    _following = false;
    _view = view;
    CheckButton();
    if (!_alone) QSettings().setValue("dialWindow/view", static_cast<int>(view));
    Refresh();
}

int TuningDialWindow::VolumeReceiver(const DialRadioState& state) {
    if (!state.rx2On) _volumeReceiver = 0;   // RX2 can be switched off while it is selected here
    return _volumeReceiver;
}

void TuningDialWindow::CheckButton() { _viewButtons[static_cast<size_t>(_view)]->setChecked(true); }

void TuningDialWindow::LeaveCt() { _following = false; }

void TuningDialWindow::FollowCt(const std::optional<CtDialScreen>& ct) {
    if (!ct) {   // the CT left T1's screens: keep the screen and choices taken from it
        _following = false;
        _ctScreen.clear();
        _ctChoice.clear();
        return;
    }
    int view = -1;
    for (int i = 0; i < kDialViewCount; ++i) {
        if (ct->screen == QLatin1String(kViews[static_cast<size_t>(i)].screen)) view = i;
    }
    if (view < 0) {   // a screen from a newer plugin
        _following = false;
        return;
    }
    // What is chosen on the CT is only in the screen's text. A screen without it (transmit, say) changes nothing.
    const DialFace& face = ct->face;
    QString choice;
    int number = -1;
    switch (static_cast<DialView>(view)) {
        case DialView::Rx1:
        case DialView::Rx2:
            for (size_t i = 0; i < kStepsHz.size(); ++i) {
                if (face.footer == QStringLiteral("step %1").arg(StepText(kStepsHz[i]))) number = static_cast<int>(i);
            }
            break;
        case DialView::Volume:
            if (face.header.startsWith(QLatin1String("RX1"))) number = 0;
            if (face.header.startsWith(QLatin1String("RX2"))) number = 1;
            break;
        case DialView::Filter:
            for (size_t i = 0; i < kFilterStepsHz.size(); ++i) {
                if (face.footer == QStringLiteral("step %1 Hz").arg(kFilterStepsHz[i])) number = static_cast<int>(i);
            }
            break;
        case DialView::Noise:
            for (size_t i = 0; i < kNoise.size(); ++i) {
                if (face.main == QLatin1String(kNoise[i])) number = static_cast<int>(i);
            }
            break;
        case DialView::Spots:
            if (face.footer.endsWith(QLatin1String("to tune"))) choice = face.main;
            break;
        case DialView::Decodes:
            if (face.header.startsWith(QLatin1String("DECODE "))) number = face.header.mid(7).section('/', 0, 0).toInt() - 1;
            break;
        case DialView::Clock:
            if (face.middle.startsWith(QLatin1String("FT8"))) number = 0;
            else if (face.middle.startsWith(QLatin1String("FT4"))) number = 1;
            else if (face.footer.endsWith(QLatin1String("for FT8"))) number = 2;
            break;
        case DialView::WorldClock: {
            const auto places = LoadWorldPlaces();
            for (size_t i = 0; i < places.size(); ++i) {
                QString name = places[i].name;   // as the plugin sends it: these characters separate the command's fields
                name.replace(';', ' ').replace(',', ' ').replace(':', ' ');
                if (face.header == name) number = static_cast<int>(i);
            }
            break;
        }
        default: break;
    }
    if (number >= 0) choice = QString::number(number);
    const bool newScreen = ct->screen != _ctScreen;
    if (!newScreen && (choice.isEmpty() || choice == _ctChoice)) return;
    _ctScreen = ct->screen;
    _ctChoice = choice;
    _view = static_cast<DialView>(view);
    if (number >= 0) {
        if (_view == DialView::Rx1 || _view == DialView::Rx2) _step = number;
        if (_view == DialView::Volume) _volumeReceiver = number;
        if (_view == DialView::Filter) _filterStep = number;
        if (_view == DialView::Noise) _pick.noise = number;
        if (_view == DialView::Decodes) _pick.decode = number;
        if (_view == DialView::Clock) _pick.clockCycle = number;
        if (_view == DialView::WorldClock) _pick.worldPlace = number;
    } else if (_view == DialView::Spots && !choice.isEmpty()) {
        _pick.spotCall = choice;
    }
    _following = true;
    CheckButton();
}

DialRadioState TuningDialWindow::Read() {
    DialRadioState state = _host.state();
    if (_host.details) _host.details(_view, state);
    if (state.utcMs == 0) state.utcMs = QDateTime::currentMSecsSinceEpoch();
    const long long now = state.utcMs;

    _pick.filterStepHz = kFilterStepsHz[static_cast<size_t>(_filterStep)];
    if (!state.transmitting) _wasKeyed = false;
    else {
        _pick.txPeakWatts = _wasKeyed ? std::max(_pick.txPeakWatts, state.txWatts) : state.txWatts;
        _wasKeyed = true;
    }

    if (_pick.rotatorPicked >= 0 && now - _rotatorPickedAt >= kRotatorPickExpiresMs) _pick.rotatorPicked = -1;
    if (!state.rotator.connected) {
        _pick.rotatorPicked = -1;
        _rotatorMovedFrom = -1;
        _rotatorAskedAt = _rotatorMovedAt = 0;
    } else if (state.rotator.azimuthKnown) {
        const int moved = _rotatorMovedFrom < 0 ? 0 : std::abs(std::remainder(state.rotator.azimuthDeg - _rotatorMovedFrom, 360.0));
        if (_rotatorMovedFrom < 0) _rotatorMovedFrom = state.rotator.azimuthDeg;
        else if (moved >= kRotatorMovedDegrees) {
            _rotatorMovedFrom = state.rotator.azimuthDeg;
            _rotatorMovedAt = now;
        }
    }
    _pick.rotatorMoving = (_rotatorMovedAt != 0 && now - _rotatorMovedAt < kRotatorMovingMs)
                          || (_rotatorAskedAt != 0 && now - _rotatorAskedAt < kRotatorAskedMs);
    if (!_pick.rotatorNote.isEmpty() && now - _rotatorNoteAt >= kRotatorNoteMs) _pick.rotatorNote.clear();
    return state;
}

int TuningDialWindow::SpotIndex(const DialRadioState& state) const { return SpotAt(state.spots, _pick.spotCall); }

void TuningDialWindow::Turn(int clicks) {
    if (clicks == 0 || !_host.state) return;
    const DialRadioState state = Read();
    switch (_view) {
        case DialView::Volume: {
            const int rx = VolumeReceiver(state);
            const int from = state.volumePercent[static_cast<size_t>(rx)];
            const int next = std::clamp(from + clicks, 0, 100);
            if (next != from && _host.setVolume) _host.setVolume(rx, next);
            break;
        }
        case DialView::Rx1:
        case DialView::Rx2: {
            const int rx = _view == DialView::Rx2 ? 1 : 0;
            // Locked while transmitting, and never tunes a receiver that is not running.
            if (!state.connected || state.transmitting || (rx == 1 && !state.rx2On)) return;
            const long long from = state.frequencyHz[static_cast<size_t>(rx)];
            const long long next = DialTunedHz(from, clicks * kStepsHz[static_cast<size_t>(_step)]);
            if (from > 0 && next != from && _host.tune) _host.tune(rx, next);
            break;
        }
        case DialView::Filter: {
            if (!state.connected || state.filterWidthHz <= 0) return;
            const int next = std::clamp(state.filterWidthHz + clicks * _pick.filterStepHz, kMinFilterHz, kMaxFilterHz);
            if (next != state.filterWidthHz && _host.setFilterWidth) _host.setFilterWidth(next);
            break;
        }
        case DialView::Squelch: {
            if (!state.connected || state.squelchPercent < 0) return;
            const int next = std::clamp(state.squelchPercent + clicks, 0, 100);
            if (next != state.squelchPercent && _host.setSquelch) _host.setSquelch(next);
            break;
        }
        case DialView::Agc: {
            if (!state.connected) return;
            for (int i = 0; i < static_cast<int>(kAgc.size()); ++i) {
                if (state.agc != QLatin1String(kAgc[static_cast<size_t>(i)].first)) continue;
                const int next = std::clamp(i + clicks, 0, static_cast<int>(kAgc.size()) - 1);
                if (next != i && _host.setAgc) _host.setAgc(QString::fromLatin1(kAgc[static_cast<size_t>(next)].first));
                break;
            }
            break;
        }
        case DialView::Noise:
            _pick.noise = ((_pick.noise + clicks) % 4 + 4) % 4;
            LeaveCt();
            break;
        case DialView::Spots: {
            if (state.spots.empty()) return;
            const int next = std::clamp(SpotIndex(state) + clicks, 0, static_cast<int>(state.spots.size()) - 1);
            _pick.spotCall = state.spots[static_cast<size_t>(next)].call;
            LeaveCt();
            break;
        }
        case DialView::Decodes:
            if (state.decodes.empty()) return;
            _pick.decode = std::clamp(_pick.decode + clicks, 0, static_cast<int>(state.decodes.size()) - 1);
            LeaveCt();
            break;
        case DialView::Rotator: {   // only picks a bearing: nothing moves until a click
            if (!state.rotator.connected || !state.rotator.azimuthKnown) return;
            const int from = _pick.rotatorPicked >= 0 ? _pick.rotatorPicked : state.rotator.azimuthDeg;
            _pick.rotatorPicked = ((from + clicks * kRotatorDegreesPerClick) % 360 + 360) % 360;
            _rotatorPickedAt = state.utcMs;
            LeaveCt();
            break;
        }
        case DialView::WorldClock: {
            const int count = static_cast<int>(LoadWorldPlaces().size());
            _pick.worldPlace = ((_pick.worldPlace + clicks) % count + count) % count;
            LeaveCt();
            break;
        }
        default: return;   // display only
    }
    Refresh();
}

void TuningDialWindow::Tap() {
    if (!_host.state) return;
    const DialRadioState state = Read();
    switch (_view) {
        case DialView::Volume:
            if (state.rx2On) _volumeReceiver = 1 - VolumeReceiver(state);
            LeaveCt();
            break;
        case DialView::Rx1:
        case DialView::Rx2:
            _step = (_step + 1) % static_cast<int>(kStepsHz.size());
            QSettings().setValue(Key("step"), _step);
            LeaveCt();
            break;
        case DialView::Filter:
            _filterStep = (_filterStep + 1) % static_cast<int>(kFilterStepsHz.size());
            QSettings().setValue(Key("filterStep"), _filterStep);
            LeaveCt();
            break;
        case DialView::Clock:
            _pick.clockCycle = (_pick.clockCycle + 1) % 3;
            QSettings().setValue(Key("clockCycle"), _pick.clockCycle);
            LeaveCt();
            break;
        case DialView::WorldClock:
            _pick.worldPlace = 0;
            LeaveCt();
            break;
        case DialView::Squelch:
            if (state.connected && _host.setSquelchOn) _host.setSquelchOn(!state.squelchOn);
            break;
        case DialView::Noise:
            if (state.connected && _host.setNoise) _host.setNoise(_pick.noise, !state.noise[static_cast<size_t>(_pick.noise)]);
            break;
        case DialView::Spots: {
            if (!state.connected || state.transmitting || state.spots.empty()) return;
            const DialSpot& spot = state.spots[static_cast<size_t>(SpotIndex(state))];
            // Following the CT, never tune to another station than the one shown (its spot may not be in this list).
            if (_following && spot.call != _pick.spotCall) return;
            const long long hz = spot.hz;
            if (hz >= kMinTuneHz && hz <= kMaxTuneHz && _host.tune) _host.tune(0, hz);
            break;
        }
        case DialView::Rotator: {
            if (!state.rotator.connected) return;
            // Go to the picked bearing if the antenna is still; in every other case, stop. The bearing is the one chosen
            // here, never the CT's.
            const int picked = _pick.rotatorPicked;
            _pick.rotatorPicked = -1;
            LeaveCt();
            if (picked >= 0 && !_pick.rotatorMoving) {
                _pick.rotatorNote = _host.rotatorGo ? _host.rotatorGo(picked) : QString();
                _rotatorNoteAt = state.utcMs;
                _rotatorAskedAt = _pick.rotatorNote.isEmpty() ? state.utcMs : 0;
            } else {
                if (_host.rotatorStop) _host.rotatorStop();
                _rotatorAskedAt = _rotatorMovedAt = 0;
            }
            break;
        }
        default: return;   // display only
    }
    Refresh();
}

void TuningDialWindow::Refresh() {
    if (!_host.state) return;
    if (++_lookTick % 5 == 0) _screen->SyncLook();   // keeps up with the remembered look
    const auto ct = _host.ctDial ? _host.ctDial() : std::nullopt;
    FollowCt(ct);
    const DialRadioState state = Read();
    const DialFace face = _following ? ct->face
                                     : BuildDialFace(state, _view, VolumeReceiver(state), kStepsHz[static_cast<size_t>(_step)], _pick);
    const DialFace& old = _screen->Face();
    if (!(face == old)) {
        _screen->SetFace(face);
    }
}

void TuningDialWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    Refresh();
    _refresh->start();
}

void TuningDialWindow::hideEvent(QHideEvent* event) {
    _refresh->stop();
    QMainWindow::hideEvent(event);
}

} // namespace hl2::gui
