#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QMap>
#include <optional>
#include <vector>

// The parts of the KiwiSDR network protocol needed to hear and tune a receiver. Our own code.
namespace hl2::kiwi {

constexpr int DefaultPort = 8073;

struct Address {
    QString host;
    int port = DefaultPort;
};
// "host", "host:port" or "http://host:port/...". Nothing when there is no usable host.
[[nodiscard]] std::optional<Address> ParseAddress(const QString& text);

// The mode names are the ones RX1's mode list shows. Unknown names are treated as USB.
struct Tuning {
    double frequencyKhz = 14074.0;
    QString mode = "USB";
    int width = 0;   // filter width in Hz; 0 is the usual width for the mode
};
[[nodiscard]] QString TuneCommand(const Tuning& tuning);

// The part of the spectrum heard in a mode, in Hz either side of the tuned frequency.
struct Passband {
    QString mode;   // the receiver's own name for it
    int low = 300;
    int high = 2700;
};
[[nodiscard]] Passband PassbandFor(const QString& mode, int width = 0);

// The waterfall: what is shown, and reading a line of it.
constexpr int MaxZoom = 14;
struct View {
    int zoom = 0;              // the span is the whole receiver halved this many times
    double centreKhz = 15000;
};
[[nodiscard]] QStringList WaterfallSetup(const View& view);
[[nodiscard]] QString ViewCommand(const View& view);
// The body of a "W/F" frame: one level in dBm for each point across the span. Empty for a frame too short.
[[nodiscard]] std::vector<float> ParseWaterfall(const QByteArray& body, int calibration);

[[nodiscard]] QString AuthCommand(const QString& password);
[[nodiscard]] QStringList SetupCommands(const Tuning& tuning);

// The body of a "MSG" frame, after the three-letter tag: space-separated key=value pairs.
[[nodiscard]] QMap<QString, QString> ParseMessage(const QByteArray& body);

struct SoundFrame {
    double dbm = -127.0;
    bool overload = false;
    std::vector<float> samples;   // mono, -1..1
};
// The body of a "SND" frame. Nothing for a frame too short, compressed or two-channel: none of those is asked for.
[[nodiscard]] std::optional<SoundFrame> ParseSound(const QByteArray& body);

[[nodiscard]] QString RefusalText(int badp);

} // namespace hl2::kiwi
