#pragma once

#include <QObject>
#include <QString>

#include <memory>

#include "hl2/cat/kenwood_cat.hpp"

class QSerialPort;
class QTimer;

namespace hl2::gui {

/// Everything the user can set for one CAT serial port (Settings > CAT). Persisted per port under cat/portN/.
struct CatPortConfig {
    bool enabled = false;
    QString portName;      // "COM3", or a virtual COM port from a pair (com0com etc.)
    int baud = 9600;
    int dataBits = 8;      // 7 or 8
    int parity = 0;        // 0 none, 1 even, 2 odd
    int stopBits = 1;      // 1 or 2
    int flowControl = 0;   // 0 none, 1 hardware (RTS/CTS), 2 software (XON/XOFF)
    int rigId = 19;        // what ID; reports: 19 TS-2000, 20 TS-480, 13 TS-50S, 900 SDR-1000

    /// Puts any value that is not one of the choices Settings offers back to its default (a damaged or hand-edited settings file must not
    /// become an out-of-list combo index that the next Apply would save as the first entry). Called by Load; header-only so tests can reach it.
    void Sanitize() {
        if (dataBits != 7 && dataBits != 8) dataBits = 8;
        if (parity < 0 || parity > 2) parity = 0;
        if (stopBits != 1 && stopBits != 2) stopBits = 1;
        if (flowControl < 0 || flowControl > 2) flowControl = 0;
        if (baud <= 0) baud = 9600;
    }
    /// Loads port `index` (0-based; stored as cat/port1.. cat/port3).
    static CatPortConfig Load(int index);
    void Save(int index) const;
    [[nodiscard]] bool operator==(const CatPortConfig&) const = default;
    /// "9600 8N1" style summary.
    [[nodiscard]] QString FramingText() const;
};

/// One CAT serial port: owns the QSerialPort and its own KenwoodCatParser (so ports never share partial commands),
/// reads bytes, feeds the parser, writes the replies. All on the GUI thread (QSerialPort is event-driven), so the
/// ICatHost the parser talks to may touch widgets directly. If the port can't be opened, or a USB serial adapter is
/// unplugged, it keeps retrying every few seconds while the port is enabled.
class CatSerialPort : public QObject {
    Q_OBJECT
public:
    CatSerialPort(int index, hl2::cat::ICatHost& host, QObject* parent = nullptr);
    ~CatSerialPort() override;

    /// Applies a new configuration: closes the port, and opens it again if `config.enabled`.
    void Apply(const CatPortConfig& config);

    [[nodiscard]] const CatPortConfig& Config() const { return _config; }
    /// Human-readable state: "Off", "Open - COM3 9600 8N1", "Cannot open COM3: Access denied - retrying", ...
    [[nodiscard]] QString Status() const { return _status; }
    [[nodiscard]] bool IsOpen() const;
    /// Number of complete commands answered since the port was opened.
    [[nodiscard]] quint64 CommandCount() const { return _commandCount; }

signals:
    void StatusChanged(int portIndex, const QString& status);
    /// The port was open and has now closed (reconfigured, disabled, unplugged...). MainWindow ends any CAT
    /// transmission this port had started - a crashed client or a pulled adapter must never leave TX keyed.
    void PortClosed(int portIndex);
    /// One line of CAT traffic for the monitor in Settings: `received` = bytes from the client, else our reply.
    void Traffic(int portIndex, bool received, const QString& text);

private:
    void TryOpen();
    void Close(bool deferDelete = true);
    void SetStatus(const QString& status);
    void OnReadyRead();
    void OnError();

    int _index;
    hl2::cat::KenwoodCatParser _parser;
    CatPortConfig _config;
    std::unique_ptr<QSerialPort> _port;
    QTimer* _retryTimer = nullptr;
    QString _status = "Off";
    quint64 _commandCount = 0;
};

} // namespace hl2::gui
